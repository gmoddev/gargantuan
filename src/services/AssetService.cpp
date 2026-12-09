// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/services/AssetService.hpp"

#include "assets/AssetImporter.hpp"
#include "assets/PreparedTextureArtifact.hpp"
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "gargantuan/assets/PreparedMeshCooker.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/ImageLabel.hpp"
#include "gargantuan/classes/AttachmentMesh.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/ReflectionProbe.hpp"
#include "gargantuan/classes/Sky.hpp"
#include "gargantuan/classes/Sound.hpp"
#include "gargantuan/classes/TextLabel.hpp"
#include "gargantuan/filesystem/BaseFilesystem.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "serialization/JsonCodec.hpp"

#include <SDL3/SDL.h>
#include <lua.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <mutex>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>

namespace gargantuan {
	namespace {
		using Json = nlohmann::ordered_json;
		constexpr std::uint32_t CatalogVersion = 2;
		constexpr std::uint32_t PreparedCatalogVersion = 3;
		constexpr std::uint32_t LegacyCatalogVersion = 1;
		constexpr std::string_view CatalogPath = ".gargantuan/assets/catalog.json";
		constexpr std::string_view ArtifactDirectory = ".gargantuan/assets/artifacts";
		constexpr std::string_view DefaultFontReference = "builtin://font/default";
		constexpr std::string_view MissingImageReference = "builtin://image/missing";
		constexpr std::string_view DefaultMaterialReference = "builtin://material/default";
		constexpr std::string_view RuntimeCatalogFormat = "GargantuanRuntimeAssets";
		constexpr std::uint32_t RuntimeCatalogVersion = 1;
		constexpr std::uint32_t PreparedRuntimeCatalogVersion = 2;
		constexpr std::size_t PreparedOwnerLimit = 16 * 1024 * 1024;

		using TextureRoles = std::unordered_map<AssetId, std::uint8_t, AssetIdHash>;
		TextureRoles PreparedRoles(const std::unordered_map<std::string, AssetRecord> &Records) {
			TextureRoles Result;
			std::unordered_set<AssetId, AssetIdHash> Normals;
			for (const auto &[Reference, Record] : Records) {
				(void)Reference;
				if (!Record.Asset || (Record.State != AssetState::Ready && Record.State != AssetState::Stale)) continue;
				const auto *Material = std::get_if<ImportedMaterial>(Record.Asset.get());
				if (!Material) continue;
				if (Material->NormalTexture) Normals.insert(*Material->NormalTexture);
				if (Material->AlphaMode == AssetMaterialAlphaMode::Mask) continue;
				for (const auto &Id : {Material->BaseColorTexture, Material->EmissiveTexture}) if (Id) Result[*Id] |= 2;
				for (const auto &Id : {Material->MetallicRoughnessTexture, Material->OcclusionTexture}) if (Id) Result[*Id] |= 1;
			}
			// The current ordinary linear slot also serves normals. Do not allow a
			// linear-data artifact to replace a shared normal's unqualified filter.
			for (const auto Id : Normals) if (auto At = Result.find(Id); At != Result.end()) At->second &= ~1u;
			return Result;
		}
		std::vector<RenderPreparedTextureKey> PreparedKeys(std::uint8_t Roles) {
			std::vector<RenderPreparedTextureKey> Result;
			if (Roles & 1) Result.push_back({RenderPreparedTextureSemantic::LinearData});
			if (Roles & 2) Result.push_back({RenderPreparedTextureSemantic::SrgbColor});
			return Result;
		}

		std::optional<AssetId> ImportedMaterial::*MaterialTextureBinding(AssetImportBindingKind Kind) {
			switch (Kind) {
				case AssetImportBindingKind::MaterialBaseColorTexture: return &ImportedMaterial::BaseColorTexture;
				case AssetImportBindingKind::MaterialNormalTexture: return &ImportedMaterial::NormalTexture;
				case AssetImportBindingKind::MaterialMetallicRoughnessTexture: return &ImportedMaterial::MetallicRoughnessTexture;
				case AssetImportBindingKind::MaterialEmissiveTexture: return &ImportedMaterial::EmissiveTexture;
				case AssetImportBindingKind::MaterialOcclusionTexture: return &ImportedMaterial::OcclusionTexture;
				default: return nullptr;
			}
		}

		struct AssetImportThreadCleanup final {
			~AssetImportThreadCleanup() { SDL_CleanupTLS(); }
		};

		std::string ExpandRuntimeCatalog(std::string_view Text) {
			auto Parsed = JsonCodec::Parse(Text, 1024 * 1024, "runtime asset catalog");
			if (!Parsed || !Parsed->is_object() || Parsed->size() != 3 ||
				!Parsed->contains("Format") || !(*Parsed)["Format"].is_string() ||
				(*Parsed)["Format"].get_ref<const std::string &>() != RuntimeCatalogFormat ||
				!Parsed->contains("Version") || !(*Parsed)["Version"].is_number_unsigned() ||
				((*Parsed)["Version"] != RuntimeCatalogVersion &&
				 (*Parsed)["Version"] != PreparedRuntimeCatalogVersion) ||
				!Parsed->contains("Assets") || !(*Parsed)["Assets"].is_array() ||
				(*Parsed)["Assets"].size() > AssetLimits::MaximumCatalogRecords)
				throw std::runtime_error("Runtime asset catalog format is invalid or unsupported");

			const bool Prepared = (*Parsed)["Version"] == PreparedRuntimeCatalogVersion;
			Json Expanded = Json::array();
			for (const auto &Record : (*Parsed)["Assets"]) {
				if (!Record.is_object() || Record.size() != (Prepared ? 10u : 8u) ||
					!Record.contains("AssetId") || !Record["AssetId"].is_string() ||
					!Record.contains("Reference") || !Record["Reference"].is_string() ||
					!Record.contains("Kind") || !Record["Kind"].is_string() ||
					!Record.contains("Name") || !Record["Name"].is_string() ||
					!Record.contains("ContentId") || !Record["ContentId"].is_string() ||
					!Record.contains("ContentRevision") || !Record["ContentRevision"].is_number_unsigned() ||
					!Record.contains("State") || !Record["State"].is_string() ||
					!Record.contains("Dependencies") || !Record["Dependencies"].is_array())
					throw std::runtime_error("Runtime asset catalog record is malformed");
				const auto Id = Record["AssetId"].get<std::string>();
				const auto State = Record["State"].get<std::string>();
				if (State != "Ready" && State != "Stale")
					throw std::runtime_error("Runtime asset catalog contains unavailable content");
				Expanded.push_back({
					{"AssetId", Id}, {"Reference", Record["Reference"]}, {"Kind", Record["Kind"]},
					{"Name", Record["Name"]}, {"Source", "runtime"}, {"ContentId", Record["ContentId"]},
					{"ContentRevision", Record["ContentRevision"]}, {"State", Record["State"]},
					{"Diagnostic", nullptr}, {"SourceGroupId", Id}, {"LogicalKey", "asset"},
					{"PrimarySourceAsset", true}, {"Dependencies", Record["Dependencies"]},
				});
				if (Prepared) {
					if (!Record.contains("PreparedContentId") || !Record.contains("PreparedDiagnostic"))
						throw std::runtime_error("Runtime prepared asset metadata is incomplete");
					Expanded.back()["PreparedContentId"] = Record["PreparedContentId"];
					Expanded.back()["PreparedDiagnostic"] = Record["PreparedDiagnostic"];
				}
			}
			return Json({{"Version", Prepared ? PreparedCatalogVersion : CatalogVersion}, {"Assets", std::move(Expanded)}}).dump();
		}

		AssetDiagnostic Error(std::string Code, std::string Message) {
			if (Message.size() > AssetLimits::MaximumDiagnosticBytes) Message.resize(AssetLimits::MaximumDiagnosticBytes);
			return {std::move(Code), std::move(Message)};
		}

		std::string LowerExtension(const std::string &Source) {
			auto Extension = std::filesystem::path(Source).extension().string();
			std::ranges::transform(Extension, Extension.begin(), [](unsigned char Character) {
				return static_cast<char>(std::tolower(Character));
			});
			return Extension;
		}

		std::string DefaultName(const std::string &Source) {
			auto Name = std::filesystem::path(Source).stem().string();
			if (Name.empty()) Name = "Asset";
			if (Name.size() > AssetLimits::MaximumNameBytes) Name.resize(AssetLimits::MaximumNameBytes);
			return Name;
		}

		std::size_t AssetBytes(const ImportedAsset &Asset) {
			return std::visit([](const auto &Value) -> std::size_t {
				using T = std::decay_t<decltype(Value)>;
				if constexpr (std::is_same_v<T, ImportedImage>)
					return Value.Pixels ? Value.Pixels->size() : 0;
				else if constexpr (std::is_same_v<T, ImportedFont>)
					return Value.Bytes ? Value.Bytes->size() : 0;
				else if constexpr (std::is_same_v<T, ImportedMesh>)
					return (Value.Vertices ? Value.Vertices->size() * sizeof(RenderVertex) : 0) +
						(Value.Indices ? Value.Indices->size() * sizeof(std::uint32_t) : 0) +
						(Value.Primitives ? Value.Primitives->size() * sizeof(ImportedMeshPrimitive) : 0) +
						(Value.SkinInfluences ? Value.SkinInfluences->size() * sizeof(ImportedSkinInfluence) : 0) +
						(Value.Skeleton && Value.Skeleton->Joints
							? Value.Skeleton->Joints->size() * sizeof(ImportedSkeletonJoint) : 0);
				else if constexpr (std::is_same_v<T, ImportedCollision>)
					return (Value.Positions ? Value.Positions->size() * sizeof(glm::vec3) : 0) +
						(Value.Indices ? Value.Indices->size() * sizeof(std::uint32_t) : 0);
				else if constexpr (std::is_same_v<T, ImportedAudio>)
					return Value.Pcm16 ? Value.Pcm16->size() * sizeof(std::int16_t) : 0;
				else if constexpr (std::is_same_v<T, ImportedAnimation>) {
					std::size_t Bytes = sizeof(ImportedAnimation);
					if (Value.Tracks) for (const auto &Track : *Value.Tracks) {
						Bytes += sizeof(ImportedAnimationTrack) + Track.JointPath.size();
						if (Track.TranslationKeys) Bytes += Track.TranslationKeys->size() * sizeof(ImportedAnimationVectorKey);
						if (Track.RotationKeys) Bytes += Track.RotationKeys->size() * sizeof(ImportedAnimationRotationKey);
						if (Track.ScaleKeys) Bytes += Track.ScaleKeys->size() * sizeof(ImportedAnimationVectorKey);
					}
					return Bytes;
				} else return sizeof(ImportedMaterial);
			}, Asset);
		}

		AssetId StableChildId(AssetId Group, std::string_view LogicalKey) {
			std::vector<std::uint8_t> Identity;
			Identity.reserve(16 + LogicalKey.size());
			for (std::size_t Shift = 0; Shift < 8; ++Shift) Identity.push_back(static_cast<std::uint8_t>(Group.High >> (Shift * 8)));
			for (std::size_t Shift = 0; Shift < 8; ++Shift) Identity.push_back(static_cast<std::uint8_t>(Group.Low >> (Shift * 8)));
			Identity.insert(Identity.end(), LogicalKey.begin(), LogicalKey.end());
			const auto Hash = AssetContentId::Hash(Identity);
			AssetId Result;
			for (std::size_t Index = 0; Index < 8; ++Index) Result.High = (Result.High << 8) | Hash.Bytes[Index];
			for (std::size_t Index = 8; Index < 16; ++Index) Result.Low = (Result.Low << 8) | Hash.Bytes[Index];
			if (!Result.IsValid()) Result.Low = 1;
			return Result;
		}

		struct PreparedGraph {
			std::vector<AssetRecord> Records;
			std::unordered_map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>> Artifacts;
			std::size_t CpuBytes = 0;
		};

		std::expected<PreparedGraph, AssetDiagnostic> PrepareGraph(
			AssetImportGraphCandidate Candidate,
			AssetId GroupId,
			const std::string &Source,
			const std::string &RequestedName,
			const std::unordered_map<std::string, AssetRecord> &ExistingByKey
		) {
			if (!GroupId.IsValid() || Candidate.Nodes.empty() ||
				Candidate.Nodes.size() > AssetLimits::MaximumGeneratedAssets ||
				Candidate.Nodes.size() > AssetLimits::MaximumCatalogRecords ||
				Candidate.Diagnostics.size() > AssetLimits::MaximumImportDiagnostics)
				return std::unexpected(Error("GeneratedAssetLimit", "Import graph asset count is invalid or oversized"));
			std::unordered_map<std::string, AssetId> Ids;
			std::unordered_map<std::string, AssetKind> Kinds;
			Ids.reserve(Candidate.Nodes.size());
			Kinds.reserve(Candidate.Nodes.size());
			std::unordered_set<AssetId, AssetIdHash> UniqueIds;
			for (const auto &Node : Candidate.Nodes) {
				if (Node.LogicalKey.empty() || Node.LogicalKey.size() > AssetLimits::MaximumNameBytes ||
					!Kinds.emplace(Node.LogicalKey, Node.Kind).second)
					return std::unexpected(Error("InvalidLogicalKey", "Import graph contains an invalid or duplicate logical child key"));
				const auto Existing = ExistingByKey.find(Node.LogicalKey);
				const auto Id = Existing != ExistingByKey.end() ? Existing->second.Id :
					(Candidate.Nodes.size() == 1 && Node.LogicalKey == "asset" ? GroupId : StableChildId(GroupId, Node.LogicalKey));
				if (!Id.IsValid() || !UniqueIds.insert(Id).second)
					return std::unexpected(Error("AssetIdentityCollision", "Import graph produced a duplicate semantic AssetId"));
				Ids.emplace(Node.LogicalKey, Id);
			}
			if (!Ids.contains(Candidate.PrimaryLogicalKey))
				return std::unexpected(Error("InvalidImportGraph", "Import graph primary logical key is missing"));

			std::unordered_map<std::string, std::vector<std::string>> DependencyKeys;
			std::size_t DependencyCount = 0;
			for (const auto &Node : Candidate.Nodes) {
				auto &Edges = DependencyKeys[Node.LogicalKey];
				for (const auto &Binding : Node.Bindings) {
					if (!Ids.contains(Binding.LogicalKey) || Binding.LogicalKey == Node.LogicalKey)
						return std::unexpected(Error("InvalidDependency", "Import graph dependency target is missing or self-referential"));
					if (Binding.Kind == AssetImportBindingKind::MeshPrimitiveMaterial &&
						(Node.Kind != AssetKind::Mesh || Kinds.at(Binding.LogicalKey) != AssetKind::Material))
						return std::unexpected(Error("InvalidDependency", "Mesh primitive dependency must target a Material asset"));
					if (MaterialTextureBinding(Binding.Kind) &&
						(Node.Kind != AssetKind::Material || Kinds.at(Binding.LogicalKey) != AssetKind::Image))
						return std::unexpected(Error("InvalidDependency", "Material texture dependency must target an Image asset"));
					if (Binding.Kind == AssetImportBindingKind::AnimationSkeletonMesh &&
						(Node.Kind != AssetKind::Animation || Kinds.at(Binding.LogicalKey) != AssetKind::Mesh))
						return std::unexpected(Error("InvalidDependency", "Animation skeleton dependency must target a Mesh asset"));
					if (Binding.Kind == AssetImportBindingKind::MeshCollision &&
						(Node.Kind != AssetKind::Mesh || Kinds.at(Binding.LogicalKey) != AssetKind::Collision))
						return std::unexpected(Error("InvalidDependency", "Mesh collision dependency must target a Collision asset"));
					if (!std::ranges::contains(Edges, Binding.LogicalKey)) Edges.push_back(Binding.LogicalKey);
				}
				if (Edges.size() > AssetLimits::MaximumDependencies)
					return std::unexpected(Error("DependencyLimit", "Import graph dependency count exceeds its limit"));
				if (Edges.size() > AssetLimits::MaximumGraphDependencies -
					std::min(DependencyCount, AssetLimits::MaximumGraphDependencies))
					return std::unexpected(Error("DependencyLimit", "Import graph aggregate dependency count exceeds its limit"));
				DependencyCount += Edges.size();
			}
			std::unordered_map<std::string, std::uint8_t> Visit;
			std::function<bool(const std::string &)> IsAcyclic = [&](const std::string &Key) {
				auto &StateValue = Visit[Key];
				if (StateValue == 1) return false;
				if (StateValue == 2) return true;
				StateValue = 1;
				for (const auto &Dependency : DependencyKeys[Key]) if (!IsAcyclic(Dependency)) return false;
				StateValue = 2;
				return true;
			};
			for (const auto &[Key, Id] : Ids) { (void)Id; if (!IsAcyclic(Key))
				return std::unexpected(Error("DependencyCycle", "Import graph dependency cycle is not allowed")); }

			PreparedGraph Result;
			Result.Records.reserve(Candidate.Nodes.size());
			std::size_t ArtifactBytes = 0;
			for (auto &Node : Candidate.Nodes) {
				for (const auto &Binding : Node.Bindings) {
					const auto DependencyId = Ids.at(Binding.LogicalKey);
					if (Binding.Kind == AssetImportBindingKind::MeshPrimitiveMaterial) {
						auto *Mesh = std::get_if<ImportedMesh>(&Node.Asset);
						if (!Mesh || !Mesh->Primitives || Binding.TargetIndex >= Mesh->Primitives->size())
							return std::unexpected(Error("InvalidDependency", "Mesh material binding target is invalid"));
						auto Primitives = std::make_shared<std::vector<ImportedMeshPrimitive>>(*Mesh->Primitives);
						(*Primitives)[Binding.TargetIndex].Material = DependencyId;
						Mesh->Primitives = std::move(Primitives);
					} else if (Binding.Kind == AssetImportBindingKind::MeshCollision) {
						auto *Mesh = std::get_if<ImportedMesh>(&Node.Asset);
						if (!Mesh || Mesh->CollisionAsset)
							return std::unexpected(Error("InvalidDependency", "Mesh collision binding target is invalid or duplicated"));
						Mesh->CollisionAsset = DependencyId;
					} else if (Binding.Kind == AssetImportBindingKind::AnimationSkeletonMesh) {
						auto *Animation = std::get_if<ImportedAnimation>(&Node.Asset);
						if (!Animation) return std::unexpected(Error("InvalidDependency", "Animation skeleton binding target is invalid"));
						Animation->SkeletonAsset = DependencyId;
					} else {
						auto *Material = std::get_if<ImportedMaterial>(&Node.Asset);
						const auto Target = MaterialTextureBinding(Binding.Kind);
						if (!Material || !Target || Material->*Target)
							return std::unexpected(Error("InvalidDependency", "Material texture binding is invalid or duplicated"));
						Material->*Target = DependencyId;
					}
				}
				auto Artifact = EncodeAssetArtifact(Node.Asset, Node.Kind);
				if (!Artifact) return std::unexpected(Artifact.error());
				if (!*Artifact || (*Artifact)->size() > AssetLimits::MaximumArtifactBytes ||
					ArtifactBytes > AssetLimits::MaximumArtifactBytes - (*Artifact)->size())
					return std::unexpected(Error("ArtifactLimit", "Import graph canonical artifacts exceed their aggregate byte limit"));
				ArtifactBytes += (*Artifact)->size();
				const auto ContentId = AssetContentId::Hash(**Artifact);
				std::vector<AssetId> Dependencies;
				for (const auto &Key : DependencyKeys[Node.LogicalKey]) Dependencies.push_back(Ids.at(Key));
				const auto Existing = ExistingByKey.find(Node.LogicalKey);
				const bool Primary = Node.LogicalKey == Candidate.PrimaryLogicalKey;
				std::string Name = Existing != ExistingByKey.end() ? Existing->second.Name : Node.Name;
				if (Primary && Existing == ExistingByKey.end() && !RequestedName.empty()) Name = RequestedName;
				if (Name.empty()) Name = Primary ? DefaultName(Source) : "Generated Asset";
				if (Name.size() > AssetLimits::MaximumNameBytes) Name.resize(AssetLimits::MaximumNameBytes);
				const bool SameContent = Existing != ExistingByKey.end() && Existing->second.ContentId == ContentId;
				const bool SameDependencies = Existing != ExistingByKey.end() && Existing->second.Dependencies == Dependencies;
				std::uint64_t Revision = Existing == ExistingByKey.end() ? 1 : Existing->second.ContentRevision;
				if (Existing != ExistingByKey.end() && (!SameContent || !SameDependencies)) {
					if (Revision == std::numeric_limits<std::uint64_t>::max())
						return std::unexpected(Error("RevisionExhausted", "Asset content revision is exhausted"));
					++Revision;
				}
				auto Asset = std::make_shared<const ImportedAsset>(std::move(Node.Asset));
				AssetRecord Record{Ids.at(Node.LogicalKey), AssetReference::FromAssetId(Ids.at(Node.LogicalKey)), Node.Kind,
					std::move(Name), Source, ContentId, Revision, AssetState::Ready, std::nullopt,
					std::move(Dependencies), std::move(Asset), false};
				Record.SourceGroupId = GroupId;
				Record.LogicalKey = Node.LogicalKey;
				Record.PrimarySourceAsset = Primary;
				if (Primary && !Candidate.Diagnostics.empty()) Record.Diagnostic = Candidate.Diagnostics.front();
				const auto Bytes = AssetBytes(*Record.Asset);
				if (Bytes > AssetLimits::MaximumCpuCacheBytes ||
					Result.CpuBytes > AssetLimits::MaximumCpuCacheBytes - Bytes)
					return std::unexpected(Error("CacheLimit", "Import graph exceeds the bounded CPU cache"));
				Result.CpuBytes += Bytes;
				Result.Artifacts.insert_or_assign(ContentId.ToString(), *Artifact);
				Result.Records.push_back(std::move(Record));
			}
			std::ranges::sort(Result.Records, {}, [](const AssetRecord &Record) { return Record.Reference.Value; });
			return Result;
		}

