#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/terrain/Types.hpp"
#include "terrain/RegionalVisualSelection.hpp"
#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cmath>
#include <glm/geometric.hpp>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace gargantuan::terrain {
    // Scheduling cursor only: no readiness or currentness facts survive a
    // decision. Every visited key is reevaluated against the caller's live
    // immutable query. Erasure/insertion is handled by upper_bound and wrap.
    template<class Keys,class Visit>
    std::size_t VisitSourceVisualBatchCandidates(const Keys&Values,std::optional<VisualTileKey>&Cursor,
        std::size_t Maximum,Visit&&Value){
        const auto Limit=std::min(Maximum,Values.size());if(!Limit)return 0;
        auto At=Cursor?Values.upper_bound(*Cursor):Values.begin();std::size_t Visited{};
        for(;Visited<Limit;){
            if(At==Values.end())At=Values.begin();const auto Key=*At++;Cursor=Key;++Visited;
            if(!Value(Key))break;
        }
        return Visited;
    }
    inline bool SourceVisualHeightTouches(VisualTileKey A,VisualTileKey B){
        const auto X=A.Span(),Y=B.Span();
        return A.X*X<=(B.X+1)*Y&&B.X*Y<=(A.X+1)*X&&A.Z*X<=(B.Z+1)*Y&&B.Z*Y<=(A.Z+1)*X;
    }
    inline constexpr std::size_t MaximumSourceVisualQueryHeights=2048;
    struct SourceVisualHeightContactVisits{bool Indexed{};std::size_t MembershipProbes{},Pairs{};};
    // One unordered pair per exact closed-XZ contact, including corners. At
    // each occupied equal/coarser level a dyadic square can meet only the3x3
    // cells around its floor-divided origin. Visit unequal pairs from the fine
    // side, and normalize BOTH endpoints to the original full-key ordering.
    // Chart/membership failure uses the original exhaustive predicate instead.
    template<class Keys,class MakeKey,class Visit>
    SourceVisualHeightContactVisits VisitSourceVisualHeightContacts(const Keys&Values,MakeKey&&Make,Visit&&Pair,bool AllowIndexed=true){
        SourceVisualHeightContactVisits Result;Result.Indexed=AllowIndexed&&Values.size()<=MaximumSourceVisualQueryHeights;
        unsigned Levels{};
        if(Result.Indexed)for(const auto&K:Values){
            if(!K.IsValid()||K.Kind!=VisualTileKind::ExteriorHeight||K!=Make(K.X,K.Z,K.Level)){Result.Indexed=false;break;}
            Levels|=1u<<K.Level;
        }
        if(!Result.Indexed){for(const auto&A:Values)for(const auto&B:Values)if(A<B&&SourceVisualHeightTouches(A,B)){++Result.Pairs;Pair(A,B);}return Result;}
        for(const auto&K:Values)for(unsigned L=K.Level;L<=VisualTileKey::MaximumLevel;++L){
            if(!(Levels&(1u<<L)))continue;
            const auto F=std::int64_t(1)<<unsigned(L-K.Level);
            const auto Floor=[&](std::int64_t V){return V/F-(V%F<0);};
            const auto X=Floor(K.X),Z=Floor(K.Z);
            for(auto DX:{-1,0,1})for(auto DZ:{-1,0,1}){
                const auto Other=Make(X+DX,Z+DZ,std::uint8_t(L));
                if(!Other.IsValid()||Other==K||(L==K.Level&&Other<K))continue;
                ++Result.MembershipProbes;
                if(!Values.contains(Other)||!SourceVisualHeightTouches(K,Other))continue;
                ++Result.Pairs;if(K<Other)Pair(K,Other);else Pair(Other,K);
            }
        }
        return Result;
    }
    // Borrowed only during one immutable Main query. Prefix maxima preserve
    // exact closed-XZ candidates even for unequal/overlapping domain boxes.
    // The caller still evaluates its ORIGINAL complete predicate per candidate.
    struct SourceVisualQueryDomains {
        static constexpr std::size_t MaximumDomains=1024;
        struct Entry{std::int64_t Maximum{};std::uint16_t Index{};};
        std::array<std::array<Entry,MaximumDomains>,2>Axes{};
        std::span<const SampleBox>Source;bool Indexed{};
        void Capture(std::span<const SampleBox>Domains){
            Source=Domains;Indexed=Domains.size()<=MaximumDomains;if(!Indexed)return;
            for(unsigned Axis=0;Axis<2;++Axis){auto Range=std::span(Axes[Axis]).first(Domains.size());
                for(std::size_t N=0;N<Range.size();++N)Range[N].Index=std::uint16_t(N);
                const auto Minimum=[&](const Entry&E){return Axis?Domains[E.Index].Min.Z:Domains[E.Index].Min.X;};
                std::ranges::sort(Range,[&](const Entry&A,const Entry&B){const auto X=Minimum(A),Y=Minimum(B);return X<Y||(X==Y&&A.Index<B.Index);});
                auto Maximum=std::numeric_limits<std::int64_t>::min();
                for(auto&E:Range){Maximum=std::max(Maximum,Axis?Domains[E.Index].MaxExclusive.Z:Domains[E.Index].MaxExclusive.X);E.Maximum=Maximum;}
            }
        }
        template<class Evaluate>bool Any(std::span<const SampleBox>Domains,std::array<double,2>Low,std::array<double,2>High,double Spacing,double Pad,Evaluate&&Value)const{
            if(!Indexed||Source.data()!=Domains.data()||Source.size()!=Domains.size()||!std::isfinite(Spacing)||Spacing<=0||
                !std::isfinite(Pad)||Pad<0||!std::isfinite(Low[0])||!std::isfinite(Low[1])||!std::isfinite(High[0])||!std::isfinite(High[1])||
                Low[0]>High[0]||Low[1]>High[1])return std::ranges::any_of(Domains,Value);
            std::array<std::pair<std::size_t,std::size_t>,2>Windows;
            for(unsigned Axis=0;Axis<2;++Axis){const auto Range=std::span(Axes[Axis]).first(Domains.size());
                // Keep the exact original floating operation order: never
                // replace Low<=Max*Spacing+Pad with Low-Pad<=Max*Spacing.
                const auto Begin=std::ranges::lower_bound(Range,Low[Axis],{},[&](const Entry&E){return E.Maximum*Spacing+Pad;});
                const auto End=std::ranges::upper_bound(Range,High[Axis]+Pad,{},[&](const Entry&E){return (Axis?Domains[E.Index].Min.Z:Domains[E.Index].Min.X)*Spacing;});
                Windows[Axis]={std::size_t(Begin-Range.begin()),std::size_t(End-Range.begin())};
            }
            const auto Count=[](auto W){return W.second>W.first?W.second-W.first:0;};
            const unsigned Axis=Count(Windows[0])<=Count(Windows[1])?0:1;const auto W=Windows[Axis];
            for(auto N=W.first;N<W.second;++N)if(Value(Domains[Axes[Axis][N].Index]))return true;
            return false;
        }
    };
    // Same nonphysical volume/domain predicate used by hierarchy capture and
    // synchronous membership invalidation. The optional index only narrows
    // candidate domains; floating operation order and full-Y intersection stay
    // identical to the exhaustive path.
    inline bool SourceExteriorVolumeDomainPotential(VisualTileKey Target,VisualTileKey Volume,GridSpec Grid,
        std::span<const SampleBox>Domains,const SourceVisualQueryDomains*Index=nullptr){
        const auto Spacing=Grid.GetSpacing();const auto A=Target.Minimum(Spacing);const auto W=Target.Span()*Spacing;
        const auto Pad=.25*Volume.Stride()*Spacing+128*std::numeric_limits<float>::epsilon()*(1+glm::length(glm::abs(A))+W);
        const auto Potential=[&](const auto&D){
            return GetExteriorVolumeIntersection(Volume,D)>0&&A.x<=D.MaxExclusive.X*Spacing+Pad&&D.Min.X*Spacing<=A.x+W+Pad&&
                A.z<=D.MaxExclusive.Z*Spacing+Pad&&D.Min.Z*Spacing<=A.z+W+Pad;};
        return Index?Index->Any(Domains,{A.x,A.z},{A.x+W,A.z+W},Spacing,Pad,Potential):std::ranges::any_of(Domains,Potential);
    }
    using SourceNumericMembershipIndices=std::array<SourceVisualQueryDomains,3>;
    inline constexpr std::size_t SourceNumericMembershipIndexBytes=sizeof(SourceNumericMembershipIndices);
    template<class CutMap>bool SourceNumericVolumeMembershipAffects(VisualTileKey Target,GridSpec Grid,
        const ExteriorVolumePlan*Before,const CutMap&BeforeCuts,const ExteriorVolumePlan&Next,const CutMap&NextCuts,
        std::span<const SampleBox>Changed,const SourceNumericMembershipIndices*Indices=nullptr){
        const ExteriorHeightKey H{Target.X,Target.Z,Target.Level};
        const auto Index=[&](unsigned N)->const SourceVisualQueryDomains*{return Indices?&(*Indices)[N]:nullptr;};
        const auto Touch=[&](VisualTileKey K,std::span<const SampleBox>Domains,unsigned N){
            return (!K.Level&&ExteriorHeightCoreContact(H,{K.X,K.Z,0}))||
                SourceExteriorVolumeDomainPotential(Target,K,Grid,Domains,Index(N));};
        if(Before)for(const auto&K:Before->Leaves){
            if(!NextCuts.contains(K)&&Touch(K,Before->Domains,0))return true;
            if(!Changed.empty()&&SourceExteriorVolumeDomainPotential(Target,K,Grid,Changed,Index(2)))return true;}
        for(const auto&K:Next.Leaves){
            if(!BeforeCuts.contains(K)&&Touch(K,Next.Domains,1))return true;
            if(!Changed.empty()&&SourceExteriorVolumeDomainPotential(Target,K,Grid,Changed,Index(2)))return true;}
        return false;
    }
    enum class SourceVisualQueryFact:std::uint8_t{Plan,Compatible,Height,Volume,FrontierRetainedHeight,FrontierRetainedVolume,VolumeNeighbors,PreparedInputs};
    static_assert(unsigned(SourceVisualQueryFact::PreparedInputs)<8,"two bits per fact must fit the fixed sixteen-bit entry");
    // ONE synchronous Main read-decision scope, discarded before any input
    // graph mutation. No callbacks/yields may install source/render state in
    // that scope. Contains no pins and never survives to another frame/query.
    struct SourceVisualQuery {
        // Actual retained geometry is a separate role from a desired ready
        // target. Neither role may authorize the other within this decision.
        struct Entry{VisualTileKey Key;std::uint16_t Facts{};std::uint16_t HeightRow{UINT16_MAX};};
        // Balanced leaves need at most12 closed-contact peers. Overflow does
        // not truncate a proof: only that row falls back to the exact scan.
        struct HeightContactRow{std::array<std::uint16_t,12>Peers{};std::uint8_t Count{};bool Complete{true};};
        static constexpr std::size_t MaximumRecords=4096;
        static_assert(MaximumRecords<UINT16_MAX&&MaximumSourceVisualQueryHeights<UINT16_MAX);
        std::array<Entry,MaximumRecords>Entries{};std::size_t Count{};
        std::bitset<MaximumRecords>OutsideDemandKnown,OutsideDemandValue;
        // Same immutable read-decision only. Empty is distinct from Unknown;
        // no geometry pins or authority survive Capture/graph mutation.
        struct VolumeSupportBounds{
            bool Captured{},Known{true},Empty{true};std::array<double,2>Minimum{},Maximum{};
        }VolumeSupport;
        ExteriorHeightReadUnion RetirementHeightReads;bool RetirementHeightReadsCaptured{};
        SourcePhysicalDemandEnvelope PhysicalAnchorEnvelope;
        const void*PhysicalAnchorRaw{},*PhysicalAnchorFine{};bool PhysicalAnchorsCaptured{};
        template<class Snapshot>bool PhysicalAnchorsDisjoint(const Snapshot&Raw,const Snapshot&Fine,ExteriorHeightKey Target){
            if(!PhysicalAnchorsCaptured||PhysicalAnchorRaw!=Raw.get()||PhysicalAnchorFine!=Fine.get()){
                PhysicalAnchorEnvelope.Begin();
                for(const auto&State:{Raw,Fine})if(State)for(const auto&[K,C]:State->Chunks)PhysicalAnchorEnvelope.Include(K);
                PhysicalAnchorRaw=Raw.get();PhysicalAnchorFine=Fine.get();PhysicalAnchorsCaptured=true;
            }
            // Complete closed XZ cores, ALL Y. A contact/unknown result still
            // runs the original per-chunk check. Snapshot identity is borrowed
            // solely within this immutable query, never retained as authority.
            return !PhysicalAnchorEnvelope.Contacts(Target);
        }
        SourceVisualQueryDomains Domains;
        std::array<HeightContactRow,MaximumSourceVisualQueryHeights>HeightRows{};
        bool HeightContactsCaptured{},HeightContactsIndexed{},HeightReadChartKnown{};unsigned HeightReadLevels{};
        // One immutable query only. Domain-to-leaf bitsets accelerate negative
        // membership discovery; original exact predicates still inspect every
        // conservative candidate. No source/readiness/currentness fact is kept.
        static constexpr std::size_t MaximumVolumeIndexBytes=SourceVisualQueryDomains::MaximumDomains*
            ((MaximumRecords+63)/64)*sizeof(std::uint64_t);
        std::unique_ptr<std::uint64_t[]>VolumeDomainMasks;std::size_t VolumeMaskCapacity{};
        std::span<const VisualTileKey>VolumeKeys;
        std::span<const VisualTileKey>AnchorKeys;bool AnchorKeysChecked{},AnchorKeysKnown{};
        std::span<const SampleBox>VolumeDomains;
        std::size_t VolumeWords{};std::uint64_t VolumeMaximumStride{};bool VolumeKeysCaptured{},VolumeIndexBuilt{};
        struct HeightMembershipWitness{const void*Identity{};bool Current{};};
        std::array<HeightMembershipWitness,8>HeightMembership{};std::size_t HeightMembershipCount{};
        template<class Evaluate>bool CheckHeightMembership(const void*Identity,Evaluate&&Value){
            if(!Identity||!Count)return Value();
            for(std::size_t N=0;N<HeightMembershipCount;++N)if(HeightMembership[N].Identity==Identity)return HeightMembership[N].Current;
            const bool Result=Value();
            if(HeightMembershipCount<HeightMembership.size())HeightMembership[HeightMembershipCount++]={Identity,Result};
            return Result;
        }
        template<class Range>void Capture(const Range&Tiles){
            Count=0;Domains.Indexed=false;Domains.Source={};HeightContactsCaptured=false;HeightContactsIndexed=false;HeightReadChartKnown=false;HeightReadLevels=0;OutsideDemandKnown.reset();OutsideDemandValue.reset();VolumeSupport={};
            RetirementHeightReads={};RetirementHeightReadsCaptured=false;
            PhysicalAnchorEnvelope.Reset();PhysicalAnchorRaw=PhysicalAnchorFine=nullptr;PhysicalAnchorsCaptured=false;
            VolumeKeysCaptured=false;VolumeIndexBuilt=false;VolumeKeys={};VolumeDomains={};VolumeWords=0;VolumeMaximumStride=0;
            AnchorKeys={};AnchorKeysChecked=false;AnchorKeysKnown=false;
            HeightMembershipCount=0;
            for(const auto&[K,T]:Tiles){if(Count==Entries.size()){Count=0;return;}Entries[Count++]={K,{}};}
        }
        bool CaptureVolumeKeys(std::span<const VisualTileKey>Keys,std::span<const SampleBox>Boxes){
            if(VolumeKeysCaptured&&VolumeKeys.data()==Keys.data()&&VolumeKeys.size()==Keys.size()&&
                VolumeDomains.data()==Boxes.data()&&VolumeDomains.size()==Boxes.size())return true;
            VolumeKeysCaptured=false;VolumeIndexBuilt=false;VolumeMaximumStride=0;
            if(Keys.size()>MaximumRecords||Boxes.size()>SourceVisualQueryDomains::MaximumDomains)return false;
            for(const auto&K:Keys){if(!K.IsValid()||K.Kind!=VisualTileKind::Volume)return false;
                VolumeMaximumStride=std::max(VolumeMaximumStride,std::uint64_t(K.Stride()));}
            VolumeKeys=Keys;VolumeDomains=Boxes;VolumeKeysCaptured=true;return true;
        }
        bool CaptureVolumeDomains(std::span<const VisualTileKey>Keys,std::span<const SampleBox>Boxes){
            if(!CaptureVolumeKeys(Keys,Boxes))return false;
            if(VolumeIndexBuilt)return true;
            VolumeWords=(Keys.size()+63)/64;
            const auto Required=Boxes.size()*VolumeWords;
            if(Required>VolumeMaskCapacity){
                // Release old data BEFORE larger allocation: no hidden growth
                // coexistence above the explicit per-query payload ceiling.
                VolumeDomainMasks.reset();VolumeMaskCapacity=0;
                try{VolumeDomainMasks=std::make_unique<std::uint64_t[]>(Required);VolumeMaskCapacity=Required;}
                catch(const std::bad_alloc&){return false;}
            }else if(Required)std::fill_n(VolumeDomainMasks.get(),Required,0);
            trace::Scope IndexTrace("SourceExteriorVolumeIndexBuild",Keys.size(),Boxes.size(),0,0,0,VolumeMaskCapacity*sizeof(std::uint64_t));
            // Reuse this query's geometry-only sorted prefix maxima. A box
            // intersecting K must have Max>Low and Min<High on BOTH XZ axes.
            // Choose the narrower conservative window, then retain the exact
            // original 3D integer intersection, including every Y slab. This
            // avoids rebuilding a dense Domains*Leaves relation every decision.
            if(!Domains.Indexed||Domains.Source.data()!=Boxes.data()||Domains.Source.size()!=Boxes.size())Domains.Capture(Boxes);
            std::size_t Checks{};
            for(std::size_t N=0;N<Keys.size();++N){const auto&K=Keys[N];const auto Span=K.Span();
                const std::array Low{K.X*Span,K.Z*Span},High{(K.X+1)*Span,(K.Z+1)*Span};
                std::array<std::pair<std::size_t,std::size_t>,2>Windows;
                for(unsigned Axis=0;Axis<2;++Axis){const auto Range=std::span(Domains.Axes[Axis]).first(Boxes.size());
                    const auto Begin=std::ranges::upper_bound(Range,Low[Axis],{},&SourceVisualQueryDomains::Entry::Maximum);
                    const auto End=std::ranges::lower_bound(Range,High[Axis],{},[&](const auto&E){return Axis?Boxes[E.Index].Min.Z:Boxes[E.Index].Min.X;});
                    Windows[Axis]={std::size_t(Begin-Range.begin()),std::size_t(End-Range.begin())};
                }
                const auto Count=[](auto W){return W.second>W.first?W.second-W.first:0;};
                const auto Axis=Count(Windows[0])<=Count(Windows[1])?0u:1u;const auto W=Windows[Axis];
                for(auto At=W.first;At<W.second;++At){const auto D=Domains.Axes[Axis][At].Index;++Checks;
                    if(GetExteriorVolumeIntersection(K,Boxes[D]))VolumeDomainMasks[D*VolumeWords+N/64]|=std::uint64_t(1)<<(N%64);
                }
            }
            trace::Event("SourceExteriorVolumeIndexProbes",Keys.size(),Boxes.size(),0,0,0,Checks);
            VolumeKeys=Keys;VolumeDomains=Boxes;VolumeIndexBuilt=true;return true;
        }
        std::optional<bool>HasVolumeAnchor(std::span<const VisualTileKey>Keys,ExteriorHeightKey Target){
            if(!Target.IsValid())return {};
            if(!AnchorKeysChecked||AnchorKeys.data()!=Keys.data()||AnchorKeys.size()!=Keys.size()){
                AnchorKeys=Keys;AnchorKeysChecked=true;
                AnchorKeysKnown=Keys.size()<=MaximumRecords&&std::ranges::is_sorted(Keys)&&
                    std::ranges::all_of(Keys,[](auto K){return K.IsValid()&&K.Kind==VisualTileKind::Volume;});
            }
            if(!AnchorKeysKnown)return {};
            // Exact closed XZ contact, independent of Y or payload readiness.
            // The original forest is full-key ordered, hence X ordered even
            // across levels. Inspect every L0 in the necessary X interval.
            const auto LowX=Target.X*Target.Stride()-1,HighX=(Target.X+1)*Target.Stride();
            const auto LowZ=Target.Z*Target.Stride()-1,HighZ=(Target.Z+1)*Target.Stride();
            const auto Begin=std::ranges::lower_bound(Keys,LowX,{},&VisualTileKey::X);
            const auto End=std::ranges::upper_bound(Keys,HighX,{},&VisualTileKey::X);
            for(auto At=Begin;At!=End;++At)if(!At->Level&&At->Z>=LowZ&&At->Z<=HighZ)return true;
            return false;
        }
        template<class Evaluate>std::optional<bool>AllVolumeCandidates(std::span<const VisualTileKey>Keys,std::span<const SampleBox>Boxes,
            std::array<double,2>Low,std::array<double,2>High,double Spacing,double RoundPadding,Evaluate&&Value){
            if(!std::isfinite(Spacing)||Spacing<=0||!std::isfinite(RoundPadding)||RoundPadding<0||
                !std::isfinite(Low[0])||!std::isfinite(Low[1])||!std::isfinite(High[0])||!std::isfinite(High[1])||
                Low[0]>High[0]||Low[1]>High[1]||!CaptureVolumeKeys(Keys,Boxes))return {};
            // Monotone maximum of the ORIGINAL per-leaf padding. This can
            // overselect, never omit a candidate; Value still tests exact Pad.
            const auto Pad=.25*VolumeMaximumStride*Spacing+RoundPadding;
            if(!std::isfinite(Pad))return {};
            if(!Domains.Indexed||Domains.Source.data()!=Boxes.data()||Domains.Source.size()!=Boxes.size())Domains.Capture(Boxes);
            // The ORIGINAL mask union is empty if no full-Y domain meets
            // this conservative padded XZ window. Prove that with the exact
            // existing prefix index before allocating/building the leaf mask
            // relation or scanning every domain for every height. Validate the
            // complete key chart first; unknown input still uses the caller's
            // original exhaustive fallback. No fact survives this query.
            if(!Domains.Any(Boxes,Low,High,Spacing,Pad,[&](const auto&B){return
                Low[0]<=B.MaxExclusive.X*Spacing+Pad&&B.Min.X*Spacing<=High[0]+Pad&&
                Low[1]<=B.MaxExclusive.Z*Spacing+Pad&&B.Min.Z*Spacing<=High[1]+Pad;}))return true;
            if(!CaptureVolumeDomains(Keys,Boxes))return {};
            std::array<std::uint64_t,(MaximumRecords+63)/64>Mask{};
            for(std::size_t D=0;D<Boxes.size();++D){const auto&B=Boxes[D];
                if(!(Low[0]<=B.MaxExclusive.X*Spacing+Pad&&B.Min.X*Spacing<=High[0]+Pad&&
                    Low[1]<=B.MaxExclusive.Z*Spacing+Pad&&B.Min.Z*Spacing<=High[1]+Pad))continue;
                for(std::size_t W=0;W<VolumeWords;++W)Mask[W]|=VolumeDomainMasks[D*VolumeWords+W];
            }
            // Original leaf-vector order preserves the first diagnostic failure.
            for(std::size_t W=0;W<VolumeWords;++W){auto Bits=Mask[W];while(Bits){const auto N=W*64+std::countr_zero(Bits);
                if(!Value(Keys[N]))return false;Bits&=Bits-1;}}
            return true;
        }
        Entry*Find(VisualTileKey Key){
            const auto Range=std::span(Entries).first(Count);
            const auto At=std::ranges::lower_bound(Range,Key,{},&Entry::Key);
            return At==Range.end()||At->Key!=Key?nullptr:&*At;
        }
        template<class Evaluate>bool OutsideDemand(VisualTileKey Key,Evaluate&&Value){
            const auto*At=Find(Key);if(!At)return Value(); // exact uncached fallback, never a truncated cache proof
            const auto Index=std::size_t(At-Entries.data());
            if(OutsideDemandKnown[Index])return OutsideDemandValue[Index];
            const bool Result=Value();OutsideDemandKnown.set(Index);OutsideDemandValue.set(Index,Result);return Result;
        }
        template<class Keys,class MakeKey>void CaptureHeightContacts(const Keys&Values,MakeKey&&Make,bool AllowIndexed=true){
            if(HeightContactsCaptured)return;HeightContactsCaptured=true;
            if(!Count||Values.size()>HeightRows.size())return;
            HeightReadChartKnown=true;
            std::uint16_t Row{};for(const auto&K:Values){auto*At=Find(K);if(!At)return;At->HeightRow=Row;HeightRows[Row++]={};
                HeightReadChartKnown&=ExteriorHeightKey{K.X,K.Z,K.Level}.IsValid();
                if(K.Level<=VisualTileKey::MaximumLevel)HeightReadLevels|=1u<<K.Level;}
            const auto Add=[&](Entry&A,Entry&B){auto&R=HeightRows[A.HeightRow];
                if(R.Count==R.Peers.size()){R.Complete=false;return;}R.Peers[R.Count++]=std::uint16_t(&B-Entries.data());};
            const auto Visits=VisitSourceVisualHeightContacts(Values,std::forward<MakeKey>(Make),[&](auto A,auto B){Add(*Find(A),*Find(B));Add(*Find(B),*Find(A));},AllowIndexed);
            HeightContactsIndexed=Visits.Indexed;
            for(std::size_t N=0;N<Row;++N)std::ranges::sort(std::span(HeightRows[N].Peers).first(HeightRows[N].Count));
        }
        template<class Evaluate>std::optional<bool>AllHeightNeighbors(VisualTileKey Key,Evaluate&&Value){
            if(!HeightContactsIndexed)return {};const auto*At=Find(Key);if(!At||At->HeightRow==UINT16_MAX)return {};
            const auto&Row=HeightRows[At->HeightRow];if(!Row.Complete)return {};
            for(auto I:std::span(Row.Peers).first(Row.Count))if(!Value(Entries[I].Key))return false;
            return true;
        }
        // Geometry-only negative-read candidates, in the original desired-key
        // order. Existing complete contact rows identify EVERY desired member;
        // retained/non-desired Tiles are never substituted. No readiness facts
        // or extra index allocation are retained. Unknown charts fall back.
        template<class Evaluate>std::optional<bool>AllHeightReadCandidates(const ExteriorHeightDefinition&D,GridSpec Grid,
            ExteriorHeightKey Target,double YOrigin,Evaluate&&Value)const{
            if(!Count||!HeightContactsIndexed||!HeightReadChartKnown)return {};
            ExteriorHeightReadUnion Bounds;Bounds.Include(D,Grid,Target,YOrigin);if(!Bounds.Known||Bounds.Empty)return {};
            const auto Spacing=Grid.GetSpacing(),Width=Target.Span()*Spacing,X=Target.X*Width,Z=Target.Z*Width;
            const auto Range=std::span(Entries).first(Count);
            std::array<std::uint64_t,(MaximumRecords+63)/64>Mask{};
            for(unsigned Level=0;Level<=VisualTileKey::MaximumLevel;++Level){if(!(HeightReadLevels&(1u<<Level)))continue;
                const auto Stride=std::int64_t(1)<<Level,Span=32*Stride;
                // Valid peer minima are inside this symmetric global bound,
                // including the extra dyadic fringe allowed by IsValid.
                const auto PeerWidth=Span*Spacing,PeerBound=(double(VisualTileKey::CoordinateLimit)+Span)*Spacing;
                const auto Relative=std::max({PeerBound+std::abs(X),PeerBound+std::abs(Z),std::abs(YOrigin)});
                auto Pad=.25*Stride*Spacing;
                Pad+=64*std::numeric_limits<float>::epsilon()*(Bounds.MaximumM+Bounds.MaximumMagnitude+Relative+4*Pad);
                Pad=std::nextafter(Pad,std::numeric_limits<double>::infinity());
                // Keep the original floating expression grouping. Entries are
                // ordered by integer X before other key components, so these
                // per-level projections are monotone even across other levels.
                const auto Begin=std::ranges::lower_bound(Range,X,{},[&](const auto&E){return E.Key.X*PeerWidth+PeerWidth+Pad;});
                const auto End=std::ranges::upper_bound(Range,X+Width,{},[&](const auto&E){return E.Key.X*PeerWidth-Pad;});
                for(auto At=Begin;At<End;++At)if(At->HeightRow!=UINT16_MAX&&At->Key.Kind==VisualTileKind::ExteriorHeight&&At->Key.Level==Level){
                    const auto N=std::size_t(At-Range.begin());Mask[N/64]|=std::uint64_t(1)<<(N%64);
                }
            }
            for(std::size_t W=0;W<Mask.size();++W){auto Bits=Mask[W];while(Bits){const auto N=W*64+std::countr_zero(Bits);
                if(!Value(Entries[N].Key))return false;Bits&=Bits-1;}}
            return true;
        }
        // Import only adjacency from an owned COMPLETE desired-key snapshot.
        // The caller supplies the current source/policy/membership identity.
        // Currentness facts remain empty and this query remains same-Step only.
        bool CaptureOwnedHeightContacts(const RegionalVisualSelection&Owned,RegionalSelectionIdentity Identity){
            if(HeightContactsCaptured||!Count||!Owned.Current(Identity)||Owned.Size()>HeightRows.size())return false;
            std::array<std::uint16_t,MaximumSourceVisualQueryHeights>Mapping;
            for(std::size_t N=0;N<Owned.Size();++N){const auto*At=Find(Owned.GetKey(N));
                if(!At)return false;Mapping[N]=std::uint16_t(At-Entries.data());}
            HeightReadChartKnown=true;
            for(std::size_t N=0;N<Owned.Size();++N){auto&R=HeightRows[N];const auto&O=Owned.GetRow(N);
                Entries[Mapping[N]].HeightRow=std::uint16_t(N);R.Count=O.Count;R.Complete=O.Complete;
                HeightReadLevels|=1u<<Owned.GetKey(N).Level;
                const auto K=Owned.GetKey(N);HeightReadChartKnown&=ExteriorHeightKey{K.X,K.Z,K.Level}.IsValid();
                for(std::size_t P=0;P<O.Count;++P)R.Peers[P]=Mapping[O.Peers[P]];}
            HeightContactsCaptured=HeightContactsIndexed=true;return true;
        }
        bool HeightContactsMatch(const RegionalVisualSelection&Owned,RegionalSelectionIdentity Identity){
            if(!Owned.Current(Identity)||!HeightContactsCaptured||!HeightContactsIndexed)return false;
            for(std::size_t N=0;N<Owned.Size();++N){const auto*At=Find(Owned.GetKey(N));
                if(!At||At->HeightRow==UINT16_MAX)return false;
                const auto&A=HeightRows[At->HeightRow];const auto&B=Owned.GetRow(N);
                if(A.Count!=B.Count||A.Complete!=B.Complete)return false;
                for(std::size_t P=0;P<A.Count;++P)if(Entries[A.Peers[P]].Key!=Owned.GetKey(B.Peers[P]))return false;}
            return true;
        }
        template<class Evaluate>bool Check(VisualTileKey Key,SourceVisualQueryFact Fact,Evaluate&&Value){
            const auto At=Find(Key);if(!At)return Value();
            const auto Shift=2u*unsigned(Fact);const auto Stored=(At->Facts>>Shift)&3u;if(Stored)return Stored==2;
            const bool Result=Value();At->Facts|=std::uint16_t((Result?2u:1u)<<Shift);return Result;
        }
    };
    static_assert(sizeof(SourceVisualQuery)<=256*1024,"query-local currentness/domain/contact metadata remains bounded to256KiB");
    // Existing call paths can nest one caller query and one selection frame;
    // fixed metadata stays<=512KiB on the native Windows1MiB stack. The larger
    // record ceiling separately bounds each domain-mask heap to512KiB.
    static_assert(2*sizeof(SourceVisualQuery)<=512*1024,"two nested source query frames exceed their fixed stack allowance");
}
