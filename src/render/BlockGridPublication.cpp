#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/render/RenderExtractor.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <set>

namespace gargantuan {
	namespace {
		constexpr std::size_t FaceBytes = 4 * sizeof(RenderVertex) + 6 * sizeof(std::uint32_t);
		constexpr std::size_t MeshRecordBytes = sizeof(RenderMeshCreate) + sizeof(RenderObjectCreate) +
			sizeof(RenderMeshRemove) + sizeof(RenderObjectUpdate);
		using CubeSlots = std::map<std::array<std::int32_t, 3>, std::uint32_t>;
		constexpr std::size_t CubeVertices = 24;

		std::array<std::uint8_t, 4> VertexTint(const blockgrid::Definition &Definition) {
			std::array<std::uint8_t, 4> Tint{0, 0, 0, 255};
			for (unsigned C = 0; C < 3; ++C) Tint[C] = static_cast<std::uint8_t>(std::lround(Definition.Color[C] * 255.0f));
			return Tint;
		}

		glm::vec3 Vector(const blockgrid::Point &Point) {
			return {Point[0], Point[1], Point[2]};
		}

		unsigned MaterialFace(glm::vec3 Normal) {
			unsigned Axis=1;
			if (std::abs(Normal.x)>std::abs(Normal.y)) Axis=0;
			if (std::abs(Normal.z)>std::abs(Normal[Axis])) Axis=2;
			return 2*Axis+unsigned(Normal[Axis]<0);
		}

		void PrimitiveUV(RenderVertex &Vertex, blockgrid::Cell Cell, std::uint8_t Orientation,
			const blockgrid::Definition &Definition, unsigned Face) {
			const auto &Basis=blockgrid::Basis(Orientation);
			const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
			const auto Local=glm::transpose(Rotation)*(Vertex.Position-glm::vec3(Cell.X,Cell.Y,Cell.Z)-glm::vec3(.5f));
			glm::vec3 U,V;
			switch (Face) {
			case 0: U={0,0,-1}; V={0,1,0}; break;
			case 1: U={0,0,1}; V={0,1,0}; break;
			case 2: U={1,0,0}; V={0,0,-1}; break;
			case 3: U={1,0,0}; V={0,0,1}; break;
			case 4: U={1,0,0}; V={0,1,0}; break;
			default: U={-1,0,0}; V={0,1,0}; break;
			}
			glm::vec2 UV(glm::dot(Local,U),glm::dot(Local,V));
			const auto Options=Definition.Assets?Definition.Assets->FaceUV[Face]:blockgrid::AssetBinding::UV{};
			for (unsigned I=0;I<Options.QuarterTurns;++I) { UV={-UV.y,UV.x}; const auto Old=U; U=-V; V=Old; }
			Vertex.TextureCoordinate=(UV+glm::vec2(.5f))*Options.Scale;
			auto Tangent=Rotation*U;
			Tangent-=Vertex.Normal*glm::dot(Tangent,Vertex.Normal);
			if (glm::length(Tangent)>1e-6f) Vertex.Tangent=glm::vec4(glm::normalize(Tangent),1.f);
		}

		bool Covered(const blockgrid::Field &Field, blockgrid::Cell Position, unsigned Face) {
			glm::ivec3 Neighbor(Position.X, Position.Y, Position.Z);
			Neighbor[Face / 2] += (Face & 1) ? -1 : 1;
			const blockgrid::Cell Adjacent{Neighbor.x, Neighbor.y, Neighbor.z};
			if (!blockgrid::ValidCell(Adjacent)) return false;
			const auto Block = Field.Get(Adjacent);
			if (Block.Definition <= blockgrid::Brick) return Block.Definition != blockgrid::Air;
			const auto &Definition = Field.GetDefinition(Block.Definition);
			if (Definition.Assets) {
				const auto &View = Definition.Assets->Resolved;
				if (!View || View->VisualMesh || !View->FullyOpaque) return false;
			}
			return (blockgrid::GetGeometry(Definition.Geometry, Block.Orientation).FullFaces & (1u << (Face ^ 1))) != 0;
		}

		std::size_t UploadBytes(const RenderMeshCreate &Mesh) {
			return Mesh.Vertices->size() * sizeof(RenderVertex) + Mesh.Indices->size() * sizeof(std::uint32_t);
		}