		RenderTextureIdentity TextureIdentity(AssetId Id, std::uint32_t Generation = 1) {
			auto Slot = 0x4153535400000000ull ^ Id.High ^ std::rotl(Id.Low, 17);
			if (Slot == 0) Slot = 0x4153535400000001ull;
			return {Slot, Generation};
		}

		RenderMeshIdentity MeshIdentity(AssetId Id, std::uint32_t Generation = 1) {
			auto Slot = 0x4153534d00000000ull ^ Id.High ^ std::rotl(Id.Low, 29);
			if (Slot == 0) Slot = 0x4153534d00000001ull;
			return {Slot, Generation};
		}

		bool IsAvailableRecord(const AssetRecord &Record) {
			return Record.Asset && (Record.State == AssetState::Ready || Record.State == AssetState::Stale ||
				(Record.State == AssetState::Importing && Record.ContentRevision > 0 && Record.ContentId.IsValid()));
		}

		std::string ArtifactPath(const AssetContentId &Id) {
			return std::string(ArtifactDirectory) + "/" + Id.ToString() + ".gasset";
		}

		void PushStringField(lua_State *L, const char *Name, std::string_view Value) {
			lua_pushlstring(L, Value.data(), Value.size());
			lua_setfield(L, -2, Name);
		}

		AssetService &CheckedService(Instance *InstanceValue) {
			auto *Service = dynamic_cast<AssetService *>(InstanceValue);
			if (!Service) throw std::invalid_argument("AssetService receiver is invalid");
			return *Service;
		}

		std::string_view ReadReference(lua_State *L, int Index) {
			size_t Length = 0;
			const auto *Value = luaL_checklstring(L, Index, &Length);
			if (Length > 256) throw std::invalid_argument("Asset reference exceeds 256 bytes");
			return {Value, Length};
		}
	}

	struct AssetService::Impl {
		struct TextureResidency {
			RenderTextureIdentity Identity;
			std::uint64_t Revision = 0;
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
			std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
		};

		struct MeshResidency {
			RenderMeshIdentity Identity;
			std::uint64_t Revision = 0;
			ImportedMesh Mesh;
			std::shared_ptr<const AssetPreparedMesh> Prepared;
			std::shared_ptr<const std::vector<AssetMeshLodResource>> Levels;
		};

		mutable std::mutex Mutex;
		JobSystem Jobs{2, JobSystem::StartPolicy::OnFirstSubmission};
		std::vector<std::unique_ptr<IAssetImporter>> Importers = CreateFoundationAssetImporters();
		std::unordered_map<std::string, AssetRecord> Records;
		std::unordered_map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>> Artifacts;
		std::unordered_map<std::string, TextureResidency> Textures;
		std::unordered_map<std::string, MeshResidency> Meshes;
		AssetTextureChanges PendingTextures;
		AssetMeshChanges PendingMeshes;
		std::deque<AssetChange> Changes;
		std::uint64_t NextChangeSequence = 1;
		std::size_t CpuBytes = 0;
		std::uint64_t RetiredCollisionArtifactBytes = 0;
		std::uint64_t RetiredCollisionArtifacts = 0;
		std::uint64_t FailedCollisionAdmissions = 0;
		std::size_t InFlight = 0;
		std::unordered_set<AssetId, AssetIdHash> InFlightGroups;
		bool TexturePreparationActive = false;
		std::size_t TexturePreparationReservedBytes = 0;
		std::size_t TexturePreparationPinnedBytes = 0;
		std::uint64_t CookedTextureBundles = 0, ReusedTextureBundles = 0, RejectedTextureCompletions = 0;
		// Bounded progress in this existing batch owner. Weak witnesses cannot
		// retain source history; pressure and fresh per-call quota permit retry.
		struct PreparationDenial {
			std::weak_ptr<const ImportedAsset> Source;
			AssetContentId Content;
			std::uint64_t Revision = 0;
			std::uint8_t Roles = 0;
			std::string Policy;
		};
		std::unordered_map<std::string, PreparationDenial> PreparationDenials;
		std::unordered_map<std::string, std::uint64_t> PreparationQueueAge;
		std::string PreparationCursor;
		// Geometry shares the existing preparation gate/workers/allowance. Only
		// the counter, never a deleted record's lifetime, issues native generations.
		std::uint32_t GeometryGeneration=0;
		std::uint64_t GeometryRevision=0;
		std::string GeometryCursor;
		struct GeometryDenial {std::weak_ptr<const ImportedAsset> Source;std::size_t Policy{};std::array<std::size_t,3> Pressure{};};
		std::unordered_map<std::string,GeometryDenial> GeometryDenials;

		AssetMeshPreparationStats MeshPreparationStats() const {
			AssetMeshPreparationStats Result;Result.Revision=GeometryRevision;
			Result.InFlightReservedBytes=TexturePreparationReservedBytes+TexturePreparationPinnedBytes;
			std::unordered_set<const void *> Seen;std::unordered_set<std::string> Encoded;
			for (const auto &[Reference,Record]:Records) if (Record.PreparedMesh && Record.PreparedContentId) {
				++Result.PreparedRecords;
				if (Seen.insert(Record.PreparedMesh.get()).second) Result.PreparedCapacityBytes+=GetPreparedMeshBytes(*Record.PreparedMesh);
				if (Encoded.insert(Record.PreparedContentId->ToString()).second)
					if (const auto At=Artifacts.find(Record.PreparedContentId->ToString());At!=Artifacts.end()) {
						Result.PreparedArtifactBytes+=At->second->size();Result.PreparedArtifactCapacityBytes+=At->second->capacity();
					}
				if (const auto At=Meshes.find(Reference);At!=Meshes.end() && At->second.Levels)
					Result.PreparedCapacityBytes+=At->second.Levels->capacity()*sizeof(AssetMeshLodResource);
				else Result.DescriptorReservedBytes+=2*sizeof(AssetMeshLodResource);
			}
			return Result;
		}
		bool QueueMeshLevels(const AssetRecord &Record,MeshResidency &Residency) {
			if (Residency.Prepared==Record.PreparedMesh) return true;
			if (Record.PreparedMesh && GeometryRevision==std::numeric_limits<std::uint64_t>::max()) return false;
			std::shared_ptr<const std::vector<AssetMeshLodResource>> Levels;
			if (Record.PreparedMesh) {
				if (GeometryGeneration==std::numeric_limits<std::uint32_t>::max()) return false;
				auto Values=std::make_shared<std::vector<AssetMeshLodResource>>();Values->reserve(Record.PreparedMesh->Levels.size());
				const auto Generation=GeometryGeneration+1;
				for (std::size_t I=0;I<Record.PreparedMesh->Levels.size();++I) {
					auto Level=Record.PreparedMesh->Levels[I];Level.SourceVertices.reset();
					Values->push_back({{Residency.Identity.Slot,Generation,I?RenderMeshDomain::PreparedMesh1:RenderMeshDomain::PreparedMesh0},std::move(Level)});
				}
				Levels=std::move(Values);GeometryGeneration=Generation;
			}
			Residency.Prepared=Record.PreparedMesh;Residency.Levels=std::move(Levels);
			if (GeometryRevision!=std::numeric_limits<std::uint64_t>::max()) ++GeometryRevision;return true;
		}

		AssetTexturePreparationStats TexturePreparationStats() const {
			AssetTexturePreparationStats Result;
			Result.CanonicalDecodedBytes = CpuBytes;
			Result.InFlightReservedBytes = TexturePreparationReservedBytes + TexturePreparationPinnedBytes;
			Result.CookedBundles = CookedTextureBundles; Result.ReusedBundles = ReusedTextureBundles;
			Result.RejectedCompletions = RejectedTextureCompletions;
			std::unordered_set<const void *> Payloads;
			std::unordered_set<std::string> Encoded;
			for (const auto &[Reference, Record] : Records) {
				(void)Reference;
				if (!Record.PreparedContentId || !Record.PreparedViews) continue;
				++Result.PreparedRecords;
				for (const auto &View : *Record.PreparedViews) if (View.Bytes && Payloads.insert(View.Bytes.get()).second)
					Result.PreparedPayloadBytes += View.Bytes->size();
				const auto Key = Record.PreparedContentId->ToString();
				if (Encoded.insert(Key).second) if (auto At = Artifacts.find(Key); At != Artifacts.end())
					Result.PreparedArtifactBytes += At->second->size();
			}
			std::unordered_set<const void *> PendingPayloads;
			const auto Pending = [&](const auto &Values) {
				for (const auto &Value : Values) if (Value.PreparedViews) for (const auto &View : *Value.PreparedViews) if (View.Bytes) {
					if (PendingPayloads.insert(View.Bytes.get()).second) Result.PendingPreparedPayloadBytes += View.Bytes->size();
					if (Payloads.insert(View.Bytes.get()).second) Result.PreparedPayloadBytes += View.Bytes->size();
				}
			};
			Pending(PendingTextures.Creates); Pending(PendingTextures.Updates);
			return Result;
		}
		std::size_t PreparedBytes() const {
			const auto Texture=TexturePreparationStats();const auto Mesh=MeshPreparationStats();
			return Texture.PreparedPayloadBytes+Texture.PreparedArtifactBytes+Mesh.PreparedCapacityBytes+Mesh.PreparedArtifactCapacityBytes+Mesh.DescriptorReservedBytes;
		}

		std::size_t ArtifactBytes() const {
			std::size_t Bytes = 0;
			for (const auto &[Content, Artifact] : Artifacts) { (void)Content; Bytes += Artifact->size(); }
			return Bytes;
		}

		Impl() { RegisterMissingImage(); RegisterDefaultMaterial(); }

		void RegisterMissingImage() {
			static constexpr std::array<std::uint8_t, 16> Pixels{
				255, 0, 255, 255, 20, 20, 20, 255, 20, 20, 20, 255, 255, 0, 255, 255,
			};
			const auto Id = AssetId::FromBuiltInName(MissingImageReference);
			auto PixelBytes = std::make_shared<const std::vector<std::uint8_t>>(Pixels.begin(), Pixels.end());
			auto Asset = std::make_shared<const ImportedAsset>(ImportedImage{2, 2, PixelBytes});
			AssetRecord Record{Id, *AssetReference::Parse(MissingImageReference), AssetKind::Image, "Missing Image",
				"engine-package", {}, 1, AssetState::Ready, std::nullopt, {}, Asset, true};
			Record.SourceGroupId = Id;
			Records.emplace(Record.Reference.Value, Record);
			TextureResidency Residency{TextureIdentity(Id), 1, 2, 2, RenderTextureFormat::Rgba8Unorm, PixelBytes};
			Textures.emplace(Record.Reference.Value, Residency);
			CpuBytes += PixelBytes->size();
			PendingTextures.Creates.push_back({Residency.Identity, 1, 2, 2, RenderTextureFormat::Rgba8Unorm, PixelBytes});
			PendingTextures.UploadBytes += PixelBytes->size();
		}

		void RegisterDefaultMaterial() {
			const auto Id = AssetId::FromBuiltInName(DefaultMaterialReference);
			auto Asset = std::make_shared<const ImportedAsset>(ImportedMaterial{});
			AssetRecord Record{Id, *AssetReference::Parse(DefaultMaterialReference), AssetKind::Material,
				"Default Material", "engine-package", {}, 1, AssetState::Ready, std::nullopt, {}, Asset, true};
			Record.SourceGroupId = Id;
			Records.emplace(Record.Reference.Value, std::move(Record));
			CpuBytes += sizeof(ImportedMaterial);
		}

		void PublishChange(const AssetRecord &Record, AssetChangeKind ChangeKind = AssetChangeKind::StateChanged) {
			if (NextChangeSequence == 0) throw std::overflow_error("Asset change sequence is exhausted");
			if (Changes.size() == AssetLimits::MaximumChangeRecords) Changes.pop_front();
			Changes.push_back({NextChangeSequence++, Record.Reference.Value, Record.Kind,
				Record.ContentRevision, Record.State, ChangeKind});
		}

		IAssetImporter *FindImporter(AssetKind Kind, std::string_view Extension) const {
			for (const auto &Importer : Importers)
				if (Importer->GetKind() == Kind && Importer->SupportsExtension(Extension)) return Importer.get();
			return nullptr;
		}

		std::optional<AssetKind> DetectKind(std::string_view Extension) const {
			std::optional<AssetKind> Result;
			for (const auto &Importer : Importers) if (Importer->SupportsExtension(Extension)) {
				if (Result && *Result != Importer->GetKind()) {
					if ((Extension == ".gltf" || Extension == ".glb") &&
						(*Result == AssetKind::Mesh || Importer->GetKind() == AssetKind::Mesh))
						return AssetKind::Mesh;
					return std::nullopt;
				}
				Result = Importer->GetKind();
			}
			return Result;
		}

		std::expected<AssetImportGraphCandidate, AssetDiagnostic> Decode(
			AssetKind Kind,
			std::string Extension,
			std::shared_ptr<const std::vector<std::uint8_t>> Source,
			std::shared_ptr<const std::unordered_map<std::string,
				std::shared_ptr<const std::vector<std::uint8_t>>>> ExternalResources,
			const AssetCancellationToken &Cancellation
		) {
			auto *Importer = FindImporter(Kind, Extension);
			if (!Importer) return std::unexpected(Error("UnsupportedFormat", "No bounded importer supports the requested kind and extension"));
			std::expected<AssetImportGraphCandidate, AssetDiagnostic> Result = std::unexpected(Error("InternalFailure", "Import job did not run"));
			auto Group = std::make_shared<JobGroup>();
			Jobs.Submit([&Result, Importer, Kind, Extension = std::move(Extension), Source = std::move(Source),
				ExternalResources = std::move(ExternalResources), Cancellation] {
				AssetImportThreadCleanup ThreadCleanup;
				try {
					Result = Importer->ImportGraph(*Source, {Kind, Extension, Cancellation,
						std::chrono::steady_clock::now() + std::chrono::seconds(5), ExternalResources});
				} catch (const std::exception &Failure) {
					Result = std::unexpected(Error("ImporterFailure", Failure.what()));
				} catch (...) {
					Result = std::unexpected(Error("ImporterFailure", "Importer failed with a non-standard exception"));
				}
			}, Group);
			Group->Wait();
			if (auto Failure = Group->GetFirstException()) {
				try { std::rethrow_exception(Failure); }
				catch (const std::exception &Exception) { return std::unexpected(Error("ImporterFailure", Exception.what())); }
				catch (...) { return std::unexpected(Error("ImporterFailure", "Importer worker failed")); }
			}
			return Result;
		}

		std::expected<AssetImportGraphCandidate, AssetDiagnostic> DecodeFromMount(
			SourceMount &Mount,
			const std::string &SourcePath,
			AssetKind Kind,
			const AssetCancellationToken &Cancellation
		) {
			const auto Extension = LowerExtension(SourcePath);
			auto *Importer = FindImporter(Kind, Extension);
			if (!Importer) return std::unexpected(Error("UnsupportedFormat", "No bounded importer supports the requested source"));
			SourceMountBudget Budget;
			auto Read = Mount.ReadFile(std::filesystem::path(SourcePath), AssetLimits::MaximumSourceBytes, Budget);
			if (!Read) return std::unexpected(Error(std::string(GetSourceMountErrorCodeName(Read.error().Code)), Read.error().Format()));
			auto Bytes = std::make_shared<const std::vector<std::uint8_t>>(Read->begin(), Read->end());
			AssetImportContext DiscoveryContext{Kind, Extension, Cancellation,
				std::chrono::steady_clock::now() + std::chrono::seconds(2), {}};
			auto ResourceUris = Importer->DiscoverExternalResources(*Bytes, DiscoveryContext);
			if (!ResourceUris) return std::unexpected(ResourceUris.error());
			if (ResourceUris->size() > AssetLimits::MaximumExternalResources)
				return std::unexpected(Error("ExternalResourceLimit", "Import external resource count exceeds its limit"));
			auto Resources = std::make_shared<std::unordered_map<std::string,
				std::shared_ptr<const std::vector<std::uint8_t>>>>();
			Resources->reserve(ResourceUris->size());
			const auto SourceDirectory = std::filesystem::path(SourcePath).parent_path();
			for (const auto &Uri : *ResourceUris) {
				auto External = Mount.ReadFile(SourceDirectory / std::filesystem::u8path(Uri),
					AssetLimits::MaximumSourceBytes, Budget);
				if (!External) return std::unexpected(Error(
					std::string(GetSourceMountErrorCodeName(External.error().Code)), External.error().Format()
				));
				auto ExternalBytes = std::make_shared<const std::vector<std::uint8_t>>(External->begin(), External->end());
				Resources->emplace(Uri, std::move(ExternalBytes));
			}
			return Decode(Kind, Extension, std::move(Bytes), std::move(Resources), Cancellation);
		}

		void QueueMeshRemoval(RenderMeshIdentity Identity) {
			// A resource not yet drained has never reached the renderer. Cancel
			// its queued creation instead of publishing a stale removal, and
			// release the superseded vertex/index buffers immediately.
			const auto Unpublished = std::erase_if(PendingMeshes.Creates, [&](const auto &Create) {
				return Create.Mesh == Identity;
			});
			if (Unpublished == 0 && !std::ranges::any_of(PendingMeshes.Removes, [&](const auto &Remove) {
				return Remove.Mesh == Identity;
			})) PendingMeshes.Removes.push_back({Identity});
		}

		void QueueTextureRemoval(RenderTextureIdentity Identity) {
			const auto Unpublished = std::erase_if(PendingTextures.Creates, [&](const auto &Value) {
				if (Value.Texture != Identity) return false;
				PendingTextures.UploadBytes -= Value.Pixels->size(); return true;
			});
			std::erase_if(PendingTextures.Updates, [&](const auto &Value) {
				if (Value.Texture != Identity) return false;
				PendingTextures.UploadBytes -= Value.Pixels->size(); return true;
			});
			if (!Unpublished && std::ranges::none_of(PendingTextures.Removes,
				[&](const auto &Value) { return Value.Texture == Identity; })) PendingTextures.Removes.push_back({Identity});
		}

