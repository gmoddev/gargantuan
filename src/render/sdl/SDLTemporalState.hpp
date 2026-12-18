#pragma once

#include "gargantuan/render/RenderProjection.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace gargantuan {

// Disposable per-view evidence about the last submitted image. This is neither
// an object/transform authority nor simulation history. Begin stages; only the
// owning renderer's successful submission may Commit. No GPU owner lives here.
class SDLTemporalState final {
  public:
    static constexpr std::uint32_t TileSize = 16;
    static constexpr std::uint32_t MaximumDimension = 4096;
    static constexpr std::size_t MaximumRecords = 65'536;
    static constexpr std::size_t MaximumTextures = 16'384;

    glm::mat4 CurrentViewProjection{1.f};
    glm::mat4 InverseCurrentViewProjection{1.f};
    glm::mat4 PreviousViewProjection{1.f}; // Previous raster, including jitter.
    glm::mat4 PreviousUnjitteredViewProjection{1.f}; // Canonical history grid.
    glm::vec2 JitterPixels{}, PreviousJitterPixels{}; // +X right, +Y down.
    bool HistoryValid = false;
    std::uint64_t Sequence = 0; // Candidate sequence during Begin, submitted after Commit.
    std::uint32_t MaskWidth = 0, MaskHeight = 0;
    std::vector<std::uint8_t> RejectionMask; // 255 rejects; 0 permits depth/color checks.

