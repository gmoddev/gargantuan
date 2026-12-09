// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/SourceVisualResidency.hpp"
#include "terrain/SourceVisualHierarchy.hpp"
#include "terrain/SourceVisualWork.hpp"
#include "terrain/VisualDensity.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>
#include <glm/geometric.hpp>

namespace gargantuan::terrain {
    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr auto Lifetime = std::chrono::seconds(30);
        constexpr std::size_t LeafSamples = ChunkSide * ChunkSide * ChunkSide;
        constexpr std::size_t DecodeCharge = MaximumChunkArtifactBytes + LeafSamples * (sizeof(SampleWrite) + sizeof(Sample) + 6);
        SampleBox Bounds(ChunkKey Key) {
            return {{std::max(Key.X * 32, -MaximumSampleCoordinate), std::max(Key.Y * 32, -MaximumSampleCoordinate), std::max(Key.Z * 32, -MaximumSampleCoordinate)},
                {std::min((Key.X + 1) * 32, MaximumSampleCoordinate + 1), std::min((Key.Y + 1) * 32, MaximumSampleCoordinate + 1), std::min((Key.Z + 1) * 32, MaximumSampleCoordinate + 1)}};
        }
        std::size_t Index(SamplePoint P) {
            const auto Key = GetChunkKey(P);
            return static_cast<std::size_t>(P.X - Key.X * 32 + 32 * (P.Y - Key.Y * 32 + 32 * (P.Z - Key.Z * 32)));
        }
        std::vector<ChunkKey> Dependencies(ChunkKey Key) {
            std::vector<ChunkKey> Result;
            for (int Z = -1; Z <= 1; ++Z) for (int Y = -1; Y <= 1; ++Y) for (int X = -1; X <= 1; ++X) {
                const ChunkKey Next{Key.X + X, Key.Y + Y, Key.Z + Z}; if (IsValid(Next)) Result.push_back(Next);
            }
            return Result;
        }
        std::size_t MeshBytes(const std::shared_ptr<const SurfaceMesh> &Mesh) {
            return Mesh ? sizeof(SurfaceMesh) + Mesh->Vertices.capacity() * sizeof(SurfaceVertex) + Mesh->Indices.capacity() * sizeof(std::uint32_t) + GetSurfaceMaterialFieldBytes(*Mesh) : 0;
        }
        std::optional<SamplePoint> LatticePoint(glm::dvec3 Position, double Spacing) {
            const auto X = std::floor(Position.x / Spacing), Y = std::floor(Position.y / Spacing), Z = std::floor(Position.z / Spacing);
            const auto Valid = [](double Value) {
                return std::isfinite(Value) && Value >= -MaximumSampleCoordinate && Value <= MaximumSampleCoordinate;
            };
            if (!Valid(X) || !Valid(Y) || !Valid(Z)) return {};
            return SamplePoint{static_cast<std::int64_t>(X), static_cast<std::int64_t>(Y), static_cast<std::int64_t>(Z)};
        }
    }
    struct SourceVisualResidency::Impl {
        enum class Status { Requested, Generating, Loading, Ready, Failed };
        struct Leaf {
            ChunkKey Key; std::uint64_t Generation{};
            Status State{Status::Requested}; SpatialResidencyAudience Issuer;
            Clock::time_point Deadline;
            std::shared_ptr<const std::vector<Sample>> Dense;
        };
        struct Target { bool Prepared{}; std::shared_ptr<const SurfaceMesh> Mesh; bool BudgetBlocked{}; };
        struct Work : SourceVisualWorkCompletion {
            ChunkKey Key; std::uint64_t Generation{}, Epoch{}; Revision SourceRevision{};
            std::stop_source Stop;
            std::size_t Charge{}; bool Geometry{}, Success{}, SubmissionRejected{};
            Clock::time_point Deadline;
            std::shared_ptr<const std::vector<Sample>> Dense;
            std::shared_ptr<const SurfaceMesh> Mesh;
        };
        std::shared_ptr<RegionSource> Source;
        std::shared_ptr<SourceDurability> Durable;
        Field &FieldValue; TerrainRuntime &Runtime; SourceResidency::IssuerCheck Check;
        TimeSource Time;
        Clock::time_point ReadTime() const { return Time ? Time() : Clock::now(); }
        std::optional<WorldVisualPolicy> Policy;
        std::uint64_t PolicyRevision{}, Epoch{1}, Sequence{};
        Revision SourceRevision{};
        std::map<ChunkKey, Leaf> Leaves;
        std::map<ChunkKey, Target> Targets;
        std::map<ChunkKey, double> Candidates;
        // Successful empty extraction is view-derived knowledge, never Field air.
        // Remember it within this view epoch so empty tiles do not spend mesh or
        // halo slots indefinitely. Metadata is bounded independently of geometry.
        std::set<ChunkKey> EmptyTargets;
        std::shared_ptr<Work> Active;
        std::string TokenEpoch{AssetId::New().ToString() + ":visual:"};
        std::size_t DirectoryCursor{};
        std::uint64_t CapacityRevision{};
        SourceVisualInfo Counters;
        bool PhysicalBusy{true};
        glm::dvec3 Position{}, Forward{0,0,-1};
        glm::dvec3 ViewRight{1,0,0}, ViewUp{0,1,0};
        double ViewTanX{}, ViewTanY{};
        bool HasViewFrustum{};
        double ViewDistance{};
        std::optional<ChunkKey> CameraCell;

        bool Air(ChunkKey Key) const {
            if (const auto Value = Source->ReadOverride(Key)) return !Value->Bytes;
            if (Source->GetDefinition().Kind != RegionSourceKind::Authored) return false;
            const auto &Directory = Source->GetBaseline().Chunks;
            const auto At = std::ranges::lower_bound(Directory, Key, {}, &TerrainChunkRef::Key);
            return At == Directory.end() || At->Key != Key;
        }
        std::size_t Bytes() const {
            std::size_t Total = Active ? Active->Charge : 0;
            for (const auto &[Key, Value] : Leaves) if (Value.Dense) Total += Value.Dense->capacity() * sizeof(Sample);
            for (const auto &[Key, Value] : Targets) Total += MeshBytes(Value.Mesh);
            return Total;
        }
        std::size_t GeometryBytes() const {
            std::size_t Total{};
            for (const auto &[Key, Value] : Targets) Total += MeshBytes(Value.Mesh);
            return Total;
        }
        void Reset() {
            if (Active) Active->Stop.request_stop();
            ++Epoch; Leaves.clear(); Targets.clear(); Candidates.clear(); EmptyTargets.clear(); CameraCell.reset(); DirectoryCursor = 0; ViewDistance=0;
            Runtime.ClearDistantVisuals();
        }
        double Score(ChunkKey Key) const {
            const auto Span = ChunkSide * Source->GetDefinition().Grid.GetSpacing();
            const auto Delta = glm::dvec3((Key.X+.5)*Span,(Key.Y+.5)*Span,(Key.Z+.5)*Span)-Position;
            const auto Distance = glm::length(Delta);
            if (!Policy || !std::isfinite(Distance) || Distance > ViewDistance ||
                glm::dot(Delta, Forward) < -.25 * Distance) return std::numeric_limits<double>::infinity();
            // Keep conservative offscreen exploration possible, but spend the
            // scarce target/halo inventory on chunks intersecting the view first.
            // Chunk spheres avoid dropping a surface whose centre is offscreen.
            const auto Depth=glm::dot(Delta,Forward);
            const auto Radius=Span*std::sqrt(3.0)*.5;
            const bool Visible=!HasViewFrustum || (Depth+Radius>=0 &&
                std::abs(glm::dot(Delta,ViewRight))<=Depth*ViewTanX+Radius*std::sqrt(1+ViewTanX*ViewTanX) &&
                std::abs(glm::dot(Delta,ViewUp))<=Depth*ViewTanY+Radius*std::sqrt(1+ViewTanY*ViewTanY));
            return Distance * (1.5 - .5 * Depth / std::max(1.0,Distance)) * (Visible?1.0:4.0);
        }
        void Discover(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height) {
            Position = glm::dvec3(Camera.Position);
            const auto Look = glm::dvec3(Camera.LookDirection);
            if (!std::isfinite(glm::length(Position)) || !std::isfinite(glm::length(Look)) || !(glm::length(Look) > 0) ||
                !std::isfinite(Camera.VerticalFieldOfView) || !std::isfinite(Camera.FarPlane) || !(Camera.FarPlane > 0)) { Reset(); return; }
            ViewDistance = std::min(Policy->MaximumDistance, static_cast<double>(Camera.FarPlane));
            const auto NewForward = glm::normalize(Look);
            const auto Spacing = Source->GetDefinition().Grid.GetSpacing();
            const auto Span = 32 * Spacing;
            const auto Point = LatticePoint(Position, Spacing);
            if (!Point) { Reset(); return; }
            const auto Cell = GetChunkKey(*Point);
            if (!CameraCell || *CameraCell != Cell || glm::dot(NewForward,Forward) < .8) {
                Candidates.clear(); EmptyTargets.clear(); DirectoryCursor = 0; CameraCell = Cell;
            }
            Forward = NewForward;
            const auto Right=glm::cross(Forward,glm::dvec3(Camera.UpDirection));
            HasViewFrustum=Width && Height && std::isfinite(glm::length(Right)) && glm::length(Right)>0;
            if (HasViewFrustum) {
                ViewRight=glm::normalize(Right);ViewUp=glm::cross(ViewRight,Forward);
                ViewTanY=std::tan(std::clamp(static_cast<double>(Camera.VerticalFieldOfView),1.0,170.0)*std::numbers::pi/360.0);
                ViewTanX=ViewTanY*Width/Height;
            }
            for (auto &[Key, Value] : Candidates) Value = Score(Key);
            std::erase_if(Candidates, [&](const auto &Value) {
                return !std::isfinite(Value.second) || EmptyTargets.contains(Value.first) ||
                    FieldValue.IsMaterialized(Value.first).value_or(false);
            });
            const auto Add = [&](ChunkKey Key) {
                if (!IsValid(Key) || EmptyTargets.contains(Key) || FieldValue.IsMaterialized(Key).value_or(false)) return;
                const auto Value=Score(Key);
                if (std::isfinite(Value)) Candidates.insert_or_assign(Key,Value);
            };
            // Camera rays alone can remain entirely above a surface during a
            // level/elevated view. Extend bounded known nonempty geometry as
            // well, sharing the same candidates, source owner and admission.
            // This is discovery, never a claim that a neighbor contains ground.
            if (const auto Published=Runtime.CaptureRender()) {
                std::vector<std::pair<ChunkKey,double>> Seeds;
                Seeds.reserve(16);
                const auto Better=[](const auto &A,const auto &B) {
                    return A.second!=B.second?A.second<B.second:A.first<B.first;
                };
                std::size_t Examined=0;
                for (const auto &[Key,Chunk]:Published->Chunks) {
                    static_cast<void>(Chunk);
                    if (++Examined>512) break;
                    const auto Value=Score(Key);
                    if (!std::isfinite(Value)) continue;
                    if (Seeds.size()<16) Seeds.emplace_back(Key,Value);
                    else if (Better(std::pair{Key,Value},Seeds.back())) Seeds.back()={Key,Value};
                    else continue;
                    std::ranges::sort(Seeds,Better);
                }
                constexpr std::array<ChunkKey,6> Neighbors{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
                for (const auto &[Key,Value]:Seeds) {
                    static_cast<void>(Value);
                    for (const auto Offset:Neighbors) {
                        const ChunkKey Next{Key.X+Offset.X,Key.Y+Offset.Y,Key.Z+Offset.Z};
                        Add(Next);
                        // Verified fine presentation excludes its one-chunk
                        // materialized support halo. That halo cannot become
                        // an optional target, but must not trap discovery at
                        // the visible interior seed. Propose one further cell;
                        // it still requires the ordinary exact source/halo path.
                        if(IsValid(Next)&&FieldValue.IsMaterialized(Next).value_or(false))
                            Add({Next.X+Offset.X,Next.Y+Offset.Y,Next.Z+Offset.Z});
                    }
                }
            }
            if (Source->GetDefinition().Kind == RegionSourceKind::Authored) {
                const auto &Directory = Source->GetBaseline().Chunks;
                for (std::size_t I=0; I<512 && I<Directory.size(); ++I) {
                    if (DirectoryCursor == Directory.size()) DirectoryCursor = 0;
                    Add(Directory[DirectoryCursor++].Key);
                }
                for (const auto &[Key, Value] : Source->GetOverrides()) { static_cast<void>(Value); Add(Key); }
            } else {
                auto Right = glm::cross(Forward, glm::dvec3(Camera.UpDirection));
                if (!std::isfinite(glm::length(Right)) || !(glm::length(Right) > 0) || !Width || !Height) { Reset(); return; }
                Right = glm::normalize(Right); const auto Up = glm::cross(Right,Forward);
                const auto TanY = std::tan(std::clamp(static_cast<double>(Camera.VerticalFieldOfView), 1.0, 170.0)*std::numbers::pi/360.0);
                const auto TanX = TanY * Width / Height;
                for (unsigned Depth=0; Depth<8; ++Depth) {
                    // DetailedDistance controls detail, not an assumption that
                    // authoritative residency fills a sphere of that radius.
                    // Existing Field chunks are excluded below; derived visuals
                    // may fill the intervening gap without granting collision.
                    const auto Distance = ViewDistance*(Depth+.5)/8;
                    for (int Y=-1;Y<=1;++Y) for (int X=-1;X<=1;++X) {
                        const auto P=Position+Distance*(Forward+.6*X*TanX*Right+.6*Y*TanY*Up);
                        const auto S = LatticePoint(P, Spacing);
                        if (S) Add(GetChunkKey(*S));
                    }
                }
            }
            std::vector<std::pair<ChunkKey,double>> Ranked(Candidates.begin(),Candidates.end());
            std::ranges::sort(Ranked, [](const auto &A,const auto &B) { return A.second != B.second ? A.second<B.second : A.first<B.first; });
            if (Ranked.size()>64) Ranked.resize(64);
            Candidates.clear(); for (const auto &Value:Ranked) Candidates.insert(Value);
            std::map<ChunkKey,Target> Wanted;
            std::set<ChunkKey> Needed;
            for (const auto &[Key, Value] : Ranked) {
                static_cast<void>(Value);
                if (FieldValue.IsMaterialized(Key).value_or(false)) continue;
                auto Next=Needed; const auto Halo=Dependencies(Key); Next.insert(Halo.begin(),Halo.end());
                if (Next.size()>MaximumLeaves) { Counters.CapacityLimited=true; continue; }
                Needed=std::move(Next);
                const auto Old=Targets.find(Key); Wanted.emplace(Key,Old==Targets.end()?Target{}:Old->second);
                if (Wanted.size()==MaximumTargets) { Counters.CapacityLimited|=Ranked.size()>MaximumTargets; break; }
            }
            std::vector<ChunkPublicationCandidate> Removed;
            for (const auto &[Key,Value]:Targets) if (!Wanted.contains(Key) && Value.Mesh) Removed.push_back({Key,{},{},false});
            if (!Removed.empty()) {
                std::size_t Sources{};for(const auto &[Key,Value]:Wanted)Sources+=MeshBytes(Value.Mesh);
                if (Runtime.PublishDistantVisuals(Removed,Sources)!=EditStatus::Committed) {
                    Runtime.ClearDistantVisuals(); for(auto &[Key,Value]:Wanted){Value.Prepared=false;Value.Mesh.reset();}
                }
                Counters.Retirements+=Removed.size();
            }
            Targets=std::move(Wanted);
            std::erase_if(Leaves,[&](const auto &Value){ return !Needed.contains(Value.first); });
            for (const auto Key:Needed) if (!Leaves.contains(Key)) {
                if (Sequence==UINT64_MAX) break;
                Leaves.emplace(Key,Leaf{.Key=Key,.Generation=++Sequence,.State=Air(Key)?Status::Ready:Status::Requested});
            }
            if (Active && ((!Active->Geometry && !Leaves.contains(Active->Key)) || (Active->Geometry && !Targets.contains(Active->Key)))) Active->Stop.request_stop();
        }
        template<class Compute> void Submit(const std::shared_ptr<Work> &Job, Compute &&Run) {
            Job->Deadline=ReadTime()+Lifetime;
            Active=Job;
            // Closure/function construction and queue admission are inside the
            // same fence after Active owns the captured reservation.
            SubmitSourceVisualWork([&] {
                Runtime.QueueSourceVisualRead([Job,Run=std::forward<Compute>(Run),Time=Time] {
                    try { if (!Job->Stop.stop_requested()) Run(*Job); } catch (...) { Job->Success=false; }
                    Job->Finish(Time ? Time() : Clock::now());
                },[Job]()noexcept{Job->SubmissionRejected=true;Job->Success=false;Job->Stop.request_stop();Job->Finish();});
            },[&]() noexcept {
                Job->SubmissionRejected=true;Job->Success=false;
                Job->Stop.request_stop();Job->Finish();
            });
        }
        Leaf *Owned(std::string_view Token,SpatialResidencyAudience Issuer) {
            if (!Policy || !Check(Issuer)) return nullptr;
            for (auto &[Key,Value]:Leaves) if (Value.State==Status::Generating && Value.Issuer==Issuer &&
                Token==TokenEpoch+std::to_string(Value.Generation) && ReadTime()<Value.Deadline) return &Value;
            return nullptr;
        }
        void Collect() {
            if (!Active) return;
            if (Active->Expired(Active->Deadline,ReadTime())) Active->Stop.request_stop();
            if (!Active->Done.load(std::memory_order_acquire)) return;
            auto Job=std::move(Active);
            // A rejected submission has no worker and cannot be successful;
            // consume its failed outcome through the normal current-owner path.
            if ((Job->Stop.stop_requested() && !Job->SubmissionRejected) || Job->Epoch!=Epoch || Job->SourceRevision!=Source->GetRevision()) { ++Counters.Stale; return; }
            if (Job->Geometry) {
                const auto At=Targets.find(Job->Key); if (At==Targets.end()) {++Counters.Stale;return;}
                At->second.Prepared=true;
                if (!Job->Success || Bytes()+MeshBytes(Job->Mesh)>MaximumBytes) {++Counters.Failures;return;}
                if(!Job->Mesh) {
                    if(EmptyTargets.size()<512) EmptyTargets.insert(Job->Key);
                    else Counters.CapacityLimited=true;
                }
                const ChunkPublicationCandidate Value{Job->Key,Job->Mesh,{},false};
                if (Runtime.PublishDistantVisuals(std::span{&Value,1},GeometryBytes()-MeshBytes(At->second.Mesh)+MeshBytes(Job->Mesh))!=EditStatus::Committed) {
                    if (GeometryBytes()-MeshBytes(At->second.Mesh)+MeshBytes(Job->Mesh)<=Policy->GetTerrainResidentGeometryBudget()) {
                        At->second.Mesh=std::move(Job->Mesh);At->second.BudgetBlocked=true;
                    }
                    Counters.CapacityLimited=true;++Counters.Failures;return;
                }
                At->second.Mesh=std::move(Job->Mesh);At->second.BudgetBlocked=false;++Counters.Publications;
            } else {
                const auto At=Leaves.find(Job->Key);
                if (At==Leaves.end() || At->second.Generation!=Job->Generation || At->second.State!=Status::Loading ||
                    (At->second.Issuer.Owner.IsValid() && !Check(At->second.Issuer))) {++Counters.Stale;return;}
                if (!Job->Success || Bytes()+(Job->Dense?Job->Dense->capacity()*sizeof(Sample):0)>MaximumBytes) {
                    At->second.State=Status::Failed;++Counters.Failures;return;
                }
                At->second.Dense=std::move(Job->Dense);At->second.State=Status::Ready;
            }
        }
        void PrepareMesh(ChunkKey Key) {
            std::map<ChunkKey,std::shared_ptr<const std::vector<Sample>>> Inputs;
            for (const auto Dependency:Dependencies(Key)) {
                const auto At=Leaves.find(Dependency); if (At==Leaves.end() || At->second.State!=Status::Ready) return;
                Inputs.emplace(Dependency,At->second.Dense);
            }
            const auto Budget=std::min(Policy->GetTerrainPreparedGeometryBudget(),MaximumWorkBytes);
            if (Budget<1024*1024 || Budget>MaximumBytes || Bytes()>MaximumBytes-Budget) return;
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->SourceRevision=SourceRevision;Job->Geometry=true;Job->Charge=Budget;
            const auto Grid=Source->GetDefinition().Grid;
            const auto Span=ChunkSide*Grid.GetSpacing();
            const auto Distance=glm::length(glm::dvec3((Key.X+.5)*Span,(Key.Y+.5)*Span,(Key.Z+.5)*Span)-Position);
            const auto Reduce=Policy->TerrainLod && Distance>=std::max(Policy->DetailedDistance,double(Policy->LodEnterDistance));
            const bool CaptureMaterials=Policy->MaterialBlending;
            Submit(Job,[Inputs=std::move(Inputs),Grid,Reduce,Budget,CaptureMaterials](Work &Job) {
                trace::Scope Trace("SourceVisualExtraction",Job.Epoch,0,Job.Key.X,Job.Key.Y,Job.Key.Z);
                constexpr int Side=ChunkSide+3;
                std::vector<Sample> Halo;Halo.reserve(Side*Side*Side);
                for (int Z=-1;Z<=ChunkSide+1;++Z) for(int Y=-1;Y<=ChunkSide+1;++Y) for(int X=-1;X<=ChunkSide+1;++X) {
                    const SamplePoint P{Job.Key.X*32+X,Job.Key.Y*32+Y,Job.Key.Z*32+Z};
                    if (!IsValid(P)) {Halo.push_back(AirSample);continue;}
                    const auto At=Inputs.find(GetChunkKey(P)); if(At==Inputs.end()) return;
                    Halo.push_back(At->second?(*At->second)[Index(P)]:AirSample);
                }
                if(Job.Stop.stop_requested()) return;
                // Conservative bounded work allowance, independent of the
                // authoritative extractor limits; denial omits only this visual.
                // Fine extraction has a fixed halo/edge-table charge under1MiB
                // plus bounded vertex/index vectors. The old reducer allowance
                // was also restricting extraction (4096 vertices/12288 indices
                // at default budget), rejecting ordinary Groundwork surface tiles.
                // Keep the same reservation; gate the optional reducer separately.
                const auto Vertices=static_cast<std::uint32_t>(std::min<std::size_t>(8192,(Budget-1024*1024)/128));
                if (!Vertices) return;
                auto Fine=std::make_shared<SurfaceMesh>();
                if(ExtractSurface({Halo,32,32,32,Grid.GetSpacing(),CaptureMaterials},{32768,Vertices,Vertices*3},*Fine,Job.Stop.get_token())!=SurfaceStatus::Success) return;
                Job.Mesh=Fine;
                if(Reduce && !Fine->Indices.empty() &&
                    Fine->Vertices.size()*256+Fine->Indices.size()*128<=Budget-1024*1024) {
                    auto Variant=VisualDensityVariant::Prepare(Fine,Job.Stop.get_token());
                    if(Variant) Job.Mesh=Variant->Select(Fine,true);
                }
                if(Job.Mesh->Indices.empty()) Job.Mesh.reset();
                Job.Success=!Job.Stop.stop_requested();
            });
        }
    };
    SourceVisualResidency::SourceVisualResidency(std::shared_ptr<RegionSource> Source,std::shared_ptr<SourceDurability> Durable,
        Field &Field,TerrainRuntime &Runtime,SourceResidency::IssuerCheck Check,
        std::function<std::optional<Sample>(SamplePoint)> ReadVerified,std::function<bool(ExteriorHeightKey)> PhysicalContact,TimeSource Time,
        std::function<std::optional<Sample>(SamplePoint)> ReadCommitted)
        :State(std::make_unique<Impl>(Impl{.Source=Source,.Durable=Durable,.FieldValue=Field,.Runtime=Runtime,.Check=Check,.Time=std::move(Time)})),
         Hierarchy(std::make_unique<SourceVisualHierarchy>(std::move(Source),std::move(Durable),Field,Runtime,std::move(Check),std::move(ReadVerified),std::move(PhysicalContact),std::move(ReadCommitted))) {}
    SourceVisualResidency::~SourceVisualResidency(){if(State->Active)State->Active->Stop.request_stop();}
    void SourceVisualResidency::Update(const RenderCameraInput &Camera,std::uint32_t Width,std::uint32_t Height,
        const WorldVisualPolicy *Policy,std::uint64_t Revision) {
        const bool Next=Policy&&Policy->Enabled&&Policy->TerrainLod&&Policy->HierarchicalTerrain;
        if(Next!=Hierarchical){State->Reset();Hierarchical=Next;}
        Hierarchy->Update(Camera,Next?Policy:nullptr,Revision,Width,Height);
        if(Hierarchical)return;
        if(Revision!=State->PolicyRevision || State->SourceRevision!=State->Source->GetRevision()) {
            State->Reset();State->PolicyRevision=Revision;State->SourceRevision=State->Source->GetRevision();State->Policy.reset();
            if(Policy && Policy->Enabled && Policy->TerrainLod && Policy->IsValid()) State->Policy=*Policy;
        }
        State->Counters.PreparationUnsupported=State->Policy && State->Policy->GetTerrainPreparedGeometryBudget()<=1024*1024;
        if(State->Policy && !State->Counters.PreparationUnsupported && State->Durable->IsInitialized()) State->Discover(Camera,Width,Height);
    }
    void SourceVisualResidency::SuspendSourceGeneration() {
        Hierarchy->SuspendSourceGeneration();
        for (auto &[Key, Leaf] : State->Leaves) {
            if (Leaf.State != Impl::Status::Generating) continue;
            Leaf.Issuer={}; Leaf.Deadline={};
            if (State->Sequence == UINT64_MAX) { Leaf.State=Impl::Status::Failed; ++State->Counters.Failures; }
            else { Leaf.Generation=++State->Sequence; Leaf.State=Impl::Status::Requested; }
            ++State->Counters.Stale;
            trace::Event("SourceVisualGenerationSuspended",Leaf.Generation,0,Key.X,Key.Y,Key.Z);
        }
    }
    void SourceVisualResidency::SetPhysicalBusy(bool Value) {
        Hierarchy->SetPhysicalBusy(Value);
        State->PhysicalBusy=Value;
        if (!Value) return;
        // A creator may have one producer coroutine. It must never hold that
        // producer on a visual Busy retry while physical source work needs it.
        for (auto &[Key, Leaf] : State->Leaves) {
            if (Leaf.State != Impl::Status::Generating) continue;
            Leaf.Issuer={}; Leaf.Deadline={};
            if (State->Sequence == UINT64_MAX) Leaf.State=Impl::Status::Failed;
            else { Leaf.Generation=++State->Sequence; Leaf.State=Impl::Status::Requested; }
            ++State->Counters.Stale;
            trace::Event("SourceVisualProducerPreempted",Leaf.Generation,0,Key.X,Key.Y,Key.Z);
        }
    }
    void SourceVisualResidency::Step(bool PhysicalBusy) {
        if(Hierarchical){State->Collect();Hierarchy->Step(PhysicalBusy||bool(State->Active));return;}
        Hierarchy->Step(PhysicalBusy); // collect canceled work after switching mode
        if(Hierarchy->GetInfo().Jobs)return;
        SetPhysicalBusy(PhysicalBusy);
        if(State->SourceRevision!=State->Source->GetRevision()){State->Reset();State->SourceRevision=State->Source->GetRevision();}
        State->Collect(); if(!State->Policy || State->Counters.PreparationUnsupported || !State->Durable->IsInitialized()) return;
        const bool CapacityChanged=State->CapacityRevision!=State->Runtime.GetVisualCapacityRevision();
        State->CapacityRevision=State->Runtime.GetVisualCapacityRevision();
        for(auto &[Key,Value]:State->Targets) {
            if(Value.Mesh && !State->Runtime.HasDistantVisual(Key,Value.Mesh) && (!Value.BudgetBlocked || CapacityChanged)) Value.Prepared=false;
            else if(Value.BudgetBlocked && CapacityChanged) Value.Prepared=false;
        }
        for(auto &[Key,Value]:State->Leaves) if((Value.State==Impl::Status::Generating || Value.State==Impl::Status::Loading) && State->ReadTime()>=Value.Deadline){Value.State=Impl::Status::Failed;++State->Counters.Failures;}
        if(State->Active) return;
        if(PhysicalBusy) return;
        for(auto &[Key,Value]:State->Targets) if(!Value.Prepared){
            if(Value.Mesh) {
                const ChunkPublicationCandidate Changed{Key,Value.Mesh,{},false};
                const auto Result=State->Runtime.PublishDistantVisuals(std::span{&Changed,1},State->GeometryBytes());
                Value.Prepared=true;Value.BudgetBlocked=Result!=EditStatus::Committed;
                if(Value.BudgetBlocked)State->Counters.CapacityLimited=true;else ++State->Counters.Publications;
                return;
            }
            State->PrepareMesh(Key);if(State->Active)return;
        }
        if(State->Bytes()>MaximumBytes-DecodeCharge)return;
        for(auto &[Key,Value]:State->Leaves) {
            if(Value.State!=Impl::Status::Requested)continue;
            const auto Override=State->Source->ReadOverride(Key);
            if(!Override && State->Source->GetDefinition().Kind!=RegionSourceKind::Authored)continue;
            auto Job=std::make_shared<Impl::Work>();Job->Key=Key;Job->Generation=Value.Generation;Job->Epoch=State->Epoch;Job->SourceRevision=State->SourceRevision;Job->Charge=DecodeCharge;
            Value.State=Impl::Status::Loading;Value.Deadline=State->ReadTime()+Lifetime;
            const auto Source=State->Source;const auto Grid=Source->GetDefinition().Grid;
            State->Submit(Job,[Source,Override,Grid](Impl::Work &Job){
                auto Region=Override?std::expected<SourceRegion,RegionSourceError>(*Override):Source->ReadAuthored(Job.Key);
                if(!Region || Job.Stop.stop_requested())return;
                if(!Region->Bytes){Job.Success=true;return;}
                auto Decoded=DecodeChunk(*Region->Bytes,Job.Key,Grid,Job.Stop.get_token());if(!Decoded)return;
                auto Dense=std::make_shared<std::vector<Sample>>(LeafSamples,AirSample);
                for(const auto &Write:Decoded->Writes)(*Dense)[Index(Write.Point)]=Write.Value;
                Job.Dense=std::move(Dense);Job.Success=true;
            });return;
        }
    }
    std::optional<SourceGenerationRequest> SourceVisualResidency::TakeRequest(SpatialResidencyAudience Issuer) {
        if(Hierarchical)return State->Active?std::nullopt:Hierarchy->TakeRequest(Issuer);
        if(Hierarchy->GetInfo().Jobs)return {};
        if(!State->Policy || State->Counters.PreparationUnsupported || State->Source->GetDefinition().Kind!=RegionSourceKind::Procedural || State->PhysicalBusy || State->Active || !State->Durable->IsInitialized() || !State->Check(Issuer) || State->Bytes()>MaximumBytes-DecodeCharge)return {};
        for(auto &[Key,Value]:State->Leaves)if(Value.State==Impl::Status::Generating)return {};
        for(auto &[Key,Value]:State->Leaves)if(Value.State==Impl::Status::Requested && !State->Source->ReadOverride(Key)) {
            Value.State=Impl::Status::Generating;Value.Issuer=Issuer;Value.Deadline=State->ReadTime()+Lifetime;
            return SourceGenerationRequest{State->TokenEpoch+std::to_string(Value.Generation),Bounds(Key)};
        }
        return {};
    }
    std::string SourceVisualResidency::Complete(std::string_view Token,SpatialResidencyAudience Issuer,std::span<const std::uint8_t> Samples) {
        if(Hierarchical)return Hierarchy->Complete(Token,Issuer,Samples);
        if (State->PhysicalBusy) { SetPhysicalBusy(true); return "Stale"; }
        auto *Value=State->Owned(Token,Issuer);if(!Value)return "Stale";
        const auto Box=Bounds(Value->Key);const auto Count=(Box.MaxExclusive.X-Box.Min.X)*(Box.MaxExclusive.Y-Box.Min.Y)*(Box.MaxExclusive.Z-Box.Min.Z);
        if(Samples.size()!=static_cast<std::size_t>(Count)*6)return "Invalid";
        if(State->Active || State->Bytes()>MaximumBytes-DecodeCharge)return "Busy";
        auto Data=std::make_shared<const std::vector<std::uint8_t>>(Samples.begin(),Samples.end());
        auto Job=std::make_shared<Impl::Work>();Job->Key=Value->Key;Job->Generation=Value->Generation;Job->Epoch=State->Epoch;Job->SourceRevision=State->SourceRevision;Job->Charge=DecodeCharge;
        Value->State=Impl::Status::Loading;
        State->Submit(Job,[Data,Box](Impl::Work &Job){
            auto Dense=std::make_shared<std::vector<Sample>>(LeafSamples,AirSample);std::size_t At{};bool Nonair{};
            for(auto Z=Box.Min.Z;Z<Box.MaxExclusive.Z;++Z)for(auto Y=Box.Min.Y;Y<Box.MaxExclusive.Y;++Y)for(auto X=Box.Min.X;X<Box.MaxExclusive.X;++X){
                if((At%(6*512))==0 && Job.Stop.stop_requested())return;
                const auto *P=Data->data()+At;At+=6;
                const auto Density=std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(P[0]|(P[1]<<8)));
                const Sample S{Density,P[2]|(static_cast<MaterialId>(P[3])<<8)|(static_cast<MaterialId>(P[4])<<16)|(static_cast<MaterialId>(P[5])<<24)};
                if(!IsValid(S))return;(*Dense)[Index({X,Y,Z})]=S;Nonair|=S!=AirSample;
            }
            if(Nonair)Job.Dense=std::move(Dense);Job.Success=true;
        });return {};
    }
    bool SourceVisualResidency::FailRequest(std::string_view Token,SpatialResidencyAudience Issuer){if(Hierarchical)return Hierarchy->FailRequest(Token,Issuer);auto *Value=State->Owned(Token,Issuer);if(!Value)return false;Value->State=Impl::Status::Failed;++State->Counters.Failures;return true;}
    std::size_t SourceVisualResidency::RetryFailures(){if(Hierarchical)return Hierarchy->RetryFailures();std::size_t Count{};for(auto &[Key,Value]:State->Leaves)if(Value.State==Impl::Status::Failed && State->Sequence!=UINT64_MAX){Value.Generation=++State->Sequence;Value.State=Impl::Status::Requested;Value.Dense.reset();Value.Issuer={};++Count;}for(auto &[Key,Value]:State->Targets)if(Value.Prepared && !Value.Mesh)Value.Prepared=false;return Count;}
    SourceVisualInfo SourceVisualResidency::GetInfo()const {
        auto HierarchyInfo=Hierarchy->GetInfo();
        // Switching presentation modes cancels the previous owner, but its
        // immutable worker/renderer pins remain charged until actual drain.
        // Only the selected mode contributes targets and coverage readiness.
        if(Hierarchical){HierarchyInfo.Bytes+=State->Bytes();HierarchyInfo.Jobs+=State->Active!=nullptr;return HierarchyInfo;}
        auto Info=State->Counters;Info.Configured=State->Policy.has_value();
        Info.Available=Info.Configured && State->Durable->IsInitialized() && !Info.PreparationUnsupported;
        Info.Targets=State->Targets.size();Info.EmptyTargets=State->EmptyTargets.size();
        Info.EffectiveDistance=Info.Configured?State->ViewDistance:0;Info.Leaves=State->Leaves.size();
        Info.Bytes=State->Bytes()+HierarchyInfo.Bytes;Info.Jobs=(State->Active!=nullptr)+HierarchyInfo.Jobs;
        Info.ExteriorPlanBuildJobs=HierarchyInfo.ExteriorPlanBuildJobs;
        Info.PublicationJobs=HierarchyInfo.PublicationJobs;Info.PublicationPreparedBytes=HierarchyInfo.PublicationPreparedBytes;
        Info.PublicationReservedBytes=HierarchyInfo.PublicationReservedBytes;
        Info.PublicationDenials=HierarchyInfo.PublicationDenials;Info.PublicationSuppressed=HierarchyInfo.PublicationSuppressed;
        for(const auto &[Key,Value]:State->Targets)Info.Ready+=State->Runtime.HasDistantVisual(Key,Value.Mesh);
        return Info;
    }
}
