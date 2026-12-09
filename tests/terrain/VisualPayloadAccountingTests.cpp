// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/SourceVisualWork.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    using Draw=std::tuple<const void*,const void*,const void*,const void*>;
    void ScratchGenerationBoundaries(VisualAccountingScratch&Scratch){
        std::array<int,1024>Objects{};
        for(unsigned Round=0;Round<12;++Round){
            Scratch.Reset();
            // Alternate key widths and table order over the SAME arena. Stale
            // words must never be read as live membership in a new table.
            if(Round&1){FlatVisualAccountingSet<Draw>First(&Scratch);
                for(unsigned N=0;N<Objects.size();++N)Require(First.insert({&Objects[N],nullptr,nullptr,&Objects[0]}).second,
                    "reordered tuple workspace reused an earlier query identity");}
            FlatVisualAccountingSet<const void*>Pointers(&Scratch);
            for(unsigned N=0;N<Objects.size();++N){Require(Pointers.insert(&Objects[N]).second,"fresh pointer membership lost after reset");
                Require(!Pointers.insert(&Objects[N]).second,"same-query pointer alias was charged twice");}
            FlatVisualAccountingSet<Draw>Last(&Scratch);
            for(unsigned N=0;N<Objects.size();++N)Require(Last.insert({&Objects[N],nullptr,nullptr,&Objects[0]}).second,
                "distinct same-query table inherited another table membership");
        }
        Scratch.Reset();Scratch.Generation=1;
        {FlatVisualAccountingSet<const void*>Old(&Scratch);
            for(auto&Object:Objects)Require(Old.insert(&Object).second,"generation-one setup retained membership");}
        Scratch.Generation=std::numeric_limits<std::uint32_t>::max();Scratch.Reset();
        Require(Scratch.Generation==1&&!Scratch.Used,"workspace generation did not wrap through complete stamp invalidation");
        FlatVisualAccountingSet<const void*>Wrapped(&Scratch);
        for(auto&Object:Objects)Require(Wrapped.insert(&Object).second,"generation wrap resurrected stale membership");
        Scratch.Reset();
        std::cout<<"[Terrain:AccountingScratch] fresh generations/reordered widths/distinct tables/wrap PASS\n";
    }
    void CurrentInventoryParity(VisualAccountingScratch&Scratch){
        std::array<int,4096>Objects{};std::vector<Draw>Current,Captured;
        for(unsigned N=0;N<3000;++N)Current.emplace_back(&Objects[N],&Objects[(N+1)%4096],nullptr,nullptr);
        for(unsigned Mode=0;Mode<4;++Mode){
            Captured.clear();
            for(unsigned N=0;N<3200;++N){const auto I=Mode==1?N:Mode==2?3199-N:(N*29)%3200;
                Captured.emplace_back(&Objects[I],&Objects[(I+1)%4096],nullptr,nullptr);
                if(N%3==0)Captured.push_back(Captured.back());}
            std::set<Draw>Original(Current.begin(),Current.end());std::vector<Draw>Expected,Actual;
            for(const auto&D:Captured)if(Original.insert(D).second)Expected.push_back(D);
            Scratch.Reset();CurrentVisualAccountingSet<Draw,FlatVisualAccountingSet>Value(&Scratch);unsigned Inventories{};
            for(const auto&D:Captured){const auto Known=[&]{return Mode!=3&&std::ranges::find(Current,D)!=Current.end();};
                if(Value.RetainDetached(D,Known,[&](auto&&Visit){++Inventories;for(const auto&C:Current)Visit(C);}))Actual.push_back(D);}
            Require(Actual==Expected&&Inventories==1,"lazy current inventory changed detached identity/first-charge alias semantics");
        }
        Scratch.Reset();CurrentVisualAccountingSet<Draw,FlatVisualAccountingSet>Known(&Scratch);
        for(const auto&D:Current)Require(!Known.RetainDetached(D,[]{return true;},[](auto&&){throw std::runtime_error("known current identity enumerated global resources");}),
            "known current buffer acquired a detached charge");
        Scratch.Reset();
        std::cout<<"[Terrain:AccountingCurrentInventory] exact eager parity, aliases, wrong-key global match and known-only no-inventory PASS\n";
    }
    struct Pin {
        std::shared_ptr<const SurfaceMesh>Mesh;
        std::shared_ptr<const PackedVisualMesh>Packed;
        std::shared_ptr<const VisualTileFaces>Faces;
        std::shared_ptr<const ExteriorHeightPayload>Height;
        Draw Buffers;std::size_t DrawBytes{};
    };
    struct Capture{std::vector<Pin>Pins;};
    struct Cover{std::vector<std::shared_ptr<const SurfaceMesh>>Masters;};
    struct Plan{std::shared_ptr<const Capture>Local;std::shared_ptr<const Cover>Shared;};
    struct Graph{
        std::vector<Pin>Tiles,Retiring;
        std::vector<std::shared_ptr<const Plan>>Current,Published,Active,Pending,Rejected;
        std::vector<Draw>Installed;
    };
    constexpr auto OwnerBytes=sizeof(VisualAccountingScratch)+sizeof(std::unique_ptr<VisualAccountingScratch>)+sizeof(bool);
    template<template<class>class Set>VisualPayloadTotals Collect(const Graph&G,VisualAccountingScratch*Scratch=nullptr,
        const std::vector<std::shared_ptr<const Plan>>*Replaced=nullptr,const std::shared_ptr<const SurfaceMesh>&ExtraMesh={},
        const std::shared_ptr<const PackedVisualMesh>&ExtraPacked={}){
        BasicVisualPayloadAccounting<Set>Result(Scratch);Result.PayloadBytes+=OwnerBytes;
        Set<const Capture*>Captures(Scratch);Set<const Plan*>Plans(Scratch);Set<const Cover*>Covers(Scratch);Set<Draw>Draws(Scratch);
        for(const auto&D:G.Installed)Draws.insert(D);
        const auto Retain=[&](const Pin&P){Result.Retain(P.Mesh);Result.Retain(P.Packed);Result.Retain(P.Faces);Result.Retain(P.Height);
            if(P.DrawBytes&&Draws.insert(P.Buffers).second)Result.GeometryBytes+=P.DrawBytes;};
        const auto PlanPins=[&](const auto&P){if(!P||!Plans.insert(P.get()).second)return;
            Result.PayloadBytes+=sizeof(Plan);
            if(P->Local&&Captures.insert(P->Local.get()).second){Result.PayloadBytes+=sizeof(Capture)+P->Local->Pins.capacity()*sizeof(Pin);
                for(const auto&Pin:P->Local->Pins)Retain(Pin);}
            if(P->Shared&&Covers.insert(P->Shared.get()).second){Result.PayloadBytes+=sizeof(Cover)+P->Shared->Masters.capacity()*sizeof(std::shared_ptr<const SurfaceMesh>);
                for(const auto&M:P->Shared->Masters)Result.Retain(M);}};
        for(const auto&P:G.Tiles)Retain(P);
        for(const auto*Owners:{&G.Current,&G.Published,&G.Active,&G.Pending,&G.Rejected})if(Owners!=Replaced)for(const auto&P:*Owners)PlanPins(P);
        for(const auto&P:G.Retiring)Retain(P);Result.Retain(ExtraMesh);Result.Retain(ExtraPacked);return Result.Totals();
    }
    VisualPayloadTotals Fast(const Graph&G,VisualAccountingScratch&Scratch,bool&Fallback,
        const std::vector<std::shared_ptr<const Plan>>*Replaced=nullptr,const std::shared_ptr<const SurfaceMesh>&ExtraMesh={},
        const std::shared_ptr<const PackedVisualMesh>&ExtraPacked={}){
        struct Reset{VisualAccountingScratch&Value;~Reset(){Value.Reset();}}ResetScope{Scratch};Scratch.Reset();Fallback=false;
        try{return Collect<FlatVisualAccountingSet>(G,&Scratch,Replaced,ExtraMesh,ExtraPacked);}
        catch(const VisualAccountingOverflow&){Scratch.Reset();Fallback=true;return Collect<OrderedVisualAccountingSet>(G,nullptr,Replaced,ExtraMesh,ExtraPacked);}
    }
    Graph MakeGraph(std::size_t Tiles,std::size_t Heights,std::size_t Volumes,unsigned Masters=1,bool DenseRevision=false){
        Graph G;std::vector<std::shared_ptr<const SurfaceMaterialField>>Fields;
        for(unsigned N=0;N<32;++N){auto F=std::make_shared<SurfaceMaterialField>();F->Palette={MaterialId(N+1)};F->Indices.resize(64);Fields.push_back(F);}
        for(std::size_t N=0;N<Tiles;++N){auto M=std::make_shared<SurfaceMesh>();M->Vertices.reserve(4+N%9);M->Indices.reserve(6+N%13);
            M->SharedMaterialField=Fields[N%Fields.size()];
            if(N%7==0){auto T=std::make_shared<SurfaceMaterialTransitions>();T->Views.push_back({{},Fields[(N+1)%Fields.size()]});T->Views.push_back({{},Fields[(N+1)%Fields.size()]});M->MaterialTransitions=T;}
            Pin P;P.Mesh=M;if(N<Heights)P.Height=std::make_shared<ExteriorHeightPayload>();
            if(N<Volumes){auto Packed=std::make_shared<PackedVisualMesh>();Packed->Bytes.reserve(64+N%23);P.Packed=Packed;}
            if(N<Heights+Volumes)P.Faces=std::make_shared<VisualTileFaces>();
            P.Buffers={M.get(),M->SharedMaterialField.get(),P.Packed.get(),nullptr};P.DrawBytes=192+N;
            G.Tiles.push_back(P);if(N%3==0)G.Installed.push_back(P.Buffers);
        }
        const auto MakeCover=[&](std::size_t N){auto V=std::make_shared<Cover>();
            for(unsigned K=0;K<Masters;++K){auto M=std::make_shared<SurfaceMesh>();
                if(DenseRevision){auto F=std::make_shared<SurfaceMaterialField>();F->Palette={1};F->Indices.resize(64);M->SharedMaterialField=F;}
                else M->SharedMaterialField=Fields[N%Fields.size()];
                V->Masters.push_back(M);}
            return V;};
        for(std::size_t N=0;N<Heights;++N){auto C=std::make_shared<Capture>();
            for(std::size_t K=0;K<16;++K)C->Pins.push_back(G.Tiles[(N*7+K)%Tiles]);
            auto V=MakeCover(N);auto P=std::make_shared<Plan>(Plan{C,V});G.Current.push_back(P);
            if(DenseRevision)G.Published.push_back(std::make_shared<Plan>(Plan{std::make_shared<Capture>(*C),MakeCover(N)}));
            else{G.Published.push_back(P);if(N%2==0)G.Published.push_back(std::make_shared<Plan>(Plan{C,V}));}
            if(N%13==0)G.Active.push_back(P);if(N%17==0)G.Pending.push_back(P);if(N%19==0)G.Rejected.push_back(P);
        }
        for(std::size_t N=0;N<32&&N<Tiles;++N)G.Retiring.push_back(G.Tiles[N]);return G;
    }
    void Parity(VisualAccountingScratch&Scratch){
        auto G=MakeGraph(2229,614,873);bool Fallback{};
        Require(Fast(G,Scratch,Fallback)==Collect<OrderedVisualAccountingSet>(G)&&!Fallback&&Scratch.Used==0,
            "representative shared/detached/rejected/retiring retained graph lost exact accounting parity");
        const auto Dense=MakeGraph(2229,614,873,8,true);
        Require(Fast(Dense,Scratch,Fallback)==Collect<OrderedVisualAccountingSet>(Dense)&&!Fallback&&Scratch.Used==0,
            "dense eight-master/two-revision/distinct-field graph did not retain exact fast parity");
        // All source records retire while immutable pending/rejected signatures
        // keep their pins. Every call starts fresh and sees the new ownership.
        G.Tiles.clear();G.Current.clear();G.Published.clear();
        Require(Fast(G,Scratch,Fallback)==Collect<OrderedVisualAccountingSet>(G)&&Scratch.Used==0,"retired-owner pins or fresh calls diverged");
        G.Active.clear();G.Pending.clear();G.Rejected.clear();G.Retiring.clear();G.Installed.clear();
        Require(Fast(G,Scratch,Fallback)==VisualPayloadTotals{0,OwnerBytes,0},"empty/reset scratch retained stale identities");
        G=MakeGraph(12300,0,0);
        Require(Fast(G,Scratch,Fallback)==Collect<OrderedVisualAccountingSet>(G)&&Fallback&&Scratch.Used==0,
            "saturated table returned partial charge or failed exact original fallback");
        // Ordered augmentation must retain its identity sets after collection;
        // detached fast totals are never used for this API.
        VisualPayloadAccounting Augmented;Augmented.Retain(G.Tiles.front().Mesh);const auto Before=Augmented.Totals();
        Augmented.Retain(G.Tiles.front().Mesh);Require(Augmented.Totals()==Before,"retained collector augmentation double-counted an alias");
        auto Other=std::make_shared<SurfaceMesh>();Augmented.Retain(std::shared_ptr<const SurfaceMesh>(Other));
        Require(Augmented.GeometryBytes==Before.GeometryBytes+sizeof(SurfaceMesh),"detached/rejected augmentation omitted distinct allocation");
        Require(FitsSourceVisualPayload(0,OwnerBytes,OwnerBytes)&&!FitsSourceVisualPayload(1,OwnerBytes,OwnerBytes),
            "workspace preflight escaped exact owner limit");
    }
    void HighParity(VisualAccountingScratch&Scratch){
        // Actual1024m identity cardinalities, not a captured object graph.
        // The retained original collector is the independent exact-byte oracle.
        const auto G=MakeGraph(3460,1631,1826);bool Fallback{};
        const auto Expected=Collect<OrderedVisualAccountingSet>(G);
        const auto At=std::chrono::steady_clock::now();const auto Actual=Fast(G,Scratch,Fallback);
        std::cout<<"[Terrain:AccountingHigh] Tiles=3460 Heights=1631 Volumes=1826 Faces="<<Actual.GetFaceBytes()/sizeof(VisualTileFaces)
            <<" Workspace="<<VisualAccountingScratch::Capacity<<" Fallback="<<Fallback
            <<" Seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-At).count()<<'\n';
        Require(Actual==Expected&&Scratch.Used==0,"large exact retained accounting or scope reset diverged");
        Require(!Fallback,"representative1024m identity graph repeatedly invokes the original ordered fallback");
        auto Extra=std::make_shared<SurfaceMesh>();Extra->Vertices.reserve(19);Extra->SharedMaterialField=G.Tiles.front().Mesh->SharedMaterialField;
        auto Packed=std::make_shared<PackedVisualMesh>();Packed->Bytes.reserve(93);
        for(const auto*Owner:{&G.Current,&G.Published,&G.Active,&G.Pending,&G.Rejected})for(bool Alias:{false,true}){
            const std::shared_ptr<const SurfaceMesh>Mesh=Alias?G.Tiles.front().Mesh:Extra;
            const std::shared_ptr<const PackedVisualMesh>Cold=Alias?G.Tiles.front().Packed:Packed;
            const auto Original=Collect<OrderedVisualAccountingSet>(G,nullptr,Owner,Mesh,Cold);
            const auto Actual=Fast(G,Scratch,Fallback,Owner,Mesh,Cold);
            Require(Actual==Original&&!Fallback&&!Scratch.Used,"completed result/replaced owner augmentation lost exact alias/field/packed accounting");
        }
        const auto Saturated=MakeGraph(12288,0,0);
        Require(Fast(Saturated,Scratch,Fallback,nullptr,Extra,Packed)==Collect<OrderedVisualAccountingSet>(Saturated,nullptr,nullptr,Extra,Packed)&&
            Fallback&&!Scratch.Used,"augmentation overflow did not rerun the complete original collector with exact added resources");
    }
    void SmallIndependentOracle(VisualAccountingScratch&Scratch){
        {FlatVisualAccountingSet<Draw>Keys(&Scratch);OrderedVisualAccountingSet<Draw>Reference;
            int A{},B{},C{},D{};
            for(const Draw Key:{Draw{},Draw{&A,&B,&C,&D},Draw{&A,&B,&C,nullptr},Draw{&A,&B,&C,&D},Draw{}})
                Require(Keys.insert(Key).second==Reference.insert(Key).second,"null or partial four-buffer identity alias changed");
            Require(Keys.size()==Reference.size(),"draw identity count diverged");}
        Scratch.Reset();
        bool Bounded{};try{(void)Scratch.Table<const void*>(VisualAccountingScratch::Capacity/sizeof(void*)+1);}
        catch(const VisualAccountingOverflow&){Bounded=true;}
        Require(Bounded&&Scratch.Used==0,"workspace overflow allocated beyond fixed owner storage");
        auto Field=std::make_shared<SurfaceMaterialField>();Field->Direct.reserve(17);
        auto Mesh=std::make_shared<SurfaceMesh>();Mesh->Vertices.reserve(9);Mesh->SharedMaterialField=Field;
        auto Transition=std::make_shared<SurfaceMaterialTransitions>();Transition->Views.push_back({{},Field});Transition->Views.push_back({{},Field});Mesh->MaterialTransitions=Transition;
        auto Faces=std::make_shared<VisualTileFaces>();auto Packed=std::make_shared<PackedVisualMesh>();Packed->Bytes.reserve(31);
        auto Height=std::make_shared<ExteriorHeightPayload>();
        const auto Expected=sizeof(SurfaceMesh)+Mesh->Vertices.capacity()*sizeof(SurfaceVertex)+GetSharedSurfaceMaterialFieldBytes(*Field)+
            sizeof(SurfaceMaterialTransitions)+2*sizeof(void*)+Transition->Views.capacity()*sizeof(SurfaceMaterialTransitionView)+GetPackedVisualMeshBytes(*Packed);
        BasicVisualPayloadAccounting<FlatVisualAccountingSet>Actual(&Scratch);
        for(unsigned N=0;N<8;++N){Actual.Retain(std::shared_ptr<const SurfaceMesh>(Mesh));Actual.Retain(std::shared_ptr<const VisualTileFaces>(Faces));
            Actual.Retain(std::shared_ptr<const PackedVisualMesh>(Packed));Actual.Retain(std::shared_ptr<const ExteriorHeightPayload>(Height));}
        Require(Actual.GeometryBytes==Expected&&Actual.PayloadBytes==sizeof(VisualTileFaces)+sizeof(ExteriorHeightPayload)+2*sizeof(void*)&&Actual.GetFaceBytes()==sizeof(VisualTileFaces),
            "independent alias/transition-first-occurrence byte oracle failed");
        Scratch.Reset();
        // Transition-first traversal charges the existing eight-pointer field
        // slack exactly once; a later SharedMaterialField alias adds nothing.
        Mesh->SharedMaterialField.reset();BasicVisualPayloadAccounting<FlatVisualAccountingSet>TransitionFirst(&Scratch);
        TransitionFirst.Retain(std::shared_ptr<const SurfaceMesh>(Mesh));
        Require(TransitionFirst.GeometryBytes==Expected-GetPackedVisualMeshBytes(*Packed)+8*sizeof(void*),"transition-first field slack changed");
        Scratch.Reset();
    }
    void Benchmark(VisualAccountingScratch&Scratch,bool Dense){
        const auto G=MakeGraph(2229,614,873,Dense?8:1,Dense);const auto Expected=Collect<OrderedVisualAccountingSet>(G);
        std::vector<double>Ordered,Flat;std::size_t Checksum{};
        for(unsigned Round=0;Round<8;++Round){
            for(const bool FastFirst:{false,true})for(unsigned Which=0;Which<2;++Which){const bool UseFast=bool(Which)^FastFirst;
                const auto Begin=std::chrono::steady_clock::now();
                for(unsigned N=0;N<24;++N){bool Fallback{};const auto Value=UseFast?Fast(G,Scratch,Fallback):Collect<OrderedVisualAccountingSet>(G);
                    Require(Value==Expected&&!Fallback,"benchmark graph changed parity or fell back");Checksum+=Value.Bytes();}
                const auto Ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-Begin).count()/24;
                (UseFast?Flat:Ordered).push_back(Ms);
            }
        }
        std::ranges::sort(Ordered);std::ranges::sort(Flat);
        std::cout<<"[Terrain:AccountingBenchmark] Dense="<<Dense<<" SyntheticTiles=2229 HeightPins=614 PackedPins=873 MastersPerCover="<<(Dense?8:1)
            <<" CoverRevisions="<<(Dense?2:1)<<" UniqueMeshes="<<(Dense?12053:2843)<<" UniqueFields="<<(Dense?9856:32)<<" AliasPinsPerCapture=16 Samples="<<Flat.size()
            <<" CallsPerSample=24 OrderedMedianMs="<<Ordered[Ordered.size()/2]<<" FlatMedianMs="<<Flat[Flat.size()/2]
            <<" WorkspaceOwnerBytes="<<OwnerBytes<<" Checksum="<<Checksum<<'\n';
    }
}
int main(int Argc,char**Argv)try{
    auto Scratch=std::make_unique<VisualAccountingScratch>();
    ScratchGenerationBoundaries(*Scratch);
    CurrentInventoryParity(*Scratch);
    if(Argc==2&&std::string_view(Argv[1])=="--high-tier"){HighParity(*Scratch);return 0;}
    Parity(*Scratch);SmallIndependentOracle(*Scratch);HighParity(*Scratch);
    if(Argc==2&&std::string_view(Argv[1])=="--benchmark"){Benchmark(*Scratch,false);Benchmark(*Scratch,true);}
    std::cout<<"[Terrain:AccountingParity] Exact graph/owner/face totals, fallback, alias and augmentation controls PASS\n";return 0;
}catch(const std::exception&Error){std::cerr<<"[Terrain:AccountingParity] "<<Error.what()<<'\n';return 1;}