		void QueueResidency(const AssetRecord &Record, bool Replacing) {
			if (!Record.Asset) return;
			if (const auto *Image = std::get_if<ImportedImage>(Record.Asset.get())) {
				auto Existing = Textures.find(Record.Reference.Value);
				if (Existing == Textures.end()) {
					TextureResidency Residency{TextureIdentity(Record.Id), 1, Image->Width, Image->Height,
						Image->Format, Image->Pixels};
					Textures.emplace(Record.Reference.Value, Residency);
					PendingTextures.Creates.push_back({Residency.Identity, Residency.Revision, Residency.Width, Residency.Height,
						Residency.Format, Residency.Pixels, Record.PreparedViews});
					PendingTextures.UploadBytes += Residency.Pixels->size();
					return;
				}
				auto &Residency = Existing->second;
				if (Residency.Width == Image->Width && Residency.Height == Image->Height &&
					Residency.Format == Image->Format && Residency.Revision != std::numeric_limits<std::uint64_t>::max()) {
					++Residency.Revision;
					Residency.Pixels = Image->Pixels;
					// These are full replacements not yet transferred to a consumer.
					// Publish the latest revision once, releasing superseded optional
					// holds instead of retaining a history between preparation calls.
					for (auto &Create : PendingTextures.Creates) if (Create.Texture == Residency.Identity) {
						PendingTextures.UploadBytes -= Create.Pixels->size();
						Create = {Residency.Identity, Residency.Revision, Residency.Width, Residency.Height,
							Residency.Format, Residency.Pixels, Record.PreparedViews};
						PendingTextures.UploadBytes += Residency.Pixels->size(); return;
					}
					for (auto &Update : PendingTextures.Updates) if (Update.Texture == Residency.Identity) {
						PendingTextures.UploadBytes -= Update.Pixels->size();
						Update = {Residency.Identity, Residency.Revision, 0, 0, Image->Width, Image->Height,
							Image->Pixels, Record.PreparedViews};
						PendingTextures.UploadBytes += Image->Pixels->size(); return;
					}
					PendingTextures.Updates.push_back({Residency.Identity, Residency.Revision, 0, 0,
						Image->Width, Image->Height, Image->Pixels, Record.PreparedViews});
					PendingTextures.UploadBytes += Image->Pixels->size();
					return;
				}
				if (Residency.Identity.Generation == std::numeric_limits<std::uint32_t>::max())
					throw std::overflow_error("[Asset:Texture] Native texture identity generation is exhausted");
				QueueTextureRemoval(Residency.Identity);
				++Residency.Identity.Generation;
				Residency.Revision = 1;
				Residency.Width = Image->Width;
				Residency.Height = Image->Height;
				Residency.Format = Image->Format;
				Residency.Pixels = Image->Pixels;
				PendingTextures.Creates.push_back({Residency.Identity, 1, Image->Width, Image->Height,
					Image->Format, Image->Pixels, Record.PreparedViews});
				PendingTextures.UploadBytes += Image->Pixels->size();
				return;
			}
			if (const auto *Mesh = std::get_if<ImportedMesh>(Record.Asset.get())) {
				auto Existing = Meshes.find(Record.Reference.Value);
				if (Existing != Meshes.end() && Replacing) {
					QueueMeshRemoval(Existing->second.Identity);
					++Existing->second.Identity.Generation;
					Existing->second.Revision = Record.ContentRevision;
					Existing->second.Mesh = *Mesh;
				} else if (Existing == Meshes.end()) {
					Existing = Meshes.emplace(Record.Reference.Value, MeshResidency{MeshIdentity(Record.Id), Record.ContentRevision, *Mesh}).first;
				}
				const auto &Residency = Existing->second;
				(void)QueueMeshLevels(Record,Existing->second);
				std::shared_ptr<const std::vector<RenderSkinInfluence>> RenderInfluences;
				if (Residency.Mesh.SkinInfluences) {
					auto Values = std::make_shared<std::vector<RenderSkinInfluence>>();
					Values->reserve(Residency.Mesh.SkinInfluences->size());
					for (const auto &Influence : *Residency.Mesh.SkinInfluences)
						Values->push_back({Influence.Joints, Influence.Weights});
					RenderInfluences = std::move(Values);
				}
				PendingMeshes.Creates.push_back({Residency.Identity, Residency.Revision, Residency.Revision,
					Residency.Mesh.Vertices, Residency.Mesh.Indices, Residency.Mesh.Bounds,
					std::move(RenderInfluences),
					Residency.Mesh.Skeleton ? RenderSkeletonIdentity{Residency.Mesh.Skeleton->CompatibilityId.Bytes}
						: RenderSkeletonIdentity{},
					Residency.Mesh.Skeleton && Residency.Mesh.Skeleton->Joints
						? static_cast<std::uint32_t>(Residency.Mesh.Skeleton->Joints->size()) : 0u});
			}
		}

		void RemoveResidency(const AssetRecord &Record) {
			if (auto Texture = Textures.find(Record.Reference.Value); Texture != Textures.end()) {
				QueueTextureRemoval(Texture->second.Identity);
				Textures.erase(Texture);
			}
			if (auto Mesh = Meshes.find(Record.Reference.Value); Mesh != Meshes.end()) {
				if (Mesh->second.Levels && GeometryRevision!=std::numeric_limits<std::uint64_t>::max()) ++GeometryRevision;
				QueueMeshRemoval(Mesh->second.Identity);
				Meshes.erase(Mesh);
			}
		}

		void RetireUnreferencedArtifacts(const std::vector<AssetRecord> &Previous) {
			std::unordered_map<std::string, AssetKind> PriorIds;
			for (const auto &Record : Previous) if (Record.ContentId.IsValid())
				PriorIds.emplace(Record.ContentId.ToString(), Record.Kind);
			for (const auto &Record : Previous) if (Record.PreparedContentId)
				PriorIds.emplace(Record.PreparedContentId->ToString(), AssetKind::Image);
			for (const auto &[Content, Kind] : PriorIds) {
				const bool StillReferenced = std::ranges::any_of(Records, [&](const auto &Entry) {
					return (Entry.second.ContentId.IsValid() && Entry.second.ContentId.ToString() == Content) ||
						(Entry.second.PreparedContentId && Entry.second.PreparedContentId->ToString() == Content);
				});
				if (StillReferenced) continue;
				const auto Artifact = Artifacts.find(Content);
				if (Artifact == Artifacts.end()) continue;
				if (Kind == AssetKind::Collision) {
					RetiredCollisionArtifactBytes += Artifact->second->size();
					++RetiredCollisionArtifacts;
				}
				Artifacts.erase(Artifact);
			}
		}

		void TrimPrepared(bool Publish = true) {
			const auto Roles = PreparedRoles(Records);
			std::vector<AssetRecord> Retired;
			for (auto &[Reference, Record] : Records) {
				(void)Reference;
				if (!Record.PreparedContentId) continue;
				const auto At = Roles.find(Record.Id);
				const auto Keys = PreparedKeys(At == Roles.end() ? 0 : At->second);
				const auto Bytes = PreparedBytes();
				if (Record.PreparedMesh && Record.Kind==AssetKind::Mesh && Record.Asset &&
					Record.PreparedMesh->SourceContent==Record.ContentId && Bytes<=PreparedOwnerLimit &&
					CpuBytes<=AssetLimits::MaximumCpuCacheBytes && Bytes<=AssetLimits::MaximumCpuCacheBytes-CpuBytes &&
					ArtifactBytes()<=AssetLimits::MaximumCpuCacheBytes) continue;
				bool Valid = Record.PreparedViews && !Keys.empty() && Record.Asset && Record.Kind == AssetKind::Image;
				if (Valid) for (const auto &View : *Record.PreparedViews)
					Valid &= View.Recipe.SourceSha256 == Record.ContentId.Bytes && std::ranges::contains(Keys, View.Key);
				if (Valid && ArtifactBytes() <= AssetLimits::MaximumCpuCacheBytes &&
					Bytes <= PreparedOwnerLimit && CpuBytes <= AssetLimits::MaximumCpuCacheBytes &&
					Bytes <= AssetLimits::MaximumCpuCacheBytes - CpuBytes) continue;
				Retired.push_back(Record);
				Record.PreparedContentId.reset(); Record.PreparedViews.reset(); Record.PreparedMesh.reset();
				Record.PreparedDiagnostic = Error("PreparedDeferred", "Optional prepared content invalidated or evicted under the combined CPU bound");
				if (Record.Kind==AssetKind::Mesh) {
					if (auto At=Meshes.find(Reference);At!=Meshes.end()) (void)QueueMeshLevels(Record,At->second);
					if (Publish) PublishChange(Record,AssetChangeKind::MetadataChanged);
				} else if (Publish) { QueueResidency(Record, true); PublishChange(Record, AssetChangeKind::MetadataChanged); }
			}
			RetireUnreferencedArtifacts(Retired);
		}

		using ArtifactReader = std::function<std::expected<
			std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic
		>(const AssetContentId &)>;

		void LoadCatalog(std::string_view Text, const ArtifactReader &ReadArtifact) {
			auto Parsed = JsonCodec::Parse(Text, 1024 * 1024, "asset catalog");
			if (!Parsed || !Parsed->is_object() || Parsed->size() != 2 || !Parsed->contains("Version") ||
				!(*Parsed)["Version"].is_number_unsigned() || !Parsed->contains("Assets") ||
				!(*Parsed)["Assets"].is_array() || (*Parsed)["Assets"].size() > AssetLimits::MaximumCatalogRecords)
				throw std::runtime_error("Asset catalog format is invalid or unsupported");
			const auto Version = (*Parsed)["Version"].get<std::uint64_t>();
			if (Version != LegacyCatalogVersion && Version != CatalogVersion && Version != PreparedCatalogVersion)
				throw std::runtime_error("Asset catalog version is unsupported");
			std::scoped_lock StateLock(Mutex);
			for (const auto &[Reference, Record] : Records) {
				(void)Reference;
				if (!Record.BuiltIn) throw std::logic_error("Project assets are already loaded");
			}

			std::unordered_set<std::string> Seen;
			std::vector<std::pair<std::string, Json>> DeferredPrepared;
			for (const auto &Encoded : (*Parsed)["Assets"]) {
				const auto ExpectedFields = Version == LegacyCatalogVersion ? 9u : Version == CatalogVersion ? 13u : 15u;
				if (!Encoded.is_object() || Encoded.size() != ExpectedFields || !Encoded.contains("AssetId") || !Encoded["AssetId"].is_string() ||
					!Encoded.contains("Reference") || !Encoded["Reference"].is_string() ||
					!Encoded.contains("Kind") || !Encoded["Kind"].is_string() ||
					!Encoded.contains("Name") || !Encoded["Name"].is_string() ||
					!Encoded.contains("Source") || !Encoded["Source"].is_string() ||
					!Encoded.contains("ContentId") || (!Encoded["ContentId"].is_null() && !Encoded["ContentId"].is_string()) ||
					!Encoded.contains("ContentRevision") || !Encoded["ContentRevision"].is_number_unsigned() ||
					!Encoded.contains("State") || !Encoded["State"].is_string() || !Encoded.contains("Diagnostic") ||
					(Version >= CatalogVersion && (!Encoded.contains("SourceGroupId") || !Encoded["SourceGroupId"].is_string() ||
						!Encoded.contains("LogicalKey") || !Encoded["LogicalKey"].is_string() ||
						!Encoded.contains("PrimarySourceAsset") || !Encoded["PrimarySourceAsset"].is_boolean() ||
						!Encoded.contains("Dependencies") || !Encoded["Dependencies"].is_array())))
					throw std::runtime_error("Asset catalog record is malformed");
				if (Version == PreparedCatalogVersion && (!Encoded.contains("PreparedContentId") ||
					(!Encoded["PreparedContentId"].is_null() && !Encoded["PreparedContentId"].is_string()) ||
					!Encoded.contains("PreparedDiagnostic") || (!Encoded["PreparedDiagnostic"].is_null() &&
					(!Encoded["PreparedDiagnostic"].is_object() || Encoded["PreparedDiagnostic"].size() != 2 ||
					 !Encoded["PreparedDiagnostic"].contains("Code") || !Encoded["PreparedDiagnostic"]["Code"].is_string() ||
					 !Encoded["PreparedDiagnostic"].contains("Message") || !Encoded["PreparedDiagnostic"]["Message"].is_string()))))
					throw std::runtime_error("Prepared asset catalog metadata is malformed");
				auto Id = AssetId::Parse(Encoded["AssetId"].get_ref<const std::string &>());
				auto Reference = AssetReference::Parse(Encoded["Reference"].get_ref<const std::string &>());
				auto Kind = ParseAssetKind(Encoded["Kind"].get_ref<const std::string &>());
				std::optional<AssetContentId> ContentId;
				if (Encoded["ContentId"].is_string())
					ContentId = AssetContentId::Parse(Encoded["ContentId"].get_ref<const std::string &>());
				auto SavedState = ParseAssetState(Encoded["State"].get_ref<const std::string &>());
				const auto Revision = Encoded["ContentRevision"].get<std::uint64_t>();
				const auto Name = Encoded["Name"].get<std::string>();
				const auto Source = Encoded["Source"].get<std::string>();
				const bool HasCanonicalContent = ContentId.has_value() && Revision != 0;
				const bool HasFailedContent = !ContentId && Revision == 0 && SavedState &&
					(*SavedState == AssetState::Failed || *SavedState == AssetState::Missing);
				if (!Id || !Reference || Reference->BuiltIn || Reference->ProjectAsset != Id || !Kind || !SavedState ||
					(!HasCanonicalContent && !HasFailedContent) || *SavedState == AssetState::Importing ||
					Name.empty() || Name.size() > AssetLimits::MaximumNameBytes ||
					Source.empty() || Source.size() > AssetLimits::MaximumSourcePathBytes || !Seen.insert(Reference->Value).second)
					throw std::runtime_error("Asset catalog record identity or bounds are invalid");

				AssetRecord Record{*Id, *Reference, *Kind, Name, Source, ContentId.value_or(AssetContentId{}), Revision, AssetState::Missing};
				Record.SourceGroupId = *Id;
				if (Version >= CatalogVersion) {
					auto GroupId = AssetId::Parse(Encoded["SourceGroupId"].get_ref<const std::string &>());
					const auto LogicalKey = Encoded["LogicalKey"].get<std::string>();
					if (!GroupId || LogicalKey.empty() || LogicalKey.size() > AssetLimits::MaximumNameBytes ||
						Encoded["Dependencies"].size() > AssetLimits::MaximumDependencies)
						throw std::runtime_error("Asset catalog source grouping is invalid");
					Record.SourceGroupId = *GroupId;
					Record.LogicalKey = LogicalKey;
					Record.PrimarySourceAsset = Encoded["PrimarySourceAsset"].get<bool>();
					std::unordered_set<AssetId, AssetIdHash> UniqueDependencies;
					for (const auto &DependencyValue : Encoded["Dependencies"]) {
						if (!DependencyValue.is_string()) throw std::runtime_error("Asset catalog dependency is malformed");
						auto Dependency = AssetId::Parse(DependencyValue.get_ref<const std::string &>());
						if (!Dependency || *Dependency == *Id || !UniqueDependencies.insert(*Dependency).second)
							throw std::runtime_error("Asset catalog dependency identity is invalid");
						Record.Dependencies.push_back(*Dependency);
					}
				}
				if (!Encoded["Diagnostic"].is_null()) {
					if (!Encoded["Diagnostic"].is_object() || Encoded["Diagnostic"].size() != 2 ||
						!Encoded["Diagnostic"].contains("Code") || !Encoded["Diagnostic"]["Code"].is_string() ||
						!Encoded["Diagnostic"].contains("Message") || !Encoded["Diagnostic"]["Message"].is_string())
						throw std::runtime_error("Asset catalog diagnostic is malformed");
					Record.Diagnostic = Error(
						Encoded["Diagnostic"]["Code"].get<std::string>(),
						Encoded["Diagnostic"]["Message"].get<std::string>()
					);
				}
				if (!ContentId) {
					if (!Record.Diagnostic) throw std::runtime_error("Failed asset catalog record has no diagnostic");
					Record.State = *SavedState;
					Records.emplace(Record.Reference.Value, std::move(Record));
					continue;
				}

				auto Artifact = ReadArtifact(*ContentId);
				if (!Artifact) {
					Record.State = AssetState::Missing;
					Record.Diagnostic = Artifact.error();
				} else {
					auto Candidate = DecodeAssetArtifact(**Artifact, *Kind, *ContentId);
					if (!Candidate) {
						Record.State = AssetState::Failed;
						Record.Diagnostic = Candidate.error();
					} else {
						const auto BytesUsed = AssetBytes(Candidate->Asset);
						if (CpuBytes > AssetLimits::MaximumCpuCacheBytes - std::min(BytesUsed, AssetLimits::MaximumCpuCacheBytes)) {
							Record.State = AssetState::Failed;
							Record.Diagnostic = Error("CacheLimit", "Loaded asset would exceed the bounded CPU cache");
						} else {
							Record.Asset = std::make_shared<const ImportedAsset>(std::move(Candidate->Asset));
							Record.State = *SavedState == AssetState::Stale ? AssetState::Stale : AssetState::Ready;
							CpuBytes += BytesUsed;
							Artifacts.insert_or_assign(ContentId->ToString(), *Artifact);
						}
					}
				}
				if (Version == PreparedCatalogVersion)
					DeferredPrepared.emplace_back(Record.Reference.Value, Json{{"PreparedContentId", Encoded["PreparedContentId"]},
						{"PreparedDiagnostic", Encoded["PreparedDiagnostic"]}});
				Records.emplace(Record.Reference.Value, Record);
			}

			std::unordered_map<AssetId, const AssetRecord *, AssetIdHash> ById;
			std::unordered_map<AssetId, std::size_t, AssetIdHash> PrimaryCounts;
			std::unordered_map<AssetId, std::string, AssetIdHash> GroupSources;
			for (const auto &[Reference, Record] : Records) if (!Record.BuiltIn) {
				(void)Reference;
				if (!ById.emplace(Record.Id, &Record).second) throw std::runtime_error("Asset catalog contains duplicate AssetIds");
				if (Record.PrimarySourceAsset) ++PrimaryCounts[Record.SourceGroupId];
				auto [Source, Inserted] = GroupSources.emplace(Record.SourceGroupId, Record.Source);
				if (!Inserted && Source->second != Record.Source) throw std::runtime_error("Asset source group has inconsistent provenance");
			}
			for (const auto &[Group, Source] : GroupSources) {
				(void)Source;
				if (PrimaryCounts[Group] != 1) throw std::runtime_error("Asset source group must contain exactly one primary record");
			}
			std::unordered_map<AssetId, std::uint8_t, AssetIdHash> Visit;
			std::function<bool(AssetId)> IsAcyclic = [&](AssetId Id) {
				auto &StateValue = Visit[Id];
				if (StateValue == 1) return false;
				if (StateValue == 2) return true;
				StateValue = 1;
				for (const auto Dependency : ById.at(Id)->Dependencies) {
					if (!ById.contains(Dependency) || !IsAcyclic(Dependency)) return false;
				}
				StateValue = 2;
				return true;
			};
			for (const auto &[Id, Record] : ById) {
				if (!IsAcyclic(Id)) throw std::runtime_error("Asset catalog dependency graph is missing a target or cyclic");
				std::vector<AssetId> SemanticDependencies;
				if (Record->Asset) {
					if (const auto *Material = std::get_if<ImportedMaterial>(Record->Asset.get())) {
						for (const auto &Texture : {Material->BaseColorTexture, Material->NormalTexture,
							Material->MetallicRoughnessTexture, Material->EmissiveTexture, Material->OcclusionTexture}) {
							if (!Texture || std::ranges::contains(SemanticDependencies, *Texture)) continue;
							const auto Dependency = ById.find(*Texture);
							if (Dependency == ById.end() || Dependency->second->Kind != AssetKind::Image)
								throw std::runtime_error("Material artifact texture must target an Image asset");
							SemanticDependencies.push_back(*Texture);
						}
					} else if (const auto *Mesh = std::get_if<ImportedMesh>(Record->Asset.get()); Mesh && Mesh->Primitives) {
						for (const auto &Primitive : *Mesh->Primitives) if (Primitive.Material &&
							!std::ranges::contains(SemanticDependencies, *Primitive.Material)) SemanticDependencies.push_back(*Primitive.Material);
						if (Mesh->CollisionAsset && !std::ranges::contains(SemanticDependencies, *Mesh->CollisionAsset))
							SemanticDependencies.push_back(*Mesh->CollisionAsset);
					} else if (const auto *Animation = std::get_if<ImportedAnimation>(Record->Asset.get());
						Animation && Animation->SkeletonAsset) {
						SemanticDependencies.push_back(*Animation->SkeletonAsset);
						const auto Dependency = ById.find(*Animation->SkeletonAsset);
						const auto *Mesh = Dependency != ById.end() && Dependency->second->Asset
							? std::get_if<ImportedMesh>(Dependency->second->Asset.get()) : nullptr;
						if (!Mesh || !Mesh->Skeleton ||
							Mesh->Skeleton->CompatibilityId != Animation->SkeletonCompatibilityId)
							throw std::runtime_error("Animation artifact skeleton is incompatible with its Mesh dependency");
					}
				}
				if (SemanticDependencies != Record->Dependencies)
					throw std::runtime_error("Asset artifact dependencies disagree with the catalog graph");
			}
			for (const auto &[Reference, Encoded] : DeferredPrepared) {
				auto &Record = Records.at(Reference);
				if (!Encoded.contains("PreparedContentId") || !Encoded.contains("PreparedDiagnostic") ||
					(!Encoded["PreparedContentId"].is_null() && !Encoded["PreparedContentId"].is_string()))
					throw std::runtime_error("Prepared asset catalog metadata is malformed");
				if (!Encoded["PreparedDiagnostic"].is_null()) {
					const auto &Value = Encoded["PreparedDiagnostic"];
					if (!Value.is_object() || Value.size() != 2 || !Value.contains("Code") || !Value["Code"].is_string() ||
						!Value.contains("Message") || !Value["Message"].is_string())
						throw std::runtime_error("Prepared diagnostic is malformed");
					auto Code = Value["Code"].get<std::string>();
					if (Code.size() > AssetLimits::MaximumDiagnosticBytes) Code.resize(AssetLimits::MaximumDiagnosticBytes);
					Record.PreparedDiagnostic = Error(std::move(Code), Value["Message"].get<std::string>());
				}
				if (Encoded["PreparedContentId"].is_string()) {
					auto PreparedId = AssetContentId::Parse(Encoded["PreparedContentId"].get_ref<const std::string &>());
					if (Record.Kind==AssetKind::Mesh) {
						const auto *Mesh=Record.Asset?std::get_if<ImportedMesh>(Record.Asset.get()):nullptr;
						try {
							if (!PreparedId || !Mesh) throw std::runtime_error("Invalid canonical mesh for optional geometry");
							auto Bytes=ReadArtifact(*PreparedId);
							if (!Bytes) throw std::runtime_error(Bytes.error().Message);
							std::shared_ptr<const AssetPreparedMesh> Value;
							for (const auto &[Key,Prior]:Records) if (Prior.ContentId==Record.ContentId &&
								Prior.PreparedContentId==PreparedId && Prior.PreparedMesh) {Value=Prior.PreparedMesh;break;}
							const auto Stored=PreparedBytes();
							const auto EncodedBytes=Artifacts.contains(PreparedId->ToString())?0:(*Bytes)->capacity();
							const auto DescriptorBytes=2*sizeof(AssetMeshLodResource);
							// Decoder membership/seen arrays are temporary and coexist with
							// the newly decoded output; reserve them before allocating either.
							const auto ScratchBytes=Mesh->Vertices->size()*8+65536;
							const auto Available=std::min(PreparedOwnerLimit-std::min(PreparedOwnerLimit,Stored),
								AssetLimits::MaximumCpuCacheBytes-std::min(AssetLimits::MaximumCpuCacheBytes,CpuBytes+Stored));
							if (EncodedBytes+DescriptorBytes+ScratchBytes>Available || EncodedBytes>AssetLimits::MaximumCpuCacheBytes-
								std::min(AssetLimits::MaximumCpuCacheBytes,ArtifactBytes())) throw std::runtime_error("Optional mesh owner bound");
							if (!Value) {
								auto Decoded=DecodePreparedMesh(**Bytes,*PreparedId,*Mesh,Record.ContentId,Available-EncodedBytes-DescriptorBytes-ScratchBytes);
								if (!Decoded) throw std::runtime_error(Decoded.error());
								Value=*Decoded;
							}
							Record.PreparedMesh=std::move(Value);Record.PreparedContentId=*PreparedId;
							Artifacts.try_emplace(PreparedId->ToString(),*Bytes);Record.PreparedDiagnostic.reset();
						} catch (const std::exception &Failure) {Record.PreparedDiagnostic=Error("PreparedFallback",Failure.what());}
						continue;
					}
					const auto *Image = Record.Asset ? std::get_if<ImportedImage>(Record.Asset.get()) : nullptr;
					if (!PreparedId || !Image || Image->Format != RenderTextureFormat::Rgba8Unorm) {
						Record.PreparedDiagnostic = Error("PreparedFallback", "Prepared reference is invalid for the canonical image");
					} else {
						std::expected<std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic> EncodedPrepared =
							std::unexpected(Error("PreparedFallback", "Prepared artifact could not be read"));
						try { EncodedPrepared = ReadArtifact(*PreparedId); }
						catch (const std::exception &Failure) { EncodedPrepared = std::unexpected(Error("PreparedFallback", Failure.what())); }
						std::expected<std::shared_ptr<const RenderPreparedTextureViews>, AssetDiagnostic> Views =
							std::unexpected(Error("PreparedFallback", "Prepared artifact missing or over the optional bound"));
						bool SharedPrepared = false;
						if (EncodedPrepared && (*EncodedPrepared)->size() <= PreparedOwnerLimit) {
							for (const auto &[Reference, Previous] : Records) if (Previous.PreparedContentId == PreparedId &&
								Previous.ContentId == Record.ContentId && Previous.PreparedViews) {
								(void)Reference; Views = Previous.PreparedViews; SharedPrepared = true; break;
							}
							if (!SharedPrepared) {
								const auto Stats = TexturePreparationStats();
								const auto Reserved = (*EncodedPrepared)->size() * 2;
								const auto Stored = PreparedBytes();
								if (Reserved <= PreparedOwnerLimit && Stored <= PreparedOwnerLimit - Reserved &&
									CpuBytes <= AssetLimits::MaximumCpuCacheBytes && Reserved <= AssetLimits::MaximumCpuCacheBytes - CpuBytes &&
									Stored <= AssetLimits::MaximumCpuCacheBytes - CpuBytes - Reserved)
									Views = DecodePreparedTextureArtifact(**EncodedPrepared, *PreparedId, Record.ContentId, Image->Width, Image->Height);
							}
							if (Views) for (const auto &View : **Views) {
								PreparedTextureCookOptions Policy;
								Policy.Quality = View.Recipe.Quality;
								const bool Compressed = View.Storage == RenderPreparedTextureStorage::Bc7RgbaUnorm ||
									View.Storage == RenderPreparedTextureStorage::Bc7RgbaSrgb;
								const bool SupportedStorage = Compressed || View.Storage == RenderPreparedTextureStorage::Rgba8Unorm ||
									View.Storage == RenderPreparedTextureStorage::Rgba8Srgb;
								if (!SupportedStorage || Policy.Quality > 4 || View.Recipe != GetPreparedTextureRecipe(Record.ContentId.Bytes, View.Key, Policy, Compressed)) {
									Views = std::unexpected(Error("PreparedFallback", "Prepared recipe is stale for the supported native cooker")); break;
								}
							}
						}
						if (!Views) Record.PreparedDiagnostic = Error("PreparedFallback", Views.error().Message);
						else {
							const auto Stats = TexturePreparationStats();
							std::size_t Payload = 0;
							for (const auto &View : **Views) Payload += View.Bytes->size();
							const auto Bytes = SharedPrepared ? 0 : Payload + (*EncodedPrepared)->size();
							const auto EncodedBytes = SharedPrepared ? 0 : (*EncodedPrepared)->size();
							if (EncodedBytes > AssetLimits::MaximumCpuCacheBytes ||
								ArtifactBytes() > AssetLimits::MaximumCpuCacheBytes - EncodedBytes ||
								Bytes > PreparedOwnerLimit || PreparedBytes() > PreparedOwnerLimit - Bytes ||
								CpuBytes > AssetLimits::MaximumCpuCacheBytes || Bytes > AssetLimits::MaximumCpuCacheBytes - CpuBytes ||
								PreparedBytes() > AssetLimits::MaximumCpuCacheBytes - CpuBytes - Bytes)
								Record.PreparedDiagnostic = Error("PreparedDeferred", "Loaded prepared resource exceeds the bounded optional owner");
							else {
								Record.PreparedContentId = *PreparedId; Record.PreparedViews = *Views;
								Artifacts.try_emplace(PreparedId->ToString(), *EncodedPrepared);
							}
						}
					}
				}
			}
			TrimPrepared(false);
			for (const auto &[Reference, Record] : Records) {
				(void)Reference;
				if (Record.Asset) QueueResidency(Record, false);
				if (!Record.BuiltIn) PublishChange(Record,AssetChangeKind::Added);
			}
		}
	};

