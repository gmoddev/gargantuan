#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/terrain/Persistence.hpp"
#include "gargantuan/persistence/PersistenceProvider.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <set>

namespace gargantuan::terrain {
    namespace {
        using Error=ExteriorHeightError;using Bytes=std::vector<std::uint8_t>;
        constexpr std::uint32_t FrameMagic=0x31484547; // GEH1, little endian
        std::int64_t Floor(std::int64_t V,std::int64_t D){return V/D-(V%D<0);}
        void Put(Bytes&B,std::uint64_t V,unsigned N){for(unsigned I=0;I<N;++I)B.push_back(std::uint8_t(V>>(I*8)));}
        std::uint64_t Get(std::span<const std::uint8_t>B,std::size_t&At,unsigned N){std::uint64_t V{};for(unsigned I=0;I<N;++I)V|=std::uint64_t(B[At++])<<(I*8);return V;}
        void PutId(Bytes&B,AssetContentId Id){B.insert(B.end(),Id.Bytes.begin(),Id.Bytes.end());}
        AssetContentId GetId(std::span<const std::uint8_t>B,std::size_t&At){AssetContentId Id;std::copy_n(B.begin()+At,32,Id.Bytes.begin());At+=32;return Id;}
        void PutDouble(Bytes&B,double V){Put(B,std::bit_cast<std::uint64_t>(V==0?0.:V),8);}
        double GetDouble(std::span<const std::uint8_t>B,std::size_t&At){return std::bit_cast<double>(Get(B,At,8));}
        bool Basic(const ExteriorHeightPayload&P){return std::isfinite(P.MaximumError)&&P.MaximumError>=0&&
            std::ranges::all_of(P.Nodes,[](auto N){return std::isfinite(N.Height)&&N.Material!=0;})&&
            std::ranges::all_of(P.Cells,[](auto V){return V<=1;});}
        bool Intersects(ExteriorHeightKey K,const ExteriorHeightDefinition&D){const auto S=K.Span();
            return K.X*S<D.MaxXExclusive&&(K.X+1)*S>D.MinX&&K.Z*S<D.MaxZExclusive&&(K.Z+1)*S>D.MinZ;}
    }
    bool ExteriorHeightDefinition::IsValid(GridSpec Grid)const{
        const auto Limit=MaximumSampleCoordinate;const auto WorldLimit=Limit*Grid.GetSpacing();
        return Grid.IsValid()&&Provider<=ExteriorHeightProvider::Baked&&!Version.empty()&&Version.size()<=64&&IsPersistenceUtf8(Version)&&
            MinX>=-Limit&&MinZ>=-Limit&&MaxXExclusive<=Limit&&MaxZExclusive<=Limit&&MinX<MaxXExclusive&&MinZ<MaxZExclusive&&
            std::isfinite(MinimumY)&&std::isfinite(MaximumY)&&MinimumY>=-WorldLimit&&MaximumY<=WorldLimit&&MinimumY<MaximumY&&
            std::isfinite(MaximumError)&&MaximumError>=0&&MaximumError<=MaximumY-MinimumY&&
            std::isfinite(ErrorLinear)&&ErrorLinear>=0&&std::isfinite(ErrorQuadratic)&&ErrorQuadratic>=0&&
            std::isfinite(ClosedShellDepth)&&ClosedShellDepth>0&&ClosedShellDepth<=MaximumY-MinimumY&&
            (Manifest.IsValid()==(Provider==ExteriorHeightProvider::Baked));
    }
    bool ExteriorHeightKey::IsValid()const noexcept{
        if(Level>6)return false;const auto S=Span();
        if(X<-MaximumSampleCoordinate/S||X>MaximumSampleCoordinate/S||Z<-MaximumSampleCoordinate/S||Z>MaximumSampleCoordinate/S)return false;
        return X*S-S/32>=-MaximumSampleCoordinate&&(X+1)*S+S/32<=MaximumSampleCoordinate&&
            Z*S-S/32>=-MaximumSampleCoordinate&&(Z+1)*S+S/32<=MaximumSampleCoordinate;
    }
    bool ExteriorHeightKey::Contains(ExteriorHeightKey Other)const noexcept{
        return IsValid()&&Other.IsValid()&&Other.Level<=Level&&X==Floor(Other.X,1LL<<(Level-Other.Level))&&Z==Floor(Other.Z,1LL<<(Level-Other.Level));
    }
    std::array<ExteriorHeightKey,4>ExteriorHeightKey::Children()const noexcept{
        if(!Level||!IsValid())return {};return {{{X*2,Z*2,std::uint8_t(Level-1)},{X*2+1,Z*2,std::uint8_t(Level-1)},
            {X*2,Z*2+1,std::uint8_t(Level-1)},{X*2+1,Z*2+1,std::uint8_t(Level-1)}}};
    }
    bool ExteriorHeightRequest::IsValid()const noexcept{return Key.IsValid()&&CanonicalBinding.IsValid()&&VisualBinding.IsValid()&&OverrideDigest.IsValid()&&Epoch&&Generation;}
    std::expected<AssetContentId,Error>BindExteriorHeight(AssetContentId Canonical,GridSpec Grid,const ExteriorHeightDefinition&D)try{
        if(!Canonical.IsValid()||!D.IsValid(Grid))return std::unexpected(Error::Invalid);
        Bytes B;B.reserve(192);Put(B,FrameMagic,4);Put(B,1,4);PutId(B,Canonical);Put(B,std::uint8_t(Grid.SpacingShift),1);Put(B,std::uint8_t(D.Provider),1);
        Put(B,D.Version.size(),1);B.insert(B.end(),D.Version.begin(),D.Version.end());
        for(auto V:{D.MinX,D.MinZ,D.MaxXExclusive,D.MaxZExclusive})Put(B,std::bit_cast<std::uint64_t>(V),8);
        for(auto V:{D.MinimumY,D.MaximumY,D.MaximumError,D.ErrorLinear,D.ErrorQuadratic,D.ClosedShellDepth})PutDouble(B,V);PutId(B,D.Manifest);
        return AssetContentId::Hash(B);
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    double GetExteriorHeightError(const ExteriorHeightDefinition&D,GridSpec Grid,std::uint8_t Level)noexcept{
        if(!Grid.IsValid()||Level>6||!std::isfinite(D.MaximumError)||D.MaximumError<0||
            !std::isfinite(D.ErrorLinear)||D.ErrorLinear<0||!std::isfinite(D.ErrorQuadratic)||D.ErrorQuadratic<0)return std::numeric_limits<double>::infinity();
        const auto Step=Grid.GetSpacing()*(1LL<<Level),Square=Step*Step;
        if(D.ErrorLinear>D.MaximumError/Step)return D.MaximumError;
        const auto Linear=D.ErrorLinear*Step;
        if(D.ErrorQuadratic>(D.MaximumError-Linear)/Square)return D.MaximumError;
        return std::min(D.MaximumError,Linear+D.ErrorQuadratic*Square);
    }
    std::expected<Bytes,Error>EncodeExteriorHeight(const ExteriorHeightRequest&R,const ExteriorHeightPayload&P)try{
        if(!R.IsValid()||!Basic(P))return std::unexpected(Error::Invalid);
        Bytes B;B.reserve(ExteriorHeightFrameBytes);Put(B,FrameMagic,4);Put(B,1,4);Put(B,R.Key.Level,4);
        Put(B,std::bit_cast<std::uint64_t>(R.Key.X),8);Put(B,std::bit_cast<std::uint64_t>(R.Key.Z),8);Put(B,R.Epoch,8);Put(B,R.Generation,8);
        PutId(B,R.CanonicalBinding);PutId(B,R.VisualBinding);PutId(B,R.OverrideDigest);PutDouble(B,P.MaximumError);
        Put(B,P.Nodes.size(),4);Put(B,P.Cells.size(),4);
        for(auto N:P.Nodes){PutDouble(B,N.Height);Put(B,N.Material,4);}B.insert(B.end(),P.Cells.begin(),P.Cells.end());return B;
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    std::expected<ExteriorHeightPayload,Error>DecodeExteriorHeight(std::span<const std::uint8_t>B,const ExteriorHeightRequest&E,
        const ExteriorHeightDefinition&D,GridSpec Grid,std::span<const MaterialId>Materials,std::stop_token Stop){
        if(!E.IsValid()||!D.IsValid(Grid)||Materials.empty()||Materials.size()>64)return std::unexpected(Error::Invalid);
        const auto Binding=BindExteriorHeight(E.CanonicalBinding,Grid,D);if(!Binding)return std::unexpected(Binding.error());
        if(*Binding!=E.VisualBinding)return std::unexpected(Error::Stale);
        if(B.size()!=ExteriorHeightFrameBytes)return std::unexpected(Error::Corrupt);std::size_t At{};
        if(Get(B,At,4)!=FrameMagic||Get(B,At,4)!=1)return std::unexpected(Error::Corrupt);
        ExteriorHeightRequest R;const auto Level=Get(B,At,4);if(Level>6)return std::unexpected(Error::Corrupt);R.Key.Level=std::uint8_t(Level);
        R.Key.X=std::bit_cast<std::int64_t>(Get(B,At,8));R.Key.Z=std::bit_cast<std::int64_t>(Get(B,At,8));R.Epoch=Get(B,At,8);R.Generation=Get(B,At,8);
        R.CanonicalBinding=GetId(B,At);R.VisualBinding=GetId(B,At);R.OverrideDigest=GetId(B,At);
        if(R!=E)return std::unexpected(Error::Stale);ExteriorHeightPayload P;P.MaximumError=GetDouble(B,At);
        if(Get(B,At,4)!=ExteriorHeightNodeCount||Get(B,At,4)!=ExteriorHeightCellCount)return std::unexpected(Error::Corrupt);
        for(auto&N:P.Nodes){if(Stop.stop_requested())return std::unexpected(Error::Canceled);N.Height=GetDouble(B,At);N.Material=std::uint32_t(Get(B,At,4));
            if(!std::isfinite(N.Height)||N.Height<D.MinimumY||N.Height>D.MaximumY||std::ranges::find(Materials,N.Material)==Materials.end())return std::unexpected(Error::Corrupt);}
        std::copy_n(B.begin()+At,P.Cells.size(),P.Cells.begin());
        if(!Basic(P)||P.MaximumError>GetExteriorHeightError(D,Grid,R.Key.Level))return std::unexpected(Error::Corrupt);
        // An eligible cell must include its one-cell source/material support;
        // finite-domain edges cannot be promoted by merely returning heights.
        for(std::size_t Z=0;Z<32;++Z)for(std::size_t X=0;X<32;++X)if(P.Cells[X+32*Z]){
            const auto S=R.Key.Stride(),A=R.Key.X*32*S+std::int64_t(X)*S,C=R.Key.Z*32*S+std::int64_t(Z)*S;
            if(A-S<D.MinX||C-S<D.MinZ||A+2*S>=D.MaxXExclusive||C+2*S>=D.MaxZExclusive)return std::unexpected(Error::Corrupt);
            for(unsigned DZ=0;DZ<4;++DZ)for(unsigned DX=0;DX<4;++DX)
                if(P.Nodes[X+DX+35*(Z+DZ)].Height-D.ClosedShellDepth<D.MinimumY)return std::unexpected(Error::Corrupt);}
        return P;
    }
    ExteriorObserverProof ProveExteriorObserver(const ExteriorHeightDefinition&D,GridSpec Grid,WorldPoint Eye,
        const std::function<std::optional<Sample>(SamplePoint)>&Read,std::span<const ChunkKey>Modified,std::size_t Limit,std::stop_token Stop){
        using S=ExteriorObserverStatus;ExteriorObserverProof P;
        const auto WorldLimit=MaximumSampleCoordinate*Grid.GetSpacing();
        if(!D.IsValid(Grid)||!std::isfinite(Eye.X)||!std::isfinite(Eye.Y)||!std::isfinite(Eye.Z)||
            std::abs(Eye.X)>WorldLimit||std::abs(Eye.Y)>WorldLimit||std::abs(Eye.Z)>WorldLimit||Modified.size()>512||Limit>4096||
            std::ranges::any_of(Modified,[](auto K){return !IsValid(K);})){P.Status=S::Invalid;return P;}
        const auto Spacing=Grid.GetSpacing(),X=std::floor(Eye.X/Spacing),Z=std::floor(Eye.Z/Spacing);
        if(X<D.MinX||X+1>=D.MaxXExclusive||Z<D.MinZ||Z+1>=D.MaxZExclusive||Eye.Y<D.MinimumY){P.Status=S::Volume;return P;}
        const auto IX=std::int64_t(X),IZ=std::int64_t(Z);
        const auto Low=std::floor(Eye.Y/Spacing);
        for(auto K:Modified)for(auto A:{IX,IX+1})for(auto C:{IZ,IZ+1})if(K.X==FloorChunk(A)&&K.Z==FloorChunk(C)){
            // An override is confined to its chunk's samples. Keep one sample
            // above the exclusive upper bound as conservative contour support.
            // This proves only observer eligibility, never canonical air or
            // height-only geometry for the edited column's all-Y fallback.
            const auto SupportTop=(std::int64_t(K.Y)+1)*ChunkSide+1;
            if(double(SupportTop)*Spacing>D.MaximumY||Low<=double(SupportTop)){P.Status=S::Volume;return P;}
        }
        if(Stop.stop_requested()){P.Status=S::Canceled;return P;}
        if(Eye.Y>D.MaximumY){P.Status=S::Exterior;return P;} // render declaration, not canonical air
        const auto High=std::ceil(D.MaximumY/Spacing);
        if(Low<-MaximumSampleCoordinate||High>MaximumSampleCoordinate){P.Status=S::Invalid;return P;}
        if((High-Low+1)*4>Limit){P.Status=S::WorkLimit;return P;}
        if(!Read)return P;
        try{for(auto Y=std::int64_t(Low);Y<=std::int64_t(High);++Y)for(auto A:{IX,IX+1})for(auto C:{IZ,IZ+1}){
            if(Stop.stop_requested()){P.Status=S::Canceled;return P;}auto V=Read({A,Y,C});++P.SamplesRead;
            if(!V||!IsValid(*V)){P.Status=S::Unknown;return P;}if(V->Density<=0){P.Status=S::Volume;return P;}
        }}catch(...){P.Status=S::Unknown;return P;}
        P.Status=S::Exterior;return P;
    }
    std::size_t GetExteriorHeightPlanWorkBytes(std::size_t Leaves,std::size_t Records)noexcept{
        if(!Leaves||Leaves>2048||!Records||Records>3072)return std::numeric_limits<std::size_t>::max();
        // Live tree + split closure, output growth overlap and fixed staging.
        // Deliberately charges node/control/slack beyond std::set value bytes.
        // Complete input ancestor metadata, including reserve/allocation slack.
        // Required<=1024 at level0 and Forced<=2048 at levels1..6. The index
        // belongs only to this pure call; old owner graphs remain additional.
        constexpr std::size_t AncestorBytes=2*(1024*6+2048*7)*sizeof(ExteriorHeightKey);
        return 4*Records*(sizeof(ExteriorHeightKey)+8*sizeof(void*))+Leaves*2*sizeof(ExteriorHeightLeaf)+65536+AncestorBytes;
    }
    std::expected<ExteriorHeightPlan,Error>BuildExteriorHeightPlan(const ExteriorHeightDefinition&D,GridSpec Grid,WorldPoint Eye,double Distance,
        std::span<const ExteriorHeightKey>Required,std::size_t MaximumLeaves,std::size_t MaximumRecords,std::size_t WorkBytes,std::stop_token Stop,
        std::span<const ExteriorHeightKey>Forced)try{
        trace::Scope PlanTrace("ExteriorHeightDemandPlan",MaximumLeaves,MaximumRecords,Required.size(),Forced.size(),0,WorkBytes);
        const auto WorldLimit=MaximumSampleCoordinate*Grid.GetSpacing();
        if(!D.IsValid(Grid)||!std::isfinite(Eye.X)||!std::isfinite(Eye.Y)||!std::isfinite(Eye.Z)||
            std::abs(Eye.X)>WorldLimit||std::abs(Eye.Y)>WorldLimit||std::abs(Eye.Z)>WorldLimit||!std::isfinite(Distance)||Distance<32||Distance>4096||Required.size()>1024||Forced.size()>2048||
            std::ranges::any_of(Forced,[](auto K){return !K.IsValid()||!K.Level;})||
            std::ranges::any_of(Required,[](auto K){return !K.IsValid()||K.Level!=0;}))return std::unexpected(Error::Invalid);
        const auto Needed=GetExteriorHeightPlanWorkBytes(MaximumLeaves,MaximumRecords);
        if(Needed==std::numeric_limits<std::size_t>::max()||WorkBytes<Needed)return std::unexpected(Error::WorkLimit);
        // Exact replacement for repeated Contains scans. A required level0
        // column splits each strict ancestor; a forced coarse key also splits
        // itself. Filter the original domain predicate BEFORE constructing its
        // ancestors, retaining signed floor division and full dyadic identity.
        // The original ordered leaf selection and whole balance closure below
        // are unchanged, including incomplete-plan behavior at smaller bounds.
        std::vector<ExteriorHeightKey>Mandatory;
        Mandatory.reserve(Required.size()*6+Forced.size()*7);
        const auto Parent=[](ExteriorHeightKey K){return ExteriorHeightKey{Floor(K.X,2),Floor(K.Z,2),std::uint8_t(K.Level+1)};};
        for(auto K:Required)if(Intersects(K,D))while(K.Level<6){K=Parent(K);Mandatory.push_back(K);}
        for(auto K:Forced)if(Intersects(K,D))for(;;){Mandatory.push_back(K);if(K.Level==6)break;K=Parent(K);}
        std::ranges::sort(Mandatory);Mandatory.erase(std::unique(Mandatory.begin(),Mandatory.end()),Mandatory.end());
        const auto Spacing=Grid.GetSpacing();const auto MinX=std::max(double(D.MinX),(Eye.X-Distance)/Spacing),MinZ=std::max(double(D.MinZ),(Eye.Z-Distance)/Spacing);
        const auto MaxX=std::min(double(D.MaxXExclusive),(Eye.X+Distance)/Spacing),MaxZ=std::min(double(D.MaxZExclusive),(Eye.Z+Distance)/Spacing);
        ExteriorHeightPlan P;if(MinX>=MaxX||MinZ>=MaxZ)return P;
        std::uint8_t Level{};while(Level<6&&32*(1LL<<Level)*Spacing<Distance)++Level;const auto Span=32*(1LL<<Level);
        std::set<ExteriorHeightKey>Leaves;
        const auto LoX=std::int64_t(std::floor(MinX/Span)),LoZ=std::int64_t(std::floor(MinZ/Span));
        const auto HiX=std::int64_t(std::ceil(MaxX/Span))-1,HiZ=std::int64_t(std::ceil(MaxZ/Span))-1;
        for(auto X=LoX;X<=HiX;++X)for(auto Z=LoZ;Z<=HiZ;++Z){ExteriorHeightKey K{X,Z,Level};
            if(!K.IsValid()||Leaves.size()==MaximumLeaves||Leaves.size()==MaximumRecords)return std::unexpected(Error::WorkLimit);Leaves.insert(K);P.Roots.push_back(K);}
        P.Records=Leaves.size();
        for(;;){
            if(Stop.stop_requested())return std::unexpected(Error::Canceled);
            const auto At=std::ranges::find_if(Leaves,[&](auto K){return K.Level&&std::ranges::binary_search(Mandatory,K);});
            if(At==Leaves.end())break;
            std::set<ExteriorHeightKey>Split{*At};std::vector<ExteriorHeightKey>Queue{*At};
            // A new child may contact at most4 coarser dyadic keys per level.
            // Add their whole splits before mutating this complete old cohort.
            for(std::size_t I=0;I<Queue.size();++I)for(auto C:Queue[I].Children())for(unsigned L=C.Level+2;L<=6;++L){
                const std::int64_t F=1LL<<(L-C.Level);const auto BX=Floor(C.X,F),BZ=Floor(C.Z,F);
                for(auto X:{BX-1,BX,BX+1})for(auto Z:{BZ-1,BZ,BZ+1}){ExteriorHeightKey K{X,Z,std::uint8_t(L)};
                    if(!Leaves.contains(K)||Split.contains(K))continue;
                    const auto A=C.Span(),B=K.Span();
                    if(C.X*A>K.X*B+B||K.X*B>C.X*A+A||C.Z*A>K.Z*B+B||K.Z*B>C.Z*A+A)continue;
                    Split.insert(K);Queue.push_back(K);
                }
            }
            if(Split.size()>(MaximumLeaves-Leaves.size())/3||Split.size()>(MaximumRecords-P.Records)/4){P.RequiredComplete=false;P.CapacityLimited=true;break;}
            for(auto K:Split){Leaves.erase(K);for(auto C:K.Children())Leaves.insert(C);}P.Records+=4*Split.size();
        }
        P.Leaves.reserve(Leaves.size());for(auto K:Leaves)P.Leaves.push_back({K,std::ranges::any_of(Required,[&](auto R){return K.Contains(R)&&Intersects(R,D);})});
        return P;
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
}
