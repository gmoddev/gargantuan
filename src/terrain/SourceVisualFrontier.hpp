#pragma once
#include "terrain/SourceVisualQuery.hpp"
#include "terrain/VisualPublicationCover.hpp"
#include "terrain/ExteriorVolumePlan.hpp"
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace gargantuan::terrain {
    // A synchronous borrowed index, never a source/currentness certificate.
    // Exact callers retain their original strict-overlap/contact predicates.
    class SourceVisualFootprintIndex {
        std::span<const VisualTileKey> Keys;
        std::vector<std::size_t>Rows;
        std::array<std::size_t,VisualTileKey::MaximumLevel+2>Offsets{};
        bool Indexed{};
        static std::int64_t Minimum(VisualTileKey K,unsigned Axis){return (Axis?K.Z:K.X)*K.Span();}
    public:
        explicit SourceVisualFootprintIndex(std::span<const VisualTileKey> Values):Keys(Values){
            trace::Scope IndexTrace("SourceVisualFootprintIndex",Values.size());
            // Full-key ordering is already X ordering within each fixed dyadic
            // level. Stable counting partitions avoid sorting two multiplied
            // footprint axes at every frontier query. Unknown inputs use the
            // conservative original caller predicates without an index.
            Indexed=std::ranges::is_sorted(Keys)&&std::ranges::all_of(Keys,[](auto K){return K.IsValid();});
            if(!Indexed)return;
            for(const auto K:Keys)++Offsets[K.Level+1];
            for(std::size_t N=1;N<Offsets.size();++N)Offsets[N]+=Offsets[N-1];
            Rows.resize(Keys.size());auto Next=Offsets;
            for(std::size_t N=0;N<Keys.size();++N)Rows[Next[Keys[N].Level]++]=N;
        }
        template<class Visit> void VisitCandidates(VisualTileKey K,Visit&&Value)const{
            if(!Indexed||!K.IsValid()){for(std::size_t N=0;N<Keys.size();++N)Value(N);return;}
            const auto LowX=Minimum(K,0),HighX=LowX+K.Span(),LowZ=Minimum(K,1),HighZ=LowZ+K.Span();
            for(unsigned L=0;L<=VisualTileKey::MaximumLevel;++L){
                const auto Range=std::span(Rows).subspan(Offsets[L],Offsets[L+1]-Offsets[L]);
                const auto Begin=std::ranges::lower_bound(Range,LowX,{},[&](auto N){return Minimum(Keys[N],0)+Keys[N].Span();});
                const auto End=std::ranges::upper_bound(Range,HighX,{},[&](auto N){return Minimum(Keys[N],0);});
                for(auto At=Begin;At!=End;++At){const auto N=*At;const auto Z=Minimum(Keys[N],1);
                    if(Z<=HighZ&&LowZ<=Z+Keys[N].Span())Value(N);}
            }
        }
        // Keys are in the ORIGINAL full-key order. Candidate enumeration order
        // must never choose a different first missing Plan/pair action.
        template<class Filter,class Visit> bool VisitOrdered(VisualTileKey K,std::vector<std::size_t>&Scratch,Filter&&Accept,Visit&&Value)const{
            Scratch.clear();
            VisitCandidates(K,[&](auto N){if(Accept(Keys[N]))Scratch.push_back(N);});
            std::ranges::sort(Scratch);
            for(auto N:Scratch)if(!Value(Keys[N]))return false;
            return true;
        }
    };
    inline bool SourceVisualFrontierOverlap(VisualTileKey A,VisualTileKey B){
        const auto S=A.Span(),T=B.Span();
        return A.X*S<(B.X+1)*T&&B.X*T<(A.X+1)*S&&A.Z*S<(B.Z+1)*T&&B.Z*T<(A.Z+1)*S;
    }
    struct SourceVisualFrontierInput {
        // Sorted full-key identities. No pins or cached graph survives return.
        std::span<const VisualTileKey> Heights,Volumes,Published;
        std::span<const SampleBox> Domains;
        // Sorted by volume then old height. Only actual nonphysical DRAW
        // dependencies belong here, not numerical no-draw transition inputs.
        std::span<const std::pair<VisualTileKey,VisualTileKey>> PublishedVolumeUsers;
    };
    struct SourceVisualFrontierWork {
        std::size_t NewVisits{},OldVisits{},DomainCandidates{},VolumeCandidates{},PublishedCandidates{},HeightCandidates{};
    };
    // Same-call peer-role comparison. Cover is an already computed exact
    // support decision, never a stored certificate. The caller supplies the
    // ORIGINAL owner predicates and must make later installation fresh.
    template<class PeerPins,class Plan,class Current>
    bool CheckSourceVisualFrontierProofRoles(VisualTileKey Target,const VisualPublicationCover&Cover,
        std::span<const VisualTileKey>PeerKeys,const PeerPins&Pins,Plan&&GetPlan,Current&&IsCurrent){
        if(!Cover.Wanted.contains(Target)||Cover.Retained.contains(Target))return false;
        std::size_t N{};
        for(const auto&K:Cover.Wanted)if(K!=Target&&K.Kind==VisualTileKind::ExteriorHeight&&SourceVisualHeightTouches(Target,K)){
            const bool Retained=Cover.Retained.contains(K);
            if(N>=PeerKeys.size()||N>=Pins.size()||PeerKeys[N]!=K||GetPlan(K,Retained)!=Pins[N])return false;
            if(!IsCurrent(K,Retained,Pins[N]))return false;++N;
        }
        return N==PeerKeys.size()&&N==Pins.size();
    }
    template<class DesiredKeys,class PeerPins,class Current>
    bool CheckSourceVisualCurrentPeerCohort(VisualTileKey Target,const DesiredKeys&Desired,
        std::span<const VisualTileKey>PeerKeys,const PeerPins&Pins,Current&&IsCurrent){
        if(!Desired.contains(Target))return false;
        std::size_t N{};
        for(const auto&K:Desired)if(K!=Target&&K.Kind==VisualTileKind::ExteriorHeight&&SourceVisualHeightTouches(Target,K)){
            if(N>=PeerKeys.size()||N>=Pins.size()||PeerKeys[N]!=K||!IsCurrent(K,Pins[N]))return false;
            ++N;
        }
        return N&&N==PeerKeys.size()&&N==Pins.size();
    }
    inline std::size_t GetSourceVisualProofDecisionBytes(std::size_t Roles,std::size_t Peers,std::size_t OwnerBytes,std::size_t QueryBytes){
        const auto Maximum=std::numeric_limits<std::size_t>::max();
        constexpr auto PerRole=sizeof(VisualTileKey)+4*sizeof(void*);
        // Reserve both peer vectors once; allow two times their element
        // storage conservatively. OwnerBytes includes Work/container controls.
        constexpr auto PerPeer=2*(sizeof(VisualTileKey)+sizeof(std::shared_ptr<const void>));
        if(QueryBytes>Maximum-OwnerBytes)return Maximum;
        const auto Fixed=OwnerBytes+QueryBytes;
        if(Roles>(Maximum-Fixed)/PerRole)return Maximum;
        const auto RoleBytes=Fixed+Roles*PerRole;
        if(Peers>(Maximum-RoleBytes)/PerPeer)return Maximum;
        return RoleBytes+Peers*PerPeer;
    }
    template<class KeepFn,class SameFn,class NoDrawFn,class RequireFn,class RejectFn>
    struct SourceVisualFrontierFacts {
        KeepFn Keep;
        SameFn Same;
        NoDrawFn NoDraw;
        RequireFn Require;
        RejectFn Reject;
    };
    inline std::size_t GetSourceVisualFrontierWorkBytes(std::size_t Heights,std::size_t Volumes,std::size_t Published,std::size_t Edges,std::size_t Domains){
        // Original support envelope covers output/two ordered work sets,
        // copied H/P keys, three two-axis indexes, per-old flags/queue and
        // ordered pair-candidate scratch. Charge reverse edges and the live
        // domain set PLUS its returned vector separately: one coarse resource
        // can serve many domains, so H+V+P does not bound domain storage.
        constexpr auto Per=8*(sizeof(VisualTileKey)+4*sizeof(void*));
        const auto Maximum=std::numeric_limits<std::size_t>::max();
        if(Heights>Maximum-Volumes||Heights+Volumes>Maximum-Published)return Maximum;
        const auto Count=Heights+Volumes+Published;
        if(Count>(Maximum-65536)/Per||Edges>(Maximum-65536-Count*Per)/sizeof(std::pair<VisualTileKey,VisualTileKey>))return Maximum;
        const auto Base=65536+Count*Per+Edges*sizeof(std::pair<VisualTileKey,VisualTileKey>);
        constexpr auto PerDomain=2*sizeof(ExteriorHeightKey)+8*sizeof(void*);
        if(Domains>(Maximum-Base)/PerDomain)return Maximum;
        return Base+Domains*PerDomain;
    }
    template<class Facts>
    bool BuildSourceVisualFrontierSupport(const SourceVisualFrontierInput&I,VisualTileKey Seed,
        VisualPublicationCover&Cover,std::vector<ExteriorHeightKey>*SelectedDomains,Facts&&State,
        const SourceVisualQueryDomains*DomainIndex=nullptr,SourceVisualFrontierWork*Observed=nullptr){
        SourceVisualFrontierWork Work;
        struct Observe {SourceVisualFrontierWork&Work;SourceVisualFrontierWork*Out;
            ~Observe(){if(Out)*Out=Work;}} Observation{Work,Observed};
        SourceVisualFootprintIndex HeightIndex(I.Heights),VolumeIndex(I.Volumes),OldIndex(I.Published);
        std::set<VisualTileKey> New,PendingNew;
        std::set<ExteriorHeightKey> Domains;
        std::set<std::size_t> PendingOld;
        struct OldState { bool Expanded{},Overlap{},Pinned{},Rejected{}; };
        std::vector<OldState> Old(I.Published.size());
        for(std::size_t N=0;N<I.Published.size();++N)PendingOld.insert(N);
        const auto Notify=[&](std::size_t N){if(!Old[N].Expanded)PendingOld.insert(N);};
        const auto AddNew=[&](VisualTileKey K){
            if(!New.insert(K).second)return;
            PendingNew.insert(K);
            if(K.Kind==VisualTileKind::ExteriorHeight){
                OldIndex.VisitCandidates(K,[&](auto N){
                    ++Work.PublishedCandidates;const auto O=I.Published[N];
                    if(O==K)return;
                    if(SourceVisualFrontierOverlap(K,O)){Old[N].Overlap=true;Notify(N);}
                    if(O.Kind==VisualTileKind::ExteriorHeight&&SourceVisualHeightTouches(K,O)&&State.Reject(K,O)){
                        Old[N].Rejected=true;Notify(N);
                    }
                });
            }else if(!State.Keep(K)){
                const auto Begin=std::ranges::lower_bound(I.PublishedVolumeUsers,K,{},[](const auto&E){return E.first;});
                for(auto At=Begin;At!=I.PublishedVolumeUsers.end()&&At->first==K;++At){
                    const auto O=std::ranges::lower_bound(I.Published,At->second);
                    if(O!=I.Published.end()&&*O==At->second){const auto N=std::size_t(O-I.Published.begin());Old[N].Pinned=true;Notify(N);}
                }
            }
        };
        const auto AddDomain=[&](const SampleBox&D){
            if(!Domains.insert({D.Min.X/32,D.Min.Z/32,0}).second)return;
            const VisualTileKey Key{D.Min.X/32,0,D.Min.Z/32,0};
            VolumeIndex.VisitCandidates(Key,[&](auto N){++Work.VolumeCandidates;
                if(GetExteriorVolumeIntersection(I.Volumes[N],D))AddNew(I.Volumes[N]);});
            OldIndex.VisitCandidates(Key,[&](auto N){++Work.PublishedCandidates;const auto O=I.Published[N];
                if(O.Kind==VisualTileKind::ExteriorHeight?SourceVisualFrontierOverlap(Key,O):bool(GetExteriorVolumeIntersection(O,D))){
                    Old[N].Overlap=true;Notify(N);
                }
            });
        };
        const auto VisitDomains=[&](VisualTileKey K,auto&&Visit){
            const auto Read=[&](const SampleBox&D){++Work.DomainCandidates;Visit(D);return false;};
            if(DomainIndex)DomainIndex->Any(I.Domains,{double(K.X*K.Span()),double(K.Z*K.Span())},
                {double((K.X+1)*K.Span()),double((K.Z+1)*K.Span())},1,0,Read);
            else for(const auto&D:I.Domains)Read(D);
        };
        if(Seed.Kind==VisualTileKind::ExteriorHeight){
            if(!std::ranges::binary_search(I.Heights,Seed))return false;AddNew(Seed);
        }else{
            const auto At=std::ranges::find_if(I.Domains,[&](const auto&D){return D.Min.X==Seed.X*32&&D.Min.Z==Seed.Z*32;});
            if(At==I.Domains.end())return false;AddDomain(*At);
        }
        // Preserve the original ordered New-then-Published rounds. In
        // particular Same(Old) depends on membership in New; eager BFS of
        // replacement predicates could expand an otherwise unchanged volume.
        // Every immutable New resource and every expanded Old runs only once.
        while(!PendingNew.empty()||!PendingOld.empty()){
            std::optional<VisualTileKey> Cursor;
            for(;;){
                auto At=Cursor?PendingNew.upper_bound(*Cursor):PendingNew.begin();
                if(At==PendingNew.end())break;
                const auto K=*At;PendingNew.erase(At);Cursor=K;++Work.NewVisits;
                if(K.Kind==VisualTileKind::Volume){
                    if(!State.NoDraw(K))VisitDomains(K,[&](const auto&D){if(GetExteriorVolumeIntersection(K,D))AddDomain(D);});
                }else if(!State.Require(K,AddNew))return false;
            }
            std::optional<std::size_t> OldCursor;
            for(;;){
                auto At=OldCursor?PendingOld.upper_bound(*OldCursor):PendingOld.begin();
                if(At==PendingOld.end())break;
                const auto N=*At;PendingOld.erase(At);OldCursor=N;
                auto&Flags=Old[N];if(Flags.Expanded)continue;
                ++Work.OldVisits;const auto K=I.Published[N];
                const bool Keep=State.Keep(K),Unchanged=New.contains(K)&&State.Same(K);
                if(Keep&&(Unchanged||!Flags.Overlap)&&!Flags.Pinned&&!Flags.Rejected)continue;
                Flags.Expanded=true;
                HeightIndex.VisitCandidates(K,[&](auto H){++Work.HeightCandidates;
                    if(SourceVisualFrontierOverlap(I.Heights[H],K))AddNew(I.Heights[H]);});
                VisitDomains(K,[&](const auto&D){const VisualTileKey Domain{D.Min.X/32,0,D.Min.Z/32,0};
                    if(K.Kind==VisualTileKind::ExteriorHeight?SourceVisualFrontierOverlap(Domain,K):bool(GetExteriorVolumeIntersection(K,D)))AddDomain(D);
                });
            }
        }
        // Expanded is NOT the final Retained predicate. A corner-only repair
        // may discover no replacement support, just as in the original scan.
        for(std::size_t N=0;N<I.Published.size();++N){const auto K=I.Published[N];
            if(State.Keep(K)&&!New.contains(K)&&!Old[N].Overlap){Cover.Wanted.insert(K);Cover.Retained.insert(K);}
        }
        for(const auto&K:New){Cover.Wanted.insert(K);if(State.Same(K))Cover.Retained.insert(K);}
        if(SelectedDomains)SelectedDomains->assign(Domains.begin(),Domains.end());
        return !Cover.Wanted.empty();
    }
}