	AssetService::AssetService() : State(std::make_unique<Impl>()) {}
	AssetService::~AssetService() = default;

	AssetOperationResult AssetService::ImportProjectAsset(
		SourceMount &Mount,
		std::string Source,
		std::optional<AssetKind> RequestedKind,
		std::string Name,
		const AssetCancellationToken &Cancellation
	) {
		if (Source.empty() || Source.size() > AssetLimits::MaximumSourcePathBytes)
			return {false, std::nullopt, Error("InvalidSource", "Asset source path is empty or oversized")};
		const auto Extension = LowerExtension(Source);
		auto Kind = RequestedKind ? RequestedKind : State->DetectKind(Extension);
		if (!Kind) return {false, std::nullopt, Error("UnsupportedFormat", "Asset source type cannot be determined unambiguously")};
		if (!State->FindImporter(*Kind, Extension))
			return {false, std::nullopt, Error("UnsupportedFormat", "Requested asset kind does not match a supported source extension")};
		if (Name.empty()) Name = DefaultName(Source);
		if (Name.empty() || Name.size() > AssetLimits::MaximumNameBytes)
			return {false, std::nullopt, Error("InvalidName", "Asset display name is empty or oversized")};

		const bool Compound = State->FindImporter(*Kind, Extension)->IsCompound();
		AssetId GroupId;
		{
			std::scoped_lock Lock(State->Mutex);
			if (State->Records.size() >= AssetLimits::MaximumCatalogRecords)
				return {false, std::nullopt, Error("CatalogLimit", "Asset catalog record limit is reached")};
			if (State->InFlight >= AssetLimits::MaximumInFlightImports)
				return {false, std::nullopt, Error("ImportQueueFull", "Asset import concurrency limit is reached")};
			if (State->TexturePreparationActive)
				return {false, std::nullopt, Error("PreparedDeferred", "Optional preparation is draining; retry the import without changing canonical state")};
			do GroupId = AssetId::New(); while (State->InFlightGroups.contains(GroupId) ||
				State->Records.contains(AssetReference::FromAssetId(GroupId).Value));
			++State->InFlight;
			State->InFlightGroups.insert(GroupId);
		}

		auto Candidate = State->DecodeFromMount(Mount, Source, *Kind, Cancellation);
		std::expected<PreparedGraph, AssetDiagnostic> Prepared = std::unexpected(
			Candidate ? Error("InternalFailure", "Import graph preparation did not run") : Candidate.error()
		);
		if (Candidate) Prepared = PrepareGraph(std::move(*Candidate), GroupId, Source, Name, {});
		AssetOperationResult Operation;
		bool Mutated = false;
		{
			std::scoped_lock Lock(State->Mutex);
			--State->InFlight;
			State->InFlightGroups.erase(GroupId);
			if (!Prepared) {
				Operation.Diagnostic = Prepared.error();
				if (Operation.Diagnostic.Code == "CacheLimit" && *Kind == AssetKind::Mesh)
					++State->FailedCollisionAdmissions;
				if (!Compound) {
					AssetRecord Failed{GroupId, AssetReference::FromAssetId(GroupId), *Kind, Name, Source, {}, 0,
						AssetState::Failed, Prepared.error()};
					Failed.SourceGroupId = GroupId;
					State->Records.emplace(Failed.Reference.Value, Failed);
					State->PublishChange(Failed, AssetChangeKind::Added);
					Operation.Record = Failed;
					Operation.Records = {Failed};
					Mutated = true;
				}
			} else if (Prepared->Records.size() > AssetLimits::MaximumCatalogRecords - State->Records.size() ||
				Prepared->CpuBytes > AssetLimits::MaximumCpuCacheBytes - State->CpuBytes) {
				Operation.Diagnostic = Error("CacheLimit", "Import graph would exceed catalog or CPU cache limits");
				if (std::ranges::any_of(Prepared->Records, [](const AssetRecord &Record) {
				return Record.Kind == AssetKind::Collision;
				})) ++State->FailedCollisionAdmissions;
			} else {
				for (const auto &Record : Prepared->Records)
					if (State->Records.contains(Record.Reference.Value)) {
						Operation.Diagnostic = Error("AssetIdentityCollision", "Import graph AssetId collides with an existing record");
						break;
					}
				if (Operation.Diagnostic.Code.empty()) {
					for (const auto &[Content, Artifact] : Prepared->Artifacts)
						State->Artifacts.try_emplace(Content, Artifact);
					for (const auto &Record : Prepared->Records) {
						State->Records.emplace(Record.Reference.Value, Record);
						State->QueueResidency(Record, false);
						State->PublishChange(Record, AssetChangeKind::Added);
						if (Record.PrimarySourceAsset) Operation.Record = Record;
					}
					State->CpuBytes += Prepared->CpuBytes;
					State->TrimPrepared();
					Operation.Ok = true;
					Operation.Records = Prepared->Records;
					Mutated = true;
				}
			}
		}
		if (auto World = GetDataModel(); World && Mutated) World->AdvanceAuthoritativeRevision();
		return Operation;
	}

	AssetTexturePreparationStats AssetService::ReadTexturePreparationStats() const {
		std::scoped_lock Lock(State->Mutex);
		return State->TexturePreparationStats();
	}

	void AssetService::VisitPreparedTextureBackings(const std::function<void(const void *, std::size_t,
		std::size_t, std::string_view)> &Visitor) const {
		if (!Visitor) return;
		std::scoped_lock Lock(State->Mutex);
		std::unordered_set<const void *> Seen;
		const auto Views = [&](const std::shared_ptr<const RenderPreparedTextureViews> &Value, std::string_view Role) {
			if (!Value) return;
			if (Seen.insert(Value.get()).second)
				Visitor(Value.get(), Value->size()*sizeof(RenderPreparedTextureView), Value->capacity()*sizeof(RenderPreparedTextureView),
					"AssetPreparedViewDescriptors");
			for (const auto &View : *Value) {
				if (Seen.insert(&View.Mips).second) Visitor(&View.Mips, View.Mips.size()*sizeof(RenderPreparedTextureMip),
					View.Mips.capacity()*sizeof(RenderPreparedTextureMip), "AssetPreparedMipDescriptors");
				if (View.Bytes && Seen.insert(View.Bytes.get()).second)
					Visitor(View.Bytes.get(), View.Bytes->size(), View.Bytes->capacity(), Role);
			}
		};
		for (const auto &[Reference, Record] : State->Records) {
			(void)Reference;
			Views(Record.PreparedViews, "AssetPreparedTexturePayload");
			if (!Record.PreparedContentId || !Record.PreparedViews) continue;
			const auto At = State->Artifacts.find(Record.PreparedContentId->ToString());
			if (At == State->Artifacts.end() || !At->second || !Seen.insert(At->second.get()).second) continue;
			Visitor(At->second.get(), At->second->size(), At->second->capacity(), "AssetPreparedArtifact");
		}
		const auto Pending = [&](const auto &Values) {
			for (const auto &Value : Values) Views(Value.PreparedViews, "AssetPreparedPendingPayload");
		};
		Pending(State->PendingTextures.Creates); Pending(State->PendingTextures.Updates);
	}

	std::vector<AssetId> AssetService::CaptureTexturePreparationMaterials(Instance &Root) const {
		std::unordered_set<AssetId, AssetIdHash> Materials;
		for (const auto &Object : Root.GetDescendants()) {
			std::string MeshReference, MaterialReference;
			if (auto Part = std::dynamic_pointer_cast<MeshPart>(Object)) {
				MeshReference = Part->GetMesh(); MaterialReference = Part->GetMaterial();
			} else if (auto Visual = std::dynamic_pointer_cast<AttachmentMesh>(Object)) {
				MeshReference = Visual->GetMesh(); MaterialReference = Visual->GetMaterial();
			} else continue;
			const auto Mesh = ResolveMesh(MeshReference);
			if (!Mesh || !Mesh->Indices || Mesh->Indices->empty()) continue;
			if (!MaterialReference.empty()) {
				const auto Reference = AssetReference::Parse(MaterialReference);
				if (Reference && Reference->ProjectAsset) Materials.insert(*Reference->ProjectAsset);
			} else if (Mesh->Primitives) for (const auto &Primitive : *Mesh->Primitives)
				if (Primitive.Material) Materials.insert(*Primitive.Material);
		}
		std::vector<AssetId> Result(Materials.begin(), Materials.end());
		std::ranges::sort(Result);
		return Result;
	}

