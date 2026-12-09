#include "terrain/HeightBoundaryCapture.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace gargantuan;using namespace gargantuan::terrain;
namespace {
    void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}
    RenderMeshCreate Mesh(std::initializer_list<glm::vec3>Positions,std::initializer_list<std::uint32_t>Indices,bool Compact=false){
        RenderMeshCreate R;R.Mesh={7,1,RenderMeshDomain::Terrain};auto V=std::make_shared<std::vector<RenderVertex>>();
        for(auto P:Positions)V->push_back({.Position=P,.Normal={0,1,0}});R.Vertices=std::move(V);
        if(Compact){auto I=std::make_shared<std::vector<std::uint16_t>>();for(auto N:Indices)I->push_back(std::uint16_t(N));R.Indices16=std::move(I);}
        else R.Indices=std::make_shared<const std::vector<std::uint32_t>>(Indices);
        return R;
    }
    RenderMeshCreate Top(bool Compact=false){return Mesh({{32,.25f,0},{32,.5f,16},{31,.375f,8},{32,.75f,32},{31,.625f,24}},
        {0,1,2,1,3,4},Compact);}
    ExteriorHeightDefinition Envelope(){return {ExteriorHeightProvider::Procedural,"capture-test",-8192,-8192,8192,8192,-16,64,.25,.125,0,1,{}};}
    void ExactAndCharts(){
        for(bool Compact:{false,true}){
            auto M=Top(Compact);const std::array R{HeightBoundaryResource{&M,{-32,0,0}}};
            const auto C=CaptureHeightBoundary(R,{}, {0,0,0},0,0);
            Require(C&&C->Points.size()==3&&C->TrianglesRead==2&&!C->OccludedComponents&&C->WorkBytes<=2*1024*1024,"complete actual draw boundary capture failed");
            SurfaceMesh Proposed;for(const auto&V:*M.Vertices){SurfaceVertex S;S.Position={V.Position.x,V.Position.y,V.Position.z};S.Normal={V.Normal.x,V.Normal.y,V.Normal.z};Proposed.Vertices.push_back(S);}
            for(std::size_t I=0;I<M.GetIndexCount();++I)Proposed.Indices.push_back(M.GetIndex(I));
            const std::array ProposedView{HeightBoundaryResource{nullptr,{-32,0,0},&Proposed}};
            const auto Native=CaptureHeightBoundary(ProposedView,{}, {0,0,0},0,0);
            Require(Native&&Native->Points.size()==C->Points.size()&&Native->TrianglesRead==C->TrianglesRead&&
                std::equal(Native->Points.begin(),Native->Points.end(),C->Points.begin(),[](const auto&A,const auto&B){return A.Position==B.Position&&A.Normal==B.Normal;}),
                "proposed final surface capture differs from its exact renderer conversion");
            const std::array Ambiguous{HeightBoundaryResource{&M,{-32,0,0},&Proposed}};
            Require(!CaptureHeightBoundary(Ambiguous,{}, {0,0,0},0,0),"ambiguous raw/converted boundary geometry accepted");
            for(std::size_t I=0;I<3;++I){const auto&V=M.Vertices->at(I==2?3:I);const auto&P=C->Points[I];
                Require(P.Position==SurfacePoint{0,V.Position.y,V.Position.z}&&P.Normal==SurfacePoint{0,1,0},"actual original breakpoint/normal changed");}
            const std::array Negative{HeightBoundaryResource{&M,{-64,0,0}}};
            const auto N=CaptureHeightBoundary(Negative,{}, {-1,0,0},0,0);
            Require(N&&N->Points.size()==C->Points.size()&&N->Points[1].Position==C->Points[1].Position,"negative chart used truncation/cube bounds");
            auto Different=std::make_shared<std::vector<RenderVertex>>(*M.Vertices);Different->at(0).Position.y=std::nextafter(.25f,1.f);M.Vertices=Different;
            Require(!CaptureHeightBoundary(R,{}, {0,0,0},32,0),"lossy canonical-to-height chart conversion was certified exact");
        }
        auto A=Mesh({{32,.25f,0},{32,.5f,16},{31,.375f,8}},{0,1,2});
        auto B=Mesh({{32,.5f,16},{32,.75f,32},{31,.625f,24}},{0,1,2});
        const std::array Split{HeightBoundaryResource{&A,{-32,0,0}},HeightBoundaryResource{&B,{-32,0,0}}};
        Require(CaptureHeightBoundary(Split,{}, {0,0,0},0,0).has_value(),"complete actual multi-resource chain lost shared endpoint");
        Require(!CaptureHeightBoundary(std::span(Split).first(1),{}, {0,0,0},0,0),"missing source interval granted boundary completeness");
    }
    void ClosedComponents(){
        auto T=Top();auto Loop=Mesh({{32,-4,8},{32,-3,16},{32,-4,24},{32,-5,16},{31,-4,16}},
            {0,1,4,1,2,4,2,3,4,3,0,4});
        const std::array R{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Loop,{-32,0,0}}};
        Require(!CaptureHeightBoundary(R,{}, {0,0,0},0,0),"unclassified closed component silently omitted");
        const auto D=Envelope();const auto C=CaptureHeightBoundary(R,{}, {0,0,0},0,0,{}, {},&D);
        Require(C&&C->Points.size()==3&&C->OccludedComponents==1&&C->OccludedEdges==4&&C->OcclusionChecks,
            "declared closed lower loop failed full actual top occlusion proof");
        auto Raised=std::make_shared<std::vector<RenderVertex>>(*Loop.Vertices);Raised->at(1).Position.y=.5f;Loop.Vertices=Raised;
        Require(!CaptureHeightBoundary(R,{}, {0,0,0},0,0,{}, {},&D),"touching/ambiguous component was classified hidden");
        // Endpoints below do not suffice: this loop's top edge crosses a low
        // breakpoint in the actual top polyline, so the whole edge is rejected.
        auto Dip=Top();auto V=std::make_shared<std::vector<RenderVertex>>(*Dip.Vertices);V->at(1).Position.y=-10;Dip.Vertices=V;
        auto FlatLoop=Mesh({{32,-1,4},{32,-1,28},{32,-2,16},{31,-1,16}},{0,1,3,1,2,3,2,0,3});
        const std::array Crossing{HeightBoundaryResource{&Dip,{-32,0,0}},HeightBoundaryResource{&FlatLoop,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Crossing,{}, {0,0,0},0,0,{}, {},&D),"closed-loop endpoints bypassed crossed top breakpoint");
    }
    void VerticalLowerComponents(){
        const auto D=Envelope();
        for(bool Compact:{false,true}){
            auto T=Top(Compact);
            auto Loop=Mesh({{32,-4,8},{32,-3,8},{32,-3,24},{32,-4,24},{31,-3.5f,16}},
                {0,1,4,1,2,4,2,3,4,3,0,4},Compact);
            const std::array R{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Loop,{-32,0,0}}};
            const auto Unclassified=CaptureHeightBoundary(R,{}, {0,0,0},0,0);
            Require(!Unclassified&&Unclassified.error()==HeightBoundaryCaptureFailure::NeedsVolume,
                "undeclared vertical lower component was omitted");
            const auto Baseline=CaptureHeightBoundary(std::span(R).first(1),{}, {0,0,0},0,0);
            const auto C=CaptureHeightBoundary(R,{}, {0,0,0},0,0,{}, {},&D);
            Require(Baseline&&C&&C->Points.size()==Baseline->Points.size()&&C->OccludedComponents==1&&
                !C->OccludedOpenComponents&&C->OccludedEdges==4&&C->OcclusionChecks&&
                std::equal(C->Points.begin(),C->Points.end(),Baseline->Points.begin(),[](const auto&A,const auto&B){
                    return A.Position==B.Position&&A.Normal==B.Normal;}),
                "strictly hidden vertical lower loop changed the exact top or forced volume");
            SurfaceMesh Proposed;for(const auto&V:*Loop.Vertices){SurfaceVertex S;
                S.Position={V.Position.x,V.Position.y,V.Position.z};S.Normal={V.Normal.x,V.Normal.y,V.Normal.z};Proposed.Vertices.push_back(S);}
            for(std::size_t N=0;N<Loop.GetIndexCount();++N)Proposed.Indices.push_back(Loop.GetIndex(N));
            const std::array Native{R[0],HeightBoundaryResource{nullptr,{-32,0,0},&Proposed}};
            const auto Raw=CaptureHeightBoundary(Native,{}, {0,0,0},0,0,{}, {},&D);
            Require(Raw&&Raw->OccludedEdges==4&&Raw->Points.size()==C->Points.size()&&
                std::equal(Raw->Points.begin(),Raw->Points.end(),C->Points.begin(),[](const auto&A,const auto&B){
                    return A.Position==B.Position&&A.Normal==B.Normal;}),"proposed vertical lower proof differed from converted geometry");
            for(float Y:{.375f,std::nextafter(.375f,-1.f),1.f}){
                auto Changed=std::make_shared<std::vector<RenderVertex>>(*Loop.Vertices);Changed->at(1).Position.y=Y;Loop.Vertices=Changed;
                const auto Exposed=CaptureHeightBoundary(R,{}, {0,0,0},0,0,{}, {},&D);
                Require(!Exposed&&Exposed.error()==HeightBoundaryCaptureFailure::NeedsVolume,
                    "touching, rounded-margin or exposed vertical component was omitted");
            }
        }
        auto Step=Mesh({{32,.25f,0},{32,.5f,16},{31,.375f,8},{32,.625f,16},{31,.5625f,16},{32,.75f,32},{31,.6875f,24}},
            {0,1,2,1,3,4,3,5,6});
        const std::array TopStep{HeightBoundaryResource{&Step,{-32,0,0}}};
        for(const auto*Declaration:{static_cast<const ExteriorHeightDefinition*>(nullptr),&D}){
            const auto C=CaptureHeightBoundary(TopStep,{}, {0,0,0},0,0,{}, {},Declaration);
            Require(!C&&C.error()==HeightBoundaryCaptureFailure::NeedsVolume,"vertical selected top was certified as an increasing chain");
        }
        auto Zero=Mesh({{32,-4,8},{32,-4,8},{31,-4,8}},{0,1,2});auto T=Top();
        const std::array Degenerate{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Zero,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Degenerate,{}, {0,0,0},0,0,{}, {},&D),"zero-length 3D edge entered the lower graph");
        auto Branch=Mesh({{32,-4,8},{32,-3,8},{32,-3,24},{32,-4,24},{31,-3.5f,16},{32,-5,8},{31,-4.5f,8}},
            {0,1,4,1,2,4,2,3,4,3,0,4,0,5,6});
        const std::array Branched{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Branch,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Branched,{}, {0,0,0},0,0,{}, {},&D),"branched vertical lower graph was classified hidden");
        auto Shared=Mesh({{32,.5f,16},{32,-4,8},{32,-4,24},{31,-2,16}},{0,1,3,1,2,3,2,0,3});
        const std::array Touching{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Shared,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Touching,{}, {0,0,0},0,0,{}, {},&D),"lower graph sharing a top vertex bypassed degree/occlusion rejection");
    }
    void CompleteLowerOpenComponents(){
        auto T=Top();auto Bottom=Mesh({{32,-16,0},{32,-16,16},{31,-16,8},{32,-16,32},{31,-16,24}},{0,1,2,1,3,4});
        auto Normals=std::make_shared<std::vector<RenderVertex>>(*Bottom.Vertices);for(auto&V:*Normals)V.Normal={0,-1,0};Bottom.Vertices=Normals;
        const std::array R{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Bottom,{-32,0,0}}};
        Require(!CaptureHeightBoundary(R,{}, {0,0,0},0,0),"undeclared lower open component silently omitted");
        const auto D=Envelope();const auto C=CaptureHeightBoundary(R,{}, {0,0,0},0,0,{}, {},&D);
        Require(C&&C->Points.size()==3&&C->OccludedComponents==1&&C->OccludedOpenComponents==1&&C->OccludedEdges==2,
            "complete declared lower face intersection forced permanent volume despite actual occlusion");
        auto Portal=Mesh({{32,-4,4},{32,-4,28},{31,-4,16}},{0,1,2});
        const std::array Incomplete{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Portal,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Incomplete,{}, {0,0,0},0,0,{}, {},&D),"interior dangling/open portal borrowed closed-envelope completeness");
        std::optional<SurfacePoint>Endpoint;HeightBoundaryCaptureOptions Discovery;Discovery.IncompleteLowerEndpoint=&Endpoint;
        const auto Missing=CaptureHeightBoundary(Incomplete,{}, {0,0,0},0,0,Discovery,{},&D);
        Require(!Missing&&Missing.error()==HeightBoundaryCaptureFailure::NeedsVolume&&Endpoint&&
            Endpoint->Y==-4&&(Endpoint->Z==4||Endpoint->Z==28),"rejected lower endpoint discovery changed rejection or lost exact chart point");
        Require(CaptureHeightBoundary(R,{}, {0,0,0},0,0,Discovery,{},&D).has_value()&&!Endpoint,
            "successful capture retained an earlier incomplete endpoint hint");
        std::stop_source Stop;Stop.request_stop();Endpoint=SurfacePoint{1,2,3};
        Require(!CaptureHeightBoundary(Incomplete,{}, {0,0,0},0,0,Discovery,Stop.get_token(),&D)&&!Endpoint,
            "canceled capture retained an earlier endpoint hint");
        auto Crossing=Mesh({{32,-4,0},{32,1,16},{31,-1,8},{32,-4,32},{31,-1,24}},{0,1,2,1,3,4});
        const std::array Exposed{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Crossing,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Exposed,{}, {0,0,0},0,0,{}, {},&D),"exposed/crossing lower open curve was omitted");
        auto U=Mesh({{32,-4,0},{32,-4.5f,16},{31,-4.25f,8},{32,-5,0},{31,-4.75f,8}},{0,1,2,1,3,4});
        const std::array SameEdge{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&U,{-32,0,0}}};
        const auto Curve=CaptureHeightBoundary(SameEdge,{}, {0,0,0},0,0,{}, {},&D);
        Require(Curve&&Curve->OccludedOpenComponents==1,"complete lower U intersection at the same face boundary rejected");
    }
    void Denials(){
        auto T=Top();const std::array R{HeightBoundaryResource{&T,{-32,0,0}}};HeightBoundaryCaptureOptions O;
        const std::array HugeOrigin{HeightBoundaryResource{&T,{-32,std::numeric_limits<double>::max(),0}}};
        const auto Origin=CaptureHeightBoundary(HugeOrigin,{}, {0,0,0},0,0);
        Require(!Origin&&Origin.error()==HeightBoundaryCaptureFailure::InvalidInput,"finite out-of-f32 origin narrowed before validation");
        auto HugeVertices=std::make_shared<std::vector<RenderVertex>>(*T.Vertices);HugeVertices->at(0).Position.y=std::numeric_limits<float>::max();
        auto HugeMesh=T;HugeMesh.Vertices=HugeVertices;const std::array HugeLocal{HeightBoundaryResource{&HugeMesh,{-32,std::numeric_limits<float>::max(),0}}};
        const auto Local=CaptureHeightBoundary(HugeLocal,{}, {0,0,0},0,0);
        Require(!Local&&Local.error()==HeightBoundaryCaptureFailure::NeedsVolume,"finite origin-plus-vertex sum narrowed outside local range");
        O.MaximumPoints=2;Require(!CaptureHeightBoundary(R,{}, {0,0,0},0,0,O),"point quota ignored");
        O={};O.MaximumTriangles=1;const auto Triangles=CaptureHeightBoundary(R,{}, {0,0,0},0,0,O);
        Require(!Triangles&&Triangles.error()==HeightBoundaryCaptureFailure::WorkLimit,"triangle work quota ignored");
        O={};O.MaximumWorkBytes=1;const auto Bytes=CaptureHeightBoundary(R,{}, {0,0,0},0,0,O);
        Require(!Bytes&&Bytes.error()==HeightBoundaryCaptureFailure::WorkLimit,"PMR/output reservation ignored");
        std::stop_source Stop;Stop.request_stop();const auto Canceled=CaptureHeightBoundary(R,{}, {0,0,0},0,0,{},Stop.get_token());
        Require(!Canceled&&Canceled.error()==HeightBoundaryCaptureFailure::Canceled,"canceled capture granted contour");
        T.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,99});
        const auto Invalid=CaptureHeightBoundary(R,{}, {0,0,0},0,0);
        Require(!Invalid&&Invalid.error()==HeightBoundaryCaptureFailure::InvalidInput,"invalid draw index was dereferenced or accepted");
    }
    void DerivedCanonicalTop(){
        auto T=Top(),Lower=Top();auto Vertices=std::make_shared<std::vector<RenderVertex>>(*Lower.Vertices);
        for(auto&V:*Vertices)V.Position.y-=4;Lower.Vertices=Vertices;
        const std::array BaseResources{HeightBoundaryResource{&T,{-32,0,0}}};
        const std::array Actual{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Lower,{-32,0,0}}};
        const auto D=Envelope();const auto Base=CaptureHeightBoundary(BaseResources,{}, {0,0,0},0,0,{}, {},&D);
        Require(bool(Base),"derived witness has no canonical top");
        Require(!CaptureHeightBoundary(Actual,{}, {0,0,0},0,0),"strict derived path changed");
        const auto Accepted=CaptureHeightBoundary(Actual,{}, {0,0,0},0,0,{}, {},&D,Base->Points);
        Require(Accepted&&Accepted->OccludedOpenComponents==1&&Accepted->OccludedEdges==2,"exact derived top/lower proof rejected");
        auto Wrong=Base->Points;Wrong[1].Position.Y=std::nextafter(Wrong[1].Position.Y,1.f);
        Require(!CaptureHeightBoundary(Actual,{}, {0,0,0},0,0,{}, {},&D,Wrong),"changed interior top borrowed canonical witness");
        Wrong=Base->Points;Wrong[1].Normal.X=std::nextafter(0.f,1.f);
        Require(!CaptureHeightBoundary(Actual,{}, {0,0,0},0,0,{}, {},&D,Wrong),"changed interior normal borrowed canonical witness");
        Require(!CaptureHeightBoundary(Actual,{}, {0,0,0},0,0,{}, {},nullptr,Base->Points),"top witness invented source envelope authority");
        auto Portal=Mesh({{32,-4,4},{32,-4,28},{31,-4,16}},{0,1,2});
        const std::array Open{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Portal,{-32,0,0}}};
        Require(!CaptureHeightBoundary(Open,{}, {0,0,0},0,0,{}, {},&D,Base->Points),"derived witness omitted dangling portal");
        HeightBoundaryCaptureOptions Limited;Limited.MaximumOcclusionChecks=1;
        const auto Work=CaptureHeightBoundary(Actual,{}, {0,0,0},0,0,Limited,{},&D,Base->Points);
        Require(!Work&&Work.error()==HeightBoundaryCaptureFailure::WorkLimit,"derived occlusion budget ignored");
    }
    void RejectedGraphDiagnostic(){
        auto T=Top(),Lower=Top();auto Vertices=std::make_shared<std::vector<RenderVertex>>(*Lower.Vertices);
        for(auto&V:*Vertices)V.Position.y-=4;Lower.Vertices=Vertices;
        const std::array Resources{HeightBoundaryResource{&T,{-32,0,0}},HeightBoundaryResource{&Lower,{-32,0,0}}};
        const auto Original=CaptureHeightBoundary(Resources,{}, {0,0,0},0,0);
        HeightBoundaryCaptureDiagnostic First;HeightBoundaryCaptureOptions Options;Options.Diagnostic=&First;
        const auto Observed=CaptureHeightBoundary(Resources,{}, {0,0,0},0,0,Options);
        Require(!Original&&!Observed&&Original.error()==HeightBoundaryCaptureFailure::NeedsVolume&&Observed.error()==Original.error(),
            "graph diagnostics changed strict multiple-chain rejection");
        if(trace::Recording())Require(First.RejectedGraphCaptured,"first rejected graph diagnostic absent");
        HeightBoundaryCaptureDiagnostic Second;Options.Diagnostic=&Second;
        Require(!CaptureHeightBoundary(Resources,{}, {0,0,0},0,0,Options)&&!Second.RejectedGraphCaptured,
            "rejected graph diagnostic repeated or changed acceptance");
    }
    void RoundedOcclusion(){
        auto T=Mesh({{32,.03f,0},{32,0,.04f},{31,.015f,.02f},{32,0,32},{31,0,16}},{0,1,2,1,3,4});
        auto Loop=Mesh({{32,.003f,.032f},{32,-.1f,.1f},{32,-.2f,.13f},{32,-.1f,.08f},{31,-.1f,.08f}},
            {0,1,4,1,2,4,2,3,4,3,0,4});
        constexpr double OriginZ=1048512;constexpr ExteriorHeightKey Key{0,32766,0};
        const std::array R{HeightBoundaryResource{&T,{-32,0,OriginZ}},HeightBoundaryResource{&Loop,{-32,0,OriginZ}}};
        auto D=Envelope();D.MinX=D.MinZ=-1048575;D.MaxXExclusive=D.MaxZExclusive=1048575;D.ClosedShellDepth=1e-4;
        Require(float(OriginZ+double(.04f))==float(OriginZ+double(.032f)),"rounded horizontal alias control not exercised");
        const auto C=CaptureHeightBoundary(R,{},Key,0,0,{}, {},&D);
        Require(!C&&C.error()==HeightBoundaryCaptureFailure::NeedsVolume,"world-XZ rounding exposed an omitted closed component");
        auto Collapsed=std::make_shared<std::vector<RenderVertex>>(*T.Vertices);Collapsed->at(1).Position.z=.01f;T.Vertices=Collapsed;
        Require(!CaptureHeightBoundary(R,{},Key,0,0,{}, {},&D),"collapsed rounded top parameters granted occlusion");
    }
}
int main()try{ExactAndCharts();ClosedComponents();VerticalLowerComponents();CompleteLowerOpenComponents();Denials();RoundedOcclusion();DerivedCanonicalTop();RejectedGraphDiagnostic();std::cout<<"[Terrain:HeightBoundary] exact capture/closed component/derived witness/work/one-shot diagnostic controls PASS\n";return 0;}
catch(const std::exception&E){std::cerr<<"[Terrain:HeightBoundary] "<<E.what()<<'\n';return 1;}
