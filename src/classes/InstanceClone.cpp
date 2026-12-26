#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/blockgrid/Persistence.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "terrain/ScenePersistence.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		using CloneMap = std::unordered_map<const Instance *, std::shared_ptr<Instance>>;

		std::vector<std::shared_ptr<Instance>> CollectCloneSources(const std::shared_ptr<Instance> &SourceRoot) {
			std::vector<std::shared_ptr<Instance>> SourceNodes;
			std::vector<std::pair<std::shared_ptr<Instance>, std::size_t>> Pending{{SourceRoot, 1}};
			while (!Pending.empty()) {
				auto [Source, Depth] = std::move(Pending.back());
				Pending.pop_back();
				if (Depth > MaximumProtocolJsonDepth)
					throw std::length_error(std::format("Cannot clone {}: subtree exceeds maximum depth", SourceRoot->GetClassName()));
				if (SourceNodes.size() == MaximumPersistenceObjects)
					throw std::length_error(std::format("Cannot clone {}: subtree exceeds maximum object count", SourceRoot->GetClassName()));
				Source->AssertIsAlive();
				auto *Definition = InstanceClassRegistry::GetDefinition(Source.get());
				if (!Definition || !Definition->EditorVisible || !InstanceClassRegistry::IsConstructible(*Definition))
					throw std::invalid_argument(std::format("Cannot clone {}: class is not cloneable", Source->GetClassName()));
				if (!Source->GetArchivable())
					throw std::invalid_argument(std::format("Cannot clone {} '{}': Archivable is false", Source->GetClassName(), Source->GetName()));
				SourceNodes.push_back(Source);
				for (auto Child = Source->Children.rbegin(); Child != Source->Children.rend(); ++Child)
					if (!dynamic_cast<Terrain *>(Child->get())) Pending.emplace_back(*Child, Depth + 1);
			}
			return SourceNodes;
		}

		// Terrain shells are recreated by their worlds. The owning regions
		// share one identity and one aggregate artifact budget for this clone.
		struct CloneTerrain {
			std::optional<ProjectId> Identity;
			std::size_t Bytes = 0, Owners = 0;

			void CopyRegion(SpatialRegion &Region, Instance &Copy, std::size_t Index) {
				const auto Owner = Region.GetTerrain();
				if (Owner && (Owner->GetField().GetRevision() || Owner->GetField().GetGrid() != terrain::GridSpec{})) {
					if (!Identity) Identity = ProjectId::New();
					const auto Id = static_cast<std::uint32_t>(Index + 1);
					const auto Capture = terrain::CaptureDomainTerrain(Region, *Identity, Id);
					if (!Capture || ++Owners > terrain::MaximumDomainTerrainBindings ||
						Capture->ClosureBytes > terrain::MaximumTerrainClosureBytes - Bytes)
						throw std::length_error("[Spatial:Clone] Domain terrain exceeds the clone budget");
					Bytes += Capture->ClosureBytes;
					auto &NewRegion = static_cast<SpatialRegion &>(Copy);
					(void)NewRegion.GetTerrain();
					NewRegion.RestoreTerrainField(terrain::LoadDomainTerrain(*Identity, Id, Capture->ManifestDigest,
						[&](const terrain::TerrainArtifactId &Artifact, std::size_t Bound) {
							return terrain::ReadCapturedTerrainArtifact(Capture->Artifacts, Artifact, Bound);
						}));
				}
			}
		};

		void CopyCloneProperties(const std::shared_ptr<Instance> &Source, const std::shared_ptr<Instance> &Copy,
			const CloneMap &Remapped) {
			auto *Definition = InstanceClassRegistry::GetDefinition(Source.get());
			std::vector<std::string> PropertyNames;
			PropertyNames.reserve(Definition->AllProperties.size());
			for (const auto &[Name, Property] : Definition->AllProperties)
				if (Name != "Parent" && Name != "Name" && Name != "SourceVersion" &&
					Name != "GuiTemplateSourceId" && Name != "GuiTemplateSourceDigest" && Name != "GuiTemplateSourceVersion" &&
					!Property->Signal && Property->Read && Property->Write &&
					Property->WritePermission != Enums::Permission::Never)
					PropertyNames.push_back(Name);
			std::sort(PropertyNames.begin(), PropertyNames.end());
			for (const auto &Name : PropertyNames) {
				auto *Property = Definition->AllProperties.at(Name);
				if (Property->ReadObjectReference && Property->WriteObjectReference) {
					auto Referenced = Property->ReadObjectReference(Source.get());
					if (Referenced) if (auto Found = Remapped.find(Referenced.get()); Found != Remapped.end())
						Referenced = Found->second;
					Property->WriteObjectReference(Copy.get(), std::move(Referenced));
				} else if (Property->PersistencePolicy != InstanceProperty::Persistence::Saved) {
					const auto Status = Copy->ApplyPropertyMutation(
						Name, Property->Read(Source.get()), Enums::Permission::Engine,
						ScriptSecurityContext::CoreTrusted()
					);
					if (Status != MutationStatus::Success)
						throw std::invalid_argument(std::format("property {} could not be copied", Name));
				}
			}
		}
	}

	void Instance::MarkPersistenceSubtreeArchivable() {
		if (dynamic_cast<Terrain *>(this)) return;
		Archivable = true;
		for (const auto &Child : Children) Child->MarkPersistenceSubtreeArchivable();
	}

	std::shared_ptr<Instance> Instance::Clone() {
		AssertIsAlive();
		auto SourceRoot = shared_from_this();
		auto SourceDataModel = GetDataModel();
		if (SourceDataModel && SourceDataModel->IsProtectedService(SourceRoot))
			throw std::invalid_argument(std::format("Cannot clone {}: class is a protected service", GetClassName()));

		const auto SourceNodes = CollectCloneSources(SourceRoot);

		blockgrid::SegmentCapture GridSegments;
		for (const auto &Source : SourceNodes)
			if (const auto *Region = dynamic_cast<SpatialRegion *>(Source.get()))
				if (const auto Owner = Region->GetTerrain(); Owner && Owner->GetRegionSource())
					throw std::invalid_argument("[Spatial:Clone] Source-backed domains require an explicitly new logical source slot");
		std::string Encoded = InstanceSerialization::SerializeClone(SourceRoot,&GridSegments);
		if (Encoded.size() > MaximumProtocolDocumentBytes)
			throw std::length_error(std::format("Cannot clone {}: semantic state exceeds its byte limit", GetClassName()));
		std::istringstream Input(std::move(Encoded));
		InstanceSerialization::DeserializationState State;
		{
			ScopedChangeJournalSuppression Suppression;
			State = InstanceSerialization::DeserializeClone(InstanceSerialization::InstanceFormat::Json, Input,&GridSegments.Parts);
		}
		if (!State.Ok || !State.Instance) {
			const auto Reason = State.Errors.empty() ? std::string("persistent state could not be reconstructed") : State.Errors.front();
			throw std::invalid_argument(std::format("Cannot clone {}: {}", GetClassName(), Reason));
		}

		auto CloneRoot = State.Instance;
		std::vector<std::shared_ptr<Instance>> CloneNodes{CloneRoot};
		CloneRoot->CollectDescendants(CloneNodes);
		std::erase_if(CloneNodes, [](const auto &Node) { return dynamic_cast<Terrain *>(Node.get()) != nullptr; });
		if (CloneNodes.size() != SourceNodes.size()) {
			CloneRoot->Destroy();
			throw std::runtime_error(std::format("Cannot clone {}: reconstructed subtree is inconsistent", GetClassName()));
		}
		CloneMap Remapped;
		Remapped.reserve(SourceNodes.size());
		for (std::size_t Index = 0; Index < SourceNodes.size(); ++Index)
			Remapped.emplace(SourceNodes[Index].get(), CloneNodes[Index]);

		try {
			ScopedChangeJournalSuppression Suppression;
			CloneTerrain TerrainState;
			for (std::size_t Index = 0; Index < SourceNodes.size(); ++Index) {
				auto &Source = SourceNodes[Index];
				auto &Copy = CloneNodes[Index];
				if (auto *Region = dynamic_cast<SpatialRegion *>(Source.get()))
					TerrainState.CopyRegion(*Region, *Copy, Index);
				CopyCloneProperties(Source, Copy, Remapped);
				if (const auto Script = std::dynamic_pointer_cast<LuaSourceContainer>(Source)) {
					const auto ScriptCopy = std::dynamic_pointer_cast<LuaSourceContainer>(Copy);
					if (!ScriptCopy) throw std::logic_error("Script clone class is inconsistent");
					ScriptSecurityScope NativeClone(ScriptSecurityContext::CoreTrusted());
					Script->CopyRuntimeScriptCodeTo(*ScriptCopy);
				}
			}
		} catch (const std::exception &Error) {
			auto Reason = std::string(Error.what());
			if (Reason.size() > 512) Reason = Reason.substr(0, 499) + "...<truncated>";
			CloneRoot->Destroy();
			throw std::invalid_argument(std::format("Cannot clone {}: {}", GetClassName(), Reason));
		} catch (...) {
			CloneRoot->Destroy();
			throw std::invalid_argument(std::format("Cannot clone {}: semantic state copy failed", GetClassName()));
		}
		return CloneRoot;
	}
}