	AssetTexturePreparationResult AssetService::PrepareProjectTextures(
		const AssetTexturePreparationOptions &Options, const AssetCancellationToken &Cancellation) {
		AssetTexturePreparationResult Result;
		const auto Diagnose = [&](std::string Code, std::string Message) {
			if (Result.Diagnostics.size() < AssetLimits::MaximumImportDiagnostics)
				Result.Diagnostics.push_back(Error(std::move(Code), std::move(Message)));
		};
		if (!Options.MaximumImages || Options.MaximumImages > AssetLimits::MaximumCatalogRecords ||
			!Options.MaximumSourceBytes || Options.MaximumSourceBytes > AssetLimits::MaximumCpuCacheBytes ||
			!Options.MaximumPreparedBytes || Options.MaximumPreparedBytes > PreparedOwnerLimit || Options.Quality > 4 ||
			(Options.MaterialRoots && Options.MaterialRoots->size() > AssetLimits::MaximumCatalogRecords)) {
			Diagnose("PreparedPolicy", "Texture preparation options exceed bounded native policy"); return Result;
		}
		struct Work {
			std::string Reference;
			AssetId Id;
			AssetContentId Content;
			std::uint64_t Revision = 0;
			std::weak_ptr<const ImportedAsset> Asset;
			std::uint8_t Roles = 0;
		};
		std::vector<Work> Pending;
		std::unordered_set<AssetId, AssetIdHash> DemandedImages;
		const auto ReleaseUndemanded = [&](bool PreserveAliases) {
			if (!Options.MaterialRoots) return;
			std::vector<AssetRecord> Retired;
			for (auto &[Reference, Record] : State->Records) if (Record.PreparedViews && !DemandedImages.contains(Record.Id)) {
				(void)Reference;
				if (PreserveAliases && std::ranges::any_of(State->Records, [&](const auto &Entry) {
					return DemandedImages.contains(Entry.second.Id) && Entry.second.ContentId == Record.ContentId;
				})) continue;
				Retired.push_back(Record);
				Record.PreparedViews.reset(); Record.PreparedContentId.reset(); Record.PreparedDiagnostic.reset();
				State->QueueResidency(Record, true); State->PublishChange(Record, AssetChangeKind::MetadataChanged);
				++Result.ReleasedRecords;
			}
			State->RetireUnreferencedArtifacts(Retired);
		};
		{
			std::scoped_lock Lock(State->Mutex);
			if (Cancellation.IsCancelled()) { Result.Cancelled = true; return Result; }
			if (State->TexturePreparationActive || State->InFlight) {
				Diagnose("PreparedDeferred", "An asset import or texture preparation batch is already active"); ++Result.Deferred; return Result;
			}
			const auto Roles = PreparedRoles(State->Records);
			if (Options.MaterialRoots) {
				for (const auto Id : *Options.MaterialRoots) {
					const auto At = State->Records.find(AssetReference::FromAssetId(Id).Value);
					if (At == State->Records.end() || !IsAvailableRecord(At->second) || !At->second.Asset) continue;
					const auto *Material = std::get_if<ImportedMaterial>(At->second.Asset.get());
					if (!Material || Material->AlphaMode == AssetMaterialAlphaMode::Mask) continue;
					for (const auto &Image : {Material->BaseColorTexture, Material->EmissiveTexture,
						Material->MetallicRoughnessTexture, Material->OcclusionTexture}) if (Image) DemandedImages.insert(*Image);
				}
				ReleaseUndemanded(true);
			}
			std::vector<const AssetRecord *> Ordered;
			for (const auto &[Reference, Record] : State->Records) {
				(void)Reference;
				if (Record.BuiltIn || !IsAvailableRecord(Record) || Record.Kind != AssetKind::Image || !Record.Asset) continue;
				if (Options.MaterialRoots && !DemandedImages.contains(Record.Id)) continue;
				const auto At = Roles.find(Record.Id);
				const auto *Image = std::get_if<ImportedImage>(Record.Asset.get());
				if (At != Roles.end() && At->second && Image && Image->Format == RenderTextureFormat::Rgba8Unorm)
					Ordered.push_back(&Record);
			}
			std::ranges::sort(Ordered, {}, [](const AssetRecord *Value) { return Value->Reference.Value; });
			const auto Pivot = std::ranges::upper_bound(Ordered, State->PreparationCursor, {},
				[](const AssetRecord *Value) { return Value->Reference.Value; });
			std::rotate(Ordered.begin(), Pivot, Ordered.end());
			std::unordered_set<std::string> References;
			for (const auto *Record : Ordered) {
				References.insert(Record->Reference.Value);
				auto &Age = State->PreparationQueueAge[Record->Reference.Value];
				if (Age != std::numeric_limits<std::uint64_t>::max()) ++Age;
				Result.MaximumQueueAgeBatches = std::max(Result.MaximumQueueAgeBatches, Age);
				Pending.push_back({Record->Reference.Value, Record->Id, Record->ContentId,
					Record->ContentRevision, Record->Asset, Roles.at(Record->Id)});
			}
			Result.Eligible = Pending.size();
			std::erase_if(State->PreparationDenials, [&](const auto &Entry) { return !References.contains(Entry.first); });
			std::erase_if(State->PreparationQueueAge, [&](const auto &Entry) { return !References.contains(Entry.first); });
			State->TexturePreparationActive = true;
		}
		struct ActiveGuard {
			Impl &Owner;
			~ActiveGuard() { std::scoped_lock Lock(Owner.Mutex); Owner.TexturePreparationReservedBytes = 0;
				Owner.TexturePreparationPinnedBytes = 0; Owner.TexturePreparationActive = false; }
		} Active{*State};
		PreparedTextureCookOptions Cook;
		Cook.CompressBc7 = Options.CompressBc7; Cook.IncludeUncompressedFallback = Options.IncludeUncompressedFallback;
		Cook.Quality = Options.Quality; Cook.Cancelled = [Cancellation] { return Cancellation.IsCancelled(); };
		std::unordered_set<const void *> SourceBackings;
		for (const auto &Input : Pending) {
			struct ReservationGuard {
				Impl &Owner;
				~ReservationGuard() { std::scoped_lock Lock(Owner.Mutex); Owner.TexturePreparationReservedBytes = 0;
					Owner.TexturePreparationPinnedBytes = 0; }
			} ReservationOwner{*State};
			if (Cancellation.IsCancelled()) { Result.Cancelled = true; break; }
			const auto Source = Input.Asset.lock();
			if (!Source) { ++Result.Stale; continue; }
			const auto &Image = std::get<ImportedImage>(*Source);
			if (!Image.Pixels) { ++Result.Deferred; continue; }
			std::string DenialPolicy;
			{
				std::scoped_lock Lock(State->Mutex);
				const auto Stats = State->TexturePreparationStats();
				DenialPolicy = std::to_string(Options.Quality) + ":" + std::to_string(Options.CompressBc7) + ":" +
					std::to_string(Options.IncludeUncompressedFallback) + ":" + std::to_string(Options.MaximumPreparedBytes - Result.PreparedBytes) + ":" +
					std::to_string(State->CpuBytes) + ":" + std::to_string(Stats.PreparedPayloadBytes) + ":" +
					std::to_string(Stats.PreparedArtifactBytes) + ":" + std::to_string(State->ArtifactBytes());
				const auto At = State->PreparationDenials.find(Input.Reference);
				if (At != State->PreparationDenials.end() && At->second.Source.lock() == Source &&
					At->second.Content == Input.Content && At->second.Revision == Input.Revision &&
					At->second.Roles == Input.Roles && At->second.Policy == DenialPolicy) {
					++Result.Deferred; ++Result.SkippedUnchanged; continue;
				}
				State->TexturePreparationPinnedBytes = Image.Pixels->size();
			}
			const auto RememberDenial = [&] { // Caller holds the existing owner mutex.
				State->PreparationDenials[Input.Reference] = {Source, Input.Content, Input.Revision, Input.Roles, DenialPolicy};
			};
			const auto Keys = PreparedKeys(Input.Roles);
			const auto Compatible = [&](const AssetRecord &Record) {
				if (Record.ContentId != Input.Content || !Record.PreparedContentId || !Record.PreparedViews ||
					!ValidateRenderPreparedTextureViews(*Record.PreparedViews, Image.Width, Image.Height)) return false;
				const auto Count = Keys.size() * (Cook.CompressBc7 && Cook.IncludeUncompressedFallback ? 2 : 1);
				if (Record.PreparedViews->size() != Count) return false;
				for (const auto &View : *Record.PreparedViews) {
					if (!std::ranges::contains(Keys, View.Key)) return false;
					const bool Compressed = View.Storage >= RenderPreparedTextureStorage::Bc1RgbaUnorm;
					const auto ExpectedStorage = Compressed ? (View.Key.Semantic == RenderPreparedTextureSemantic::SrgbColor ?
						RenderPreparedTextureStorage::Bc7RgbaSrgb : RenderPreparedTextureStorage::Bc7RgbaUnorm) :
						(View.Key.Semantic == RenderPreparedTextureSemantic::SrgbColor ? RenderPreparedTextureStorage::Rgba8Srgb : RenderPreparedTextureStorage::Rgba8Unorm);
					if ((Compressed && !Cook.CompressBc7) || (!Compressed && Cook.CompressBc7 && !Cook.IncludeUncompressedFallback) ||
						View.Storage != ExpectedStorage || View.Recipe != GetPreparedTextureRecipe(Input.Content.Bytes, View.Key, Cook, Compressed)) return false;
				}
				return State->Artifacts.contains(Record.PreparedContentId->ToString());
			};
			std::shared_ptr<const RenderPreparedTextureViews> Views;
			std::shared_ptr<const std::vector<std::uint8_t>> Encoded;
			AssetContentId Derived;
			{
				std::scoped_lock Lock(State->Mutex);
				for (const auto &[Reference, Record] : State->Records) {
					(void)Reference;
					if (Compatible(Record)) {
						Views = Record.PreparedViews; Derived = *Record.PreparedContentId;
						Encoded = State->Artifacts.at(Derived.ToString()); break;
					}
				}
			}
			bool Reused = bool(Views);
			if (!Reused) {
				const auto SourceBytes = SourceBackings.contains(Image.Pixels.get()) ? 0 : Image.Pixels->size();
				if (Result.Attempted >= Options.MaximumImages || SourceBytes > Options.MaximumSourceBytes - Result.SourceBytes) {
					++Result.Deferred; continue;
				}
				std::size_t OutputBound = 0;
				for (const auto &Key : Keys) {
					auto Width = Image.Width, Height = Image.Height;
					for (;;) {
						const auto Format = Cook.CompressBc7 ? RenderPreparedTextureStorage::Bc7RgbaUnorm : RenderPreparedTextureStorage::Rgba8Unorm;
						OutputBound += *GetRenderPreparedTextureMipBytes(Width, Height, Format);
						if (Cook.CompressBc7 && Cook.IncludeUncompressedFallback)
							OutputBound += *GetRenderPreparedTextureMipBytes(Width, Height, RenderPreparedTextureStorage::Rgba8Unorm);
						if (Width == 1 && Height == 1) break;
						Width = std::max(1u, Width / 2); Height = std::max(1u, Height / 2);
					}
					(void)Key;
				}
				// Conservative service reservation, not an owned-memory measurement:
				// pinned source plus mip scratch, candidate payload and encoded bundle.
				const auto Reservation = Image.Pixels->size() * 3 + OutputBound * 3 + 4096;
				{
					std::scoped_lock Lock(State->Mutex);
					const auto Stats = State->TexturePreparationStats();
					const auto Stored = State->PreparedBytes();
					const auto TotalReservation = Reservation + State->TexturePreparationPinnedBytes;
					if (Reservation > 32u * 1024 * 1024 || State->CpuBytes > AssetLimits::MaximumCpuCacheBytes ||
						Stored > AssetLimits::MaximumCpuCacheBytes - State->CpuBytes ||
						TotalReservation > AssetLimits::MaximumCpuCacheBytes - State->CpuBytes - Stored) {
						RememberDenial(); ++Result.Deferred; Diagnose("PreparedDeferred", "Optional texture preparation reservation exceeds the combined CPU bound"); continue;
					}
					State->TexturePreparationReservedBytes = Reservation;
					State->PreparationCursor = Input.Reference;
				}
				++Result.Attempted; Result.SourceBytes += SourceBytes; SourceBackings.insert(Image.Pixels.get());
				std::expected<std::shared_ptr<const RenderPreparedTextureViews>, std::string> Candidate =
					std::unexpected("Preparation job did not run");
				std::expected<std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic> Artifact =
					std::unexpected(Error("PreparedFallback", "Preparation job did not encode"));
				auto Group = std::make_shared<JobGroup>();
				try {
					State->Jobs.Submit([&] {
						Candidate = CookPreparedTextureViews(Image.Width, Image.Height, *Image.Pixels, Input.Content.Bytes, Keys, Cook);
						if (Candidate && !Cancellation.IsCancelled()) Artifact = EncodePreparedTextureArtifact(**Candidate, Input.Content, Image.Width, Image.Height);
					}, Group);
					Group->Wait();
					if (auto Exception = Group->GetFirstException()) std::rethrow_exception(Exception);
				} catch (const std::exception &Failure) { Diagnose("PreparedFallback", Failure.what()); }
				if (Cancellation.IsCancelled()) { Result.Cancelled = true; break; }
				if (!Candidate || !Artifact) {
					const auto Message = !Candidate ? Candidate.error() : Artifact.error().Message;
					++Result.Deferred; Diagnose("PreparedFallback", Message);
					std::scoped_lock Lock(State->Mutex);
					if (auto At = State->Records.find(Input.Reference); At != State->Records.end() &&
						At->second.Asset == Source && At->second.ContentId == Input.Content)
						At->second.PreparedDiagnostic = Error("PreparedFallback", Message);
					continue;
				}
				Views = *Candidate; Encoded = *Artifact; Derived = AssetContentId::Hash(*Encoded);
			}
			std::scoped_lock Lock(State->Mutex);
			auto Current = State->Records.find(Input.Reference);
			const auto Roles = PreparedRoles(State->Records);
			const auto CurrentRole = Roles.find(Input.Id);
			if (Cancellation.IsCancelled()) { Result.Cancelled = true; break; }
			if (Current == State->Records.end() || !IsAvailableRecord(Current->second) ||
				Current->second.State == AssetState::Importing || Current->second.ContentRevision != Input.Revision ||
				Current->second.ContentId != Input.Content || Current->second.Asset != Source ||
				CurrentRole == Roles.end() || CurrentRole->second != Input.Roles) {
				++Result.Stale; ++State->RejectedTextureCompletions; continue;
			}
			std::size_t Payload = 0;
			for (const auto &[Reference, Record] : State->Records) if (Record.PreparedContentId == Derived && Record.PreparedViews) {
				(void)Reference; Views = Record.PreparedViews; break;
			}
			for (const auto &View : *Views) Payload += View.Bytes->size();
			const auto Stats = State->TexturePreparationStats();
			const auto ExistingBytes = State->PreparedBytes();
			const bool AlreadyOwned = std::ranges::any_of(State->Records, [&](const auto &Pair) { return Pair.second.PreparedContentId == Derived; });
			const auto NewBytes = AlreadyOwned ? 0 : Payload + Encoded->size();
			const auto LiveBytes = NewBytes + State->TexturePreparationPinnedBytes;
			const auto NewArtifactBytes = AlreadyOwned ? 0 : Encoded->size();
			if (NewArtifactBytes > AssetLimits::MaximumCpuCacheBytes ||
				State->ArtifactBytes() > AssetLimits::MaximumCpuCacheBytes - NewArtifactBytes ||
				NewBytes > Options.MaximumPreparedBytes - Result.PreparedBytes ||
				NewBytes > PreparedOwnerLimit || ExistingBytes > PreparedOwnerLimit - NewBytes ||
				State->CpuBytes > AssetLimits::MaximumCpuCacheBytes || LiveBytes > AssetLimits::MaximumCpuCacheBytes - State->CpuBytes ||
				ExistingBytes > AssetLimits::MaximumCpuCacheBytes - State->CpuBytes - LiveBytes) {
				RememberDenial();
				++Result.Deferred; Diagnose("PreparedDeferred", "Completed texture bundle denied optional CPU/snapshot admission");
				Current->second.PreparedDiagnostic = Error("PreparedDeferred", "Completed texture bundle denied optional CPU/snapshot admission"); continue;
			}
			const auto Previous = Current->second;
			State->PreparationDenials.erase(Input.Reference);
			State->PreparationQueueAge[Input.Reference] = 0;
			if (Current->second.PreparedContentId == Derived && Current->second.PreparedViews == Views) {
				Current->second.PreparedDiagnostic.reset();
				++Result.Reused; ++State->ReusedTextureBundles; continue;
			}
			Current->second.PreparedViews = std::move(Views); Current->second.PreparedContentId = Derived;
			Current->second.PreparedDiagnostic.reset(); State->Artifacts.try_emplace(Derived.ToString(), std::move(Encoded));
			State->RetireUnreferencedArtifacts({Previous});
			State->QueueResidency(Current->second, true);
			State->PublishChange(Current->second, AssetChangeKind::MetadataChanged);
			Result.PreparedBytes += NewBytes;
			if (Reused) { ++Result.Reused; ++State->ReusedTextureBundles; }
			else { ++Result.Prepared; ++State->CookedTextureBundles; }
		}
		{
			std::scoped_lock Lock(State->Mutex);
			ReleaseUndemanded(false);
		}
		return Result;
	}

