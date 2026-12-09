#pragma once
#include "terrain/VisualCoverage.hpp"
#include "terrain/VisualOverrideFence.hpp"
#include "gargantuan/render/RenderPublication.hpp"
#include <array>
#include <memory>
#include <tuple>
#include <vector>

namespace gargantuan::terrain {
    enum class RegionalVisualReadKind:std::uint8_t{Height,Volume,Physical,VolumeAnchor,RawAnchor,FineAnchor};
    // Pointer values are diagnostic immutable-allocation identities only. The
    // enclosing record owns the original capture; they are never permits/IDs.
    struct RegionalVisualReadFact{
        RegionalVisualReadKind Kind{};VisualTileKey Key;std::uint64_t Generation{},Flags{};
        std::array<const void*,8>Identity{};
        RenderMeshIdentity Mesh;std::uint64_t Topology{},Vertices{};
        std::vector<VisualCoverageBox>Coverage;
        std::vector<std::tuple<unsigned,VisualTileKey,std::uint64_t>>Neighbors;
        bool operator==(const RegionalVisualReadFact&)const=default;
        std::size_t Bytes()const{return sizeof(*this)+Coverage.capacity()*sizeof(VisualCoverageBox)+Neighbors.capacity()*sizeof(decltype(Neighbors)::value_type);}
    };
    struct RegionalVisualReadMetadata{
        VisualTileKey Key;double YOrigin{};
        bool operator==(const RegionalVisualReadMetadata&)const=default;
    };
    struct RegionalVisualReads{
        // Two simultaneously live inventories fit one bounded metadata slice.
        static constexpr std::size_t MaximumBytes=512u*1024u;
        static constexpr std::size_t MaximumFacts=4096;
        std::shared_ptr<const void>Inputs;
        AssetContentId CanonicalBinding,VisualBinding;
        ExteriorHeightDefinition Definition;GridSpec Grid;
        std::uint64_t Epoch{},PolicyRevision{};bool Eligible{true};
        std::vector<RegionalVisualReadFact>Facts;
        std::vector<RegionalVisualReadMetadata>Metadata;
        std::vector<SampleBox>Domains; // owned separately; never borrow Local
        std::vector<VisualOverrideIdentity>Overrides;
        bool PhysicalContact{},RawWithoutFine{};
        std::size_t Bytes()const{
            std::size_t Total=sizeof(*this)+2*sizeof(void*)+Definition.Version.capacity()+Facts.capacity()*sizeof(RegionalVisualReadFact)+
                Metadata.capacity()*sizeof(RegionalVisualReadMetadata)+Domains.capacity()*sizeof(SampleBox)+
                Overrides.capacity()*sizeof(VisualOverrideIdentity);
            for(const auto&F:Facts)Total+=F.Bytes()-sizeof(F);
            return Total;
        }
        bool Bounded()const{return Facts.size()<=MaximumFacts&&Bytes()<=MaximumBytes;}
    };
    enum class RegionalVisualReadDifference:std::uint8_t{None,Unavailable,Context,Membership,Positive,Override,Anchor};
    // Fresh Facts use the ORIGINAL spatial predicates, independently extracted
    // from Main-owned live rows. This compares records, never calls the oracle.
    inline RegionalVisualReadDifference CompareRegionalVisualReads(const RegionalVisualReads&Before,const RegionalVisualReads&Now){
        if(!Before.Bounded()||!Now.Bounded())return RegionalVisualReadDifference::Unavailable;
        if(!Now.Eligible||Before.Epoch!=Now.Epoch||Before.PolicyRevision!=Now.PolicyRevision||
            Before.CanonicalBinding!=Now.CanonicalBinding||Before.VisualBinding!=Now.VisualBinding||
            Before.Definition!=Now.Definition||Before.Grid!=Now.Grid)return RegionalVisualReadDifference::Context;
        if(Before.PhysicalContact!=Now.PhysicalContact||Before.RawWithoutFine!=Now.RawWithoutFine)
            return RegionalVisualReadDifference::Anchor;
        // Original capture validates old nonnumeric metadata membership, while
        // a newly inserted irrelevant peer need not invalidate numeric reads.
        for(const auto&M:Before.Metadata)if(std::ranges::find(Now.Metadata,M)==Now.Metadata.end())
            return RegionalVisualReadDifference::Membership;
        if(Before.Facts.size()!=Now.Facts.size())return RegionalVisualReadDifference::Membership;
        for(std::size_t N=0;N<Before.Facts.size();++N){
            if(Before.Facts[N].Kind!=Now.Facts[N].Kind||Before.Facts[N].Key!=Now.Facts[N].Key)
                return RegionalVisualReadDifference::Membership;
            if(Before.Facts[N]!=Now.Facts[N])return RegionalVisualReadDifference::Positive;
        }
        if(Before.Overrides!=Now.Overrides)return RegionalVisualReadDifference::Override;
        return RegionalVisualReadDifference::None;
    }
}
