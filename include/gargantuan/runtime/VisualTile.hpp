#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>
#include <functional>
#include <glm/vec3.hpp>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

namespace gargantuan {
    enum class VisualTileKind : std::uint8_t { Volume=0, ExteriorHeight=1 };
    // Logical derived visual identity. Never a Field page, collision key,
    // ObjectId or persisted content identity. Source/lifetime/revision remain
    // part of its owning request, not this reusable coordinate value.
    struct VisualTileKey {
        std::int64_t X{}, Y{}, Z{};
        std::uint8_t Level{};
        VisualTileKind Kind{VisualTileKind::Volume};
        auto operator<=>(const VisualTileKey &) const = default;
        static constexpr std::uint8_t MaximumLevel = 6;
        static constexpr std::int64_t CoordinateLimit = (1LL << 20) - 1;
        [[nodiscard]] constexpr std::int64_t Stride() const noexcept { return 1LL << Level; }
        [[nodiscard]] constexpr std::int64_t Span() const noexcept { return 32 * Stride(); }
        [[nodiscard]] bool IsValid() const noexcept {
            if(Level>MaximumLevel||Kind>VisualTileKind::ExteriorHeight)return false;
            const auto Limit=CoordinateLimit/Span()+1;
            return X>=-Limit&&X<Limit&&Y>=-Limit&&Y<Limit&&Z>=-Limit&&Z<Limit;
        }
        [[nodiscard]] std::array<VisualTileKey,8> Children() const noexcept {
            std::array<VisualTileKey,8> Result{};
            if(!Level)return Result;
            for(unsigned I=0;I<8;++I)Result[I]={X*2+(I&1),Y*2+((I>>1)&1),Z*2+((I>>2)&1),std::uint8_t(Level-1)};
            return Result;
        }
        [[nodiscard]] glm::dvec3 Minimum(double Spacing)const noexcept{return glm::dvec3(X,Y,Z)*(Span()*Spacing);}
        [[nodiscard]] bool Contains(const VisualTileKey &Other)const noexcept {
            if(Kind!=Other.Kind||Level<Other.Level)return false;
            const auto Floor=[](std::int64_t A,std::int64_t B){return A/B-(A%B<0);};
            const auto Factor=1LL<<(Level-Other.Level);
            return X==Floor(Other.X,Factor)&&Y==Floor(Other.Y,Factor)&&Z==Floor(Other.Z,Factor);
        }
        [[nodiscard]] bool Touches(const VisualTileKey&Other)const noexcept{
            if(Kind!=Other.Kind)return false;
            const std::array A{X*Span(),Y*Span(),Z*Span()},B{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};
            bool Boundary=false;
            for(unsigned I=0;I<3;++I){if(A[I]+Span()<B[I]||B[I]+Other.Span()<A[I])return false;Boundary|=A[I]+Span()==B[I]||B[I]+Other.Span()==A[I];}
            return Boundary;
        }
    };

