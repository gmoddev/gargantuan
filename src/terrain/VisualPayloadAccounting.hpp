#pragma once
#include "terrain/transitions/VisualTileFaces.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "terrain/VisualAccountingIdentity.hpp"

namespace gargantuan::terrain {
    // Short-lived Main-side accounting of an immutable retained object graph.
    // Signatures can outlive the tile record that originally owned a payload.
    struct VisualPayloadTotals {
        std::size_t GeometryBytes{},PayloadBytes{},FaceBytes{};
        [[nodiscard]]std::size_t GetFaceBytes()const{return FaceBytes;}
        [[nodiscard]]std::size_t Bytes()const{return GeometryBytes+PayloadBytes;}
        bool operator==(const VisualPayloadTotals&)const=default;
    };
    template<template<class>class IdentitySet>class BasicVisualPayloadAccounting {
        IdentitySet<const SurfaceMesh*> Meshes;
        IdentitySet<const VisualTileFaces*> Faces;
        IdentitySet<const SurfaceMaterialField*> MaterialFields;
        IdentitySet<const PackedVisualMesh*> PackedMeshes;
        IdentitySet<const ExteriorHeightPayload*> HeightPayloads;
    public:
        explicit BasicVisualPayloadAccounting(VisualAccountingScratch*Scratch=nullptr):
            Meshes(Scratch),Faces(Scratch),MaterialFields(Scratch),PackedMeshes(Scratch),HeightPayloads(Scratch){}
        std::size_t GeometryBytes{},PayloadBytes{};
        [[nodiscard]]VisualPayloadTotals Totals()const{return {GeometryBytes,PayloadBytes,GetFaceBytes()};}
        [[nodiscard]] std::size_t GetFaceBytes()const{return Faces.size()*sizeof(VisualTileFaces);}
        void Retain(const SurfaceMesh*Mesh) {
            if(Mesh&&Meshes.insert(Mesh).second){
                GeometryBytes+=sizeof(SurfaceMesh)+Mesh->Vertices.capacity()*sizeof(SurfaceVertex)+
                    Mesh->Indices.capacity()*sizeof(std::uint32_t)+Mesh->MaterialField.capacity()*sizeof(MaterialId);
                if(Mesh->SharedMaterialField&&MaterialFields.insert(Mesh->SharedMaterialField.get()).second)
                    GeometryBytes+=GetSharedSurfaceMaterialFieldBytes(*Mesh->SharedMaterialField);
                if(Mesh->MaterialTransitions){const auto&T=*Mesh->MaterialTransitions;
                    // Attachment metadata is conservatively charged per mesh;
                    // exact field buffers share the existing unique graph walk.
                    GeometryBytes+=sizeof(T)+2*sizeof(void*)+T.Views.capacity()*sizeof(SurfaceMaterialTransitionView);
                    for(const auto&V:T.Views)if(V.Field&&MaterialFields.insert(V.Field.get()).second)
                        GeometryBytes+=GetSharedSurfaceMaterialFieldBytes(*V.Field)+8*sizeof(void*);
                }
            }
        }
        void Retain(const std::shared_ptr<const SurfaceMesh>&Mesh) {Retain(Mesh.get());}
        void Retain(const std::shared_ptr<const VisualTileFaces>&Value) {
            if(Value&&Faces.insert(Value.get()).second)PayloadBytes+=sizeof(VisualTileFaces);
        }
        void Retain(const std::shared_ptr<const PackedVisualMesh>&Value){
            if(Value&&PackedMeshes.insert(Value.get()).second)GeometryBytes+=GetPackedVisualMeshBytes(*Value);
        }
        void Retain(const std::shared_ptr<const ExteriorHeightPayload>&Value){
            if(Value&&HeightPayloads.insert(Value.get()).second)PayloadBytes+=sizeof(ExteriorHeightPayload)+2*sizeof(void*);
        }
        void Retain(const VisualTileSurface&Value) {Retain(Value.Mesh);Retain(Value.Faces);}
        [[nodiscard]] std::size_t Bytes()const{return GeometryBytes+PayloadBytes;}
    };
    using VisualPayloadAccounting=BasicVisualPayloadAccounting<OrderedVisualAccountingSet>;
}