    void Begin(const RenderProjection &Projection, std::uint32_t Width, std::uint32_t Height) {
        if (Pending) Abort();
        Pending = true;
        Prepared = false;
        HistoryValid = false;
        Sequence = SubmittedSequence == std::numeric_limits<std::uint64_t>::max() ? 0 : SubmittedSequence + 1;
        Current.clear();
        CurrentTextures.clear();
        RejectedTiles = 0;
        if (!Width || !Height || Width > MaximumDimension || Height > MaximumDimension || !Sequence) {
            MaskWidth = MaskHeight = 0;
            RejectionMask.clear();
            return;
        }
        MaskWidth = (Width + TileSize - 1) / TileSize;
        MaskHeight = (Height + TileSize - 1) / TileSize;
        RejectionMask.assign(std::size_t(MaskWidth) * MaskHeight, 0);
        StagedWidth = Width;
        StagedHeight = Height;
        StagedCamera = Projection.GetFrame().Camera;
        StagedEnvironment = Projection.GetFrame().Environment;
        StagedPublication = Projection.GetLastPublicationId();
        UnjitteredViewProjection = StagedCamera.ProjectionMatrix * StagedCamera.ViewMatrix;
        const auto Sample = static_cast<std::uint32_t>(SubmittedSequence % 8) + 1;
        JitterPixels = {Halton(Sample, 2) - .5f, Halton(Sample, 3) - .5f};
        glm::mat4 Jitter{1.f};
        Jitter[3][0] = 2.f * JitterPixels.x / Width;
        Jitter[3][1] = -2.f * JitterPixels.y / Height;
        CurrentViewProjection = Jitter * UnjitteredViewProjection;
        InverseCurrentViewProjection = glm::inverse(CurrentViewProjection);
        PreviousViewProjection = SubmittedViewProjection;
        PreviousUnjitteredViewProjection = SubmittedUnjitteredViewProjection;
        PreviousJitterPixels = SubmittedJitter;
        if (!Finite(CurrentViewProjection) || !Finite(InverseCurrentViewProjection)) {
            RejectAll();
            return;
        }
        bool Overflow = false;
        const auto Add = [&](const RenderProjectedObject &Draw, std::uint8_t Domain) {
            if (!Draw.Visible) return;
            if (Current.size() == MaximumRecords) { Overflow = true; return; }
            Record Value;
            Value.Key.Namespace = Domain;
            Value.Key.Object = Draw.Item.Object;
            if (Domain) Value.Key.Mesh = Draw.Mesh.value_or(RenderMeshIdentity{});
            if (Domain == 2 && Draw.LogicalInstance) {
                Value.Key.Namespace = 3;
                Value.Key.Mesh = {};
                Value.Key.LogicalInstance = Draw.LogicalInstance;
            }
            Value.Model = Draw.Item.ModelMatrix;
            Value.Color = Draw.Item.Color;
            Value.Geometry = Draw.Item.Geometry;
            Value.Mesh = Draw.Mesh;
            Value.CastShadow = Draw.Item.CastShadow;
            Value.Material = Draw.Material;
            Value.Primitives = Draw.Primitives;
            Value.HasPrimitives = bool(Draw.Primitives);
            Value.AlwaysReject = Draw.GeometryVariants && !Draw.GeometryVariants->empty();
            Value.TexturesStable = CaptureMaterial(Projection, Draw.Material, Overflow);
            if (Draw.Primitives) for (const auto &Range : *Draw.Primitives) {
                Value.TexturesStable &= CaptureMaterial(Projection, Range.Material, Overflow);
                Value.AlwaysReject |= Range.Material.OpacityMode == RenderOpacityMode::Transparent;
            }
            Value.AlwaysReject |= Draw.Material.OpacityMode == RenderOpacityMode::Transparent;
            Value.Bounds = {glm::vec3(-.5f), glm::vec3(.5f)};
            if (Draw.Mesh) {
                const auto Revisions = Projection.GetMeshRevisions(*Draw.Mesh);
                Value.TopologyRevision = Revisions.first;
                Value.VertexRevision = Revisions.second;
                const auto *Bounds = Projection.GetMeshBounds(*Draw.Mesh);
                if (Bounds) Value.Bounds = *Bounds;
                else Value.UnknownBounds = true;
                const auto Blend = Projection.GetMeshTerrainBlend(*Draw.Mesh);
                Value.Blend = Blend;
                Value.HasBlend = bool(Blend);
                if (Blend && Blend->Palette) for (const auto &Layer : Blend->Palette->Layers)
                    Value.TexturesStable &= CaptureMaterial(Projection, Layer.Material, Overflow);
            }
            if (const auto *Pose = Projection.GetAnimationPose(Draw.Item.Object); Domain == 0 && Pose) {
                Value.PoseRevision = Pose->PoseRevision;
                Value.PoseMode = Pose->Mode;
                Value.PoseSource = Pose->SourceMesh;
                Value.Skeleton = Pose->Palette.Skeleton;
                if (Pose->Mode == RenderAnimationSkinningMode::GpuPalette) {
                    if (!Pose->Palette.Entries || Pose->Palette.Entries->empty()) Value.UnknownBounds = true;
                    else {
                        RenderBounds Posed{glm::vec3(std::numeric_limits<float>::infinity()),
                                           glm::vec3(-std::numeric_limits<float>::infinity())};
                        for (const auto &Entry : *Pose->Palette.Entries) for (unsigned Corner = 0; Corner < 8; ++Corner) {
                            const auto Point = Entry.PositionMatrix * glm::vec4(CornerPoint(Value.Bounds, Corner), 1.f);
                            if (!Finite(Point) || std::abs(Point.w - 1.f) > 1e-4f) { Value.UnknownBounds = true; continue; }
                            Posed.Minimum = glm::min(Posed.Minimum, glm::vec3(Point));
                            Posed.Maximum = glm::max(Posed.Maximum, glm::vec3(Point));
                        }
                        Value.Bounds = Posed;
                    }
                }
            }
            Current.push_back(std::move(Value));
        };
        for (const auto &[Object, Draw] : Projection.GetObjects()) { (void)Object; Add(Draw, 0); }
        for (const auto &Draw : Projection.GetTerrainDraws()) Add(Draw, 1);
        for (const auto &Draw : Projection.GetBlockGridDraws()) Add(Draw, 2);
        // Screen history has no per-water motion vectors. Invalidate both old
        // and current footprints through the existing transparent draw path.
        if (const auto &Water = Projection.GetFrame().Water) {
            for (std::size_t I = 0; I < Water->Count; ++I) {
                if (Current.size() == MaximumRecords) { Overflow = true; break; }
                const auto &Body = Water->Bodies[I];
                Record Value;
                Value.Key.Namespace = 4;
                Value.Key.LogicalInstance = Body.Id;
                Value.Bounds = {Body.Center - Body.Extent(), Body.Center + Body.Extent()};
                Value.AlwaysReject = true;
                Current.push_back(std::move(Value));
            }
        }
        std::ranges::sort(Current, {}, &Record::Key);
        Prepared = !Overflow;
        HistoryValid = Prepared && HaveHistory && Width == SubmittedWidth && Height == SubmittedHeight &&
            StagedPublication >= SubmittedPublication && !CameraCut(SubmittedCamera, StagedCamera) &&
            SameEnvironment(SubmittedEnvironment, StagedEnvironment);
        if (!HistoryValid) { RejectAll(); return; }
        std::size_t Before = 0, After = 0;
        while (Before < Previous.size() || After < Current.size()) {
            if (After == Current.size() || (Before < Previous.size() && Previous[Before].Key < Current[After].Key)) {
                Reject(Previous[Before++]);
            } else if (Before == Previous.size() || Current[After].Key < Previous[Before].Key) {
                Reject(Current[After++]);
            } else {
                const auto &Old = Previous[Before++];
                const auto &Next = Current[After++];
                if (!SameDraw(Old, Next) || Next.AlwaysReject || Next.UnknownBounds || !Next.TexturesStable) {
                    Reject(Old);
                    Reject(Next);
                }
            }
        }
        // A duplicate logical key is ambiguous display evidence, never a reuse permit.
        for (std::size_t I = 1; I < Current.size(); ++I) if (Current[I-1].Key == Current[I].Key) {
            Reject(Current[I-1]); Reject(Current[I]);
        }
    }

