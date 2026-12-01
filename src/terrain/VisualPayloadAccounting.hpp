#pragma once
#include "terrain/transitions/VisualTileFaces.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include <set>

namespace gargantuan::terrain {
    // Short-lived Main-side accounting of an immutable retained object graph.
    // Signatures can outlive the tile record that originally owned a payload.
    class VisualPayloadAccounting {
        std::set<const SurfaceMesh*> Meshes;
        std::set<const VisualTileFaces*> Faces;
        std::set<const SurfaceMaterialField*> MaterialFields;
        std::set<const PackedVisualMesh*> PackedMeshes;
    public:
        std::size_t GeometryBytes{},PayloadBytes{};
        [[nodiscard]] std::size_t GetFaceBytes()const{return Faces.size()*sizeof(VisualTileFaces);}
        void Retain(const std::shared_ptr<const SurfaceMesh>&Mesh) {
            if(Mesh&&Meshes.insert(Mesh.get()).second){
                GeometryBytes+=sizeof(SurfaceMesh)+Mesh->Vertices.capacity()*sizeof(SurfaceVertex)+
                    Mesh->Indices.capacity()*sizeof(std::uint32_t)+Mesh->MaterialField.capacity()*sizeof(MaterialId);
                if(Mesh->SharedMaterialField&&MaterialFields.insert(Mesh->SharedMaterialField.get()).second)
                    GeometryBytes+=GetSharedSurfaceMaterialFieldBytes(*Mesh->SharedMaterialField);
            }
        }
        void Retain(const std::shared_ptr<const VisualTileFaces>&Value) {
            if(Value&&Faces.insert(Value.get()).second)PayloadBytes+=sizeof(VisualTileFaces);
        }
        void Retain(const std::shared_ptr<const PackedVisualMesh>&Value){
            if(Value&&PackedMeshes.insert(Value.get()).second)GeometryBytes+=GetPackedVisualMeshBytes(*Value);
        }
        void Retain(const VisualTileSurface&Value) {Retain(Value.Mesh);Retain(Value.Faces);}
        [[nodiscard]] std::size_t Bytes()const{return GeometryBytes+PayloadBytes;}
    };
}