    struct VisualTilePlan {
        std::vector<VisualTileKey> Roots;
        std::vector<VisualTileKey> Leaves;
        // Zero-triangle derived representations, certified by completed native
        // extraction. These are compact coverage facts, never canonical air.
        std::vector<VisualTileKey> EmptyLeaves;
        std::vector<VisualTileKey> RequiredParents;
        bool CapacityLimited{};
        bool RequiredComplete{true};
        bool RefinementComplete{true};
    private:
        struct BuildNode {
            VisualTileKey Key;
            // At each coarser dyadic level a finer box can contact at most
            // two coordinates per axis. Historical parents use the same bins.
            std::array<std::uint16_t,8*VisualTileKey::MaximumLevel> Coarser{};
            std::uint8_t CoarserCount{};
            bool Live{true},Empty{},Required{},MandatorySeed{},Mandatory{},Forced{};
            double Score{};
        };
    public:
        // Temporary per-call ownership only. Predicates must describe immutable
        // facts for the duration of Build; they are not event callbacks.
        [[nodiscard]] static std::size_t GetMaximumBuildScratchBytes(std::size_t MaximumLeaves,
            std::size_t MaximumCertificates,bool HasCertifiedEmpty=true)noexcept{
            if(MaximumLeaves>1024||MaximumCertificates>2048)return std::numeric_limits<std::size_t>::max();
            const auto Leaves=MaximumLeaves+(HasCertifiedEmpty?MaximumCertificates:0);
            const auto Nodes=Leaves+Leaves/7+27;
            // Node storage, returned vectors while building, vector growth
            // overlap and bounded recursion/child staging metadata.
            return Nodes*sizeof(BuildNode)+4*Leaves*sizeof(VisualTileKey)+65536;
        }
        // Complete root coverage is established first. Refinement replaces one
        // parent with all eight children, never a sparse selection of patches.
        // A runtime keeps its ready parent until its complete child cohort is
        // admitted; plan construction itself grants no readiness.
        [[nodiscard]] static std::optional<VisualTilePlan> Build(glm::dvec3 Position,
            double Distance,double Spacing,std::size_t MaximumLeaves=192,
            std::span<const VisualTileKey> Refine={},std::span<const VisualTileKey> RequiredFine={},
            const std::function<bool(VisualTileKey,VisualTileKey)>&NeedsBalance={},
            const std::function<bool(VisualTileKey)>&CertifiedEmpty={},
            std::size_t MaximumOptionalSplits=std::numeric_limits<std::size_t>::max(),
            std::size_t MaximumRecords=256,std::size_t MaximumCertificates=512) {
            if(!std::isfinite(Position.x)||!std::isfinite(Position.y)||!std::isfinite(Position.z)||
                !std::isfinite(Distance)||Distance<32||Distance>4096||!std::isfinite(Spacing)||
                Spacing<.5||Spacing>2||MaximumLeaves<8||MaximumLeaves>1024||
                MaximumRecords<8||MaximumRecords>1536||MaximumCertificates<8||MaximumCertificates>2048)return {};
            if(RequiredFine.size()>3072||std::ranges::any_of(RequiredFine,[](const auto&K){return !K.IsValid()||K.Level!=0||K.Kind!=VisualTileKind::Volume;}))return {};
            std::uint8_t RootLevel=0;
            // A mandatory canonical collar should not spend its bounded leaf
            // budget refining large root volumes outside the requested view.
            // The tighter roots still cover the complete requested cube, with
            // at most27 roots, and retain whole child cohorts at every split.
            const auto RootDistance=RequiredFine.empty()?Distance*2:Distance;
            while(RootLevel<VisualTileKey::MaximumLevel&&32.0*(1LL<<RootLevel)*Spacing<RootDistance)++RootLevel;
            const auto Span=32.0*(1LL<<RootLevel)*Spacing;
            // At most27 root tiles cover the requested axis-aligned volume.
            const auto Low=glm::floor((Position-glm::dvec3(Distance))/Span);
            const auto High=glm::floor((Position+glm::dvec3(Distance))/Span);
            if(glm::any(glm::greaterThan(High-Low,glm::dvec3(2))))return {};
            VisualTilePlan Result;
            for(auto Z=Low.z;Z<=High.z;++Z)for(auto Y=Low.y;Y<=High.y;++Y)for(auto X=Low.x;X<=High.x;++X){
                if(std::abs(X)>VisualTileKey::CoordinateLimit||std::abs(Y)>VisualTileKey::CoordinateLimit||std::abs(Z)>VisualTileKey::CoordinateLimit)return {};
                VisualTileKey Key{std::int64_t(X),std::int64_t(Y),std::int64_t(Z),RootLevel};
                if(!Key.IsValid())return {};
                Result.Roots.push_back(Key);
            }
            if(Result.Roots.size()>MaximumLeaves)return {};
            const auto Empty=[&](VisualTileKey K){return CertifiedEmpty&&CertifiedEmpty(K);};
            const auto MakeNode=[&](VisualTileKey Key){BuildNode Node;Node.Key=Key;Node.Empty=Empty(Key);
                Node.MandatorySeed=Key.Level&&std::ranges::any_of(RequiredFine,[&](const auto&F){return Key.Contains(F);});
                Node.Required=std::ranges::any_of(Refine,[&](const auto&F){return Key.Contains(F)||(Key.Level>F.Level&&Key.Touches(F));});
                const auto TileSpan=Key.Span()*Spacing;
                const auto Delta=glm::max(glm::abs(Position-(Key.Minimum(Spacing)+glm::dvec3(TileSpan*.5)))-glm::dvec3(TileSpan*.5),glm::dvec3(0));
                Node.Score=glm::length(Delta)/TileSpan;return Node;};
            const auto MaximumLeafCount=MaximumLeaves+(CertifiedEmpty?MaximumCertificates:0);
            const auto MaximumNodes=Result.Roots.size()+8*((MaximumLeafCount-Result.Roots.size())/7);
            std::vector<BuildNode> Nodes;Nodes.reserve(MaximumNodes);
            std::array<std::size_t,2>Counts{};
            for(const auto&Key:Result.Roots){Nodes.push_back(MakeNode(Key));++Counts[Nodes.back().Empty];}
            auto Records=Counts[0];
            std::size_t OptionalSplits{};
            for(;;){
                for(auto&Node:Nodes){Node.Mandatory=false;Node.Forced=false;}
                const auto Mark=[&](auto&&Self,std::size_t I,bool Forced)->void{
                    auto&Node=Nodes[I];auto&Marked=Forced?Node.Forced:Node.Mandatory;if(Marked)return;Marked=true;
                    for(unsigned J=0;J<Node.CoarserCount;++J)if(Nodes[Node.Coarser[J]].Live)Self(Self,Node.Coarser[J],Forced);
                };
                for(std::size_t I=0;I<Nodes.size();++I)if(Nodes[I].Live){
                    if(Nodes[I].MandatorySeed)Mark(Mark,I,false);
                    if(Nodes[I].Key.Level&&Nodes[I].Required)Mark(Mark,I,true);
                }
                std::optional<std::size_t> Selected;double Best=std::numeric_limits<double>::infinity();
                for(std::size_t I=0;I<Nodes.size();++I){
                    const auto&Node=Nodes[I];const auto&Key=Node.Key;if(!Node.Live||!Key.Level)continue;
                    bool Blocked=false;for(unsigned J=0;J<Node.CoarserCount;++J)if(Nodes[Node.Coarser[J]].Live){Blocked=true;break;}
                    const bool Required=Node.Required||Node.Forced;
                    if(Blocked||(!Node.Mandatory&&!Required&&OptionalSplits==MaximumOptionalSplits))continue;
                    if(Node.Empty&&!Node.Mandatory&&!Required)continue;
                    const auto Score=Node.Mandatory?-2000.0-Key.Level:Required?-1000.0-Key.Level:Node.Score;
                    if(Score<1.5&&(Score<Best||(Score==Best&&(!Selected||Key<Nodes[*Selected].Key)))){Selected=I;Best=Score;}
                }
                if(!Selected)break;
                const auto&Parent=Nodes[*Selected];const auto Children=Parent.Key.Children();
                std::array<BuildNode,8>NewNodes;auto Cost=Counts;--Cost[Parent.Empty];auto NextRecords=Records+Parent.Empty;
                for(unsigned I=0;I<Children.size();++I){NewNodes[I]=MakeNode(Children[I]);++Cost[NewNodes[I].Empty];NextRecords+=!NewNodes[I].Empty;}
                if(Cost[0]>MaximumLeaves||Cost[1]>MaximumCertificates||(CertifiedEmpty&&(NextRecords>MaximumRecords||NextRecords+Cost[1]>MaximumCertificates))){Result.CapacityLimited=true;break;}
                Records=NextRecords;Counts=Cost;
                if(!Parent.Mandatory&&!Parent.Required&&!Parent.Forced)++OptionalSplits;
                if(Parent.Mandatory||Parent.Forced)Result.RequiredParents.push_back(Parent.Key);
                Nodes[*Selected].Live=false;
                if(Nodes.size()+8>MaximumNodes)return {};
                for(const auto&Child:NewNodes){
                    const auto I=Nodes.size();Nodes.push_back(Child);
                    for(std::size_t J=0;J<I;++J)if(Nodes[J].Live&&Nodes[J].Key.Level!=Child.Key.Level){
                        const auto Fine=Nodes[J].Key.Level<Child.Key.Level?J:I,Coarse=Fine==I?J:I;
                        if(!Nodes[Fine].Key.Touches(Nodes[Coarse].Key)||
                            (NeedsBalance&&!NeedsBalance(Nodes[Fine].Key,Nodes[Coarse].Key)))continue;
                        auto&Node=Nodes[Fine];if(Node.CoarserCount==Node.Coarser.size())return {};
                        Node.Coarser[Node.CoarserCount++]=std::uint16_t(Coarse);
                    }
                }
            }
            Result.Leaves.reserve(Counts[0]+Counts[1]);for(const auto&Node:Nodes)if(Node.Live)Result.Leaves.push_back(Node.Key);
            for(const auto&F:RequiredFine)if(std::ranges::any_of(Result.Roots,[&](const auto&R){return R.Contains(F);})&&
                std::ranges::none_of(Result.Leaves,[&](const auto&K){return K==F;}))Result.RequiredComplete=false;
            for(const auto&F:Refine)if(F.Level&&std::ranges::any_of(Result.Roots,[&](const auto&R){return R.Contains(F);})&&
                std::ranges::any_of(Result.Leaves,[&](const auto&K){return K.Contains(F);}))Result.RefinementComplete=false;
            for(const auto&K:Result.Leaves)if(Empty(K))Result.EmptyLeaves.push_back(K);
            std::erase_if(Result.Leaves,Empty);
            std::ranges::sort(Result.EmptyLeaves);
            std::ranges::sort(Result.Roots);std::ranges::sort(Result.Leaves);
            return Result;
        }
    };
}
