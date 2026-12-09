#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include <set>

namespace gargantuan::terrain {
    struct VisualPublishedContent {
        std::uint64_t Epoch{},Generation{},SourceRevision{};
        bool operator==(const VisualPublishedContent&)const=default;
        bool Current(const VisualPublishedContent&Expected,bool PhysicalCurrent)const noexcept{
            return Epoch&&Generation&&*this==Expected&&PhysicalCurrent;
        }
    };
    // A publication replaces whole root cohorts. A root still preparing keeps
    // its actual old cohort; old tiles spanning several new roots couple those
    // roots. This is scheduling metadata, never a new source or air proof.
    struct VisualPublicationCover {
        std::set<VisualTileKey> Wanted,Retained,Blocked;
        // Preserve an exact selected current resource without overwriting the
        // one prepared variant for a different future neighborhood.
        template<class Current>
        void RetainPublished(const std::set<VisualTileKey>&Published,Current IsCurrent){
            for(const auto&K:Wanted)if(Published.contains(K)&&!Retained.contains(K)&&IsCurrent(K))Retained.insert(K);
        }
        bool Block(std::span<const VisualTileKey> Roots,VisualTileKey Key){
            bool Changed=false;
            for(const auto&R:Roots)if(R.Contains(Key)||Key.Contains(R))Changed=Blocked.insert(R).second||Changed;
            return Changed;
        }
        template<class Select>
        void Build(std::span<const VisualTileKey> Roots,const std::set<VisualTileKey>&Published,Select SelectRoot){
            std::vector<std::set<VisualTileKey>> Selected(Roots.size());
            for(std::size_t I=0;I<Roots.size();++I)if(!Blocked.contains(Roots[I])&&!SelectRoot(Roots[I],Selected[I]))Blocked.insert(Roots[I]);
            // A retained old tile cannot overlap a separately changing root.
            bool Changed;
            do{Changed=false;for(const auto&K:Published)if(std::ranges::any_of(Blocked,[&](auto R){return R.Contains(K)||K.Contains(R);}))Changed=Block(Roots,K)||Changed;}while(Changed);
            Wanted.clear();Retained.clear();
            for(std::size_t I=0;I<Roots.size();++I)if(!Blocked.contains(Roots[I]))Wanted.insert(Selected[I].begin(),Selected[I].end());
            for(const auto&K:Published)if(std::ranges::any_of(Blocked,[&](auto R){return R.Contains(K)||K.Contains(R);})){
                Wanted.insert(K);Retained.insert(K);
            }
        }
        // The future target has already closed hard incompatibilities. Missing
        // preparation holds actual old roots, without changing that target's
        // neighbor signatures. Rebuild a fresh future target next time; these
        // temporary holds never become persistent source/planning facts.
        template<class Select>
        void HoldUnprepared(std::span<const VisualTileKey> Roots,const std::set<VisualTileKey>&Published,
            std::span<const VisualTileKey> Missing,Select SelectRoot){
            for(const auto&Key:Missing)Block(Roots,Key);
            Build(Roots,Published,SelectRoot);
        }
    };
}