		std::optional<RenderMeshCreate> MakeGridMesh(const blockgrid::Field &Field, std::size_t Budget,
			std::shared_ptr<CubeSlots> &Slots, std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> &Primitives,
			const std::vector<std::pair<blockgrid::Cell, const blockgrid::Leaf *>> *Leaves = nullptr) {
			// Keep retained vertex ranges only for sparse fields. Rebuilds of compact solids use the surface path.
			if (!Field.HasAssetBindings() && Field.GetOccupiedCount() >= 64 && Field.GetOccupiedCount() <= Field.GetLeafCount() * blockgrid::LeafVolume / 8)
				Slots = std::make_shared<CubeSlots>();
			auto Vertices = std::make_shared<std::vector<RenderVertex>>();
			auto Indices = std::make_shared<std::vector<std::uint32_t>>();
			RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest())};
			bool WithinBudget = true;
			std::vector<RenderPrimitiveMaterialState> Ranges;
			const auto AddRange = [&](std::size_t First, std::size_t Count, const RenderMaterialState &Material) {
				if (!Count || !WithinBudget) return;
				if (!Ranges.empty() && Ranges.back().Material == Material &&
					Ranges.back().FirstIndex + Ranges.back().IndexCount == First) {
					Ranges.back().IndexCount += static_cast<std::uint32_t>(Count);
					return;
				}
				if (Budget < sizeof(RenderPrimitiveMaterialState)) { WithinBudget = false; return; }
				Budget -= sizeof(RenderPrimitiveMaterialState);
				Ranges.push_back({static_cast<std::uint32_t>(First), static_cast<std::uint32_t>(Count), Material});
			};
			const auto Visit = [&](blockgrid::Cell Cell, blockgrid::Block Value) {
				if (!WithinBudget) return;
				const glm::ivec3 Position(Cell.X, Cell.Y, Cell.Z);
				const auto &Definition = Field.GetDefinition(Value.Definition);
				const auto Tint = VertexTint(Definition);
				const auto *View = Definition.Assets ? Definition.Assets->Resolved.get() : nullptr;
				const auto FirstIndex = Indices->size();
				if (View && View->VisualMesh) {
					const auto &Mesh = *View->VisualMesh;
					const auto Bytes = Mesh.Vertices->size() * sizeof(RenderVertex) + Mesh.Indices->size() * sizeof(std::uint32_t);
					if (Budget < Bytes || !View->Primitives) { WithinBudget = false; return; }
					Budget -= Bytes;
					const auto FirstVertex = static_cast<std::uint32_t>(Vertices->size());
					const auto &Basis = blockgrid::Basis(Value.Orientation);
					const glm::mat3 Rotation(Vector(Basis[0]), Vector(Basis[1]), Vector(Basis[2]));
					const auto Center = glm::vec3(Position) + glm::vec3(0.5f);
					for (auto Vertex : *Mesh.Vertices) {
						Vertex.Position = Center + Rotation * Vertex.Position;
						Vertex.Normal = Rotation * Vertex.Normal;
						Vertex.Tangent = glm::vec4(Rotation * glm::vec3(Vertex.Tangent),Vertex.Tangent.w);
						for (unsigned C=0; C<3; ++C)
							Vertex.Tint[C] = static_cast<std::uint8_t>((unsigned(Vertex.Tint[C]) * Tint[C] + 127) / 255);
						Bounds.Minimum = glm::min(Bounds.Minimum,Vertex.Position);
						Bounds.Maximum = glm::max(Bounds.Maximum,Vertex.Position);
						Vertices->push_back(Vertex);
					}
					for (const auto Index : *Mesh.Indices) Indices->push_back(FirstVertex + Index);
					for (const auto &Range : *View->Primitives)
						AddRange(FirstIndex + Range.FirstIndex,Range.IndexCount,Range.Material);
					return;
				}
				if (Definition.Geometry != blockgrid::Shape::Cube) {
					for (const auto &Face : blockgrid::GetGeometry(Definition.Geometry, Value.Orientation).Faces) {
						if (Face.Boundary >= 0 && Covered(Field, Cell, static_cast<unsigned>(Face.Boundary))) continue;
						const auto Bytes = Face.Count * sizeof(RenderVertex) + (Face.Count - 2) * 3 * sizeof(std::uint32_t);
						if (Bytes > Budget) { WithinBudget = false; return; }
						Budget -= Bytes;
						const auto First = static_cast<std::uint32_t>(Vertices->size());
						const auto Origin = Vector(Face.Corners[0]);
						const auto Normal = Vector(Face.Normal);
						const auto &Basis=blockgrid::Basis(Value.Orientation);
						const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
						const auto LocalFace=MaterialFace(glm::transpose(Rotation)*Normal);
						const auto FaceFirst=Indices->size();
						const auto Tangent = glm::normalize(Vector(Face.Corners[1]) - Origin);
						const auto Bitangent = glm::cross(Normal, Tangent);
						for (unsigned I = 0; I < Face.Count; ++I) {
							const auto Offset = Vector(Face.Corners[I]);
							RenderVertex Vertex;
							Vertex.Position = glm::vec3(Position) + Offset;
							Vertex.Normal = Normal;
							Vertex.Tangent = glm::vec4(Tangent, 1.0f);
							Vertex.TextureCoordinate = {glm::dot(Offset - Origin, Tangent), glm::dot(Offset - Origin, Bitangent)};
							Vertex.Tint = Tint;
							if (Definition.Assets) PrimitiveUV(Vertex,Cell,Value.Orientation,Definition,LocalFace);
							Vertices->push_back(Vertex);
							Bounds.Minimum = glm::min(Bounds.Minimum, Vertex.Position);
							Bounds.Maximum = glm::max(Bounds.Maximum, Vertex.Position);
						}
						Indices->insert(Indices->end(), {First, First + 1, First + 2});
						if (Face.Count == 4) Indices->insert(Indices->end(), {First, First + 2, First + 3});
						if (Field.HasAssetBindings()) AddRange(FaceFirst,Indices->size()-FaceFirst,
							View?View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{});
					}
					return;
				}
				const auto Start = static_cast<std::uint32_t>(Vertices->size());
				for (unsigned Axis = 0; Axis < 3; ++Axis) {
					glm::ivec3 Normal(0), U(0), V(0);
					U[(Axis + 1) % 3] = 1;
					V[(Axis + 2) % 3] = 1;
					for (int Sign : {-1, 1}) {
						Normal[Axis] = Sign;
						if (Covered(Field, Cell, 2 * Axis + (Sign < 0))) continue;
						if (Budget < FaceBytes) { WithinBudget = false; return; }
						Budget -= FaceBytes;
						const auto Origin = Position + (Sign > 0 ? Normal : glm::ivec3(0));
						const auto First = static_cast<std::uint32_t>(Vertices->size());
						const auto &Basis=blockgrid::Basis(Value.Orientation);
						const glm::mat3 Rotation(Vector(Basis[0]),Vector(Basis[1]),Vector(Basis[2]));
						const auto LocalFace=MaterialFace(glm::transpose(Rotation)*glm::vec3(Normal));
						const auto FaceFirst=Indices->size();
						for (const auto &Offset : {glm::ivec3(0), U, U + V, V}) {
							RenderVertex Vertex;
							Vertex.Position = glm::vec3(Origin + Offset);
							Vertex.Normal = glm::vec3(Normal);
							Vertex.Tangent = glm::vec4(glm::vec3(U), float(Sign));
							Vertex.TextureCoordinate = {float(Offset[(Axis+1)%3]), float(Offset[(Axis+2)%3])};
							Vertex.Tint = Tint;
							if (Definition.Assets) PrimitiveUV(Vertex,Cell,Value.Orientation,Definition,LocalFace);
							Vertices->push_back(Vertex);
							Bounds.Minimum = glm::min(Bounds.Minimum, Vertex.Position);
							Bounds.Maximum = glm::max(Bounds.Maximum, Vertex.Position);
						}
						if (Sign > 0) Indices->insert(Indices->end(), {First, First+1, First+2, First, First+2, First+3});
						else Indices->insert(Indices->end(), {First, First+2, First+1, First, First+3, First+2});
						if (Field.HasAssetBindings()) AddRange(FaceFirst,Indices->size()-FaceFirst,
							View?View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{})):RenderMaterialState{});
					}
				}
				if (Slots && Vertices->size() - Start == CubeVertices)
					Slots->emplace(std::array{Cell.X, Cell.Y, Cell.Z}, Start);
			};
			if (Leaves) {
				for (const auto &[Origin, Leaf] : *Leaves) Leaf->ForEachOccupied([&](unsigned X, unsigned Y, unsigned Z, blockgrid::Block Value) {
					Visit({Origin.X + static_cast<int>(X), Origin.Y + static_cast<int>(Y), Origin.Z + static_cast<int>(Z)}, Value);
				});
			} else Field.ForEachOccupied(Visit);
			if (Slots && Slots->size() < Field.GetOccupiedCount() / 2) Slots.reset();
			if (!WithinBudget || Indices->empty()) return std::nullopt;
			if (!Ranges.empty())
				Primitives = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(std::move(Ranges));
			static std::atomic<std::uint64_t> NextMesh{1};
			const RenderMeshIdentity Identity{NextMesh.fetch_add(1, std::memory_order_relaxed), 1, RenderMeshDomain::BlockGrid};
			return RenderMeshCreate{Identity, 1, 1, std::move(Vertices), std::move(Indices), Bounds};
		}

		bool HasFaceNeighbor(const blockgrid::Field &Field, blockgrid::Cell Cell) {
			for (unsigned Axis = 0; Axis < 3; ++Axis) {
				for (int Sign : {-1, 1}) {
					glm::ivec3 Position(Cell.X, Cell.Y, Cell.Z);
					Position[Axis] += Sign;
					const blockgrid::Cell Adjacent{Position.x, Position.y, Position.z};
					if (blockgrid::ValidCell(Adjacent) && Field.Get(Adjacent).Definition != blockgrid::Air) return true;
				}
			}
			return false;
		}
	}

	void RenderPublisher::PrepareBlockGrids(const WorldRoot &World, RenderPublication &Result,
		std::size_t Budget, GridMeshes &Next) const {
		using Key = std::array<std::int32_t,3>;
		using Page = PublishedGrid::Page;
		using PageMap = std::map<Key,Page>;
		const auto PageKey = [](Key Position) {
			for (auto &Axis : Position) Axis = (Axis < 0 ? (Axis - 31) / 32 : Axis / 32) * 32;
			return Position;
		};
		bool PageBindingsChanged = Result.FullResync;
		std::size_t PageCount = 0;
		std::size_t ReservedPages = 0;
		for (const auto &[Id,Prior] : PublishedGrids) if (Prior.Pages) ReservedPages+=Prior.Pages->size();
		World.ForEachBlockGrid([&](const BlockGrid &Grid) {
			const auto &Field = Grid.GetField();
			if (!Grid.GetVisible() || !Field.GetOccupiedCount()) return;
			const auto Id = Grid.GetObjectId();
			if (Field.HasAssetBindings() && !Grid.EnsureAssetBindings()) {
				Result.Diagnostics.push_back({RenderExtractionIssue::UnsupportedGeometry,Id,"[BlockGrid:Render] Required asset pins are unavailable"});
				return;
			}
			const auto Old = PublishedGrids.find(Id);
			const auto Pose = Grid.GetCFrame();
			RenderItem Item;
			Item.Object = Id;
			Item.ModelMatrix = glm::mat4(Pose.Rotation * static_cast<float>(Grid.GetCellSize()));
			Item.ModelMatrix[3] = glm::vec4(Pose.Position, 1);
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			const auto GeometryRevision = Field.GetGeometryRevision();
			const bool Changed = Old == PublishedGrids.end() || Old->second.Revision != GeometryRevision;
			if (Field.HasAssetBindings()) {
				auto State = Old == PublishedGrids.end() ? PublishedGrid{} : Old->second;
				if (State.Pages) ReservedPages-=State.Pages->size();
				const bool Fresh = !State.Pages;
				PageBindingsChanged |= Changed || Fresh || Item != State.Item;
				if (Changed || Fresh) {
					std::map<Key,std::vector<std::pair<blockgrid::Cell,const blockgrid::Leaf *>>> Groups;
					std::map<Key,const blockgrid::Leaf *> CurrentLeaves;
					const std::map<Key,const blockgrid::Leaf *> EmptyLeaves;
					const auto &PriorLeaves=State.SourceLeaves?*State.SourceLeaves:EmptyLeaves;
					Field.ForEachLeaf([&](blockgrid::Cell Origin,const blockgrid::Leaf &Leaf) {
						const Key Position{Origin.X,Origin.Y,Origin.Z};
						Groups[PageKey(Position)].push_back({Origin,&Leaf}); CurrentLeaves.emplace(Position,&Leaf);
					});
					std::set<Key> DirtyPages;
					const auto Mark = [&](Key Origin) {
						const auto Page = PageKey(Origin); DirtyPages.insert(Page);
						for (unsigned Axis=0;Axis<3;++Axis) {
							if (Origin[Axis] == Page[Axis]) { auto Neighbor=Page; Neighbor[Axis]-=32; DirtyPages.insert(Neighbor); }
							if (Origin[Axis] == Page[Axis]+24) { auto Neighbor=Page; Neighbor[Axis]+=32; DirtyPages.insert(Neighbor); }
						}
					};
					for (const auto &[Origin,Leaf] : CurrentLeaves) {
						const auto Prior=PriorLeaves.find(Origin);
						if (Prior==PriorLeaves.end() || Prior->second!=Leaf) Mark(Origin);
					}
					for (const auto &[Origin,Leaf] : PriorLeaves) if (!CurrentLeaves.contains(Origin)) Mark(Origin);
					bool DefinitionsChanged = !State.FieldSnapshot || State.FieldSnapshot->GetDefinitionCount()!=Field.GetDefinitionCount();
					if (!DefinitionsChanged) for (std::size_t Index=0;Index<Field.GetDefinitionCount();++Index) {
						const auto &Before=State.FieldSnapshot->GetDefinition(static_cast<std::uint16_t>(Index+3));
						const auto &After=Field.GetDefinition(static_cast<std::uint16_t>(Index+3));
						if (!(Before==After) || (Before.Assets && After.Assets && Before.Assets->Resolved!=After.Assets->Resolved)) {
							DefinitionsChanged=true; break;
						}
					}
					if (DefinitionsChanged) for (const auto &[Key,Leaves] : Groups) DirtyPages.insert(Key);
					auto Pages=std::make_shared<PageMap>();
					if (State.Pages) *Pages=*State.Pages;
					std::size_t LocalBudget=Budget;
					std::vector<RenderMeshCreate> Creates;
					std::vector<RenderMeshRemove> Removes;
					bool Admitted=Groups.size()<=MaximumRenderBlockGridPages-std::min(PageCount+ReservedPages,MaximumRenderBlockGridPages);
					for (const auto &Key : DirtyPages) {
						if (!Admitted) break;
						if (const auto Prior=Pages->find(Key);Prior!=Pages->end()) { Removes.push_back({Prior->second.Resource.Mesh}); Pages->erase(Prior); }
						const auto Group=Groups.find(Key); if (Group==Groups.end()) continue;
						std::shared_ptr<CubeSlots> Slots;
						std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
						// A fully enclosed page has no exposed faces and intentionally owns no mesh.
						const auto Mesh=LocalBudget>=MeshRecordBytes ? MakeGridMesh(Field,LocalBudget-MeshRecordBytes,Slots,Primitives,&Group->second) : std::nullopt;
						if (!Mesh) {
							// Distinguish a truly enclosed page from failed geometry admission.
							bool Exposed=false;
							for (const auto &[Origin,Leaf] : Group->second) Leaf->ForEachOccupied([&](unsigned X,unsigned Y,unsigned Z,blockgrid::Block Value) {
								const blockgrid::Cell Cell{Origin.X+static_cast<int>(X),Origin.Y+static_cast<int>(Y),Origin.Z+static_cast<int>(Z)};
								const auto &Definition=Field.GetDefinition(Value.Definition);
								if (Definition.Assets && Definition.Assets->Resolved && Definition.Assets->Resolved->VisualMesh) Exposed=true;
								else for (const auto &Face : blockgrid::GetGeometry(Definition.Geometry,Value.Orientation).Faces)
									Exposed|=Face.Boundary<0 || !Covered(Field,Cell,static_cast<unsigned>(Face.Boundary));
							});
							if (Exposed) Admitted=false;
							continue;
						}
						const auto Bytes=UploadBytes(*Mesh)+MeshRecordBytes+(Primitives?Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
						if (Bytes>LocalBudget) { Admitted=false; break; }
						LocalBudget-=Bytes; Creates.push_back(*Mesh);
						Page PageState{*Mesh,Primitives};
						Pages->emplace(Key,std::move(PageState));
					}
					if (!Admitted) {
						Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow,Id,"[BlockGrid:Render] Page geometry exceeds publication or page capacity; retaining prior revision"});
						if (Result.FullResync)
							throw std::length_error("[BlockGrid:Render] Full resync page geometry exceeds publication or page capacity");
						if (!Result.FullResync && Old!=PublishedGrids.end()) { Next.emplace(Id,Old->second); PageCount+=Old->second.Pages?Old->second.Pages->size():0; }
						return;
					}
					Budget=LocalBudget;
					Result.MeshCreates.insert(Result.MeshCreates.end(),Creates.begin(),Creates.end());
					if (!Result.FullResync) Result.MeshRemoves.insert(Result.MeshRemoves.end(),Removes.begin(),Removes.end());
					State.Pages=std::move(Pages); State.FieldSnapshot=std::make_shared<const blockgrid::Field>(Field);
					State.SourceLeaves=std::make_shared<const std::map<Key,const blockgrid::Leaf *>>(std::move(CurrentLeaves));
					State.Revision=GeometryRevision;
				}
				if (Result.FullResync) for (const auto &[Key,Page] : *State.Pages) {
					if (std::ranges::none_of(Result.MeshCreates,[&](const auto &Mesh) { return Mesh.Mesh==Page.Resource.Mesh; })) {
						const auto Bytes=UploadBytes(Page.Resource)+MeshRecordBytes+(Page.Primitives?Page.Primitives->size()*sizeof(RenderPrimitiveMaterialState):0);
						if (Bytes>Budget) throw std::length_error("[BlockGrid:Render] Full resync page resources exceed publication capacity");
						Budget-=Bytes; Result.MeshCreates.push_back(Page.Resource);
					}
				}
				PageCount+=State.Pages->size();
				if (Old==PublishedGrids.end() || Result.FullResync) Result.Creates.push_back({Item,std::nullopt,{},false,{}});
				else if (Fresh || Item!=State.Item) {
					Result.Updates.push_back({Id,RenderUpdateDomain::Transform|RenderUpdateDomain::Geometry|RenderUpdateDomain::Material,Item,std::nullopt,{},false,{}});
					if (Fresh && State.Resource.Mesh.IsValid()) Result.MeshRemoves.push_back({State.Resource.Mesh});
				}
				State.Resource={}; State.IsolatedCubeSlots.reset(); State.Patched=false;
				State.Item=Item; Next.emplace(Id,std::move(State)); return;
			}
			const auto &Edit = Grid.GetLastCellEdit();
			constexpr auto PatchBytes = CubeVertices * sizeof(RenderVertex) + sizeof(RenderMeshVertexUpdate) + sizeof(RenderObjectUpdate);
			if (Changed && !Field.HasAssetBindings() && !Result.FullResync && Old != PublishedGrids.end() && Old->second.IsolatedCubeSlots && Edit &&
				GeometryRevision - Old->second.Revision == 1 && Budget >= PatchBytes &&
				(Edit->After.Definition == blockgrid::Air || Field.GetDefinition(Edit->After.Definition).Geometry == blockgrid::Shape::Cube) &&
				!HasFaceNeighbor(Field, Edit->Position)) {
				auto GridState = Old->second;
				const auto Slot = GridState.IsolatedCubeSlots->find({Edit->Position.X, Edit->Position.Y, Edit->Position.Z});
				// Compact once more than one eighth of the retained cube ranges would be empty.
				const bool Removing = Edit->After.Definition == blockgrid::Air;
				if (Slot != GridState.IsolatedCubeSlots->end() &&
					(!Removing || GridState.VacantSlots + 1 <= GridState.IsolatedCubeSlots->size() / 8)) {
					const auto Start = GridState.Resource.Vertices->begin() + Slot->second;
					auto Vertices = std::make_shared<std::vector<RenderVertex>>(Start, Start + CubeVertices);
					if (Removing) {
						for (auto &Vertex : *Vertices) Vertex.Position = Start->Position;
						++GridState.VacantSlots;
					} else {
						const auto Tint = VertexTint(Field.GetDefinition(Edit->After.Definition));
						for (auto &Vertex : *Vertices) Vertex.Tint = Tint;
						if (Edit->Before.Definition == blockgrid::Air) --GridState.VacantSlots;
					}
					Result.MeshVertexUpdates.push_back({GridState.Resource.Mesh, ++GridState.Resource.VertexRevision,
						Slot->second, std::move(Vertices), GridState.Resource.Bounds});
					Result.Updates.push_back({Id, RenderUpdateDomain::Geometry | RenderUpdateDomain::Transform, Item, GridState.Resource.Mesh, {}});
					GridState.Item = Item;
					GridState.Patched = true;
					GridState.Revision = GeometryRevision;
					Next.emplace(Id, std::move(GridState));
					Budget -= PatchBytes;
					return;
				}
			}
			const bool Build = Changed || (Result.FullResync && Old != PublishedGrids.end() && Old->second.Patched);
			const bool Upload = Build || Result.FullResync;
			std::optional<RenderMeshCreate> Mesh;
			std::shared_ptr<CubeSlots> Slots;
			std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Ranges;
			if (Build && Budget >= MeshRecordBytes) Mesh = MakeGridMesh(Field, Budget - MeshRecordBytes, Slots,Ranges);
			else if (!Build) { Mesh = Old->second.Resource; Ranges = Old->second.Primitives; }
			const auto RangeBytes = Ranges ? Ranges->size() * sizeof(RenderPrimitiveMaterialState) : 0;
			if (!Mesh || (Upload && (Budget < MeshRecordBytes + RangeBytes || UploadBytes(*Mesh) > Budget - MeshRecordBytes - RangeBytes))) {
				Result.Diagnostics.push_back({RenderExtractionIssue::PublicationOverflow, Id,
					"[BlockGrid:Render] Grid surface exceeds the available publication budget"});
				return;
			}
			if (Upload) {
				Budget -= UploadBytes(*Mesh) + MeshRecordBytes + RangeBytes;
				Result.MeshCreates.push_back(*Mesh);
			}
			if (Old == PublishedGrids.end() || Result.FullResync) {
				Result.Creates.push_back({Item, Mesh->Mesh, {}, true, Ranges});
			} else if (Build || Item != Old->second.Item) {
				auto Domains = RenderUpdateDomain::Transform;
				if (Build) {
					Domains = Domains | RenderUpdateDomain::Geometry | RenderUpdateDomain::Material;
					if (Old->second.Pages) {
						for (const auto &[Key,Page] : *Old->second.Pages) Result.MeshRemoves.push_back({Page.Resource.Mesh});
						PageBindingsChanged=true;
					} else Result.MeshRemoves.push_back({Old->second.Resource.Mesh});
				}
				Result.Updates.push_back({Id, Domains, Item, Mesh->Mesh, {}, true, Ranges});
			}
			if (Build) Next.emplace(Id, PublishedGrid{std::move(*Mesh), Item, GeometryRevision, std::move(Slots),0,false,std::move(Ranges)});
			else {
				auto State = Old->second;
				State.Item = Item;
				Next.emplace(Id, std::move(State));
			}
		});
		if (!Result.FullResync) {
			for (const auto &[Id, Prior] : PublishedGrids) {
				if (Next.contains(Id)) continue;
				if (Prior.Pages) { for (const auto &[Key,Page] : *Prior.Pages) Result.MeshRemoves.push_back({Page.Resource.Mesh}); PageBindingsChanged=true; }
				else Result.MeshRemoves.push_back({Prior.Resource.Mesh});
				Result.Removes.push_back({Id});
			}
		}
		if (PageBindingsChanged) {
			auto Draws=std::make_shared<std::vector<RenderObjectCreate>>();
			for (const auto &[Id,State] : Next) if (State.Pages)
				for (const auto &[Key,Page] : *State.Pages) Draws->push_back({State.Item,Page.Resource.Mesh,{},true,Page.Primitives});
			std::ranges::sort(*Draws,{},[](const auto &Draw) { return *Draw.Mesh; });
			Result.BlockGridDraws=std::move(Draws);
		}
	}
}