    void Commit() noexcept {
        if (!Pending) return;
        if (Sequence) SubmittedSequence = Sequence;
        HaveHistory = Prepared;
        if (Prepared) {
            Previous.swap(Current);
            PreviousTextures.swap(CurrentTextures);
            SubmittedCamera = StagedCamera;
            SubmittedEnvironment = std::move(StagedEnvironment);
            SubmittedWidth = StagedWidth;
            SubmittedHeight = StagedHeight;
            SubmittedPublication = StagedPublication;
            SubmittedViewProjection = CurrentViewProjection;
            SubmittedUnjitteredViewProjection = UnjitteredViewProjection;
            SubmittedJitter = JitterPixels;
        }
        Current.clear();
        CurrentTextures.clear();
        Pending = false;
    }

    void Abort() noexcept {
        Pending = Prepared = HaveHistory = HistoryValid = false;
        Sequence = SubmittedSequence;
        Current.clear();
        CurrentTextures.clear();
    }

    void Reset() noexcept {
        Abort();
        SubmittedSequence = Sequence = 0;
        Previous.clear();
        PreviousTextures.clear();
        RejectionMask.clear();
        MaskWidth = MaskHeight = 0;
        SubmittedWidth = SubmittedHeight = 0;
        SubmittedPublication = 0;
        SubmittedEnvironment = {};
    }

    [[nodiscard]] std::size_t GetRecordCount() const noexcept { return Previous.size(); }
    [[nodiscard]] std::size_t GetRejectedTileCount() const noexcept { return RejectedTiles; }
    // Logical retained payload/capacity estimate, excluding allocator metadata,
    // weak control blocks and shared environment-vector backing. Not RSS.
    [[nodiscard]] std::uint64_t GetCpuCapacityBytes() const noexcept {
        return sizeof(*this) + (Previous.capacity() + Current.capacity()) * sizeof(Record) + RejectionMask.capacity() +
            (PreviousTextures.size() + CurrentTextures.size()) * sizeof(decltype(PreviousTextures)::value_type) +
            (PreviousTextures.bucket_count() + CurrentTextures.bucket_count()) * sizeof(void *);
    }

  private:
    struct DrawKey {
        std::uint8_t Namespace{};
        ObjectId Object;
        RenderMeshIdentity Mesh;
        std::uint64_t LogicalInstance{};
        auto operator<=>(const DrawKey &) const = default;
    };
    struct Record {
        DrawKey Key;
        glm::mat4 Model{1.f};
        glm::vec4 Color{1.f};
        RenderBounds Bounds;
        RenderGeometry Geometry{};
        std::optional<RenderMeshIdentity> Mesh;
        std::uint64_t TopologyRevision{}, VertexRevision{}, PoseRevision{};
        RenderAnimationSkinningMode PoseMode{};
        RenderMeshIdentity PoseSource;
        RenderSkeletonIdentity Skeleton;
        RenderMaterialState Material;
        std::weak_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
        std::weak_ptr<const RenderTerrainBlend> Blend;
        bool HasPrimitives{}, HasBlend{}, CastShadow{}, AlwaysReject{}, UnknownBounds{}, TexturesStable{};
    };
    using Textures = std::unordered_map<RenderTextureIdentity, std::uint64_t, RenderTextureIdentityHash>;
    std::vector<Record> Previous, Current;
    Textures PreviousTextures, CurrentTextures;
    RenderCameraSnapshot SubmittedCamera, StagedCamera;
    RenderEnvironmentState SubmittedEnvironment, StagedEnvironment;
    glm::mat4 SubmittedViewProjection{1.f}, SubmittedUnjitteredViewProjection{1.f}, UnjitteredViewProjection{1.f};
    glm::vec2 SubmittedJitter{};
    std::uint64_t SubmittedSequence{}, SubmittedPublication{}, StagedPublication{};
    std::uint32_t SubmittedWidth{}, SubmittedHeight{}, StagedWidth{}, StagedHeight{};
    std::size_t RejectedTiles{};
    bool Pending{}, Prepared{}, HaveHistory{};