	AssetMeshPreparationStats AssetService::ReadMeshPreparationStats() const {
		std::scoped_lock Lock(State->Mutex);return State->MeshPreparationStats();
	}
	std::uint64_t AssetService::ReadGeometryPreparationRevision() const {
		std::scoped_lock Lock(State->Mutex);return State->GeometryRevision;
	}
	AssetGeometryPreparationSnapshot AssetService::CapturePreparedMeshGeometry() const {
		std::scoped_lock Lock(State->Mutex);
		AssetGeometryPreparationSnapshot Result;Result.Revision=State->GeometryRevision;
		// Saturation permanently retires optional exposure for this owner. It can
		// never make an unchanged revision authorize newly changed availability.
		if (Result.Revision==std::numeric_limits<std::uint64_t>::max()) return Result;
		for (const auto &[Key,Value]:State->Meshes) if (Value.Levels && Value.Mesh.Indices)
			Result.Meshes.push_back({Value.Identity,Value.Revision,Value.Mesh.Indices->size(),Value.Levels});
		std::ranges::sort(Result.Meshes,{},&AssetPreparedMeshResource::Fine);return Result;
	}
	std::vector<AssetId> AssetService::CaptureMeshPreparationRoots(Instance &Root) const {
		std::vector<AssetId> Result;
		for (const auto &Object:Root.GetDescendants()) if (const auto Part=std::dynamic_pointer_cast<MeshPart>(Object)) {
			const auto Reference=AssetReference::Parse(Part->GetMesh());
			if (Reference && Reference->ProjectAsset) Result.push_back(*Reference->ProjectAsset);
		}
		std::ranges::sort(Result);Result.erase(std::unique(Result.begin(),Result.end()),Result.end());return Result;
	}
	AssetMeshPreparationResult AssetService::PrepareProjectMeshes(
		const AssetMeshPreparationOptions &Options,const AssetCancellationToken &Cancellation) {
		AssetMeshPreparationResult Result;
		const auto Diagnose=[&](std::string Message) {
			if (Result.Diagnostics.size()<AssetLimits::MaximumImportDiagnostics)
				Result.Diagnostics.push_back(Error("PreparedMeshFallback",std::move(Message)));
		};
		if (!Options.MaximumMeshes || Options.MaximumMeshes>AssetLimits::MaximumCatalogRecords ||
			!Options.MaximumSourceBytes || Options.MaximumSourceBytes>AssetLimits::MaximumCpuCacheBytes ||
			!Options.MaximumPreparedBytes || Options.MaximumPreparedBytes>PreparedOwnerLimit ||
			(Options.MeshRoots && Options.MeshRoots->size()>AssetLimits::MaximumCatalogRecords)) {
			Diagnose("Mesh preparation policy exceeds bounded native limits");return Result;
		}
		struct Work {std::string Reference;AssetContentId Content;std::uint64_t Revision;std::weak_ptr<const ImportedAsset> Source;};
		std::vector<Work> Pending;
		{
			std::scoped_lock Lock(State->Mutex);
			if (Cancellation.IsCancelled()) {Result.Cancelled=true;return Result;}
			if (State->TexturePreparationActive || State->InFlight) {++Result.Deferred;Diagnose("Asset preparation/import already active");return Result;}
			std::unordered_set<AssetId,AssetIdHash> Roots;
			if (Options.MeshRoots) Roots.insert(Options.MeshRoots->begin(),Options.MeshRoots->end());
			std::vector<AssetRecord> Retired;
			for (auto &[Key,Record]:State->Records) {
				if (Record.PreparedMesh && Options.MeshRoots && !Roots.contains(Record.Id)) {
					// A demanded exact-content alias gets its warm handoff before the
					// last existing owner is retired. Both descriptors stay charged.
					const bool Handoff=std::ranges::any_of(State->Records,[&](const auto &Pair) {
						return Roots.contains(Pair.second.Id) && Pair.second.ContentId==Record.ContentId;
					});
					if (!Handoff) {
						Retired.push_back(Record);Record.PreparedMesh.reset();Record.PreparedContentId.reset();Record.PreparedDiagnostic.reset();
						if (auto At=State->Meshes.find(Key);At!=State->Meshes.end()) (void)State->QueueMeshLevels(Record,At->second);
						State->PublishChange(Record,AssetChangeKind::MetadataChanged);
					}
				}
				if (Record.BuiltIn || !IsAvailableRecord(Record) || !Record.Asset || Record.Kind!=AssetKind::Mesh ||
					(Options.MeshRoots && !Roots.contains(Record.Id))) continue;
				const auto &Mesh=std::get<ImportedMesh>(*Record.Asset);
				if (Mesh.Skeleton || Mesh.SkinInfluences || !Mesh.Vertices || !Mesh.Indices ||
					Mesh.Vertices->size()>MaximumPreparedMeshVertices || Mesh.Indices->size()>MaximumPreparedMeshIndices) continue;
				Pending.push_back({Key,Record.ContentId,Record.ContentRevision,Record.Asset});
			}
			State->RetireUnreferencedArtifacts(Retired);
			std::erase_if(State->GeometryDenials,[&](const auto &Pair) {
				return !std::ranges::any_of(Pending,[&](const auto &Value){return Value.Reference==Pair.first;});
			});
			std::ranges::sort(Pending,{},&Work::Reference);
			std::rotate(Pending.begin(),std::ranges::upper_bound(Pending,State->GeometryCursor,{},&Work::Reference),Pending.end());
			Result.Eligible=Pending.size();State->TexturePreparationActive=true;
		}
		struct Guard {Impl &Owner;~Guard(){std::scoped_lock Lock(Owner.Mutex);Owner.TexturePreparationActive=false;
			Owner.TexturePreparationReservedBytes=0;Owner.TexturePreparationPinnedBytes=0;}} Active{*State};
		std::size_t Attempts=0;
		for (const auto &Input:Pending) {
			if (Cancellation.IsCancelled()) {Result.Cancelled=true;break;}
			const auto Source=Input.Source.lock();if (!Source) {++Result.Stale;continue;}
			const auto &Mesh=std::get<ImportedMesh>(*Source);
			std::shared_ptr<const AssetPreparedMesh> Value;
			std::shared_ptr<const std::vector<std::uint8_t>> Encoded;
			AssetContentId Derived;
			std::array<std::size_t,3> Pressure{};
			const auto Policy=Options.MaximumPreparedBytes-Result.PreparedBytes;
			const auto SourceBytes=Mesh.Vertices->size()*sizeof(RenderVertex)+Mesh.Indices->size()*sizeof(std::uint32_t);
			{
				std::scoped_lock Lock(State->Mutex);
				State->TexturePreparationReservedBytes=0;State->TexturePreparationPinnedBytes=0;
				for (const auto &[Key,Record]:State->Records) if (Record.PreparedMesh && Record.ContentId==Input.Content && Record.PreparedContentId) {
					if (auto At=State->Artifacts.find(Record.PreparedContentId->ToString());At!=State->Artifacts.end()) {
						Value=Record.PreparedMesh;Encoded=At->second;Derived=*Record.PreparedContentId;break;
					}
				}
				Pressure={State->CpuBytes,State->PreparedBytes(),State->ArtifactBytes()};
				if (!Value) {
					if (const auto At=State->GeometryDenials.find(Input.Reference);At!=State->GeometryDenials.end() &&
						At->second.Source.lock()==Source && At->second.Policy==Policy && At->second.Pressure==Pressure) {
						++Result.Deferred;++Result.SkippedUnchanged;continue;
					}
					if (Attempts>=Options.MaximumMeshes || SourceBytes>Options.MaximumSourceBytes-Result.SourceBytes) {++Result.Deferred;continue;}
					const auto Stored=State->PreparedBytes();const auto Reservation=GetPreparedMeshWorkBytes(Mesh)+SourceBytes;
					if (Reservation>AssetLimits::MaximumCpuCacheBytes-std::min(AssetLimits::MaximumCpuCacheBytes,State->CpuBytes+Stored)) {
						State->GeometryDenials[Input.Reference]={Source,Policy,Pressure};++Result.Deferred;Diagnose("Mesh cook reservation exceeds combined CPU bound");continue;
					}
					State->TexturePreparationReservedBytes=Reservation-SourceBytes;State->TexturePreparationPinnedBytes=SourceBytes;
					State->GeometryCursor=Input.Reference;
				}
			}
			const bool Reused=bool(Value);
			if (!Value) {
				++Attempts;Result.SourceBytes+=SourceBytes;
				std::expected<std::shared_ptr<const AssetPreparedMesh>,std::string> Candidate=std::unexpected("Mesh preparation job did not run");
				std::expected<std::shared_ptr<const std::vector<std::uint8_t>>,std::string> Artifact=std::unexpected("Mesh encoding job did not run");
				auto Group=std::make_shared<JobGroup>();
				try {
					State->Jobs.Submit([&]{Candidate=CookPreparedMesh(Mesh,Input.Content,Cancellation);
						if (Candidate && !Cancellation.IsCancelled()) Artifact=EncodePreparedMesh(**Candidate);},Group);
					Group->Wait();if (auto Failure=Group->GetFirstException()) std::rethrow_exception(Failure);
				} catch (const std::exception &Failure) {Diagnose(Failure.what());}
				if (Cancellation.IsCancelled()) {Result.Cancelled=true;break;}
				if (!Candidate || !Artifact) {
					++Result.Deferred;Diagnose(!Candidate?Candidate.error():Artifact.error());
					// Only a deterministic lack of useful reduction can be memoized.
					// Worker/allocator/encoder/deadline failures remain retryable under
					// the same source and policy after this operation drains.
					if (!Candidate && Candidate.error()=="[Assets:MeshLOD] cancelled or no useful reduction") {
						std::scoped_lock Lock(State->Mutex);State->GeometryDenials[Input.Reference]={Source,Policy,Pressure};
					}
					continue;
				}
				Value=*Candidate;Encoded=*Artifact;Derived=AssetContentId::Hash(*Encoded);
			}
			std::scoped_lock Lock(State->Mutex);
			auto At=State->Records.find(Input.Reference);
			if (At==State->Records.end() || At->second.Asset!=Source || At->second.ContentId!=Input.Content ||
				At->second.ContentRevision!=Input.Revision || !IsAvailableRecord(At->second)) {++Result.Stale;continue;}
			auto Residency=State->Meshes.find(Input.Reference);
			if (Residency==State->Meshes.end()) {++Result.Stale;continue;}
			if (At->second.PreparedMesh==Value && Residency->second.Prepared==Value) {++Result.Reused;continue;}
			const auto Stored=State->PreparedBytes();
			const auto Added=(Reused?0:GetPreparedMeshBytes(*Value))+(State->Artifacts.contains(Derived.ToString())?0:Encoded->capacity())+
				Value->Levels.size()*sizeof(AssetMeshLodResource);
			if (Added>Policy || Added>PreparedOwnerLimit-std::min(PreparedOwnerLimit,Stored) ||
				Added>AssetLimits::MaximumCpuCacheBytes-std::min(AssetLimits::MaximumCpuCacheBytes,State->CpuBytes+Stored+State->TexturePreparationPinnedBytes) ||
				Encoded->size()>AssetLimits::MaximumCpuCacheBytes-std::min(AssetLimits::MaximumCpuCacheBytes,State->ArtifactBytes()) ||
				State->GeometryGeneration==std::numeric_limits<std::uint32_t>::max() || State->GeometryRevision==std::numeric_limits<std::uint64_t>::max()) {
				State->GeometryDenials[Input.Reference]={Source,Policy,Pressure};++Result.Deferred;Diagnose("Completed mesh denied optional owner admission");continue;
			}
			const auto Previous=At->second;
			At->second.PreparedMesh=Value;At->second.PreparedContentId=Derived;At->second.PreparedDiagnostic.reset();
			if (!State->QueueMeshLevels(At->second,Residency->second)) {At->second=Previous;++Result.Deferred;continue;}
			State->Artifacts.try_emplace(Derived.ToString(),Encoded);State->RetireUnreferencedArtifacts({Previous});
			State->GeometryDenials.erase(Input.Reference);State->PublishChange(At->second,AssetChangeKind::MetadataChanged);
			Result.PreparedBytes+=Added;if (Reused) ++Result.Reused;else ++Result.Prepared;
		}
		if (Options.MeshRoots) {
			std::scoped_lock Lock(State->Mutex);std::vector<AssetRecord> Retired;
			for (auto &[Key,Record]:State->Records) if (Record.PreparedMesh && !std::ranges::contains(*Options.MeshRoots,Record.Id)) {
				Retired.push_back(Record);Record.PreparedMesh.reset();Record.PreparedContentId.reset();Record.PreparedDiagnostic.reset();
				if (auto At=State->Meshes.find(Key);At!=State->Meshes.end()) (void)State->QueueMeshLevels(Record,At->second);
				State->PublishChange(Record,AssetChangeKind::MetadataChanged);
			}
			State->RetireUnreferencedArtifacts(Retired);
		}
		return Result;
	}

