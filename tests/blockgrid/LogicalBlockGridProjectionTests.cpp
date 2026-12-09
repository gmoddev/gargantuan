#include "gargantuan/render/RenderProjection.hpp"
#include <iostream>
#include <stdexcept>
using namespace gargantuan;
namespace {void Require(bool V,const char *M){if(!V)throw std::runtime_error(M);}}
int main()try{
    RenderPublication P;P.Id=1;P.FullResync=true;P.Frame.ViewportWidth=P.Frame.ViewportHeight=100;
    const RenderMeshIdentity Mesh{100,1,RenderMeshDomain::BlockGrid};
    const auto Vertices=std::make_shared<const std::vector<RenderVertex>>(std::vector<RenderVertex>{{{0,0,0}},{{1,0,0}},{{0,1,0}}});
    const auto Indices=std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2});
    P.MeshCreates.push_back({Mesh,1,1,Vertices,Indices,{{0,0,0},{1,1,0}}});
    RenderObjectCreate A;A.Item.Object={20,1};A.Mesh=Mesh;A.LogicalInstance=7;
    auto B=A;B.LogicalInstance=8;B.Item.ModelMatrix[3].x=3;B.Item.InverseModelMatrix[3].x=-3;
    P.BlockGridDraws=std::make_shared<const RenderTerrainDraws>(RenderTerrainDraws{A,B});
    RenderLogicalBlockGridCoverage Coverage;Coverage.World={10,1};Coverage.Enabled=true;Coverage.MaximumDistance=256;
    Coverage.SourceCount=Coverage.OwnerCount=1;Coverage.Required=2;Coverage.Held=1;Coverage.Incomplete=Coverage.CapacityBlocked=1;
    Coverage.Owners[0]={A.Item.Object,4,3,true,2,1,1,1};P.LogicalBlockGridCoverage=Coverage;
    RenderProjection Projection;(void)Projection.Apply(P);
    Require(Projection.GetBlockGridDraws().size()==2&&Projection.GetBlockGridDraws()[1].LogicalInstance==8,"shared descriptor instances not preserved");
    Require(Projection.GetLogicalBlockGridCoverage().Required==2&&Projection.GetLogicalBlockGridCoverage().Held==1&&Projection.GetLogicalBlockGridCoverage().CapacityBlocked==1,"immutable logical coverage observations were not copied");
    const auto Reject=[&](RenderTerrainDraws Values){
        RenderPublication Bad;Bad.Id=2;Bad.BaseId=1;Bad.Frame=P.Frame;Bad.BlockGridDraws=std::make_shared<const RenderTerrainDraws>(std::move(Values));
        bool Failed=false;try{(void)Projection.Apply(Bad);}catch(const std::exception&){Failed=true;}
        Require(Failed&&Projection.GetLastPublicationId()==1,"malformed logical instances changed projection");
    };
    Reject({A,A});Reject({B,A});auto Legacy=A;Legacy.LogicalInstance=0;Reject({A,Legacy});
    for(unsigned Fault=0;Fault<3;++Fault){RenderPublication Bad;Bad.Id=2;Bad.BaseId=1;Bad.Frame=P.Frame;Bad.LogicalBlockGridCoverage=Coverage;
        if(Fault==0)Bad.LogicalBlockGridCoverage->Held=3;else if(Fault==1)Bad.LogicalBlockGridCoverage->Owners[0].Required=256+1;else Bad.LogicalBlockGridCoverage->OwnerCount=5;
        bool Failed=false;try{(void)Projection.Apply(Bad);}catch(const std::exception &){Failed=true;}
        Require(Failed&&Projection.GetLastPublicationId()==1&&Projection.GetLogicalBlockGridCoverage().Held==1,"malformed coverage observations mutated projection");
    }
    RenderPublication Retire;Retire.Id=2;Retire.BaseId=1;Retire.Frame=P.Frame;Retire.BlockGridDraws=std::make_shared<const RenderTerrainDraws>();Retire.MeshRemoves.push_back({Mesh});
    Retire.LogicalBlockGridCoverage=RenderLogicalBlockGridCoverage{};
    (void)Projection.Apply(Retire);Require(Projection.GetBlockGridDraws().empty()&&Projection.GetMeshCount()==0,"logical retirement leaked binding or descriptor");
    Require(Projection.GetLogicalBlockGridCoverage().Required==0,"logical retirement leaked coverage observations");
    auto Boundary=std::make_shared<RenderTerrainDraws>();Boundary->reserve(MaximumRenderLogicalBlockGridInstances);
    for(std::size_t I=0;I<MaximumRenderLogicalBlockGridInstances;++I){auto Draw=A;Draw.LogicalInstance=I+1;Boundary->push_back(Draw);}
    RenderPublication Large;Large.Id=3;Large.FullResync=true;Large.Frame=P.Frame;Large.MeshCreates=P.MeshCreates;Large.BlockGridDraws=Boundary;
    (void)Projection.Apply(Large);
    Require(Projection.GetBlockGridDraws().size()==131072&&Projection.GetBlockGridDraws().back().LogicalInstance==131072,
        "bounded logical projection ceiling truncated32-bit instance addresses");
    auto Excess=std::make_shared<RenderTerrainDraws>(*Boundary);auto Extra=A;Extra.LogicalInstance=131073;Excess->push_back(Extra);
    RenderPublication TooLarge;TooLarge.Id=4;TooLarge.BaseId=3;TooLarge.Frame=P.Frame;TooLarge.BlockGridDraws=Excess;
    bool Denied=false;try{(void)Projection.Apply(TooLarge);}catch(const std::exception&){Denied=true;}
    Require(Denied&&Projection.GetLastPublicationId()==3&&Projection.GetBlockGridDraws().size()==131072,
        "logical ceiling plus one mutated accepted projection");
    Require(MaximumRenderBlockGridPages==4096&&MaximumRenderTerrainChunks==4096&&MaximumRenderLogicalBlockGridTileParts==65536,
        "aggregate logical calibration changed ordinary/per-tile or current Terrain display limits");
    std::cout<<"[BlockGrid:LogicalProjection] shared descriptors, identity denial and retirement passed\n";return 0;
}catch(const std::exception &E){std::cerr<<"[BlockGrid:LogicalProjection] "<<E.what()<<'\n';return 1;}