    static float Halton(std::uint32_t Index, std::uint32_t Base) noexcept {
        float Result = 0.f, Fraction = 1.f;
        while (Index) { Fraction /= Base; Result += Fraction * (Index % Base); Index /= Base; }
        return Result;
    }
    static bool Finite(const glm::vec4 &V) noexcept {
        return std::isfinite(V.x) && std::isfinite(V.y) && std::isfinite(V.z) && std::isfinite(V.w);
    }
    static bool Finite(const glm::mat4 &M) noexcept {
        for (unsigned I = 0; I < 4; ++I) if (!Finite(M[I])) return false;
        return true;
    }
    static glm::vec3 CornerPoint(const RenderBounds &B, unsigned C) noexcept {
        return {C&1 ? B.Maximum.x : B.Minimum.x, C&2 ? B.Maximum.y : B.Minimum.y, C&4 ? B.Maximum.z : B.Minimum.z};
    }
    static bool CameraCut(const RenderCameraSnapshot &A, const RenderCameraSnapshot &B) noexcept {
        const auto Delta = B.Position - A.Position;
        const auto LookLength = glm::length(A.LookDirection) * glm::length(B.LookDirection);
        return !std::isfinite(glm::dot(Delta, Delta)) || glm::dot(Delta, Delta) > 256.f ||
            !(LookLength > 1e-6f) || glm::dot(A.LookDirection, B.LookDirection) / LookLength < .5f ||
            std::abs(A.VerticalFieldOfView - B.VerticalFieldOfView) > 5.f ||
            A.NearPlane != B.NearPlane || A.FarPlane != B.FarPlane;
    }
    template<class T> static bool SameValues(const std::shared_ptr<const std::vector<T>> &A,
                                            const std::shared_ptr<const std::vector<T>> &B) {
        return A == B || (A && B && *A == *B) || ((!A || A->empty()) && (!B || B->empty()));
    }
    static bool SameEnvironment(const RenderEnvironmentState &A, const RenderEnvironmentState &B) {
        return A.AmbientColor == B.AmbientColor && A.SunDirection == B.SunDirection && A.SunColor == B.SunColor &&
            A.SunIntensity == B.SunIntensity && A.ExposureMultiplier == B.ExposureMultiplier &&
            A.EnvironmentColor == B.EnvironmentColor && A.Fog == B.Fog && A.Sky == B.Sky &&
            SameValues(A.LocalLights, B.LocalLights) && A.EnvironmentRotation == B.EnvironmentRotation &&
            A.IblIntensity == B.IblIntensity && A.ToneMapping == B.ToneMapping &&
            SameValues(A.ReflectionProbes, B.ReflectionProbes) && A.DirectionalShadows == B.DirectionalShadows &&
            A.PostProcessing == B.PostProcessing && A.Atmosphere == B.Atmosphere && A.Occlusion == B.Occlusion;
    }
    template<class T> static bool SameOwner(const std::weak_ptr<const T> &A, const std::weak_ptr<const T> &B) {
        return !A.owner_before(B) && !B.owner_before(A);
    }
    static bool SameDraw(const Record &A, const Record &B) {
        return A.Model == B.Model && A.Color == B.Color && A.Geometry == B.Geometry && A.Mesh == B.Mesh &&
            A.TopologyRevision == B.TopologyRevision && A.VertexRevision == B.VertexRevision &&
            A.PoseRevision == B.PoseRevision && A.PoseMode == B.PoseMode && A.PoseSource == B.PoseSource &&
            A.Skeleton == B.Skeleton && A.Material == B.Material && A.HasPrimitives == B.HasPrimitives &&
            A.HasBlend == B.HasBlend && A.CastShadow == B.CastShadow && A.AlwaysReject == B.AlwaysReject && A.UnknownBounds == B.UnknownBounds &&
            A.Bounds.Minimum == B.Bounds.Minimum && A.Bounds.Maximum == B.Bounds.Maximum &&
            (!B.HasPrimitives || SameOwner(A.Primitives, B.Primitives)) && (!B.HasBlend || SameOwner(A.Blend, B.Blend));
    }
    bool CaptureMaterial(const RenderProjection &Projection, const RenderMaterialState &M, bool &Overflow) {
        bool Stable = true;
        const std::array References{M.BaseColorTexture, M.NormalTexture, M.MetallicRoughnessTexture, M.EmissiveTexture, M.OcclusionTexture};
        for (const auto &Texture : References) if (Texture) {
            const auto Revision = Projection.GetTextureRevision(*Texture);
            const auto Old = PreviousTextures.find(*Texture);
            Stable &= Revision && Old != PreviousTextures.end() && Old->second == Revision;
            if (!CurrentTextures.contains(*Texture)) {
                if (CurrentTextures.size() == MaximumTextures) Overflow = true;
                else CurrentTextures.emplace(*Texture, Revision);
            }
        }
        return Stable;
    }
    void RejectAll() noexcept {
        std::ranges::fill(RejectionMask, 255);
        RejectedTiles = RejectionMask.size();
    }
    void Reject(const Record &Value) noexcept {
        if (Value.UnknownBounds || !Finite(Value.Model)) { RejectAll(); return; }
        const glm::mat4 Transform = UnjitteredViewProjection * Value.Model;
        std::array<glm::vec4, 8> Corners;
        bool AnyNear = false, AnyFar = false;
        for (unsigned C = 0; C < 8; ++C) {
            Corners[C] = Transform * glm::vec4(CornerPoint(Value.Bounds, C), 1.f);
            if (!Finite(Corners[C])) { RejectAll(); return; }
            AnyNear |= Corners[C].z >= 0.f;
            AnyFar |= Corners[C].z <= Corners[C].w;
        }
        if (!AnyNear || !AnyFar) return;
        glm::vec2 Minimum(std::numeric_limits<float>::infinity()), Maximum(-std::numeric_limits<float>::infinity());
        bool Included = false;
        const auto Include = [&](const glm::vec4 &Clip) {
            if (Clip.w <= 1e-6f || Clip.z < -1e-5f) return;
            const glm::vec2 Pixel((Clip.x / Clip.w * .5f + .5f) * StagedWidth,
                                 (.5f - Clip.y / Clip.w * .5f) * StagedHeight);
            if (!std::isfinite(Pixel.x) || !std::isfinite(Pixel.y)) return;
            Minimum = glm::min(Minimum, Pixel);
            Maximum = glm::max(Maximum, Pixel);
            Included = true;
        };
        for (const auto &Corner : Corners) Include(Corner);
        for (unsigned C = 0; C < 8; ++C) for (unsigned Axis = 0; Axis < 3; ++Axis) {
            const unsigned Next = C ^ (1u << Axis);
            if (C >= Next) continue;
            const auto &A = Corners[C], &B = Corners[Next];
            if ((A.z < 0) != (B.z < 0)) Include(A + (B - A) * (A.z / (A.z - B.z)));
        }
        if (!Included) { RejectAll(); return; }
        if (Maximum.x < 0 || Maximum.y < 0 || Minimum.x >= StagedWidth || Minimum.y >= StagedHeight) return;
        constexpr float Padding = 3.f; // Current jitter/filter footprint and tile-edge safety.
        const auto LowX = static_cast<std::uint32_t>(std::max(0.f, std::floor((Minimum.x - Padding) / TileSize)));
        const auto LowY = static_cast<std::uint32_t>(std::max(0.f, std::floor((Minimum.y - Padding) / TileSize)));
        const auto HighX = static_cast<std::uint32_t>(std::min(float(MaskWidth - 1), std::max(0.f, std::floor((Maximum.x + Padding) / TileSize))));
        const auto HighY = static_cast<std::uint32_t>(std::min(float(MaskHeight - 1), std::max(0.f, std::floor((Maximum.y + Padding) / TileSize))));
        for (auto Y = LowY; Y <= HighY && Y < MaskHeight; ++Y) for (auto X = LowX; X <= HighX && X < MaskWidth; ++X) {
            auto &Tile = RejectionMask[std::size_t(Y) * MaskWidth + X];
            if (!Tile) { Tile = 255; ++RejectedTiles; }
        }
    }
};
}
