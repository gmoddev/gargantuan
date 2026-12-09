#include "terrain/ExteriorHeightCover.hpp"
#include "terrain/HeightSurfaceTopology.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include "terrain/ExteriorPreparationRecovery.hpp"
#include "terrain/ExteriorPreparationStatus.hpp"
#include "terrain/SourceVisualWork.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <cstdlib>
#include <stdexcept>

namespace {thread_local bool FailNextExteriorAllocation{};}
// One-shot current-thread fault at a REAL material/codec allocation. No native
// status is fabricated and the switch is disabled for every other test action.
void*operator new(std::size_t Bytes){
    if(std::exchange(FailNextExteriorAllocation,false))throw std::bad_alloc{};
    if(auto*Value=std::malloc(std::max(Bytes,std::size_t{1})))return Value;
    throw std::bad_alloc{};
}
void operator delete(void*Value)noexcept{std::free(Value);}
void operator delete(void*Value,std::size_t)noexcept{std::free(Value);}

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
	void Require(bool V, const char *M) {
		if (!V) throw std::runtime_error(M);
	}
	template <class T> T Take(std::expected<T, ExteriorHeightCoverFailure> V, const char *M) {
		if (!V) {
			std::cerr << "[Terrain:ExteriorHeightCover] " << M << " failure=" << unsigned(V.error()) << '\n';
			throw std::runtime_error(M);
		}
		return std::move(*V);
	}
	AssetContentId Binding() {
		const std::array<std::uint8_t, 3> Data{1, 2, 3};
		return AssetContentId::Hash(Data);
	}
	ExteriorHeightDefinition Definition() {
		return {
			ExteriorHeightProvider::Procedural, "mixed-cover", -8192, -8192, 8192, 8192, -64, 64, .25, .125, 0, 1, {}
		};
	}
	ExteriorHeightPayload Payload(ExteriorHeightKey K, bool Flat = false) {
		ExteriorHeightPayload P;
		P.Cells.fill(1);
		for (int Z = -1; Z <= 33; ++Z)
			for (int X = -1; X <= 33; ++X) {
				const auto Wx = K.X * K.Span() + X * K.Stride(), Wz = K.Z * K.Span() + Z * K.Stride();
				P.Nodes[std::size_t(X + 1 + 35 * (Z + 1))] = {
					Flat ? 16. : 16. + double(Wx + Wz) / 64., MaterialId((Wx + Wz) % 7 == 0 ? 2 : 1)
				};
			}
		return P;
	}
	std::array<double, 3> World(const HeightBoundaryPoint &P, ExteriorHeightKey K, double Y) {
		return {K.X * K.Span() + P.Position.X, Y + P.Position.Y, K.Z * K.Span() + P.Position.Z};
	}
	void BuildReadClosure(const ExteriorHeightCoverInput &I,const ExteriorHeightCoverPlan &P,bool Compatible) {
		const auto Full=Take(BuildExteriorHeightCover(I,P,{},Compatible),"full Build read oracle");
		// Provenance indices refer to the ORIGINAL complete Plan input order.
		// A Build must not dereference them as a newly localized peer row.
		auto Owned=P;Owned.HeightDependencies={std::numeric_limits<std::size_t>::max()};
		Owned.VolumeDependencies=Owned.HeightDependencies;
		for(auto&M:Owned.Masters)M.SourceIndex=std::numeric_limits<std::size_t>::max();
		for(auto&M:Owned.BoundaryMaterials)if(M)M->SourceIndex=std::numeric_limits<std::size_t>::max();
		const ExteriorHeightBuildInput Local{I.Grid,I.Target,I.YOrigin,I.Payload,I.CanonicalBinding};
		const auto Built=Take(BuildExteriorHeightCover(Local,Owned,{},Compatible),"explicit owned Build closure");
		Require(Full.Metrics.TotalError==Built.Metrics.TotalError&&Full.Metrics.ReconstructionError==Built.Metrics.ReconstructionError&&
			Full.Metrics.RoundoffAllowance==Built.Metrics.RoundoffAllowance,"local Build changed error certificate");
		const auto A=PackVisualMesh(Full.Mesh,MaximumPackedTransitionVisualMeshBytes),
			B=PackVisualMesh(Built.Mesh,MaximumPackedTransitionVisualMeshBytes);
		Require(A&&B&&(*A)->Bytes==(*B)->Bytes,"local Build changed actual packed geometry/material bytes");
		auto Legacy=I;Legacy.Heights={};Legacy.Volumes={};Legacy.MetadataOnlyHeights=true;
		const auto Refused=BuildExteriorHeightCover(Legacy,Owned,{},Compatible);
		Require(!Refused&&Refused.error()==ExteriorHeightCoverFailure::Unavailable,"legacy metadata refusal bypassed");
		{auto Bad=Local;Bad.Target.Level=255;
		Require(!BuildExteriorHeightCover(Bad,Owned,{},Compatible),"invalid local key accepted");}
		{auto Bad=Local;Bad.YOrigin=std::numeric_limits<double>::infinity();
		Require(!BuildExteriorHeightCover(Bad,Owned,{},Compatible),"invalid local chart accepted");}
		{auto Bad=Local;Bad.CanonicalBinding={};
		Require(!BuildExteriorHeightCover(Bad,Owned,{},Compatible),"missing local binding accepted");}
		ExteriorHeightCoverOptions O;O.MaximumWorkBytes=1;
		const auto Limited=BuildExteriorHeightCover(Local,Owned,O,Compatible);
		Require(!Limited&&Limited.error()==ExteriorHeightCoverFailure::WorkLimit,"local Build work bound ignored");
		std::stop_source Stop;Stop.request_stop();const auto Canceled=BuildExteriorHeightCover(Local,Owned,{},Compatible,Stop.get_token());
		Require(!Canceled&&Canceled.error()==ExteriorHeightCoverFailure::Canceled,"local Build cancellation ignored");
	}
	void SameLevel() {
		const auto D = Definition();
		auto A = Payload({-1, 0, 0}), B = Payload({0, 0, 0});
		const std::array Heights{
			ExteriorHeightCoverPatch{{-1, 0, 0}, &A, -32}, ExteriorHeightCoverPatch{{0, 0, 0}, &B, 0}
		};
		const ExteriorHeightCoverInput Ia{D, {}, {-1, 0, 0}, -32, A, Heights, {}, Binding()},
			Ib{D, {}, {0, 0, 0}, 0, B, Heights, {}, Binding()};
		const auto Pa = Take(PlanExteriorHeightCover(Ia), "same-level first plan"),
				   Pb = Take(PlanExteriorHeightCover(Ib), "same-level second plan");
		Require(
			Pa.Masters.empty() && Pb.Masters.empty() && Pa.Boundaries[1].size() == 33 && Pb.Boundaries[0].size() == 33,
			"same-level complete strict plan absent"
		);
		for (std::size_t N = 0; N < 33; ++N)
			Require(
				World(Pa.Boundaries[1][N], Ia.Target, Ia.YOrigin) ==
						World(Pb.Boundaries[0][N], Ib.Target, Ib.YOrigin) &&
					Pa.Boundaries[1][N].Normal == Pb.Boundaries[0][N].Normal,
				"same-level native edge/normal disagreement"
			);
		const auto Built = Take(BuildExteriorHeightCover(Ib, Pb, {}), "same-level strict material build");
		BuildReadClosure(Ib,Pb,false);
		Require(
			Take(AreExteriorHeightCoverPlansCompatible(Ia, Pa, Ib, Pb), "same-level pair proof"),
			"coherent same-level pair rejected"
		);
		Require(
			Built.Mesh.MaterialMode == TerrainMaterialFieldMode::SurfaceLayersV1 &&
				Built.Metrics.MaterialCompatibleMask == 1,
			"strict coherent material halo was not preserved"
		);
		A.Nodes[std::size_t(33 + 35 * 2)].Material = 9;
		Require(!PlanExteriorHeightCover(Ib), "shared halo mismatch admitted");
	}
	void LocalBuildGrids() {
		const auto D=Definition();
		for(const auto Shift:{-1,0,1})for(unsigned L=0;L<4;++L){
			const GridSpec Grid{std::int8_t(Shift)};const ExteriorHeightKey A{-1,0,std::uint8_t(L)},B{0,0,std::uint8_t(L)};
			auto P=Payload(A,true),Q=Payload(B,true);for(auto&N:P.Nodes)N.Material=1;for(auto&N:Q.Nodes)N.Material=1;
			const std::array H{ExteriorHeightCoverPatch{A,&P,-32},ExteriorHeightCoverPatch{B,&Q,0}};
			const ExteriorHeightCoverInput I{D,Grid,A,-32,P,H,{},Binding()};
			const auto Plan=Take(PlanExteriorHeightCover(I),"local Build grid/level plan");BuildReadClosure(I,Plan,false);
		}
	}
	void ReadEnvelope() {
		const auto Compare=[](const auto&A,const auto&B){
			Require(A.Kinds==B.Kinds&&A.HeightDependencies==B.HeightDependencies&&A.VolumeDependencies==B.VolumeDependencies&&
				A.LowerResources==B.LowerResources&&A.Masters.size()==B.Masters.size()&&A.Checks==B.Checks&&A.WorkBytes==B.WorkBytes,
				"selected numeric plan changed dependency/layout facts");
			for(unsigned S=0;S<4;++S){Require(A.Boundaries[S].size()==B.Boundaries[S].size(),"selected edge count changed");
				for(std::size_t N=0;N<A.Boundaries[S].size();++N)Require(A.Boundaries[S][N].Position==B.Boundaries[S][N].Position&&
					A.Boundaries[S][N].Normal==B.Boundaries[S][N].Normal,"selected edge/normal changed");}
			for(unsigned S=0;S<4;++S){Require(bool(A.BoundaryMaterials[S])==bool(B.BoundaryMaterials[S]),"selected boundary material absent");
				if(A.BoundaryMaterials[S]){const auto&X=*A.BoundaryMaterials[S];const auto&Y=*B.BoundaryMaterials[S];
					Require(X.Origin.X==Y.Origin.X&&X.Origin.Y==Y.Origin.Y&&X.Origin.Z==Y.Origin.Z&&X.Field.Spacing==Y.Field.Spacing,
						"selected boundary material chart changed");
					for(std::size_t K=0;K<GetSurfaceMaterialFieldSize(X.Field);++K)
						Require(GetSurfaceMaterial(X.Field,K)==GetSurfaceMaterial(Y.Field,K),"selected boundary material IDs changed");}}
			for(std::size_t N=0;N<A.Masters.size();++N){const auto&X=A.Masters[N];const auto&Y=B.Masters[N];
				Require(X.Origin.X==Y.Origin.X&&X.Origin.Y==Y.Origin.Y&&X.Origin.Z==Y.Origin.Z&&X.SourceIndex==Y.SourceIndex&&X.Volume==Y.Volume,
					"selected master chart changed");
				Require(X.Field.MaterialMode==Y.Field.MaterialMode&&X.Field.Spacing==Y.Field.Spacing&&X.Field.MaterialExtent==Y.Field.MaterialExtent,
					"selected master field changed");
				for(std::size_t K=0;K<GetSurfaceMaterialFieldSize(X.Field);++K)
					Require(GetSurfaceMaterial(X.Field,K)==GetSurfaceMaterial(Y.Field,K),"selected material changed");}
		};
		for(const auto Shift:{-1,0,1})for(unsigned Level=0;Level<4;++Level){
			const GridSpec Grid{std::int8_t(Shift)};auto D=Definition();
			const ExteriorHeightKey T{-1,0,std::uint8_t(Level)},C{0,0,std::uint8_t(Level+1)},Corner{0,-1,std::uint8_t(Level)},Far{8,8,std::uint8_t(Level)};
			std::array P{Payload(T,true),Payload(C,true),Payload(Corner,true),Payload(Far,true)};
			std::array H{ExteriorHeightCoverPatch{T,&P[0],-64},ExteriorHeightCoverPatch{C,&P[1],0},
				ExteriorHeightCoverPatch{Corner,&P[2],32},ExteriorHeightCoverPatch{Far,&P[3],0}};
			ExteriorHeightCoverInput I{D,Grid,T,-64,P[0],H,{},Binding()};
			const auto Full=Take(PlanExteriorHeightCover(I),"read-envelope full oracle");
			for(auto N:Full.HeightDependencies)Require(ExteriorHeightReadPotential(D,Grid,T,-64,H[N].Key),"actual numeric reader omitted");
			Require(!ExteriorHeightReadPotential(D,Grid,T,-64,Far),"control far peer is not outside envelope");
			H.back().Payload=nullptr;I.MetadataOnlyHeights=true;
			Compare(Full,Take(PlanExteriorHeightCover(I),"read-envelope selected oracle"));
			Require(!BuildExteriorHeightCover(I,Full,{},true),"metadata-only capture enabled final Build");
			H[1].Payload=nullptr;auto Missing=PlanExteriorHeightCover(I);
			Require(!Missing&&Missing.error()==ExteriorHeightCoverFailure::Unavailable,"consumed unknown refined instead of waiting");
			H[1].Payload=&P[1];H.back().Key={-2,0,std::uint8_t(Level)}; // same-count metadata replacement
			Missing=PlanExteriorHeightCover(I);Require(!Missing&&Missing.error()==ExteriorHeightCoverFailure::Unavailable,"new contact missed by membership proof");
			H.back().Key=Far;H.back().YOrigin=std::numeric_limits<double>::infinity();
			Require(!PlanExteriorHeightCover(I),"invalid chart bypassed complete metadata validation");
			H.back().YOrigin=0;
			ExteriorHeightCoverVolume V;V.Key={-1,0,0,0};I.Volumes=std::span(&V,1);
			Missing=PlanExteriorHeightCover(I);Require(!Missing&&Missing.error()==ExteriorHeightCoverFailure::Unavailable,"mixed anchor metadata accepted local contract");
		}
		// Independent full-plan dependency oracle for the previously missed pad:
		// helper reads a non-touching coarse field because target chart Y is large.
		auto D=Definition();D.MinimumY=2000000;D.MaximumY=2000032;D.MaximumError=1;
		const GridSpec Grid{1};const ExteriorHeightKey T{0,0,0},C{1,0,1},Far{16,16,0};
		std::array P{Payload(T,true),Payload(C,true),Payload(Far,true)};
		for(auto&V:P)for(auto&N:V.Nodes)N={2000016,1};
		std::array H{ExteriorHeightCoverPatch{T,&P[0],2000000},ExteriorHeightCoverPatch{C,&P[1],2000000},ExteriorHeightCoverPatch{Far,&P[2],2000000}};
		ExteriorHeightCoverInput I{D,Grid,T,2000000,P[0],H,{},Binding()};
		const auto Full=Take(PlanExteriorHeightCover(I),"large-chart full dependency oracle");
		Require(std::ranges::find(Full.HeightDependencies,1)!=Full.HeightDependencies.end()&&ExteriorHeightReadPotential(D,Grid,T,2000000,C),"large chart pad read missing");
		H.back().Payload=nullptr;I.MetadataOnlyHeights=true;Compare(Full,Take(PlanExteriorHeightCover(I),"large-chart selected oracle"));
		Require(ExteriorHeightReadPotential(D,Grid,T,std::numeric_limits<double>::infinity(),Far),"unsupported chart did not select exhaustive input");
		// A coarse peer replaced by four children changes membership even when
		// every height value is flat. Compare actual split/merged plans afresh.
		D=Definition();const ExteriorHeightKey Left{-1,0,0},Parent{0,0,1},Remote{8,8,0};
		const auto Children=Parent.Children();
		std::array SplitPayload{Payload(Left,true),Payload(Children[0],true),Payload(Children[1],true),
			Payload(Children[2],true),Payload(Children[3],true),Payload(Remote,true)};
		std::array<ExteriorHeightCoverPatch,6> Split;
		Split[0]={Left,&SplitPayload[0],0};for(unsigned N=0;N<4;++N)Split[N+1]={Children[N],&SplitPayload[N+1],0};
		Split.back()={Remote,&SplitPayload.back(),0};
		ExteriorHeightCoverInput S{D,{},Left,0,SplitPayload[0],Split,{},Binding()};
		const auto Whole=Take(PlanExteriorHeightCover(S),"split complete metadata oracle");
		for(auto&Peer:Split)if(!ExteriorHeightReadPotential(D,{},Left,0,Peer.Key))Peer.Payload=nullptr;
		S.MetadataOnlyHeights=true;Compare(Whole,Take(PlanExteriorHeightCover(S),"split selected metadata oracle"));
		Split[1].Payload=nullptr;const auto MissingSplit=PlanExteriorHeightCover(S);
		Require(!MissingSplit&&MissingSplit.error()==ExteriorHeightCoverFailure::Unavailable,"split selected child unknown was ignored");
	}
	void Dyadic() {
		const auto D = Definition();
		auto C = Payload({0, 0, 1}), F = Payload({2, 0, 0}), G = Payload({2, 1, 0});
		const std::array H{
			ExteriorHeightCoverPatch{{0, 0, 1}, &C, -64},
			ExteriorHeightCoverPatch{{2, 0, 0}, &F, 0},
			ExteriorHeightCoverPatch{{2, 1, 0}, &G, -32}
		};
		const ExteriorHeightCoverInput Ic{D, {}, {0, 0, 1}, -64, C, H, {}, Binding()},
			If{D, {}, {2, 0, 0}, 0, F, H, {}, Binding()};
		const auto Pc = Take(PlanExteriorHeightCover(Ic), "dyadic coarse plan"),
				   Pf = Take(PlanExteriorHeightCover(If), "dyadic fine plan");
		Require(
			Pc.Boundaries[1].size() == 65 && Pf.Boundaries[0].size() == 33 && Pc.Masters.size() == 1 &&
				Pf.Masters.size() == 1,
			"dyadic shared finer-grid anchors/master absent"
		);
		for (std::size_t N = 0; N < 33; ++N)
			Require(
				World(Pc.Boundaries[1][N], Ic.Target, Ic.YOrigin) ==
						World(Pf.Boundaries[0][N], If.Target, If.YOrigin) &&
					Pc.Boundaries[1][N].Normal == Pf.Boundaries[0][N].Normal,
				"dyadic native edge/normal disagreement"
			);
		Require(!BuildExteriorHeightCover(If, Pf, {}), "unverified propagated layout granted a transition");
		Require(
			Take(AreExteriorHeightCoverPlansCompatible(Ic, Pc, If, Pf), "dyadic pair proof"),
			"dyadic effective cascade rejected"
		);
		auto Missing = Pf;
		Missing.Masters.clear();
		Require(
			!Take(AreExteriorHeightCoverPlansCompatible(Ic, Pc, If, Missing), "missing dyadic master comparison"),
			"fine edge without common coarse master passed"
		);
		const auto Coarse = Take(BuildExteriorHeightCover(Ic, Pc, {}, true), "dyadic coarse transition"),
				   Fine = Take(BuildExteriorHeightCover(If, Pf, {}, true), "dyadic fine transition");
		BuildReadClosure(Ic,Pc,true);BuildReadClosure(If,Pf,true);
		Require(
			Coarse.Mesh.MaterialTransitions && Fine.Mesh.MaterialTransitions && Fine.Metrics.TotalError <= .25,
			"dyadic explicit material/error contract absent"
		);
	}
	SurfaceMesh Top() {
		SurfaceMesh S;
		for (const auto P :
			 std::array<SurfacePoint, 5>{{{32, 16, 0}, {32, 16, 16}, {31, 16, 8}, {32, 16, 32}, {31, 16, 24}}})
			S.Vertices.push_back({P, {0, 1, 0}, 1, 0, 0, 3});
		S.Indices = {0, 1, 2, 1, 3, 4};
		S.MaterialExtent = {35, 35, 35};
		S.MaterialField.resize(35 * 35 * 35);
		for (int Z = -1; Z <= 33; ++Z)
			for (int Y = -1; Y <= 33; ++Y)
				for (int X = -1; X <= 33; ++X)
					S.MaterialField[std::size_t(X + 1 + 35 * (Y + 1 + 35 * (Z + 1)))] = Y > 16 ? 0 : Y >= 16 ? 1 : 2;
		return S;
	}
	SurfaceMesh Bottom(float Y) {
		SurfaceMesh S;
		S.Vertices = {{{64, Y, 0}, {0, -1, 0}}, {{64, Y, 64}, {0, -1, 0}}, {{63, Y, 32}, {0, -1, 0}}};
		S.Indices = {0, 1, 2};
		S.Spacing = 2;
		return S;
	}
    void BoundarySupportDiscovery(){
        auto D=Definition();auto P=Payload({0,0,0},true);for(auto&N:P.Nodes)N.Material=1;
        const std::array H{ExteriorHeightCoverPatch{{0,0,0},&P,0}};
        auto Base=Top();const auto First=std::uint32_t(Base.Vertices.size());
        for(const auto Position:std::array<SurfacePoint,5>{{{32,0,8},{32,4,8},{32,4,24},{32,0,24},{31,2,16}}})
            Base.Vertices.push_back({Position,{0,1,0},1,0,0,3});
        for(auto N:std::array<unsigned,9>{0,1,4,1,2,4,2,3,4})Base.Indices.push_back(First+N);
        auto Lower=Bottom(48);std::array V{
            ExteriorHeightCoverVolume{{-1,0,0,0},{-32,0,0},&Base,nullptr,&Base,true,false,true},
            ExteriorHeightCoverVolume{{-1,-1,0,1},{-64,-64,0},&Lower,nullptr,&Lower,true}
        };
        ExteriorHeightCoverInput I{D,{}, {0,0,0},0,P,H,V,Binding()};
        const auto Original=PlanExteriorHeightCover(I);
        std::optional<VisualTileKey>Hint;ExteriorHeightCoverOptions O;O.BoundaryRefinement=&Hint;
        const auto Discovered=PlanExteriorHeightCover(I,O);
        Require(!Original&&!Discovered&&Original.error()==ExteriorHeightCoverFailure::NeedsVolume&&
            Discovered.error()==Original.error()&&Hint==V[1].Key,"missing lower closure did not preserve rejection and identify existing coarse support");
        I.Volumes=std::span(V).first(1);Hint=V[1].Key;
        Require(!PlanExteriorHeightCover(I,O)&&!Hint,"missing selected coarse support invented a refinement key");
        I.Volumes=V;
        for(std::size_t N=First;N<Base.Vertices.size();++N)Base.Vertices[N].Position.Y+=1;
        Hint=V[1].Key;Require(!PlanExteriorHeightCover(I,O)&&!Hint,"interior endpoint borrowed a resource boundary hint");
        for(std::size_t N=First;N<Base.Vertices.size();++N)Base.Vertices[N].Position.Y-=1;
        std::stop_source Stop;Stop.request_stop();Hint=V[1].Key;
        const auto Canceled=PlanExteriorHeightCover(I,O,Stop.get_token());
        Require(!Canceled&&Canceled.error()==ExteriorHeightCoverFailure::Canceled&&!Hint,"canceled Plan preserved stale support hint");
        O.MaximumChecks=1;Hint=V[1].Key;
        Require(!PlanExteriorHeightCover(I,O)&&!Hint,"work denial preserved stale support hint");
    }
	void TopologyParity(){
		using Triangle=std::array<int,6>;std::vector<Triangle>Expected,Actual;
		const std::array<std::size_t,4>Counts{33,65,2,7};const double Step=1;
		const auto Core=[](int X,int Z){return X+33*Z;};
		const auto Outer=[](unsigned Side,std::size_t N){return 10000+int(Side*100+N);};
		const auto Parameter=[&](unsigned Side,std::size_t N){return double(N)*32/(Counts[Side]-1);};
		const auto Emit=[&](auto&Into,int X,int Z,int A,int B,int C,int Side){Into.push_back({X,Z,A,B,C,Side});};
		// Frozen pre-factor builder order, including long sparse outer edges.
		for(int Z=1;Z<31;++Z)for(int X=1;X<31;++X){Emit(Expected,X,Z,Core(X,Z),Core(X,Z+1),Core(X+1,Z+1),-1);Emit(Expected,X,Z,Core(X,Z),Core(X+1,Z+1),Core(X+1,Z),-1);}
		unsigned Checks{},OldChecks{};
		for(unsigned Side=0;Side<4;++Side){const auto Inner=[&](unsigned P){return Core(Side<2?((Side&1)?31:1):P,Side<2?P:((Side&1)?31:1));};
			const auto Strip=[&](int A,int B,int C){if(Side==1||Side==2)std::swap(B,C);Emit(Expected,0,0,A,B,C,int(Side));};
			std::size_t Oa{};unsigned Ia=1;
			while(Oa+1<Counts[Side]||Ia<31){++OldChecks;
				if(Oa+1<Counts[Side]&&(Ia==31||Parameter(Side,Oa+1)<=(Ia+1)*Step)){Strip(Outer(Side,Oa),Outer(Side,Oa+1),Inner(Ia));++Oa;}
				else{Strip(Outer(Side,Oa),Inner(Ia+1),Inner(Ia));++Ia;}}
		}
		Require(VisitHeightSurfaceTopology(Step,Counts,Core,Outer,Parameter,[&](int X,int Z,int A,int B,int C,int Side){Emit(Actual,X,Z,A,B,C,Side);return true;},[&]{++Checks;})&&
			Actual==Expected&&Checks==OldChecks,"shared topology changed actual builder indices/winding/certification cells/work checkpoints");
	}
	SurfaceMesh SlopeVolume(VisualTileKey Key,bool Cave=false){
		const auto O=Key.Minimum(1);SurfaceMesh S;const auto L=Cave?0.:std::max(0.,O.y-8-O.x),R=Cave?32.:std::min(32.,O.y+32-8-O.x);
		Require(L<R,"sloped volume control is empty");
		const auto Y=[&](double X){return float(Cave?20-O.y:8+O.x+X-O.y);};
		const auto N=Cave?SurfacePoint{0,-1,0}:SurfacePoint{float(-1/std::sqrt(2.)),float(1/std::sqrt(2.)),0};
		for(auto P:std::array<SurfacePoint,4>{{{float(L),Y(L),0},{float(L),Y(L),32},{float(R),Y(R),32},{float(R),Y(R),0}}})S.Vertices.push_back({P,N,1,0,0,3});
		S.Indices={0,1,2,0,2,3};S.MaterialExtent={35,35,35};S.MaterialField.assign(35*35*35,1);return S;
	}
	void MaterialRegionPruning(){
		auto D=Definition();D.MaximumY=128;auto P=Payload({0,0,0},true);
		for(int Z=-1;Z<=33;++Z)for(int X=-1;X<=33;++X)P.Nodes[std::size_t(X+1+35*(Z+1))]={8.+X,1};
		const std::array H{ExteriorHeightCoverPatch{{0,0,0},&P,0}};
		const std::array<VisualTileKey,10>Keys{{{-1,0,0,0},{1,1,0,0},{0,0,-1,0},{0,1,-1,0},{1,0,0,0},{0,0,1,0},{0,1,1,0},{-1,0,-1,0},{1,1,-1,0},{-1,0,1,0}}};
		std::array<SurfaceMesh,10>Fields;std::array<ExteriorHeightCoverVolume,10>Volumes;
		for(unsigned N=0;N<Keys.size();++N){Fields[N]=SlopeVolume(Keys[N],N==4);const auto O=Keys[N].Minimum(1);
			Volumes[N]={Keys[N],{O.x,O.y,O.z},&Fields[N],nullptr,&Fields[N],true,true};}
		const ExteriorHeightCoverInput I{D,{}, {0,0,0},0,P,H,std::span(Volumes).first(5),Binding()};
		const auto Plan=Take(PlanExteriorHeightCover(I),"sloped corner prunes unreachable lower field");
		Require(Plan.Masters.size()==4&&Plan.CanonicalSides==3&&std::ranges::none_of(Plan.Masters,[](const auto&M){return M.Volume&&M.Origin.X==32&&M.Origin.Y==0;}),
			"whole-patch height AABB still spends a master on the disjoint lower cave field");
		const auto Built=Take(BuildExteriorHeightCover(I,Plan,{},true),"four actual finite sloped masters build");
		Require(Built.Mesh.MaterialTransitions&&Built.Mesh.MaterialTransitions->Views.size()==4,"reachable canonical masters were silently discarded");
		const auto CheckPlane=[&](const auto&Output,double YOrigin){for(auto N:Output.Mesh.Indices){const auto&Q=Output.Mesh.Vertices[N].Position;
			Require(YOrigin+Q.Y==8+double(Q.X)&&double(float(float(YOrigin)+Q.Y))==8+double(Q.X),"actual native/GPU triangle left the analytic separating plane");}};
		// All three vertices satisfy the affine equation, so EVERY point of
		// every actual triangle does. In the excluded region expanded to0.5,
		// X>=31.5 impliesY>=39.5>32.5, including long sparse zipper triangles
		// whose axis-aligned boxes overlap that region.
		CheckPlane(Built,0);
		const std::array RebasedH{ExteriorHeightCoverPatch{{0,0,0},&P,-32}};
		const ExteriorHeightCoverInput Rebased{D,{}, {0,0,0},-32,P,RebasedH,std::span(Volumes).first(5),Binding()};
		const auto RebasedPlan=Take(PlanExteriorHeightCover(Rebased),"rebase preserves finite-region exclusion");
		Require(RebasedPlan.Masters.size()==4,"rebase lost an affecting master or added the excluded lower region");
		CheckPlane(Take(BuildExteriorHeightCover(Rebased,RebasedPlan,{},true),"rebased four-master build"),-32);
		Require(MaximumTerrainMaterialTransitionViews==8,"helper/material framing calibration was not composed atomically");
		const ExteriorHeightCoverInput Full{D,{}, {0,0,0},0,P,H,std::span(Volumes).first(7),Binding()};
		const auto Six=Take(PlanExteriorHeightCover(Full),"six genuinely affecting regions fit calibrated eight-view bound");
		Require(Six.Masters.size()==6,"six-region control removed affecting fields or retained the excluded cave region");
		CheckPlane(Take(BuildExteriorHeightCover(Full,Six,{},true),"six-view actual mixed helper build"),0);
		const ExteriorHeightCoverInput AtLimit{D,{}, {0,0,0},0,P,H,std::span(Volumes).first(9),Binding()};
		const auto Eight=Take(PlanExteriorHeightCover(AtLimit),"eight genuinely affecting regions fit exact calibrated bound");
		Require(Eight.Masters.size()==8,"eight-view control lost an affecting side/diagonal master");
		CheckPlane(Take(BuildExteriorHeightCover(AtLimit,Eight,{},true),"eight-view actual mixed helper build"),0);
		const HeightSurfaceOptions Limits;
		const auto MaximumOutput=sizeof(SurfaceMesh)+std::size_t(Limits.Limits.MaxVertices)*sizeof(SurfaceVertex)+
			std::size_t(Limits.Limits.MaxIndices)*sizeof(std::uint32_t)+1225*sizeof(MaterialId)+sizeof(SurfaceMaterialTransitions)+
			MaximumTerrainMaterialTransitionViews*(sizeof(SurfaceMaterialTransitionView)+sizeof(SurfaceMaterialField)+35*35*35*sizeof(MaterialId)+8*sizeof(void*));
		Require(MaximumOutput+65536+MaximumTransitionVisualMeshCodecPackWorkBytes<=8*1024*1024,
			"eight-view worst source output plus complete codec pack overlap no longer fits captured worker8MiB");
		std::cout<<"[Terrain:ExteriorHeightCover] eight-view output/pack/control bound "<<MaximumOutput<<'/'<<MaximumTransitionVisualMeshCodecPackWorkBytes<<"/65536 bytes; vertex "<<sizeof(SurfaceVertex)<<'\n';
		const ExteriorHeightCoverInput Over{D,{}, {0,0,0},0,P,H,Volumes,Binding()};const auto TooMany=PlanExteriorHeightCover(Over);
		Require(!TooMany&&TooMany.error()==ExteriorHeightCoverFailure::NeedsVolume,"genuine ninth affecting region bypassed bounded fallback");
	}
	SurfaceMesh ElbowVolume(bool Upper){
		SurfaceMesh S;S.MaterialExtent={35,35,35};S.MaterialField.assign(35*35*35,1);
		const auto Quad=[&](std::array<SurfacePoint,4>Points){const auto Base=std::uint32_t(S.Vertices.size());
			for(auto P:Points)S.Vertices.push_back({P,{0,1,0},1,0,0,3});
			for(auto N:std::array<std::uint32_t,6>{0,1,2,0,2,3})S.Indices.push_back(Base+N);};
		if(Upper)Quad({{{0,8,0},{0,0,.5f},{1,0,.5625f},{1,9,0}}});
		else{Quad({{{0,32,.5f},{0,24,1},{1,25,1},{1,32,.5625f}}});
			Quad({{{0,24,1},{0,24,32},{1,25,32},{1,25,1}}});}
		return S;
	}
	void ActualSharedRegionProof(){
		auto D=Definition();D.MaximumY=128;auto A=Payload({0,0,0}),B=Payload({0,-1,0});
		const auto Fill=[](ExteriorHeightPayload&P,ExteriorHeightKey K){for(int Z=-1;Z<=33;++Z)for(int X=-1;X<=33;++X){
			const auto Wz=K.Z*K.Span()+Z;P.Nodes[std::size_t(X+1+35*(Z+1))]={8.+X-16*std::clamp(double(Wz),0.,1.),1};}};
		Fill(A,{0,0,0});Fill(B,{0,-1,0});const std::array Heights{ExteriorHeightCoverPatch{{0,0,0},&A,0},ExteriorHeightCoverPatch{{0,-1,0},&B,0}};
		auto Lower=ElbowVolume(false),Upper=ElbowVolume(true);
		const std::array Volumes{ExteriorHeightCoverVolume{{1,0,0,0},{32,0,0},&Lower,nullptr,&Lower,true,true},
			ExteriorHeightCoverVolume{{1,1,0,0},{32,32,0},&Upper,nullptr,&Upper,true,true}};
		const ExteriorHeightCoverInput Ia{D,{}, {0,0,0},0,A,Heights,Volumes,Binding()},Ib{D,{}, {0,-1,0},0,B,Heights,Volumes,Binding()};
		const auto Pa=Take(PlanExteriorHeightCover(Ia),"elbow canonical/height plan"),Pb=Take(PlanExteriorHeightCover(Ib),"elbow neighbor exact-support plan");
		Require(Pa.Masters.size()==2&&Pb.Masters.size()==1&&Pb.Masters.front().Origin.Y==32,"elbow control did not retain actual lower support only on the southern tile");
		Require(Take(AreExteriorHeightCoverPlansCompatible(Ia,Pa,Ib,Pb),"actual sloped common-curve proof"),
			"shared-edge AABB still demands a proven-zero field across the actual common polyline");
		const auto BuiltA=Take(BuildExteriorHeightCover(Ia,Pa,{},true),"elbow source material build"),BuiltB=Take(BuildExteriorHeightCover(Ib,Pb,{},true),"elbow neighbor material build");
		Require(BuiltA.Mesh.MaterialTransitions->Views.size()==2&&BuiltB.Mesh.MaterialTransitions->Views.size()==1,"elbow helper outputs lost captured finite material fields");
		auto Missing=Pb;Missing.Masters.clear();Require(!Take(AreExteriorHeightCoverPlansCompatible(Ia,Pa,Ib,Missing),"missing positive corner view"),
			"genuinely influencing common-corner master was omitted");
		// Native and GPU shared points lie onY=8+X. The lower region's expanded
		// X>=31.5/Y<=32.5 cannot meet any affine segment, although its box overlaps
		// the complete shared boundsX[0,32],Y[8,40]. This is not an endpoint test.
		for(const auto&P:Pa.Boundaries[2])Require(P.Position.Y==8+P.Position.X,"elbow shared segment left analytic separating plane");
	}
	void DerivedTopProvenance(){
		const auto D=Definition();auto P=Payload({0,0,0},true);for(auto&N:P.Nodes)N.Material=1;
		const std::array H{ExteriorHeightCoverPatch{{0,0,0},&P,-32}};
		auto Base=Top(),Actual=Base;const auto Offset=std::uint32_t(Actual.Vertices.size());
		for(auto V:Base.Vertices){V.Position.Y-=32;Actual.Vertices.push_back(V);}
		for(auto N:Base.Indices)Actual.Indices.push_back(Offset+N);
		std::array V{ExteriorHeightCoverVolume{{-1,0,0,0},{-32,0,0},&Actual,nullptr,&Base,true,false,false}};
		const ExteriorHeightCoverInput I{D,{}, {0,0,0},-32,P,H,V,Binding()};
		Require(!PlanExteriorHeightCover(I),"uncertified Base or level0 key authorized a derived witness");
		V[0].CanonicalBaseTopology=true;
		const auto Plan=Take(PlanExteriorHeightCover(I),"owner-proved derived canonical top");
		Require(!V[0].CanonicalTopology&&Plan.CanonicalSides==1&&Plan.Boundaries[0].size()==3,"derived proof changed canonical Final provenance");
		Take(BuildExteriorHeightCover(I,Plan,{},true),"derived actual material/geometry Build");
		ExteriorHeightCoverOptions Limited;Limited.Capture.MaximumTriangles=8;
		const auto Deferred=PlanExteriorHeightCover(I,Limited);
		Require(!Deferred&&Deferred.error()==ExteriorHeightCoverFailure::WorkLimit,
			"derived proof allowance exhaustion was mislabeled as proved NeedsVolume");
		// Same immutable input, original allowance: the deferred proof and actual
		// output succeed without replacing the representation or source values.
		const auto Recovered=Take(PlanExteriorHeightCover(I),"derived proof after allowance becomes available");
		Take(BuildExteriorHeightCover(I,Recovered,{},true),"deferred derived geometry recovery");
		Actual.Vertices[1].Position.Y=16.125f;
		Require(!PlanExteriorHeightCover(I),"changed interior actual top borrowed Base witness");
		Actual.Vertices[1].Position.Y=16;Actual.Vertices[1].Normal.X=std::nextafter(0.f,1.f);
		Require(!PlanExteriorHeightCover(I),"changed interior actual normal borrowed Base witness");
		// A real incomplete lower opening remains geometric NeedsVolume, even
		// with canonical Base provenance and the full original work allowance.
		auto Portal=Base;const auto First=std::uint32_t(Portal.Vertices.size());
		for(const SurfacePoint Position:std::array{SurfacePoint{32,-4,4},SurfacePoint{32,-4,28},SurfacePoint{31,-4,16}}){
			auto Vertex=Base.Vertices.front();Vertex.Position=Position;Portal.Vertices.push_back(Vertex);}
		Portal.Indices.insert(Portal.Indices.end(),{First,First+1,First+2});V[0].Surface=&Portal;
		const auto Open=PlanExteriorHeightCover(I);
		Require(!Open&&Open.error()==ExteriorHeightCoverFailure::NeedsVolume,"real portal became a recoverable proof-pressure denial");
	}
	void AdmissionPressureRecovery(){
		const auto D=Definition();const auto P=Payload({0,0,0},true);
		const std::array H{ExteriorHeightCoverPatch{{0,0,0},&P,0}};
		const ExteriorHeightCoverInput I{D,{}, {0,0,0},0,P,H,{},Binding()};
		const auto Plan=std::make_shared<const ExteriorHeightCoverPlan>(Take(PlanExteriorHeightCover(I),"pressure source Plan"));
		const auto Built=Take(BuildExteriorHeightCover(I,*Plan,{},true),"pressure source Build");
		const auto Packed=PackVisualMesh(Built.Mesh,MaximumPackedTransitionVisualMeshBytes);Require(bool(Packed),"pressure source packing failed");
		const auto Bytes=GetPackedVisualMeshBytes(**Packed),Limit=Bytes+4096;
		auto Retained=std::make_shared<const std::vector<std::uint8_t>>(Limit,7);
		Require(!FitsSourceVisualPayload(Retained->capacity(),Bytes,Limit),"pressure control did not deny actual candidate coexistence");
		ExteriorPreparationRecovery Recovery;const ExteriorPreparationPressure Before{Retained->capacity(),Bytes,0,8*1024*1024};
		Recovery.Defer(ExteriorPreparationDeferral::Admission,2,Before);
		for(unsigned N=0;N<64;++N)Require(!Recovery.Eligible(2,Before),"unchanged admission denial hot-retried");
		const auto Identity=Plan.get();Retained.reset();auto Released=Before;Released.Payload=0;
		Require(FitsSourceVisualPayload(0,Bytes,Limit)&&Recovery.Eligible(2,Released),"actual retained input release did not rearm admission");
		const auto Again=Take(BuildExteriorHeightCover(I,*Plan,{},true),"same valid Plan after actual retained release");
		const auto Repacked=PackVisualMesh(Again.Mesh,MaximumPackedTransitionVisualMeshBytes);
		Require(Plan.get()==Identity&&Repacked&&(*Repacked)->Bytes==(*Packed)->Bytes,"pressure recovery changed valid Plan or actual geometry/material bytes");
		Recovery.Reset();Recovery.Defer(ExteriorPreparationDeferral::Work,1,Before);
		Require(!Recovery.Eligible(1,Released),"intrinsic proof allowance denial retried on unrelated output release");
		Require(Recovery.Eligible(2,Before),"blocked Plan prevented an independent Build work class");
		Recovery.Defer(ExteriorPreparationDeferral::Allocation,2,Before);
		Require(!Recovery.Eligible(1,Before)&&!Recovery.Eligible(2,Before),"two stable failed stages erased one another's denial");
		Recovery.Reset(2);Require(!Recovery.Eligible(1,Before)&&Recovery.Eligible(2,Before),"Build dispatch erased blocked Plan state");
		Recovery.Reset();Require(Recovery.Eligible(1,Before),"relevant immutable input change could not rearm strict proof");
		std::cout<<"[Terrain:ExteriorRecovery] actual candidate denied/released/same Plan+bytes/intrinsic denial PASS\n";
	}
	void PreparationStatusPropagation(){
		auto Mesh=Top();const auto Before=Mesh.MaterialField;SurfaceStatus Raw=SurfaceStatus::WorkLimit;
		FailNextExteriorAllocation=true;
		const auto Compact=CompactExteriorMaterials(Mesh,Raw);
		const bool CompactFaultConsumed=!std::exchange(FailNextExteriorAllocation,false);
		Require(CompactFaultConsumed&&!Compact&&Compact.error()==ExteriorHeightCoverFailure::AllocationFailure&&Raw==SurfaceStatus::AllocationFailure,
			"actual material allocation failure lost its exterior recovery cause");
		Require(Mesh.MaterialField==Before&&!Mesh.SharedMaterialField,"failed material compaction mutated the original field");
		ExteriorPreparationRecovery Recovery;const ExteriorPreparationPressure Held{4096,2048,1024,8*1024*1024};
		Recovery.Defer(Compact.error()==ExteriorHeightCoverFailure::AllocationFailure?ExteriorPreparationDeferral::Allocation:ExteriorPreparationDeferral::Work,2,Held);
		auto Released=Held;Released.Payload=0;
		Require(!Recovery.Eligible(2,Held)&&Recovery.Eligible(2,Released),"real allocator failure did not retain release-based recovery eligibility");
		Require(bool(CompactExteriorMaterials(Mesh,Raw))&&Raw==SurfaceStatus::Success,"material compaction could not recover after one-shot allocation failure");
		FailNextExteriorAllocation=true;
		const auto PackedFault=PackExteriorMesh(Mesh,MaximumPackedVisualMeshBytes,{},Raw);
		const bool PackFaultConsumed=!std::exchange(FailNextExteriorAllocation,false);
		Require(PackFaultConsumed&&!PackedFault&&PackedFault.error()==ExteriorHeightCoverFailure::AllocationFailure&&Raw==SurfaceStatus::AllocationFailure,
			"actual pack allocation failure was left as intrinsic WorkLimit");
		const auto Packed=PackExteriorMesh(Mesh,MaximumPackedVisualMeshBytes,{},Raw);
		Require(bool(Packed)&&Raw==SurfaceStatus::Success,"codec did not recover after one-shot pack allocation failure");
		FailNextExteriorAllocation=true;
		const auto WarmFault=ExteriorPreparationResult(UnpackVisualMesh(**Packed),Raw);
		const bool WarmFaultConsumed=!std::exchange(FailNextExteriorAllocation,false);
		Require(WarmFaultConsumed&&!WarmFault&&WarmFault.error()==ExteriorHeightCoverFailure::AllocationFailure&&Raw==SurfaceStatus::AllocationFailure,
			"actual warm decode allocation failure was collapsed to intrinsic WorkLimit");
		const auto Warm=ExteriorPreparationResult(UnpackVisualMesh(**Packed),Raw);
		Require(Warm&&Raw==SurfaceStatus::Success&&(*Warm)->Indices==Mesh.Indices&&AreSurfaceMaterialFieldsEqual(**Warm,Mesh),
			"warm decode did not preserve actual indices/materials after one-shot allocation failure");
		std::stop_source Stop;Stop.request_stop();
		const auto Canceled=PackExteriorMesh(Mesh,MaximumPackedVisualMeshBytes,Stop.get_token(),Raw);
		Require(!Canceled&&Canceled.error()==ExteriorHeightCoverFailure::Canceled&&Raw==SurfaceStatus::Canceled,"actual pack cancellation became a retryable work denial");
		const auto WarmCanceled=ExteriorPreparationResult(UnpackVisualMesh(**Packed,Stop.get_token()),Raw);
		Require(!WarmCanceled&&WarmCanceled.error()==ExteriorHeightCoverFailure::Canceled&&Raw==SurfaceStatus::Canceled,"actual warm cancellation lost its cause");
		const auto Limited=PackExteriorMesh(Mesh,1,{},Raw);
		Require(!Limited&&Limited.error()==ExteriorHeightCoverFailure::WorkLimit&&Raw==SurfaceStatus::WorkLimit,"intrinsic codec byte denial lost its WorkLimit cause");
		auto Invalid=Mesh;Invalid.Indices[0]=std::uint32_t(Invalid.Vertices.size());
		const auto Bad=PackExteriorMesh(Invalid,MaximumPackedVisualMeshBytes,{},Raw);
		Require(!Bad&&Bad.error()==ExteriorHeightCoverFailure::InvalidInput&&Raw==SurfaceStatus::InvalidInput,"malformed geometry became a retryable work denial");
		PackedVisualMesh Corrupt;Corrupt.Bytes={0,1,2,3};
		const auto WarmBad=ExteriorPreparationResult(UnpackVisualMesh(Corrupt),Raw);
		Require(!WarmBad&&WarmBad.error()==ExteriorHeightCoverFailure::InvalidInput&&Raw==SurfaceStatus::InvalidInput,"malformed warm codec input became retryable WorkLimit");
		std::cout<<"[Terrain:ExteriorStatus] real allocation faults/material+pack+warm/status/cancel/malformed/limit controls PASS\n";
	}
	unsigned RegionalMissingPeerControls{};
	void RegionalAnchoredParity(const ExteriorHeightCoverInput&Original){
		const ExteriorHeightKey Far{64,64,0};auto FarPayload=Payload(Far,true);
		std::vector<ExteriorHeightCoverPatch>Heights(Original.Heights.begin(),Original.Heights.end());Heights.push_back({Far,&FarPayload,0});
		auto Full=Original;Full.Heights=Heights;
		const auto Reference=Take(PlanExteriorHeightCover(Full),"regional anchored exhaustive oracle");
		Require(std::ranges::find(Reference.HeightDependencies,Heights.size()-1)==Reference.HeightDependencies.end(),"far fixture is an actual numeric dependency");
		const auto ReferenceMesh=Take(BuildExteriorHeightCover(Full,Reference,{},true),"regional exhaustive geometry oracle");
		Heights.back().Payload=nullptr;auto Regional=Full;Regional.RegionalHeightReads=true;
		std::optional<ExteriorHeightKey>Missing;ExteriorHeightCoverOptions Options;Options.MissingHeightRead=&Missing;
		const auto Local=Take(PlanExteriorHeightCover(Regional,Options),"regional anchored sparse plan");
		Require(!Missing&&Reference.Kinds==Local.Kinds&&Reference.HeightDependencies==Local.HeightDependencies&&Reference.VolumeDependencies==Local.VolumeDependencies&&
			Reference.CanonicalSides==Local.CanonicalSides&&Reference.HeightSides==Local.HeightSides&&Reference.LowerResources==Local.LowerResources&&
			Reference.Checks==Local.Checks&&Reference.WorkBytes==Local.WorkBytes,"regional semantic read/layout/dependency facts changed");
		const ExteriorHeightBuildInput Owned{Regional.Grid,Regional.Target,Regional.YOrigin,Regional.Payload,Regional.CanonicalBinding};
		const auto LocalMesh=Take(BuildExteriorHeightCover(Owned,Local,{},true),"regional owned Plan geometry oracle");
		const auto A=PackVisualMesh(ReferenceMesh.Mesh,MaximumPackedTransitionVisualMeshBytes),B=PackVisualMesh(LocalMesh.Mesh,MaximumPackedTransitionVisualMeshBytes);
		Require(A&&B&&(*A)->Bytes==(*B)->Bytes,"regional geometry/material/normal output is not byte-identical to exhaustive");
		const auto Legacy=BuildExteriorHeightCover(Regional,Local,{},true);
		Require(!Legacy&&Legacy.error()==ExteriorHeightCoverFailure::Unavailable,"sparse planning contract enabled legacy full-input Build");
		for(const auto N:Reference.HeightDependencies)if(Heights[N].Key!=Original.Target){const auto*Saved=Heights[N].Payload;Heights[N].Payload=nullptr;
			++RegionalMissingPeerControls;
			const auto Blocked=PlanExteriorHeightCover(Regional,Options);
			Require(!Blocked&&Blocked.error()==ExteriorHeightCoverFailure::Unavailable&&Missing==Heights[N].Key,"missing actual anchored read refined or lacked exact dependency");
			Heights[N].Payload=Saved;Take(PlanExteriorHeightCover(Regional,Options),"regional missing-read recovery");Require(!Missing,"recovered Plan retained stale missing-read output");break;}
		const ExteriorHeightKey Inserted{Original.Target.X+1,Original.Target.Z,Original.Target.Level};
		Require(std::ranges::none_of(Heights,[&](const auto&H){return H.Key==Inserted;}),"regional negative insertion fixture already exists");
		Heights.push_back({Inserted,nullptr,Original.YOrigin});Regional.Heights=Heights;
		const auto Added=PlanExteriorHeightCover(Regional,Options);
		Require(!Added&&Added.error()==ExteriorHeightCoverFailure::Unavailable&&Missing==Inserted,"new touching metadata member bypassed actual missing read");
		Heights.pop_back();Regional.Heights=Heights;Heights.back().YOrigin=std::numeric_limits<double>::infinity();
		Require(!PlanExteriorHeightCover(Regional,Options),"regional mode skipped complete metadata validation");Heights.back().YOrigin=0;
		std::stop_source Stop;Stop.request_stop();const auto Canceled=PlanExteriorHeightCover(Regional,Options,Stop.get_token());
		Require(!Canceled&&Canceled.error()==ExteriorHeightCoverFailure::Canceled&&!Missing,"sparse cancellation became dependency wait");
		Options.MaximumChecks=1;const auto Limited=PlanExteriorHeightCover(Regional,Options);
		Require(!Limited&&Limited.error()==ExteriorHeightCoverFailure::WorkLimit&&!Missing,"sparse bounded checks changed cause");
	}
	void RegionalExtremeCorner(){
		const auto D=Definition();const ExteriorHeightKey Target{0,0,0},Coarse{1,0,1};
		auto P=Payload(Target,true),Q=Payload(Coarse,true);for(auto*V:{&P,&Q})for(auto&N:V->Nodes)N.Material=1;
		std::array H{ExteriorHeightCoverPatch{Target,&P,0},ExteriorHeightCoverPatch{Coarse,nullptr,0}};
		auto T=Top();std::array V{ExteriorHeightCoverVolume{{-1,0,-1,0},{-32,0,-32},&T,nullptr,&T,true,true}};
		ExteriorHeightCoverInput I{D,{},Target,0,P,H,V,Binding()};I.RegionalHeightReads=true;
		std::optional<ExteriorHeightKey>Missing;ExteriorHeightCoverOptions Options;Options.MissingHeightRead=&Missing;
		Take(PlanExteriorHeightCover(I,Options),"ordinary diagonal corner leaves remote coarse material unread");Require(!Missing,"ordinary corner fabricated remote numeric read");
		for(auto&N:T.Vertices)N.Position.Y=4000000.f;
		const auto High=PlanExteriorHeightCover(I,Options);
		Require(!High&&High.error()==ExteriorHeightCoverFailure::Unavailable&&Missing==Coarse,
			"extreme actual corner pad silently omitted remote material dependency");
		H[1].Payload=&Q;auto Full=I;Full.RegionalHeightReads=false;
		const auto Reference=PlanExteriorHeightCover(Full),Regional=PlanExteriorHeightCover(I,Options);
		Require(Reference.has_value()==Regional.has_value()&&!Missing&&
			(Reference?Reference->HeightDependencies==Regional->HeightDependencies:Reference.error()==Regional.error()),
			"extreme corner recovery changed exhaustive semantic result");
		if(Reference)Require(std::ranges::find(Reference->HeightDependencies,1)!=Reference->HeightDependencies.end(),"extreme corner reference did not record remote read");
	}
	void CanonicalAndLower() {
		const auto D = Definition();
		auto P = Payload({0, 0, 0}, true);
		for (auto &N : P.Nodes)
			N.Material = 1;
		const std::array H{ExteriorHeightCoverPatch{{0, 0, 0}, &P, -32}};
		auto T = Top(), L = Bottom(32);
		const std::array V{
			ExteriorHeightCoverVolume{{-1, 0, 0, 0}, {-32, 0, 0}, &T, nullptr, &T, true, true},
			ExteriorHeightCoverVolume{{-1, -1, 0, 1}, {-64, -64, 0}, &L, nullptr, &L, true}
		};
		const ExteriorHeightCoverInput I{D, {}, {0, 0, 0}, -32, P, H, V, Binding()};
		RegionalAnchoredParity(I);
		const auto Plan = Take(PlanExteriorHeightCover(I), "canonical/lower complete plan");
		Require(
			Plan.CanonicalSides == 1 && Plan.LowerResources == 1 && Plan.Masters.size() == 1 &&
				Plan.VolumeDependencies.size() == 2,
			"actual canonical/lower witnesses not recorded"
		);
		const auto Built = Take(BuildExteriorHeightCover(I, Plan, {}, true), "mixed grass/soil transition build");
		Require(
			Built.Mesh.MaterialMode == TerrainMaterialFieldMode::SurfaceLayersTransitionV1 &&
				Built.Metrics.ConstrainedMask == 1 && Built.Metrics.MaterialCompatibleMask == 1,
			"actual mixed material transition did not validate"
		);
		for (auto &X : L.Vertices)
			X.Position.Y = 81;
		const auto Raised = PlanExteriorHeightCover(I);
		Require(
			!Raised && Raised.error() == ExteriorHeightCoverFailure::NeedsVolume,
			"crossing entire lower resource was omitted"
		);
		for (auto &X : L.Vertices)
			X.Position.Y = std::nextafter(80.f, 0.f);
		Require(!PlanExteriorHeightCover(I), "GPU-rounded lower/top ambiguity was accepted");
		const auto Missing = ExteriorHeightCoverInput{D, {}, {0, 0, 0}, -32, P, H, std::span(V).subspan(1), Binding()};
		for (auto &X : L.Vertices)
			X.Position.Y = 32;
		const auto GraphOnly = Take(PlanExteriorHeightCover(Missing), "complete graph-only lower witness");
		Require(
			GraphOnly.LowerResources == 1 && !GraphOnly.CanonicalSides && GraphOnly.Masters.empty(),
			"graph-only lower witness invented a canonical side or omitted complete lower geometry"
		);
	}
	void Diagonal() {
		const auto D = Definition();
		auto P = Payload({0, -1, 0}, true), Q = Payload({0, 0, 0}, true);
		for (auto &N : P.Nodes)
			N.Material = 1;
		for (auto &N : Q.Nodes)
			N.Material = 1;
		const std::array H{ExteriorHeightCoverPatch{{0, -1, 0}, &P, -32}, ExteriorHeightCoverPatch{{0, 0, 0}, &Q, -32}};
		auto T = Top();
		const std::array V{ExteriorHeightCoverVolume{{-1, 0, 0, 0}, {-32, 0, 0}, &T, nullptr, &T, true, true}};
		const ExteriorHeightCoverInput I{D, {}, {0, -1, 0}, -32, P, H, V, Binding()};
		RegionalAnchoredParity(I);
		const auto Plan = Take(PlanExteriorHeightCover(I), "diagonal region plan");
		Require(
			!Plan.CanonicalSides && Plan.HeightSides == 1 && Plan.Masters.size() == 1 && Plan.Masters[0].Volume,
			"diagonal finite volume region was dropped"
		);
		const auto Built = Take(BuildExteriorHeightCover(I, Plan, {}, true), "diagonal region build");
		const ExteriorHeightCoverInput Other{D, {}, {0, 0, 0}, -32, Q, H, V, Binding()};
		const auto OtherPlan = Take(PlanExteriorHeightCover(Other), "incident canonical plan");
		Require(
			Take(AreExteriorHeightCoverPlansCompatible(I, Plan, Other, OtherPlan), "diagonal propagation proof"),
			"complete finite diagonal propagation rejected"
		);
		auto Missing = OtherPlan;
		Missing.Masters.clear();
		Require(
			!Take(AreExteriorHeightCoverPlansCompatible(I, Plan, Other, Missing), "missing diagonal propagation proof"),
			"missing incident finite region passed cohort comparison"
		);
		Require(
			Built.Metrics.TransitionRegionMask == 1 && Built.Metrics.ConstrainedMask == 8,
			"diagonal region invented a canonical face/readiness"
		);
	}
	void DiagonalLower() {
		const auto D = Definition();
		auto P = Payload({0, -1, 0}, true), Q = Payload({0, 0, 0}, true);
		for (auto &N : P.Nodes)
			N.Material = 1;
		for (auto &N : Q.Nodes)
			N.Material = 1;
		const std::array H{ExteriorHeightCoverPatch{{0, -1, 0}, &P, -32}, ExteriorHeightCoverPatch{{0, 0, 0}, &Q, -32}};
		auto T = Top(), L = Bottom(47.75f); // worldY=-16.25 over the ENTIRE lower resource
		const std::array V{
			ExteriorHeightCoverVolume{{-1, 0, 0, 0}, {-32, 0, 0}, &T, nullptr, &T, true, true},
			ExteriorHeightCoverVolume{{-1, -1, 0, 1}, {-64, -64, 0}, &L, nullptr, &L, true}
		};
		const ExteriorHeightCoverInput I{D, {}, {0, -1, 0}, -32, P, H, V, Binding()};
		const auto Plan = Take(PlanExteriorHeightCover(I), "flat diagonal lower plan");
		Require(
			!Plan.CanonicalSides && Plan.LowerResources == 1 && Plan.Masters.size() == 1 && Plan.Masters.front().Volume,
			"diagonal lower geometry required a fictitious canonical side or lost its finite master"
		);
		const auto Built = Take(BuildExteriorHeightCover(I, Plan, {}, true), "flat diagonal lower build");
		Require(
			Built.Metrics.ConstrainedMask == 8 && Built.Metrics.MaterialCompatibleMask == 8 &&
				Built.Metrics.TransitionRegionMask == 1,
			"diagonal lower support changed actual side/material invariants"
		);
		for (auto &X : L.Vertices)
			X.Position.Y = 80;
		const auto Touch = PlanExteriorHeightCover(I);
		Require(
			!Touch && Touch.error() == ExteriorHeightCoverFailure::NeedsVolume,
			"top-touching diagonal lower mesh accepted"
		);
		for (auto &X : L.Vertices)
			X.Position.Y = 47.75f;
		L.Vertices.front().Position.Y = 81;
		const auto Crossing = PlanExteriorHeightCover(I);
		Require(
			!Crossing && Crossing.error() == ExteriorHeightCoverFailure::NeedsVolume,
			"one crossing diagonal lower vertex was omitted"
		);
		for (auto &X : L.Vertices)
			X.Position.Y = std::nextafter(80.f, 0.f);
		Require(!PlanExteriorHeightCover(I), "GPU-rounded diagonal lower ambiguity accepted");
		for (auto &X : L.Vertices)
			X.Position.Y = 47.75f;
		P.Nodes[std::size_t(17 + 35 * 17)].Height = -20;
		Require(!PlanExteriorHeightCover(I), "interior proposed height control was excluded from complete lower bound");
		P.Nodes[std::size_t(17 + 35 * 17)].Height = 16;
		T.Vertices.front().Position.Y = -20;
		Require(!PlanExteriorHeightCover(I), "actual canonical corner control was excluded from complete lower bound");
	}
	void CanonicalProvenance() {
		const auto D = Definition();
		auto P = Payload({0, 0, 0}, true);
		for (auto &N : P.Nodes)
			N.Material = 1;
		const std::array H{ExteriorHeightCoverPatch{{0, 0, 0}, &P, -32}};
		auto T = Top(), B = Top();
		for (auto &V : B.Vertices) {
			V.Position.Y = 15.75f;
			V.Normal = {0, -1, 0};
		}
		for (int Z = -1; Z <= 33; ++Z)
			for (int Y = -1; Y <= 33; ++Y)
				for (int X = -1; X <= 33; ++X)
					B.MaterialField[std::size_t(X + 1 + 35 * (Y + 1 + 35 * (Z + 1)))] = double(Y) - 32 > -16.25 ? 1 : 0;
		std::array V{
			ExteriorHeightCoverVolume{{-1, 0, 0, 0}, {-32, 0, 0}, &T, nullptr, &T, true, true},
			ExteriorHeightCoverVolume{{-1, -1, 0, 0}, {-32, -32, 0}, &B, nullptr, &B, true}
		};
		Require(!V[1].CanonicalTopology, "unproven topology did not default false");
		const ExteriorHeightCoverInput I{D, {}, {0, 0, 0}, -32, P, H, V, Binding()};
		const auto Unknown = PlanExteriorHeightCover(I);
		Require(
			!Unknown && Unknown.error() == ExteriorHeightCoverFailure::NeedsVolume,
			"level0 key alone authorized lower-component omission for unproven final topology"
		);
		V[1].CanonicalTopology = true;
		const auto Plan = Take(PlanExteriorHeightCover(I), "explicit canonical topology plan");
		Require(
			Plan.CanonicalSides == 1 && Plan.Masters.size() == 1,
			"explicit canonical topology lost complete side/material capture"
		);
		const auto Built = Take(BuildExteriorHeightCover(I, Plan, {}, true), "explicit canonical topology build");
		Require(
			Built.Metrics.ConstrainedMask == 1 && Built.Metrics.MaterialCompatibleMask == 1,
			"canonical topology control changed actual side/material invariants"
		);
		V[0].CanonicalTopology = false;
		Require(!PlanExteriorHeightCover(I), "partial provenance authorized declaration omission across a mixed side");
		const ExteriorHeightCoverInput StrictTop{D, {}, {0, 0, 0}, -32, P, H, std::span(V).first(1), Binding()};
		Require(
			PlanExteriorHeightCover(StrictTop).has_value(),
			"strict top-only capture was denied merely for unknown topology"
		);
	}
	void LargeMetadata() {
		const auto D = Definition();
		auto P = Payload({0, 0, 0}, true);
		for (auto &N : P.Nodes)
			N.Material = 1;
		std::vector<ExteriorHeightCoverPatch> H;
		H.reserve(1024);
		for (int Z = 0; Z < 32; ++Z)
			for (int X = 0; X < 32; ++X)
				H.push_back({{X, Z, 0}, &P, -32});
		const ExteriorHeightCoverInput I{D, {}, {0, 0, 0}, -32, P, H, {}, Binding()};
		const auto Plan = Take(PlanExteriorHeightCover(I), "bounded global metadata plan");
		Require(
			Plan.Checks < 262144 && Plan.HeightDependencies.size() <= 9,
			"whole-horizon metadata work/value dependencies expanded"
		);
		H.back() = {{0, 0, 1}, &P, -32};
		const auto Overlap = PlanExteriorHeightCover(I);
		Require(
			!Overlap && Overlap.error() == ExteriorHeightCoverFailure::InvalidInput,
			"ancestor overlap escaped dyadic structural validation"
		);
	}
	void Bounds() {
		const auto D = Definition();
		auto P = Payload({0, 0, 0});
		const std::array H{ExteriorHeightCoverPatch{{0, 0, 0}, &P, 0}};
		const ExteriorHeightCoverInput I{D, {}, {0, 0, 0}, 0, P, H, {}, Binding()};
		std::stop_source Stop;
		Stop.request_stop();
		const auto C = PlanExteriorHeightCover(I, {}, Stop.get_token());
		Require(!C && C.error() == ExteriorHeightCoverFailure::Canceled, "canceled plan returned output");
		ExteriorHeightCoverOptions O;
		O.MaximumChecks = 1;
		const auto W = PlanExteriorHeightCover(I, O);
		Require(!W && W.error() == ExteriorHeightCoverFailure::WorkLimit, "check bound ignored");
		O = {};
		O.MaximumWorkBytes = 1;
		Require(!PlanExteriorHeightCover(I, O), "byte bound ignored");
		const ExteriorHeightCoverInput HugeTarget{
			D, {}, {0, 0, 0}, std::numeric_limits<double>::max(), P, H, {}, Binding()
		};
		const auto Huge = PlanExteriorHeightCover(HugeTarget);
		Require(
			!Huge && Huge.error() == ExteriorHeightCoverFailure::InvalidInput,
			"out-of-float target chart narrowed before range denial"
		);
		auto BadPeers = H;
		BadPeers[0].YOrigin = std::numeric_limits<double>::max();
		const ExteriorHeightCoverInput HugePeer{D, {}, {0, 0, 0}, 0, P, BadPeers, {}, Binding()};
		const auto Peer = PlanExteriorHeightCover(HugePeer);
		Require(
			!Peer && Peer.error() == ExteriorHeightCoverFailure::InvalidInput,
			"out-of-float peer chart narrowed before range denial"
		);
		P.Cells[0] = 0;
		Require(!PlanExteriorHeightCover(I), "unsupported height cell granted a cover");
		P.Cells[0] = 1;
		P.Nodes[0].Height = std::numeric_limits<double>::quiet_NaN();
		Require(!PlanExteriorHeightCover(I), "nonfinite halo accepted");
		P.Nodes[0].Height = 16;
		P.MaximumError = .1;
		const auto Plan = Take(PlanExteriorHeightCover(I), "error test plan");
		O = {};
		O.Surface.MaximumVisualError = .05;
		const auto E = BuildExteriorHeightCover(I, Plan, O);
		Require(!E && E.error() == ExteriorHeightCoverFailure::ErrorLimit, "declared source error omitted");
	}
}
int main() try {
	LocalBuildGrids();
	ReadEnvelope();
	RegionalExtremeCorner();
	TopologyParity();
    BoundarySupportDiscovery();
	MaterialRegionPruning();
	ActualSharedRegionProof();
	SameLevel();
	Dyadic();
	CanonicalAndLower();
	Diagonal();
	DiagonalLower();
	CanonicalProvenance();
	DerivedTopProvenance();
	AdmissionPressureRecovery();
	PreparationStatusPropagation();
	Bounds();
	LargeMetadata();
	Require(RegionalMissingPeerControls,"regional missing-existing-peer control was never exercised");
	std::cout << "[Terrain:ExteriorHeightCover] same/dyadic/canonical/diagonal/lower/bounds PASS; pure geometry helper "
				 "only\n";
	return 0;
} catch (const std::exception &E) {
	std::cerr << "[Terrain:ExteriorHeightCover] " << E.what() << '\n';
	return 1;
}
