#pragma once
#include "gargantuan/terrain/Surface.hpp"
#include <expected>

namespace gargantuan::terrain {
    // Private, process-local cold display storage. No raw geometry, decoded
    // material halo, Instance, or authoritative source is retained here.
    struct PackedVisualMesh {
        std::vector<std::uint8_t> Bytes;
    };

    // Actual Hybrid canonical tiles exceed the former 8192/24576 display
    // envelope. These bounded counts preserve their exact extracted surface;
    // whole-worker and renderer admission remain independently enforced.
    inline constexpr std::size_t MaximumPackedVisualMeshVertices=16384;
    inline constexpr std::size_t MaximumPackedVisualMeshIndices=49152;
    inline constexpr std::size_t MaximumPackedVisualMeshMaterials=35u*35u*35u;
    inline constexpr std::size_t MaximumPackedVisualMeshBytes=1024u+
        MaximumPackedVisualMeshVertices*34u+MaximumPackedVisualMeshIndices*4u+
        MaximumPackedVisualMeshMaterials*8u+256u*4u;
    inline constexpr std::size_t MaximumPackedTransitionVisualMeshBytes=MaximumPackedVisualMeshBytes+
        128u+MaximumTerrainMaterialTransitionViews*(64u+MaximumPackedVisualMeshMaterials*4u);
    // Conservative peak additional pack storage, including final immutable
    // output and control allowance; no trial buffers are allocated. The caller
    // separately charges its retained source mesh.
    inline constexpr std::size_t MaximumVisualMeshCodecPackWorkBytes=
        2u*MaximumPackedVisualMeshBytes+5u*MaximumPackedVisualMeshMaterials+65536u;
    // Transition packing additionally owns one bounded base-mesh copy, its
    // nested GVM2 output and the final GVM5+raw-view output. Canonical formats
    // and their byte ceilings remain unchanged.
    inline constexpr std::size_t MaximumTransitionVisualMeshCodecPackWorkBytes=MaximumVisualMeshCodecPackWorkBytes+
        MaximumPackedTransitionVisualMeshBytes+MaximumPackedVisualMeshVertices*sizeof(SurfaceVertex)+
        MaximumPackedVisualMeshIndices*4u+MaximumPackedVisualMeshMaterials*4u;
    [[nodiscard]] inline std::size_t GetVisualMeshCodecPackWorkBytes(const SurfaceMesh&Source){
        return Source.MaterialTransitions?MaximumTransitionVisualMeshCodecPackWorkBytes:MaximumVisualMeshCodecPackWorkBytes;
    }

    [[nodiscard]] std::expected<std::shared_ptr<const PackedVisualMesh>,SurfaceStatus>
        PackVisualMesh(const SurfaceMesh &Source,std::size_t ByteLimit,std::stop_token Stop={});
    [[nodiscard]] std::expected<std::shared_ptr<const SurfaceMesh>,SurfaceStatus>
        UnpackVisualMesh(const PackedVisualMesh &Source,std::stop_token Stop={});
    // Unique allocation charge; owners deduplicate shared PackedVisualMesh pins.
    [[nodiscard]] std::size_t GetPackedVisualMeshBytes(const PackedVisualMesh &Source);
    // Complete decode allocation/output ceiling, excludes the separately charged
    // packed input. Constant even for malformed input; decoding uses no full-size
    // temporary field/mesh buffers and performs bounded linear work.
    [[nodiscard]] std::size_t GetPackedVisualMeshDecodeWorkBytes(const PackedVisualMesh &Source);
}