	AssetOperationResult AssetService::ReimportProjectAsset(
		SourceMount &Mount,
		std::string_view Reference,
		const AssetCancellationToken &Cancellation
	) {
		AssetRecord Requested;
		AssetKind SourceKind = AssetKind::Image;
		std::vector<AssetRecord> PreviousRecords;
		std::unordered_map<std::string, AssetRecord> PreviousByKey;
		{
			std::scoped_lock Lock(State->Mutex);
			auto Existing = State->Records.find(std::string(Reference));
			if (Existing == State->Records.end() || Existing->second.BuiltIn)
				return {false, std::nullopt, Error("UnknownAsset", "Project asset reference is unknown")};
			Requested = Existing->second;
			if (State->TexturePreparationActive)
				return {false, Existing->second, Error("PreparedDeferred", "Optional preparation is draining; retry reimport without changing canonical state")};
			if (State->InFlight >= AssetLimits::MaximumInFlightImports || State->InFlightGroups.contains(Requested.SourceGroupId))
				return {false, Existing->second, Error("ImportQueueFull", "Asset import concurrency limit is reached")};
			for (auto &[RecordReference, Record] : State->Records) if (!Record.BuiltIn && Record.SourceGroupId == Requested.SourceGroupId) {
				(void)RecordReference;
				PreviousRecords.push_back(Record);
				PreviousByKey.emplace(Record.LogicalKey, Record);
				if (Record.PrimarySourceAsset) SourceKind = Record.Kind;
				Record.State = AssetState::Importing;
				State->PublishChange(Record, AssetChangeKind::StateChanged);
			}
			if (PreviousRecords.empty()) return {false, Existing->second, Error("InvalidImportGroup", "Asset source group is empty")};
			++State->InFlight;
			State->InFlightGroups.insert(Requested.SourceGroupId);
		}

		auto Candidate = State->DecodeFromMount(Mount, Requested.Source, SourceKind, Cancellation);
		std::expected<PreparedGraph, AssetDiagnostic> Prepared = std::unexpected(
			Candidate ? Error("InternalFailure", "Reimport graph preparation did not run") : Candidate.error()
		);
		if (Candidate) Prepared = PrepareGraph(std::move(*Candidate), Requested.SourceGroupId,
			Requested.Source, {}, PreviousByKey);
		AssetOperationResult Operation;
		std::unordered_set<AssetId, AssetIdHash> ContentChanged;
		std::unordered_set<AssetId, AssetIdHash> SemanticallyChanged;
		{
			std::scoped_lock Lock(State->Mutex);
			--State->InFlight;
			State->InFlightGroups.erase(Requested.SourceGroupId);
			if (!Prepared) {
				for (const auto &Previous : PreviousRecords) {
					auto Restored = Previous;
					Restored.State = Restored.Asset ? AssetState::Stale : AssetState::Failed;
					Restored.Diagnostic = Prepared.error();
					State->Records.insert_or_assign(Restored.Reference.Value, Restored);
					State->PublishChange(Restored, AssetChangeKind::StateChanged);
					Operation.Records.push_back(Restored);
					if (Restored.PrimarySourceAsset) Operation.Record = Restored;
				}
				Operation.Diagnostic = Prepared.error();
			} else {
				std::unordered_set<AssetId, AssetIdHash> OldIds;
				std::unordered_set<AssetId, AssetIdHash> NextIds;
				std::size_t PreviousBytes = 0;
				for (const auto &Previous : PreviousRecords) {
					OldIds.insert(Previous.Id);
					if (Previous.Asset) PreviousBytes += AssetBytes(*Previous.Asset);
				}
				for (const auto &Next : Prepared->Records) NextIds.insert(Next.Id);
				AssetDiagnostic CommitFailure;
				for (const auto &Next : Prepared->Records) {
					auto Collision = State->Records.find(Next.Reference.Value);
					if (Collision != State->Records.end() && !OldIds.contains(Collision->second.Id)) {
						CommitFailure = Error("AssetIdentityCollision", "Reimport generated AssetId collides with another source group");
						break;
					}
				}
				for (const auto &Previous : PreviousRecords) if (!NextIds.contains(Previous.Id) && CommitFailure.Code.empty()) {
					for (const auto &[OtherReference, Other] : State->Records) {
						(void)OtherReference;
						if (OldIds.contains(Other.Id)) continue;
						if (std::ranges::contains(Other.Dependencies, Previous.Id)) {
							CommitFailure = Error("AssetReferenced", "Removed generated asset still has a catalog dependent");
							break;
						}
					}
					if (CommitFailure.Code.empty()) if (auto World = GetDataModel()) {
						const auto RemovedReference = Previous.Reference.Value;
						for (const auto &Object : World->GetDescendants()) {
							if (auto Image = std::dynamic_pointer_cast<ImageLabel>(Object); Image && Image->GetImage() == RemovedReference) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by ImageLabel");
								break;
							}
							if (auto Text = std::dynamic_pointer_cast<TextLabel>(Object); Text && Text->GetFontFace() == RemovedReference) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by a text object");
								break;
							}
							if (auto Mesh = std::dynamic_pointer_cast<MeshPart>(Object); Mesh &&
								(Mesh->GetMesh() == RemovedReference || Mesh->GetMaterial() == RemovedReference)) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by MeshPart");
								break;
							}
							if (auto Visual = std::dynamic_pointer_cast<AttachmentMesh>(Object); Visual &&
								(Visual->GetMesh() == RemovedReference || Visual->GetMaterial() == RemovedReference)) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by AttachmentMesh");
								break;
							}
							if (auto SoundValue = std::dynamic_pointer_cast<Sound>(Object); SoundValue &&
								SoundValue->GetSoundId() == RemovedReference) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by Sound");
								break;
							}
							if (auto SkyValue = std::dynamic_pointer_cast<Sky>(Object); SkyValue &&
								(SkyValue->GetSkyboxPositiveX() == RemovedReference ||
								 SkyValue->GetSkyboxNegativeX() == RemovedReference ||
								 SkyValue->GetSkyboxPositiveY() == RemovedReference ||
								 SkyValue->GetSkyboxNegativeY() == RemovedReference ||
								 SkyValue->GetSkyboxPositiveZ() == RemovedReference ||
								 SkyValue->GetSkyboxNegativeZ() == RemovedReference)) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by Sky");
								break;
							}
							if (auto Probe = std::dynamic_pointer_cast<ReflectionProbe>(Object); Probe &&
								(Probe->GetProbePositiveX() == RemovedReference ||
								 Probe->GetProbeNegativeX() == RemovedReference ||
								 Probe->GetProbePositiveY() == RemovedReference ||
								 Probe->GetProbeNegativeY() == RemovedReference ||
								 Probe->GetProbePositiveZ() == RemovedReference ||
								 Probe->GetProbeNegativeZ() == RemovedReference)) {
								CommitFailure = Error("AssetReferenced", "Removed generated asset is referenced by ReflectionProbe");
								break;
							}
						}
					}
				}
				if (Prepared->CpuBytes > AssetLimits::MaximumCpuCacheBytes ||
					State->CpuBytes - PreviousBytes > AssetLimits::MaximumCpuCacheBytes - Prepared->CpuBytes)
					CommitFailure = Error("CacheLimit", "Reimport graph would exceed the bounded CPU cache");
				if (CommitFailure.Code == "CacheLimit" && std::ranges::any_of(Prepared->Records,
					[](const AssetRecord &Record) { return Record.Kind == AssetKind::Collision; }))
					++State->FailedCollisionAdmissions;
				if (!CommitFailure.Code.empty()) {
					for (const auto &Previous : PreviousRecords) {
						auto Restored = Previous;
						Restored.State = AssetState::Stale;
						Restored.Diagnostic = CommitFailure;
						State->Records.insert_or_assign(Restored.Reference.Value, Restored);
						State->PublishChange(Restored, AssetChangeKind::StateChanged);
						Operation.Records.push_back(Restored);
						if (Restored.PrimarySourceAsset) Operation.Record = Restored;
					}
					Operation.Diagnostic = CommitFailure;
				} else {
					for (auto &Next : Prepared->Records) {
						auto Previous = PreviousByKey.find(Next.LogicalKey);
						if (Previous == PreviousByKey.end() || Previous->second.ContentId != Next.ContentId)
							ContentChanged.insert(Next.Id);
						if (Previous == PreviousByKey.end() || Previous->second.ContentId != Next.ContentId ||
							Previous->second.Dependencies != Next.Dependencies) SemanticallyChanged.insert(Next.Id);
					}
					bool Propagated = true;
					while (Propagated) {
						Propagated = false;
						for (auto &Next : Prepared->Records) {
							if (SemanticallyChanged.contains(Next.Id) ||
								!std::ranges::any_of(Next.Dependencies, [&](AssetId Id) { return SemanticallyChanged.contains(Id); })) continue;
							if (Next.ContentRevision == std::numeric_limits<std::uint64_t>::max()) {
								CommitFailure = Error("RevisionExhausted", "Dependency revision propagation is exhausted");
								break;
							}
							++Next.ContentRevision;
							SemanticallyChanged.insert(Next.Id);
							Propagated = true;
						}
						if (!CommitFailure.Code.empty()) break;
					}
					if (!CommitFailure.Code.empty()) {
						for (const auto &Previous : PreviousRecords) {
							auto Restored = Previous;
							Restored.State = AssetState::Stale;
							Restored.Diagnostic = CommitFailure;
							State->Records.insert_or_assign(Restored.Reference.Value, Restored);
							State->PublishChange(Restored, AssetChangeKind::StateChanged);
							Operation.Records.push_back(Restored);
							if (Restored.PrimarySourceAsset) Operation.Record = Restored;
						}
						Operation.Diagnostic = CommitFailure;
					} else {
						for (const auto &Previous : PreviousRecords) if (!NextIds.contains(Previous.Id)) {
							State->RemoveResidency(Previous);
							State->Records.erase(Previous.Reference.Value);
							auto Removed = Previous;
							Removed.State = AssetState::Missing;
							State->PublishChange(Removed, AssetChangeKind::Removed);
						}
						for (const auto &[Content, Artifact] : Prepared->Artifacts)
							State->Artifacts.try_emplace(Content, Artifact);
						for (auto &Next : Prepared->Records) {
							auto Previous = PreviousByKey.find(Next.LogicalKey);
							const bool NewRecord = Previous == PreviousByKey.end();
							if (!NewRecord && Previous->second.Asset && Previous->second.Kind == Next.Kind &&
								Previous->second.ContentId == Next.ContentId) {
								// One immutable revision must not acquire different canonical
								// buffers during an unchanged reimport. Native projections
								// retain and validate this ownership until replacement.
								Next.Asset = Previous->second.Asset;
								Next.PreparedContentId = Previous->second.PreparedContentId;
								Next.PreparedViews = Previous->second.PreparedViews;
								Next.PreparedMesh = Previous->second.PreparedMesh;
								Next.PreparedDiagnostic = Previous->second.PreparedDiagnostic;
							}
							if (!NewRecord && ContentChanged.contains(Next.Id)) State->QueueResidency(Next, true);
							else if (NewRecord) State->QueueResidency(Next, false);
							State->Records.insert_or_assign(Next.Reference.Value, Next);
							const auto ChangeKind = NewRecord ? AssetChangeKind::Added :
								(ContentChanged.contains(Next.Id) ? AssetChangeKind::ContentChanged :
								(SemanticallyChanged.contains(Next.Id) ? AssetChangeKind::DependencyChanged : AssetChangeKind::StateChanged));
							State->PublishChange(Next, ChangeKind);
							if (Next.PrimarySourceAsset) Operation.Record = Next;
						}
						State->CpuBytes = State->CpuBytes - PreviousBytes + Prepared->CpuBytes;
						State->TrimPrepared();
					State->RetireUnreferencedArtifacts(PreviousRecords);
						Operation.Ok = true;
						Operation.Records = Prepared->Records;
					}
				}
			}
		}
		if (auto World = GetDataModel()) {
			World->AdvanceAuthoritativeRevision();
			if (Operation.Ok && !SemanticallyChanged.empty()) {
				for (const auto &Object : World->GetDescendants()) if (auto Mesh = std::dynamic_pointer_cast<MeshPart>(Object)) {
					auto MeshReference = AssetReference::Parse(Mesh->GetMesh());
					auto MaterialReference = AssetReference::Parse(Mesh->GetMaterial());
					RenderUpdateDomain Domains = RenderUpdateDomain::None;
					if (MeshReference && MeshReference->ProjectAsset && SemanticallyChanged.contains(*MeshReference->ProjectAsset))
						Domains = Domains | (ContentChanged.contains(*MeshReference->ProjectAsset) ?
							RenderUpdateDomain::Geometry : RenderUpdateDomain::Material);
					if (MaterialReference && MaterialReference->ProjectAsset && SemanticallyChanged.contains(*MaterialReference->ProjectAsset))
						Domains = Domains | RenderUpdateDomain::Material;
					if (Domains != RenderUpdateDomain::None)
						RenderDirtyAccumulator::Get().Mark(World->GetReplicationScopeId(), Mesh->GetObjectId(), Domains);
				}
				for (const auto &Object : World->GetDescendants()) if (auto SkyValue = std::dynamic_pointer_cast<Sky>(Object)) {
					const std::array References{
						SkyValue->GetSkyboxPositiveX(),
						SkyValue->GetSkyboxNegativeX(),
						SkyValue->GetSkyboxPositiveY(),
						SkyValue->GetSkyboxNegativeY(),
						SkyValue->GetSkyboxPositiveZ(),
						SkyValue->GetSkyboxNegativeZ(),
					};
					const bool Changed = std::ranges::any_of(References, [&](const std::string &Reference) {
						auto Parsed = AssetReference::Parse(Reference);
						return Parsed && Parsed->ProjectAsset && SemanticallyChanged.contains(*Parsed->ProjectAsset);
					});
					if (Changed)
						RenderDirtyAccumulator::Get().Mark(
							World->GetReplicationScopeId(), SkyValue->GetObjectId(), RenderUpdateDomain::Environment
						);
				}
				for (const auto &Object : World->GetDescendants()) if (auto Probe = std::dynamic_pointer_cast<ReflectionProbe>(Object)) {
					const std::array References{
						Probe->GetProbePositiveX(), Probe->GetProbeNegativeX(),
						Probe->GetProbePositiveY(), Probe->GetProbeNegativeY(),
						Probe->GetProbePositiveZ(), Probe->GetProbeNegativeZ(),
					};
					const bool Changed = std::ranges::any_of(References, [&](const std::string &Reference) {
						auto Parsed = AssetReference::Parse(Reference);
						return Parsed && Parsed->ProjectAsset && SemanticallyChanged.contains(*Parsed->ProjectAsset);
					});
					if (Changed)
						RenderDirtyAccumulator::Get().Mark(
							World->GetReplicationScopeId(), Probe->GetObjectId(), RenderUpdateDomain::Environment
						);
				}
			}
		}
		return Operation;
	}

	AssetOperationResult AssetService::DeleteProjectAsset(std::string_view Reference) {
		AssetOperationResult Operation;
		{
			std::scoped_lock Lock(State->Mutex);
			auto Existing = State->Records.find(std::string(Reference));
			if (Existing == State->Records.end() || Existing->second.BuiltIn)
				return {false, std::nullopt, Error("UnknownAsset", "Project asset reference is unknown")};
			if (State->InFlightGroups.contains(Existing->second.SourceGroupId))
				return {false, Existing->second, Error("ImportInProgress", "Asset source group is being imported")};
			std::vector<AssetRecord> Group;
			std::unordered_set<AssetId, AssetIdHash> GroupIds;
			for (const auto &[RecordReference, Record] : State->Records) if (!Record.BuiltIn &&
				Record.SourceGroupId == Existing->second.SourceGroupId) {
				(void)RecordReference;
				Group.push_back(Record);
				GroupIds.insert(Record.Id);
			}
			for (const auto &[RecordReference, Record] : State->Records) {
				(void)RecordReference;
				if (GroupIds.contains(Record.Id)) continue;
				for (const auto Dependency : Record.Dependencies) if (GroupIds.contains(Dependency))
					return {false, Existing->second, Error("AssetReferenced", "Asset source group has a live catalog dependent")};
			}
			if (auto World = GetDataModel()) {
				for (const auto &Object : World->GetDescendants()) {
					auto IsGroupReference = [&](std::string_view Value) {
						auto Parsed = AssetReference::Parse(Value);
						return Parsed && Parsed->ProjectAsset && GroupIds.contains(*Parsed->ProjectAsset);
					};
					if (auto Image = std::dynamic_pointer_cast<ImageLabel>(Object); Image && IsGroupReference(Image->GetImage()))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by ImageLabel")};
					if (auto Text = std::dynamic_pointer_cast<TextLabel>(Object); Text && IsGroupReference(Text->GetFontFace()))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by a text object")};
					if (auto Mesh = std::dynamic_pointer_cast<MeshPart>(Object); Mesh &&
						(IsGroupReference(Mesh->GetMesh()) || IsGroupReference(Mesh->GetMaterial())))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by MeshPart")};
					if (auto Visual = std::dynamic_pointer_cast<AttachmentMesh>(Object); Visual &&
						(IsGroupReference(Visual->GetMesh()) || IsGroupReference(Visual->GetMaterial())))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by AttachmentMesh")};
					if (auto SoundValue = std::dynamic_pointer_cast<Sound>(Object); SoundValue &&
						IsGroupReference(SoundValue->GetSoundId()))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by Sound")};
					if (auto SkyValue = std::dynamic_pointer_cast<Sky>(Object); SkyValue &&
						(IsGroupReference(SkyValue->GetSkyboxPositiveX()) ||
						 IsGroupReference(SkyValue->GetSkyboxNegativeX()) ||
						 IsGroupReference(SkyValue->GetSkyboxPositiveY()) ||
						 IsGroupReference(SkyValue->GetSkyboxNegativeY()) ||
						 IsGroupReference(SkyValue->GetSkyboxPositiveZ()) ||
						 IsGroupReference(SkyValue->GetSkyboxNegativeZ())))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by Sky")};
					if (auto Probe = std::dynamic_pointer_cast<ReflectionProbe>(Object); Probe &&
						(IsGroupReference(Probe->GetProbePositiveX()) ||
						 IsGroupReference(Probe->GetProbeNegativeX()) ||
						 IsGroupReference(Probe->GetProbePositiveY()) ||
						 IsGroupReference(Probe->GetProbeNegativeY()) ||
						 IsGroupReference(Probe->GetProbePositiveZ()) ||
						 IsGroupReference(Probe->GetProbeNegativeZ())))
						return {false, Existing->second, Error("AssetReferenced", "Asset source group is referenced by ReflectionProbe")};
				}
			}
			for (auto Removed : Group) {
				if (Removed.Asset) State->CpuBytes -= AssetBytes(*Removed.Asset);
				State->RemoveResidency(Removed);
				State->Records.erase(Removed.Reference.Value);
				Removed.State = AssetState::Missing;
				State->PublishChange(Removed, AssetChangeKind::Removed);
				Operation.Records.push_back(Removed);
				if (Removed.PrimarySourceAsset) Operation.Record = Removed;
			}
			State->RetireUnreferencedArtifacts(Group);
			State->TrimPrepared();
			Operation.Ok = true;
		}
		if (auto World = GetDataModel()) World->AdvanceAuthoritativeRevision();
		return Operation;
	}

	std::optional<AssetRecord> AssetService::GetAsset(std::string_view Reference) const {
		std::scoped_lock Lock(State->Mutex);
		auto Existing = State->Records.find(std::string(Reference));
		return Existing == State->Records.end() ? std::nullopt : std::optional(Existing->second);
	}

	std::vector<AssetRecord> AssetService::GetCatalog(bool IncludeBuiltIns) const {
		std::scoped_lock Lock(State->Mutex);
		std::vector<AssetRecord> Result;
		Result.reserve(State->Records.size());
		for (const auto &[Reference, Record] : State->Records) {
			(void)Reference;
			if (IncludeBuiltIns || !Record.BuiltIn) Result.push_back(Record);
		}
		std::ranges::sort(Result, {}, [](const AssetRecord &Record) { return Record.Reference.Value; });
		return Result;
	}

	bool AssetService::IsAvailable(std::string_view Reference) const {
		auto Record = GetAsset(Reference);
		return Record && IsAvailableRecord(*Record);
	}

	std::optional<AssetImageResource> AssetService::ResolveImage(std::string_view Reference) {
		std::scoped_lock Lock(State->Mutex);
		auto Existing = State->Records.find(std::string(Reference));
		if (Existing == State->Records.end() || !IsAvailableRecord(Existing->second) ||
			!std::holds_alternative<ImportedImage>(*Existing->second.Asset)) Existing = State->Records.find(std::string(MissingImageReference));
		if (Existing == State->Records.end()) return std::nullopt;
		auto Residency = State->Textures.find(Existing->first);
		if (Residency == State->Textures.end()) return std::nullopt;
		return AssetImageResource{Residency->second.Identity, Residency->second.Width, Residency->second.Height,
			Existing->second.ContentRevision, Residency->second.Revision};
	}

	std::optional<AssetFontResource> AssetService::ResolveFont(std::string_view Reference) const {
		std::scoped_lock Lock(State->Mutex);
		if (Reference.empty()) Reference = DefaultFontReference;
		auto Existing = State->Records.find(std::string(Reference));
		if (Existing == State->Records.end() || !IsAvailableRecord(Existing->second))
			Existing = State->Records.find(std::string(DefaultFontReference));
		if (Existing == State->Records.end() || !Existing->second.Asset) return std::nullopt;
		const auto *Font = std::get_if<ImportedFont>(Existing->second.Asset.get());
		return Font ? std::optional(AssetFontResource{Font->Bytes, Existing->second.ContentRevision,
			Font->FaceCount, Existing->second.Id}) : std::nullopt;
	}

	std::optional<ImportedMesh> AssetService::ResolveMesh(std::string_view Reference) const {
		auto Record = GetAsset(Reference);
		if (!Record || !IsAvailableRecord(*Record) || !Record->Asset) return std::nullopt;
		const auto *Mesh = std::get_if<ImportedMesh>(Record->Asset.get());
		return Mesh ? std::optional(*Mesh) : std::nullopt;
	}

	std::optional<AssetMeshResource> AssetService::ResolveMeshResource(std::string_view Reference) const {
		return ResolveMeshResource(std::string(Reference));
	}

	std::optional<AssetMeshResource> AssetService::ResolveMeshResource(const std::string &Reference) const {
		std::scoped_lock Lock(State->Mutex);
		auto Record = State->Records.find(Reference);
		if (Record == State->Records.end() || !IsAvailableRecord(Record->second) || !Record->second.Asset)
			return std::nullopt;
		const auto *Mesh = std::get_if<ImportedMesh>(Record->second.Asset.get());
		const auto Residency = State->Meshes.find(Record->first);
		if (!Mesh || Residency == State->Meshes.end()) return std::nullopt;
		return AssetMeshResource{Residency->second.Identity, *Mesh, Record->second.ContentRevision};
	}

	std::optional<AssetMaterialResource> AssetService::ResolveMaterial(std::string_view Reference) {
		std::scoped_lock Lock(State->Mutex);
		if (Reference.empty()) Reference = DefaultMaterialReference;
		auto Record = State->Records.find(std::string(Reference));
		if (Record == State->Records.end() || !IsAvailableRecord(Record->second) || !Record->second.Asset ||
			!std::holds_alternative<ImportedMaterial>(*Record->second.Asset))
			Record = State->Records.find(std::string(DefaultMaterialReference));
		if (Record == State->Records.end() || !Record->second.Asset) return std::nullopt;
		const auto *Material = std::get_if<ImportedMaterial>(Record->second.Asset.get());
		if (!Material) return std::nullopt;
		RenderMaterialState Render;
		Render.Revision = Record->second.ContentRevision;
		Render.BaseColorFactor = Material->BaseColorFactor;
		Render.Metallic = Material->MetallicFactor;
		Render.Roughness = Material->RoughnessFactor;
		Render.AlphaCutoff = Material->AlphaCutoff;
		Render.DoubleSided = Material->DoubleSided;
		Render.EmissiveFactor = Material->EmissiveFactor;
		Render.OcclusionStrength = Material->OcclusionStrength;
		Render.NormalScale = Material->NormalScale;
		Render.TextureSamplers = Material->TextureSamplers;
		if (Record->first != DefaultMaterialReference) Render.ShadingModel = RenderShadingModel::MetallicRoughness;
		switch (Material->AlphaMode) {
			case AssetMaterialAlphaMode::Opaque: Render.OpacityMode = RenderOpacityMode::Opaque; break;
			case AssetMaterialAlphaMode::Mask: Render.OpacityMode = RenderOpacityMode::Masked; break;
			case AssetMaterialAlphaMode::Blend: Render.OpacityMode = RenderOpacityMode::Transparent; break;
		}
		auto ResolveTexture = [&](const std::optional<AssetId> &Id) -> std::optional<RenderTextureIdentity> {
			if (!Id) return std::nullopt;
			const auto Texture = State->Textures.find(AssetReference::FromAssetId(*Id).Value);
			return Texture == State->Textures.end() ? std::nullopt : std::optional(Texture->second.Identity);
		};
		Render.BaseColorTexture = ResolveTexture(Material->BaseColorTexture);
		Render.NormalTexture = ResolveTexture(Material->NormalTexture);
		Render.MetallicRoughnessTexture = ResolveTexture(Material->MetallicRoughnessTexture);
		Render.EmissiveTexture = ResolveTexture(Material->EmissiveTexture);
		Render.OcclusionTexture = ResolveTexture(Material->OcclusionTexture);
		return AssetMaterialResource{*Material, Render, Record->second.ContentRevision};
	}

	std::optional<AssetAudioResource> AssetService::ResolveAudio(std::string_view Reference) const {
		auto Record = GetAsset(Reference);
		if (!Record || !IsAvailableRecord(*Record) || !Record->Asset) return std::nullopt;
		const auto *Audio = std::get_if<ImportedAudio>(Record->Asset.get());
		return Audio ? std::optional(AssetAudioResource{*Audio, Record->ContentRevision}) : std::nullopt;
	}

	std::optional<AssetAnimationResource> AssetService::ResolveAnimation(std::string_view Reference) const {
		auto Record = GetAsset(Reference);
		if (!Record || !IsAvailableRecord(*Record) || !Record->Asset) return std::nullopt;
		const auto *Animation = std::get_if<ImportedAnimation>(Record->Asset.get());
		return Animation ? std::optional(AssetAnimationResource{*Animation, Record->ContentRevision}) : std::nullopt;
	}

	std::optional<AssetCollisionResource> AssetService::ResolveCollision(std::string_view Reference) const {
		std::scoped_lock Lock(State->Mutex);
		const auto Record = State->Records.find(std::string(Reference));
		if (Record == State->Records.end() || !IsAvailableRecord(Record->second)) return std::nullopt;
		const auto *Collision = std::get_if<ImportedCollision>(Record->second.Asset.get());
		return Collision ? std::optional(AssetCollisionResource{
			Record->second.Id, *Collision, Record->second.ContentRevision, AssetBytes(*Record->second.Asset)}) : std::nullopt;
	}

	std::optional<AssetCollisionResource> AssetService::ResolveCollisionForMesh(std::string_view MeshReference) const {
		std::scoped_lock Lock(State->Mutex);
		const auto MeshRecord = State->Records.find(std::string(MeshReference));
		// Reimport retains one complete previous revision until its atomic commit.
		// Physics must continue to resolve that revision while the worker runs.
		if (MeshRecord == State->Records.end() || !IsAvailableRecord(MeshRecord->second)) return std::nullopt;
		const auto *Mesh = std::get_if<ImportedMesh>(MeshRecord->second.Asset.get());
		if (!Mesh || !Mesh->CollisionAsset) return std::nullopt;
		const auto CollisionRecord = State->Records.find(AssetReference::FromAssetId(*Mesh->CollisionAsset).Value);
		if (CollisionRecord == State->Records.end() || !IsAvailableRecord(CollisionRecord->second)) return std::nullopt;
		const auto *Collision = std::get_if<ImportedCollision>(CollisionRecord->second.Asset.get());
		return Collision ? std::optional(AssetCollisionResource{
			CollisionRecord->second.Id, *Collision, CollisionRecord->second.ContentRevision,
			AssetBytes(*CollisionRecord->second.Asset)}) : std::nullopt;
	}

	AssetCollisionStats AssetService::ReadCollisionStats() const {
		std::scoped_lock Lock(State->Mutex);
		AssetCollisionStats Stats;
		Stats.PendingMeshPublications = State->PendingMeshes.Creates.size();
		Stats.PendingMeshRemovals = State->PendingMeshes.Removes.size();
		for (const auto &Create : State->PendingMeshes.Creates) {
			Stats.PendingMeshBytes += Create.Vertices->size() * sizeof(RenderVertex) +
				Create.Indices->size() * sizeof(std::uint32_t);
			if (Create.SkinInfluences)
				Stats.PendingMeshBytes += Create.SkinInfluences->size() * sizeof(RenderSkinInfluence);
		}
		for (const auto &[Content, Artifact] : State->Artifacts) {
			(void)Content;
			Stats.TotalRetainedArtifactBytes += Artifact->size();
		}
		Stats.RetiredArtifactBytes = State->RetiredCollisionArtifactBytes;
		Stats.RetiredArtifacts = State->RetiredCollisionArtifacts;
		Stats.FailedAdmissions = State->FailedCollisionAdmissions;
		std::unordered_set<std::string> ContentIds;
		for (const auto &[Reference, Record] : State->Records) {
			(void)Reference;
			if (Record.Kind != AssetKind::Collision || !IsAvailableRecord(Record)) continue;
			++Stats.ResidentRecords;
			Stats.CanonicalBytes += AssetBytes(*Record.Asset);
			ContentIds.insert(Record.ContentId.ToString());
		}
		for (const auto &Content : ContentIds) if (const auto Artifact = State->Artifacts.find(Content);
			Artifact != State->Artifacts.end()) Stats.RetainedArtifactBytes += Artifact->second->size();
		return Stats;
	}

	AssetTextureChanges AssetService::DrainTextureChanges() {
		std::scoped_lock Lock(State->Mutex);
		auto Result = std::move(State->PendingTextures);
		State->PendingTextures = {};
		return Result;
	}

	AssetMeshChanges AssetService::DrainMeshChanges() {
		std::scoped_lock Lock(State->Mutex);
		auto Result = std::move(State->PendingMeshes);
		State->PendingMeshes = {};
		return Result;
	}

	AssetChangeBatch AssetService::ReadChanges(std::uint64_t Sequence) const {
		std::scoped_lock Lock(State->Mutex);
		AssetChangeBatch Result{State->NextChangeSequence, false, {}};
		if (Sequence == 0 || (!State->Changes.empty() && Sequence < State->Changes.front().Sequence)) {
			Result.RescanRequired = true;
			return Result;
		}
		for (const auto &Change : State->Changes) if (Change.Sequence >= Sequence) Result.Changes.push_back(Change);
		return Result;
	}

	void AssetService::ConfigureBuiltInFont(const std::filesystem::path &Path) {
		std::ifstream Input(Path, std::ios::binary | std::ios::ate);
		if (!Input) return;
		const auto Size = Input.tellg();
		if (Size <= 0 || static_cast<std::uint64_t>(Size) > AssetLimits::MaximumFontBytes) return;
		Input.seekg(0);
		auto Bytes = std::make_shared<std::vector<std::uint8_t>>(static_cast<std::size_t>(Size));
		Input.read(reinterpret_cast<char *>(Bytes->data()), Size);
		if (!Input) return;
		auto *Importer = State->FindImporter(AssetKind::Font, ".ttf");
		if (!Importer) return;
		auto Candidate = Importer->Import(*Bytes, {AssetKind::Font, ".ttf", {}, std::chrono::steady_clock::now() + std::chrono::seconds(2)});
		if (!Candidate) return;
		std::scoped_lock Lock(State->Mutex);
		const auto Id = AssetId::FromBuiltInName(DefaultFontReference);
		if (State->TexturePreparationActive) return;
		auto Asset = std::make_shared<const ImportedAsset>(std::move(Candidate->Asset));
		AssetRecord Record{Id, *AssetReference::Parse(DefaultFontReference), AssetKind::Font, "Gargantuan Sans",
			"engine-package", Candidate->ContentId, 1, AssetState::Ready, std::nullopt, {}, Asset, true};
		Record.SourceGroupId = Id;
		auto Existing = State->Records.find(Record.Reference.Value);
		const auto PreviousBytes = Existing != State->Records.end() && Existing->second.Asset
			? AssetBytes(*Existing->second.Asset) : 0;
		const auto NextBytes = AssetBytes(*Asset);
		if (NextBytes > AssetLimits::MaximumCpuCacheBytes ||
			State->CpuBytes - PreviousBytes > AssetLimits::MaximumCpuCacheBytes - NextBytes) return;
		if (Existing != State->Records.end()) {
			if (Existing->second.ContentId == Record.ContentId) return;
			Record.ContentRevision = Existing->second.ContentRevision + 1;
			State->CpuBytes -= PreviousBytes;
			Existing->second = Record;
		} else State->Records.emplace(Record.Reference.Value, Record);
		State->CpuBytes += NextBytes;
		State->TrimPrepared();
		State->PublishChange(Record);
	}

	std::string AssetService::RegisterMemoryImage(
		std::string Name,
		std::uint32_t Width,
		std::uint32_t Height,
		std::span<const std::uint8_t> Rgba8
	) {
		if (Name.empty() || Name.size() > AssetLimits::MaximumNameBytes || Width == 0 || Height == 0 ||
			Width > AssetLimits::MaximumImageDimension || Height > AssetLimits::MaximumImageDimension ||
			Rgba8.size() != static_cast<std::size_t>(Width) * Height * 4)
			throw std::invalid_argument("Memory image does not satisfy AssetService limits");
		std::vector<std::uint8_t> IdentityBytes;
		IdentityBytes.reserve(Rgba8.size() + 8);
		for (std::size_t Shift = 0; Shift < 4; ++Shift)
			IdentityBytes.push_back(static_cast<std::uint8_t>(Width >> (Shift * 8)));
		for (std::size_t Shift = 0; Shift < 4; ++Shift)
			IdentityBytes.push_back(static_cast<std::uint8_t>(Height >> (Shift * 8)));
		IdentityBytes.insert(IdentityBytes.end(), Rgba8.begin(), Rgba8.end());
		const auto ContentId = AssetContentId::Hash(IdentityBytes);
		auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(Rgba8.begin(), Rgba8.end());
		auto Asset = std::make_shared<const ImportedAsset>(ImportedImage{Width, Height, Pixels});
		std::scoped_lock Lock(State->Mutex);
		if (State->TexturePreparationActive)
			throw std::length_error("[Asset:PreparedDeferred] Optional preparation is draining; retry memory image update");
		for (auto &[Reference, Existing] : State->Records) {
			if (!Existing.BuiltIn || Existing.Source != "memory" || Existing.Name != Name) continue;
			if (Existing.ContentId == ContentId) return Reference;
			const auto PreviousBytes = AssetBytes(*Existing.Asset);
			if (Pixels->size() > AssetLimits::MaximumCpuCacheBytes ||
				State->CpuBytes - PreviousBytes > AssetLimits::MaximumCpuCacheBytes - Pixels->size())
				throw std::length_error("Memory image would exceed the bounded AssetService CPU cache");
			State->CpuBytes -= PreviousBytes;
			Existing.ContentId = ContentId;
			++Existing.ContentRevision;
			Existing.Asset = Asset;
			State->CpuBytes += Pixels->size();
			State->TrimPrepared();
			State->QueueResidency(Existing, true);
			State->PublishChange(Existing);
			return Reference;
		}
		if (Pixels->size() > AssetLimits::MaximumCpuCacheBytes ||
			State->CpuBytes > AssetLimits::MaximumCpuCacheBytes - Pixels->size())
			throw std::length_error("Memory image would exceed the bounded AssetService CPU cache");
		const auto Id = AssetId::New();
		AssetRecord Record{Id, AssetReference::FromAssetId(Id), AssetKind::Image, std::move(Name), "memory", ContentId, 1,
			AssetState::Ready, std::nullopt, {}, Asset, true};
		Record.SourceGroupId = Id;
		State->Records.emplace(Record.Reference.Value, Record);
		State->CpuBytes += Pixels->size();
		State->TrimPrepared();
		State->QueueResidency(Record, false);
		State->PublishChange(Record);
		return Record.Reference.Value;
	}

	void AssetService::LoadProjectAssets(BaseFilesystem &Filesystem) {
		if (!Filesystem.Exists(Filesystem.Root / std::filesystem::path(CatalogPath))) return;
		auto Metadata = Filesystem.Metadata(Filesystem.Root / std::filesystem::path(CatalogPath));
		if (Metadata.Type != FileType::File || Metadata.Size > 1024 * 1024) throw std::runtime_error("Asset catalog exceeds its byte limit");
		auto Text = Filesystem.ReadFileToString(Filesystem.Root / std::filesystem::path(CatalogPath));
		SourceMount Mount(Filesystem);
		SourceMountBudget Budget;
		// Catalog records can share canonical content. Charge each immutable file
		// once per load while retaining SourceMount's unique-byte ceiling.
		std::unordered_map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>> ReadArtifacts;
		State->LoadCatalog(Text, [&](const AssetContentId &ContentId) -> std::expected<
			std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic
		> {
			const auto Key = ContentId.ToString();
			if (auto Cached = ReadArtifacts.find(Key); Cached != ReadArtifacts.end()) return Cached->second;
			auto Artifact = Mount.ReadFile(
				std::filesystem::path(ArtifactPath(ContentId)), AssetLimits::MaximumArtifactBytes, Budget
			);
			if (!Artifact) return std::unexpected(Error(
				std::string(GetSourceMountErrorCodeName(Artifact.error().Code)), Artifact.error().Format()
			));
			auto Bytes = std::make_shared<const std::vector<std::uint8_t>>(Artifact->begin(), Artifact->end());
			ReadArtifacts.emplace(Key, Bytes);
			return Bytes;
		});
	}

	void AssetService::LoadProjectAssetSnapshot(const AssetProjectSnapshot &Snapshot) {
		if (Snapshot.CatalogJson.empty()) return;
		if (Snapshot.CatalogJson.size() > 1024 * 1024)
			throw std::runtime_error("Asset snapshot catalog exceeds its byte limit");

		std::unordered_map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>> Artifacts;
		std::size_t TotalBytes = 0;
		for (const auto &Artifact : Snapshot.Artifacts) {
			if (!Artifact.Bytes || Artifact.Bytes->size() > AssetLimits::MaximumArtifactBytes ||
				Artifact.RelativePath.size() > AssetLimits::MaximumSourcePathBytes)
				throw std::runtime_error("Asset snapshot artifact exceeds its bounds");
			if (TotalBytes > AssetLimits::MaximumCpuCacheBytes -
				std::min(Artifact.Bytes->size(), AssetLimits::MaximumCpuCacheBytes))
				throw std::runtime_error("Asset snapshot artifacts exceed their aggregate byte limit");
			TotalBytes += Artifact.Bytes->size();
			if (!Artifacts.emplace(Artifact.RelativePath, Artifact.Bytes).second)
				throw std::runtime_error("Asset snapshot contains a duplicate artifact path");
		}

		State->LoadCatalog(Snapshot.CatalogJson, [&](const AssetContentId &ContentId) -> std::expected<
			std::shared_ptr<const std::vector<std::uint8_t>>, AssetDiagnostic
		> {
			const auto Path = ArtifactPath(ContentId);
			auto Artifact = Artifacts.find(Path);
			if (Artifact == Artifacts.end())
				return std::unexpected(Error("Missing", "Asset artifact is absent from the captured Play snapshot"));
			return Artifact->second;
		});
	}

	AssetProjectSnapshot AssetService::CaptureProjectAssets() const {
		std::scoped_lock Lock(State->Mutex);
		Json Assets = Json::array();
		std::vector<const AssetRecord *> Ordered;
		for (const auto &[Reference, Record] : State->Records) {
			(void)Reference;
			if (!Record.BuiltIn && (Record.State != AssetState::Importing || IsAvailableRecord(Record)))
				Ordered.push_back(&Record);
		}
		std::ranges::sort(Ordered, {}, [](const AssetRecord *Record) { return Record->Reference.Value; });
		std::unordered_set<std::string> RequiredArtifacts;
		const bool HasPrepared = std::ranges::any_of(Ordered, [](const AssetRecord *Record) { return Record->PreparedContentId.has_value(); });
		for (const auto *Record : Ordered) {
			Json Diagnostic = nullptr;
			if (Record->Diagnostic) Diagnostic = {{"Code", Record->Diagnostic->Code}, {"Message", Record->Diagnostic->Message}};
			Json Dependencies = Json::array();
			for (const auto Dependency : Record->Dependencies) Dependencies.push_back(Dependency.ToString());
			Assets.push_back({
				{"AssetId", Record->Id.ToString()}, {"Reference", Record->Reference.Value},
				{"Kind", GetAssetKindName(Record->Kind)}, {"Name", Record->Name}, {"Source", Record->Source},
				{"ContentId", Record->ContentId.IsValid() ? Json(Record->ContentId.ToString()) : Json(nullptr)},
				{"ContentRevision", Record->ContentRevision},
				{"State", GetAssetStateName(Record->State == AssetState::Importing ? AssetState::Stale : Record->State)},
				{"Diagnostic", std::move(Diagnostic)},
				{"SourceGroupId", Record->SourceGroupId.ToString()}, {"LogicalKey", Record->LogicalKey},
				{"PrimarySourceAsset", Record->PrimarySourceAsset}, {"Dependencies", std::move(Dependencies)},
			});
			if (HasPrepared) {
				Assets.back()["PreparedContentId"] = Record->PreparedContentId ? Json(Record->PreparedContentId->ToString()) : Json(nullptr);
				Assets.back()["PreparedDiagnostic"] = Record->PreparedDiagnostic ?
					Json{{"Code", Record->PreparedDiagnostic->Code}, {"Message", Record->PreparedDiagnostic->Message}} : Json(nullptr);
				if (Record->PreparedContentId) RequiredArtifacts.insert(Record->PreparedContentId->ToString());
			}
			if (Record->ContentId.IsValid()) RequiredArtifacts.insert(Record->ContentId.ToString());
		}
		AssetProjectSnapshot Result{Json({{"Version", HasPrepared ? PreparedCatalogVersion : CatalogVersion}, {"Assets", std::move(Assets)}}).dump(), {}};
		for (const auto &Content : RequiredArtifacts) {
			auto Artifact = State->Artifacts.find(Content);
			if (Artifact == State->Artifacts.end()) throw std::runtime_error("Asset catalog references a missing in-memory artifact");
			Result.Artifacts.push_back({std::string(ArtifactDirectory) + "/" + Content + ".gasset", Artifact->second});
		}
		std::ranges::sort(Result.Artifacts, {}, &AssetArtifactFile::RelativePath);
		return Result;
	}

	void AssetService::LoadRuntimeAssetSnapshot(const AssetRuntimeSnapshot &Snapshot) {
		AssetProjectSnapshot Expanded{
			.CatalogJson = ExpandRuntimeCatalog(Snapshot.CatalogJson),
			.Artifacts = {},
		};
		Expanded.Artifacts.reserve(Snapshot.Artifacts.size());
		for (const auto &Artifact : Snapshot.Artifacts)
			Expanded.Artifacts.push_back({".gargantuan/" + Artifact.RelativePath, Artifact.Bytes});
		LoadProjectAssetSnapshot(Expanded);
	}

	AssetRuntimeSnapshot AssetService::CaptureRuntimeAssets(
		std::optional<std::span<const AssetId>> SharedAssets
	) const {
		std::unordered_set<AssetId, AssetIdHash> Shared;
		if (SharedAssets) Shared.insert(SharedAssets->begin(), SharedAssets->end());
		std::scoped_lock Lock(State->Mutex);
		Json Assets = Json::array();
		std::vector<const AssetRecord *> Ordered;
		for (const auto &[Reference, Record] : State->Records) {
			(void)Reference;
			if (Record.BuiltIn) continue;
			if (SharedAssets && !Shared.contains(Record.Id)) continue;
			if (!IsAvailableRecord(Record) || !Record.ContentId.IsValid())
				throw std::runtime_error("Runtime packaging requires every project asset to have canonical content");
			if (SharedAssets && !std::ranges::all_of(Record.Dependencies,
				[&](AssetId Dependency) { return Shared.contains(Dependency); }))
				throw std::runtime_error("Distributed Player assets require explicitly shared dependencies");
			Ordered.push_back(&Record);
		}
		if (SharedAssets && Ordered.size() != Shared.size())
			throw std::runtime_error("Distributed Player policy names an unavailable or non-project asset");
		std::ranges::sort(Ordered, {}, [](const AssetRecord *Record) { return Record->Reference.Value; });
		std::unordered_set<std::string> RequiredArtifacts;
		const bool HasPrepared = std::ranges::any_of(Ordered, [](const AssetRecord *Record) { return Record->PreparedContentId.has_value(); });
		for (const auto *Record : Ordered) {
			Json Dependencies = Json::array();
			for (const auto Dependency : Record->Dependencies) Dependencies.push_back(Dependency.ToString());
			Assets.push_back({
				{"AssetId", Record->Id.ToString()}, {"Reference", Record->Reference.Value},
				{"Kind", GetAssetKindName(Record->Kind)}, {"Name", Record->Name},
				{"ContentId", Record->ContentId.ToString()}, {"ContentRevision", Record->ContentRevision},
				{"State", GetAssetStateName(Record->State == AssetState::Importing ? AssetState::Stale : Record->State)},
				{"Dependencies", std::move(Dependencies)},
			});
			if (HasPrepared) {
				Assets.back()["PreparedContentId"] = Record->PreparedContentId ? Json(Record->PreparedContentId->ToString()) : Json(nullptr);
				Assets.back()["PreparedDiagnostic"] = Record->PreparedDiagnostic ?
					Json{{"Code", Record->PreparedDiagnostic->Code}, {"Message", Record->PreparedDiagnostic->Message}} : Json(nullptr);
				if (Record->PreparedContentId) RequiredArtifacts.insert(Record->PreparedContentId->ToString());
			}
			RequiredArtifacts.insert(Record->ContentId.ToString());
		}
		AssetRuntimeSnapshot Result{
			Json({{"Format", RuntimeCatalogFormat}, {"Version", HasPrepared ? PreparedRuntimeCatalogVersion : RuntimeCatalogVersion}, {"Assets", std::move(Assets)}}).dump(),
			{},
		};
		for (const auto &Content : RequiredArtifacts) {
			auto Artifact = State->Artifacts.find(Content);
			if (Artifact == State->Artifacts.end())
				throw std::runtime_error("Runtime asset catalog references a missing in-memory artifact");
			Result.Artifacts.push_back({"assets/artifacts/" + Content + ".gasset", Artifact->second});
		}
		std::ranges::sort(Result.Artifacts, {}, &AssetArtifactFile::RelativePath);
		return Result;
	}

	int AssetService::ResolveAsset(lua_State *L, Instance *InstanceValue) {
		auto &Service = CheckedService(InstanceValue);
		const auto Reference = ReadReference(L, 2);
		if (!AssetReference::Parse(Reference) || !Service.IsAvailable(Reference)) { lua_pushnil(L); return 1; }
		lua_pushlstring(L, Reference.data(), Reference.size());
		return 1;
	}

	int AssetService::IsAssetAvailable(lua_State *L, Instance *InstanceValue) {
		const auto Reference = ReadReference(L, 2);
		lua_pushboolean(L, AssetReference::Parse(Reference) && CheckedService(InstanceValue).IsAvailable(Reference));
		return 1;
	}

	int AssetService::GetAssetMetadata(lua_State *L, Instance *InstanceValue) {
		const auto Reference = ReadReference(L, 2);
		if (!AssetReference::Parse(Reference)) { lua_pushnil(L); return 1; }
		auto Record = CheckedService(InstanceValue).GetAsset(Reference);
		if (!Record) { lua_pushnil(L); return 1; }
		lua_createtable(L, 0, 12);
		PushStringField(L, "Reference", Record->Reference.Value);
		PushStringField(L, "AssetId", Record->Id.ToString());
		PushStringField(L, "Kind", GetAssetKindName(Record->Kind));
		PushStringField(L, "Name", Record->Name);
		PushStringField(L, "State", GetAssetStateName(Record->State));
		PushStringField(L, "ContentId", Record->ContentId.IsValid() ? Record->ContentId.ToString() : "");
		lua_pushnumber(L, static_cast<double>(Record->ContentRevision)); lua_setfield(L, -2, "ContentRevision");
		lua_pushboolean(L, IsAvailableRecord(*Record)); lua_setfield(L, -2, "Available");
		if (Record->Diagnostic) {
			PushStringField(L, "DiagnosticCode", Record->Diagnostic->Code);
			PushStringField(L, "Diagnostic", Record->Diagnostic->Message);
		}
		if (Record->Asset) std::visit([&](const auto &Asset) {
			using T = std::decay_t<decltype(Asset)>;
			if constexpr (std::is_same_v<T, ImportedImage>) {
				lua_pushnumber(L, Asset.Width); lua_setfield(L, -2, "Width");
				lua_pushnumber(L, Asset.Height); lua_setfield(L, -2, "Height");
			} else if constexpr (std::is_same_v<T, ImportedMesh>) {
				lua_pushnumber(L, Asset.Vertices ? Asset.Vertices->size() : 0); lua_setfield(L, -2, "VertexCount");
				lua_pushnumber(L, Asset.Indices ? Asset.Indices->size() : 0); lua_setfield(L, -2, "IndexCount");
			} else if constexpr (std::is_same_v<T, ImportedFont>) {
				lua_pushnumber(L, Asset.FaceCount); lua_setfield(L, -2, "FaceCount");
			} else if constexpr (std::is_same_v<T, ImportedMaterial>) {
				lua_pushnumber(L, Asset.MetallicFactor); lua_setfield(L, -2, "MetallicFactor");
				lua_pushnumber(L, Asset.RoughnessFactor); lua_setfield(L, -2, "RoughnessFactor");
				lua_pushboolean(L, Asset.DoubleSided); lua_setfield(L, -2, "DoubleSided");
			} else if constexpr (std::is_same_v<T, ImportedAudio>) {
				lua_pushnumber(L, Asset.SampleRate); lua_setfield(L, -2, "SampleRate");
				lua_pushnumber(L, Asset.Channels); lua_setfield(L, -2, "Channels");
				lua_pushnumber(L, Asset.FrameCount); lua_setfield(L, -2, "FrameCount");
				lua_pushnumber(L, static_cast<double>(Asset.FrameCount) / Asset.SampleRate); lua_setfield(L, -2, "Duration");
			} else if constexpr (std::is_same_v<T, ImportedCollision>) {
				PushStringField(L, "Representation", "StaticTriangleMesh");
				lua_pushnumber(L, Asset.Positions ? Asset.Positions->size() : 0); lua_setfield(L, -2, "VertexCount");
				lua_pushnumber(L, Asset.Indices ? Asset.Indices->size() : 0); lua_setfield(L, -2, "IndexCount");
			} else if constexpr (std::is_same_v<T, ImportedAnimation>) {
				lua_pushnumber(L, Asset.Duration); lua_setfield(L, -2, "Duration");
				lua_pushnumber(L, Asset.Tracks ? Asset.Tracks->size() : 0); lua_setfield(L, -2, "TrackCount");
			}
		}, *Record->Asset);
		return 1;
	}
}
