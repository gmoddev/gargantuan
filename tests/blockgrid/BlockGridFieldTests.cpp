// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/blockgrid/Field.hpp"
#include "gargantuan/blockgrid/Picking.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/blockgrid/Traversal.hpp"
#include "gargantuan/blockgrid/Transfer.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/blockgrid/AssetAudience.hpp"
#include "RegionalGridFixture.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace gargantuan::blockgrid;
namespace {
	void Check(bool Value) { if (!Value) throw std::runtime_error("[BlockGrid:FieldTest] Incorrect result"); }
	template<class F> void Reject(F Action) {
		try { Action(); } catch (const std::exception&) { return; }
		throw std::runtime_error("[BlockGrid:FieldTest] Invalid input was accepted");
	}
	bool Fill(Field& Grid, Region Bounds, Block B) {
		const Write W{Bounds,B}; return Grid.Apply(std::span(&W,1));
	}
	using DVec=std::array<double,3>;
	void TestReplicaPages() {
		auto Source=gargantuan::blockgrid::test::LargePublicField();
		const auto Canonical=Encode(Source,DataProfile::RelevantPeers);
		Check(Canonical.size()>1024*1024 && Source.GetOccupiedCount()==393216);
		Field RayField;
		const Cell NearStone{-4,1,1},FarStone{18,1,1};
		Check(Fill(RayField,SingleCell(NearStone),{Stone,0}) && Fill(RayField,SingleCell(FarStone),{Stone,0}));
		const ReplicaCoverage RayView{.Origins={{16,0,0}},.Rectangle=Region{{-8,0,0},{8,8,8}}};
		const auto NearHit=Cast(RayField,{-7.5,1.5,1.5},{6,0,0},MaximumRayVisits,&RayView);
		const auto FarHit=Cast(RayField,{16.5,1.5,1.5},{6,0,0},MaximumRayVisits,&RayView);
		Check(NearHit && NearHit->Position==NearStone && FarHit && FarHit->Position==FarStone);
		Check(!Cast(RayField,{-7.5,2.5,1.5},{15,0,0},MaximumRayVisits,&RayView));
		Reject([&]{(void)Cast(RayField,{7.5,1.5,1.5},{15,0,0},MaximumRayVisits,&RayView);});
		ReplicaCoverage Near;
		for (int Z=0;Z<24;Z+=8) for (int Y=0;Y<24;Y+=8) for (int X=0;X<24;X+=8) Near.Origins.push_back({X,Y,Z});
		Check(Near.Contains({{0,0,0},{24,24,24}}) && !Near.Contains({{0,0,0},{25,24,24}}));
		auto Selected=Source.CapturePages(Near,[](const Field& F) {
			return F.GetDefinitionCount()==1 && F.FindDefinitionId("project:near") && F.GetChannelCount()==1 &&
				F.GetChannel(0).Spec.Name=="charge";
		});
		Check(Selected && Selected->Records.size()==27 && Selected->Bytes.size()<45000);
		ReplicaCoverage Seen;
		auto Installed=Field::DecodePages(Selected->Bytes,Seen);
		Check(Seen==Near && Installed.GetOccupiedCount()==27*512 && Installed.GetValue({12,12,12},0)==17 &&
			Installed.Get({12,12,12})==Block{3,11} && !Installed.FindDefinitionId("project:distant"));
		Check(Cast(Installed,{3.1,3.4,3.5},{10,0,0},MaximumRayVisits,&Seen).has_value());
		Reject([&]{ (void)Cast(Installed,{-1.5,3.4,3.5},{10,0,0},MaximumRayVisits,&Seen); });
		Installed.ForEachOccupied([&](Cell P,Block B) {
			const auto A=Source.Get(P);
			Check(Seen.Contains(SingleCell(P)) && A.Orientation==B.Orientation &&
				Source.GetDefinition(A.Definition).Key==Installed.GetDefinition(B.Definition).Key);
		});
		auto Broken=Selected->Bytes;
		Broken[7]=1;Reject([&]{(void)Field::DecodePages(Broken,Seen);});
		Broken=Selected->Bytes;Broken.pop_back();Reject([&]{(void)Field::DecodePages(Broken,Seen);});
		Broken=Selected->Bytes;Broken[Selected->Records[0].Offset+2]=8;
		Reject([&]{(void)Field::DecodePages(Broken,Seen);});
		Reject([&]{(void)Source.CapturePages(ReplicaCoverage{true});});
		const std::array<Operation,1> SecretEdit{ValueWrite{{12,12,12},0,18}};
		Check(Source.ApplyOperations(SecretEdit) && Source.CapturePages(Near)->Bytes==Selected->Bytes);
		Check(Fill(Source,SingleCell({84,52,52}),{Stone,19}) && Source.CapturePages(Near)->Bytes==Selected->Bytes);
		ReplicaCoverage Vacant{false,{{-80,-80,-80}}};
		const auto Empty=Source.CapturePages(Vacant);
		Check(Empty && Empty->Records.empty() && Field::DecodePages(Empty->Bytes,Seen).GetOccupiedCount()==0 &&
			Seen.Contains(SingleCell({-79,-79,-79})) && !Seen.Contains(SingleCell({-71,-79,-79})));
		Check(!Cast(Field{}, {-79.5,-79.5,-79.5},{2,0,0},MaximumRayVisits,&Seen));
		Reject([&]{(void)Cast(Field{}, {-79.5,-79.5,-79.5},{12,0,0},MaximumRayVisits,&Seen);});
		std::cout<<"[BlockGrid:RegionalField] sourceBytes="<<Canonical.size()<<" sourceCells="<<Source.GetOccupiedCount()
			<<" windowBytes="<<Selected->Bytes.size()<<" windowCells="<<Installed.GetOccupiedCount()<<" pages="<<Selected->Records.size()<<'\n';
	}
	DVec Rotate(DVec P,std::uint8_t R,double Pivot) {
		DVec Out{Pivot,Pivot,Pivot};
		for (unsigned I=0;I<3;++I) for (unsigned J=0;J<3;++J) Out[I]+=Basis(R)[J][I]*(P[J]-Pivot);
		return Out;
	}
	void TestBilateralTransfer() {
		Field S,T;
		const ChannelSpec Private{"charge",ChannelKind::UInt8,3,false,false,true,false};
		Check(S.Define({"project:ramp",Shape::Wedge}) && S.DefineChannel(Private));
		Check(T.Define({"project:other",Shape::Slab}) && T.DefineChannel({"other",ChannelKind::Int32,7}));
		const Cell P{-3,2,4};
		Check(Fill(S,SingleCell(P),{3,9}) && Fill(S,SingleCell({30,0,0}),{Stone,0}));
		const std::array<Operation,1> Op{ValueWrite{P,0,19}}; Check(S.ApplyOperations(Op));
		const auto S0=S,T0=T;
		for (std::uint8_t R=0;R<24;++R) {
			auto A=PlanGridTransfer(S,T,SingleCell(P),{{10,0,-8},R});
			const auto M=Rotate({P.X+.5,P.Y+.5,P.Z+.5},R,0);
			const Cell Q{10+static_cast<int>(std::floor(M[0])),static_cast<int>(std::floor(M[1])),-8+static_cast<int>(std::floor(M[2]))};
			const auto B=A.Destination.Get(Q);
			Check(B.Definition==4 && A.Destination.GetDefinition(B.Definition).Geometry==Shape::Wedge);
			const DVec V{1,2,3};
			Check(Rotate(V,B.Orientation,0)==Rotate(Rotate(V,9,0),R,0));
			Check(A.Destination.GetValue(Q,1)==19 && A.Destination.GetValue(Q,0)==7);
			Check(A.Source.Get(P)==Block{} && !A.Source.GetOverrideCount() && A.Source.GetOccupiedCount()==1);
			Check(A.Source.GetRevision()==S.GetRevision()+1 && A.Destination.GetRevision()==T.GetRevision()+1);
			Reject([&]{(void)PlanGridTransfer(S,A.Destination,SingleCell(P),{{10,0,-8},R});});
		}
		Check(S.HasSameContents(S0) && T.HasSameContents(T0));
		Reject([&]{(void)PlanGridTransfer(S,T,SingleCell({0,0,0}),{});});
		Reject([&]{(void)PlanGridTransfer(S,T,Region{{0,0,0},{4097,1,1}},{});});
		Check(T.Define({"project:ramp",Shape::Stairs}));
		Reject([&]{(void)PlanGridTransfer(S,T,{},{});});
		Check(!T.HasSameContents(T0) && S.HasSameContents(S0));
	}
	void TestAssetPins() {
		using namespace gargantuan;
		const std::string Id(32,'1'), Sum(64,'a');
		auto Binding=std::make_shared<AssetBinding>();
		Binding->Mesh=Id; Binding->Pins={{Id,Sum,static_cast<std::uint8_t>(AssetKind::Mesh)}};
		auto Data=std::make_shared<ResolvedBlockAssets>();
		auto Positions=std::make_shared<const std::vector<glm::vec3>>(std::vector<glm::vec3>{{-.5f,-.25f,-.5f},{-.5f,-.25f,.5f},{.5f,.25f,-.5f}});
		auto Indices=std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2});
		Data->QueryMesh=std::make_shared<const PhysicsTriangleMesh>(PhysicsTriangleMesh{Id,1,Positions,Indices});
		Binding->Resolved=Data;
		Definition D{"project:surface",Shape::Mesh,{1,1,1},false,true,3,Binding};
		Field F;
		Check(F.Define(D) && F.HasAssetBindings());
		for (std::uint8_t R=0;R<24;++R) {
			Check(Fill(F,SingleCell({0,0,0}),{3,R}));
			const auto Down=Rotate({0,-2,0},R,0);
			const auto Hit=Cast(F,Rotate({.25,2,.25},R,.5),Down);
			Check(Hit && std::abs(Hit->Fraction-.8125)<1e-12);
			Check(!Cast(F,Rotate({.8,2,.8},R,.5),Down));
			Check(!Cast(F,Rotate({.25,-1,.25},R,.5),Rotate({0,2,0},R,0)));
			const auto OnSurface=Rotate({.25,.375,.25},R,.5), Above=Rotate({.25,.875,.25},R,.5);
			const auto ToSurface=Rotate({0,-.5,0},R,0);
			const auto AtNear=CastVisibleSegment(F,OnSurface,ToSurface), AtFar=CastVisibleSegment(F,Above,ToSurface);
			Check(AtNear && AtNear->Fraction==0 && AtFar && AtFar->Fraction==1);
			Check(!Cast(F,OnSurface,ToSurface) && !Cast(F,Above,ToSurface));
		}
		const auto Bytes=Encode(F);
		auto Decoded=Decode(Bytes);
		Check(Bytes[4]==4 && Encode(Decoded)==Bytes && !Decoded.GetDefinition(3).Assets->Resolved);
		Reject([&]{(void)Cast(Decoded,Rotate({.25,2,.25},23,.5),Rotate({0,-2,0},23,0));});
		auto Stale=std::make_shared<AssetBinding>(*Binding); Stale->Pins[0].Digest[0]='b';
		Reject([&]{Decoded.HydrateAssets([&](const auto&){return Stale;});});
		Check(!Decoded.GetDefinition(3).Assets->Resolved);
		const auto Semantic=Decoded.GetRevision(),Public=Decoded.GetPublicRevision();
		Decoded.HydrateAssets([&](const auto&){return Binding;});
		Check(Encode(Decoded)==Bytes && Decoded.GetRevision()==Semantic && Decoded.GetPublicRevision()==Public);
		auto Previous=D; Previous.Assets=Stale; Check(DefinitionDigest(D)!=DefinitionDigest(Previous));
		auto Broken=Bytes; Broken[4]=2; Reject([&]{(void)Decode(Broken);});
		Broken=Bytes; Broken.resize(30); Reject([&]{(void)Decode(Broken);});
		auto Bad=std::make_shared<AssetBinding>(*Binding); Bad->Pins[0].Kind=0; Previous.Assets=Bad;
		Reject([&]{(void)F.Define(Previous,true);}); Check(Encode(F)==Bytes);
		auto Mat=std::make_shared<AssetBinding>();
		Mat->Material=Id; Mat->Pins={{Id,Sum,static_cast<std::uint8_t>(AssetKind::Material)}};
		Definition Alias{"material:"+Id}; Alias.Assets=Mat;
		Field Site; const auto Before=Encode(Site);
		StateChange Placement{{1,0,0},{},{{3,0}}};
		std::span<const Definition> Materials(&Alias,1); std::span<StateChange> Changes(&Placement,1);
		Reject([&]{(void)Site.ApplyMaterialChanges(Materials,Changes,false,[&](const auto& Candidate,auto) {
			Check(Candidate.GetDefinition(3)==Alias && Candidate.Get(Placement.Position)==Block{3,0}); return false;
		});});
		Check(Encode(Site)==Before && Site.GetRevision()==1);
		Check(Site.ApplyMaterialChanges(Materials,Changes,false) && Site.GetRevision()==2);
		std::swap(Placement.Before,Placement.After);
		Check(Site.ApplyMaterialChanges(Materials,Changes,true) && Site.GetRevision()==3 && Encode(Site)==Before);
	}
	void TestFaceMaterialCodec() {
		using gargantuan::AssetKind;
		const std::string Primary(32,'1'), Accent(32,'2');
		auto Binding=std::make_shared<AssetBinding>();
		Binding->Material=Primary;
		Binding->Pins={{Primary,std::string(64,'a'),static_cast<std::uint8_t>(AssetKind::Material)}};
		Definition Plain{"project:plain"}; Plain.Assets=Binding;
		Field Legacy; Check(Legacy.Define(Plain));
		// Frozen V4 record and BDEF2 digest, independently derived from the
		// accepted b350fd540 little-endian representation, not today's encoder.
		constexpr std::string_view GoldenHex=
			"424752440401000d70726f6a6563743a706c61696e000000803f0000803f0000803f073f01"
			"31313131313131313131313131313131313131313131313131313131313131310103"
			"3131313131313131313131313131313131313131313131313131313131313131"
			"6161616161616161616161616161616161616161616161616161616161616161"
			"616161616161616161616161616161616161616161616161616161616161616100000000";
		std::vector<std::uint8_t> Golden;
		const auto Nibble=[](char Value) { return Value<='9'?Value-'0':Value-'a'+10; };
		for (std::size_t I=0;I<GoldenHex.size();I+=2) Golden.push_back(static_cast<std::uint8_t>(Nibble(GoldenHex[I])*16+Nibble(GoldenHex[I+1])));
		if (Encode(Legacy)!=Golden || Encode(Decode(Golden))!=Golden ||
			DefinitionDigest(Plain)!="c14e3de31f037f5ba11e38df2bfec43a4a311828bb0ba2570321f275f245b9f2")
			throw std::runtime_error("[BlockGrid:FaceCodec] Legacy V4 bytes or BDEF2 digest changed");
		auto Faces=std::make_shared<AssetBinding>(*Binding);
		Faces->FaceMaterials[2]=Accent;
		Faces->FaceUV[0]={1,2.f};
		Faces->Pins.push_back({Accent,std::string(64,'b'),static_cast<std::uint8_t>(AssetKind::Material)});
		Definition Spec{"project:faces"}; Spec.Assets=Faces;
		Field Source; Check(Source.Define(Spec) && Fill(Source,SingleCell({0,0,0}),{3,0}));
		const auto Bytes=Encode(Source);
		Check(Bytes[4]==5 && Encode(Decode(Bytes))==Bytes);
		SharedAssetPins Shared;
		for (const auto &Pin : Faces->Pins) Shared.emplace(Pin.Id,Pin.Digest);
		Check(AdmitsAssetPins(Source,&Shared));
		Shared.erase(Accent);
		if (AdmitsAssetPins(Source,&Shared)) throw std::runtime_error("[BlockGrid:FaceCodec] Audience admitted an unshared face material");
		Shared.emplace(Accent,std::string(64,'c'));
		if (AdmitsAssetPins(Source,&Shared)) throw std::runtime_error("[BlockGrid:FaceCodec] Audience admitted a stale face material digest");
		const ReplicaCoverage Whole{.Whole=true};
		Check(!Source.CapturePages(Whole,[&](const Field &Schema) { return AdmitsAssetPins(Schema,&Shared); }));
		Shared[Accent]=std::string(64,'b');
		const auto PublicPages=Source.CapturePages(Whole,[&](const Field &Schema) { return AdmitsAssetPins(Schema,&Shared); });
		Check(PublicPages.has_value());
		ReplicaCoverage InstalledCoverage;
		const auto Replica=Field::DecodePages(PublicPages->Bytes,InstalledCoverage);
		Check(Replica.GetDefinition(3)==Spec && Replica.Get({0,0,0})==Block{3,0});
		constexpr std::size_t Roles=36, MaterialMask=69, UVMask=70, Turns=71, AccentRole=76, SecondPinKind=206;
		Check(Bytes[Roles]==9 && Bytes[MaterialMask]==4 && Bytes[UVMask]==1 && Bytes[Turns]==1 && Bytes[SecondPinKind]==3);
		const auto RejectBytes=[&](std::vector<std::uint8_t> Invalid,const char *Case) {
			try { (void)Decode(Invalid); } catch (const std::exception&) { return; }
			throw std::runtime_error(std::string("[BlockGrid:FaceCodec] Accepted malformed V5 ")+Case);
		};
		auto Bad=Bytes; Bad[MaterialMask]=64; RejectBytes(Bad,"material mask");
		Bad=Bytes; Bad[UVMask]=64; RejectBytes(Bad,"UV mask");
		Bad=Bytes; Bad[MaterialMask]=Bad[UVMask]=0; RejectBytes(Bad,"empty extension");
		Bad=Bytes; Bad[Turns]=4; RejectBytes(Bad,"quarter turn");
		Bad=Bytes; Bad[Turns+1]=0; Bad[Turns+2]=0; Bad[Turns+3]=0xc0; Bad[Turns+4]=0x7f; RejectBytes(Bad,"NaN UV scale");
		Bad=Bytes; Bad[SecondPinKind]=static_cast<std::uint8_t>(AssetKind::Image); RejectBytes(Bad,"wrong face material role");
		Bad=Bytes; std::fill_n(Bad.begin()+AccentRole,32,static_cast<std::uint8_t>('3')); RejectBytes(Bad,"unresolved face material role");
		Check(Source.DefineChannel({"charge",ChannelKind::UInt8,0,true,true,false,true}));
		const Operation Write=ValueWrite{{0,0,0},0,42}; Check(Source.ApplyOperations(std::span(&Write,1)));
		const auto Stateful=Encode(Source);
		Check(Stateful[4]==3 && Stateful[13]==5);
		const auto Restored=Decode(Stateful);
		if (Restored.GetValue({0,0,0},0)!=42 || Restored.GetDefinition(3)!=Spec || Encode(Restored)!=Stateful)
			throw std::runtime_error("[BlockGrid:FaceCodec] V3 state envelope lost nested V5 descriptor or channel value");
	}
	void TestDefinitions() {
		Field F;
		const auto Empty=Encode(F);
		Definition Ramp{"project:ramp",Shape::Wedge,{.25f,.5f,.75f},true,true,9};
		Check(F.Define(Ramp) && !F.Define(Ramp) && F.GetDefinitionId(Ramp.Key)==3 && F.IsValid({3,23}));
		Reject([&]{ (void)F.GetDefinitionId("project:unknown"); });
		for (const auto Key:{"Stone","material:x","project:","project:A","project:0-a","project:bad/key"}) {
			auto Invalid=Ramp; Invalid.Key=Key; Reject([&]{ (void)F.Define(Invalid); });
		}
		auto Other=Ramp; Other.Color[1]=.2f;
		Reject([&]{ (void)F.Define(Other); });
		Check(DefinitionDigest(Ramp).size()==64 && DefinitionDigest(Other)!=DefinitionDigest(Ramp));
		const auto Inactive=F;
		Check(Fill(F,SingleCell({-1,1,1}),{3,23}) && Fill(F,SingleCell({8,0,0}),{3,1}));
		const auto Original=Encode(F);
		Check(Original[4]==2 && Encode(Decode(Original))==Original);
		auto Restored=Decode(Original);
		Reject([&]{ Restored.UndoDefinitionInsertion(Ramp); });
		Check(Restored.GetDefinition(3)==Ramp);
		unsigned Dirty=0;
		Reject([&]{ (void)Restored.Define(Other,true,[&](const Field::Candidate& Next,auto Writes) {
			Check(Writes.empty() && Next.GetDefinition(3)==Other && Next.GetOccupiedCount()==2);
			Next.ForEachChangedLeaf([&](Cell,const Leaf* L){ Check(L && L->GetOccupiedCount()==1); ++Dirty; });
			return false;
		}); });
		Check(Dirty==2 && Encode(Restored)==Original);
		auto Changed=Restored;
		Check(Fill(Changed,SingleCell({-1,1,1}),{}));
		Dirty=0;
		Check(Changed.Define(Other,true,[&](const auto& Next,auto) {
			Next.ForEachChangedLeaf([&](Cell P,const Leaf*){ Check(P==Cell{8,0,0}); ++Dirty; });
			return true;
		}) && Dirty==1 && Restored.GetDefinition(3)==Ramp);
		auto Undo=Inactive; Undo.UndoDefinitionInsertion(Ramp); Check(Encode(Undo)==Empty);
		auto Broken=Original; Broken[7]=255; Reject([&]{ (void)Decode(Broken); });
		Broken=Original; Broken[8]='x'; Reject([&]{ (void)Decode(Broken); });
		Broken=Original; Broken[8+Ramp.Key.size()]=255; Reject([&]{ (void)Decode(Broken); });
		Broken=Original; Broken[8+Ramp.Key.size()+14]=128; Reject([&]{ (void)Decode(Broken); });
		for (unsigned S=0;S<4;++S) for (std::uint8_t R=0;R<24;++R) {
			const auto Kind=static_cast<Shape>(S);
			const auto& G=GetGeometry(Kind,R);
			const auto [U,Front]=OrientationFaces(R);
			Check(OrientationIndex(U,Front)==R && G.Collision.size()==(Kind==Shape::Stairs?2:1));
			double Volume=0;
			for (const auto& Face:G.Faces) {
				Check(Face.Count==3 || Face.Count==4);
				for (unsigned J=1;J+1<Face.Count;++J) {
					const auto A=Face.Corners[0],B=Face.Corners[J],C=Face.Corners[J+1];
					Volume+=(A[0]*(B[1]*C[2]-B[2]*C[1])+A[1]*(B[2]*C[0]-B[0]*C[2])+A[2]*(B[0]*C[1]-B[1]*C[0]))/6.;
				}
			}
			Check(std::abs(Volume-(Kind==Shape::Cube?1.:Kind==Shape::Stairs?.75:.5))<1e-6);
			unsigned Mask=0;
			for (unsigned A=0;A<6;++A) if (Kind==Shape::Cube || A==3 || (Kind!=Shape::Slab && A==4))
				Mask|=1u<<RotateFace(A,R);
			Check(G.FullFaces==Mask);
			if (Kind==Shape::Wedge) {
				Check(G.Collision[0].Kind==PieceKind::Wedge && RotateFace(5,G.Collision[0].Orientation)==RotateFace(4,R));
			}
			Field ShapeField; auto Spec=Ramp; Spec.Geometry=Kind; Check(ShapeField.Define(Spec));
			Check(Fill(ShapeField,SingleCell({0,0,0}),{3,R}));
			for (double Z:{.25,.75}) {
				const auto Hit=Cast(ShapeField,Rotate({.25,2,Z},R,.5),Rotate({0,-2,0},R,0));
				const auto Top=Kind==Shape::Cube?1.:Kind==Shape::Slab?.5:Kind==Shape::Wedge?Z:Z<.5?.5:1.;
				Check(Hit && Hit->Position==Cell{} && std::abs(Hit->Fraction-(2.-Top)/2.)<1e-12);
				const auto N=Rotate(Kind==Shape::Wedge?DVec{0,std::sqrt(.5),-std::sqrt(.5)}:DVec{0,1,0},R,0);
				for (unsigned Axis=0;Axis<3;++Axis) Check(std::abs(Hit->Normal[Axis]-N[Axis])<1e-12);
			}
			if (Kind==Shape::Stairs) {
				const auto Interior=Cast(ShapeField,Rotate({.25,.25,.75},R,.5),Rotate({0,1,0},R,0));
				Check(Interior && Interior->Fraction==.75);
			}
			Spec.Queryable=false; Check(ShapeField.Define(Spec,true));
			Check(!Cast(ShapeField,Rotate({.25,2,.75},R,.5),Rotate({0,-2,0},R,0)));
		}
	}
	void TestState() {
		Field F;
		const auto G=F.GetGeometryRevision(), P=F.GetPublicRevision();
		const ChannelSpec Damage{"damage",ChannelKind::UInt8,0,true,false,true,false};
		const ChannelSpec Device{"device",ChannelKind::Bool,0,true,true,true,true};
		const ChannelSpec Heat{"heat",ChannelKind::Float32,ScalarBits(ChannelKind::Float32,2.5),false,true,false,true};
		Check(F.DefineChannel(Damage) && !F.DefineChannel(Damage) && F.GetGeometryRevision()==G && F.GetPublicRevision()==P);
		Check(F.DefineChannel(Device) && F.DefineChannel(Heat));
		Reject([&]{ (void)ScalarBits(ChannelKind::Bool,1.); });
		Reject([&]{ (void)ScalarBits(ChannelKind::UInt8,256.); });
		Reject([&]{ (void)ScalarBits(ChannelKind::Float32,std::numeric_limits<double>::infinity()); });
		Reject([&]{ (void)ScalarBits(ChannelKind::Int32,.25); });
		Check(ScalarBits(ChannelKind::Float32,-0.)==0 && std::get<double>(ScalarValue(ChannelKind::Int32,ScalarBits(ChannelKind::Int32,-3.)))==-3);
		const Cell A{-1,0,0},B{0,0,0},C{1,0,0};
		const std::vector<Operation> Batch{Write{SingleCell(A),{Stone,0}},ValueWrite{A,0,9},ValueWrite{A,1,1},
			ValueWrite{A,2,ScalarBits(ChannelKind::Float32,4.5)},Write{SingleCell(A),{Stone,2}}};
		Check(F.ApplyOperations(Batch) && F.GetValue(A,0)==9 && F.GetValue(A,1)==1 && F.GetOverrideCount()==3);
		const auto Machine=F;
		const auto PublicBefore=Encode(F,DataProfile::RelevantPeers);
		const auto PublicRev=F.GetPublicRevision(), Geo=F.GetGeometryRevision();
		const std::array<Operation,1> PrivateChange{ValueWrite{A,0,10}};
		bool ProviderCalled=false;
		Check(F.ApplyOperations(PrivateChange,[&](const auto&,auto){ProviderCalled=true;return false;}) && !ProviderCalled);
		Check(F.GetGeometryRevision()==Geo && F.GetPublicRevision()==PublicRev && PublicBefore==Encode(F,DataProfile::RelevantPeers));
		Check(Machine.GetValue(A,0)==9 && F.GetValue(A,0)==10);
		auto Saved=Decode(Encode(F)),Client=Decode(Encode(F,DataProfile::ClientPersistent)),Clone=Decode(Encode(F,DataProfile::Clone));
		Check(Saved.GetChannelCount()==2 && Saved.GetValue(A,Saved.GetChannelId("damage"))==10);
		Check(Client.GetChannelCount()==1 && Client.GetValue(A,Client.GetChannelId("device"))==1);
		Check(Clone.GetValue(A,0)==0 && Clone.GetValue(A,1)==1 && Clone.GetValue(A,2)==ScalarBits(ChannelKind::Float32,4.5));
		Check(Decode(PublicBefore).GetChannelCount()==2 && Encode(Saved)==Encode(F));
		const std::array<Operation,1> Copy{Transfer{SingleCell(A),B,false}};
		Check(F.ApplyOperations(Copy) && F.GetValue(B,0)==0 && F.GetValue(B,1)==1 && F.Get(B)==Block{Stone,2});
		const std::array<Operation,1> Move{Transfer{{A,{1,1,1}},B,true}};
		Check(F.ApplyOperations(Move) && !F.Get(A).Definition && F.GetValue(B,0)==10 && F.GetValue(C,0)==0);
		auto Prior=Encode(F,DataProfile::RelevantPeers);
		const auto R=F.GetRevision();
		const std::array<Operation,2> Invalid{Write{SingleCell(B),{}},ValueWrite{B,0,1}};
		Reject([&]{(void)F.ApplyOperations(Invalid);});
		Check(F.GetRevision()==R && Prior==Encode(F,DataProfile::RelevantPeers));
		const std::array<Operation,2> Reset{Write{SingleCell(B),{}},Write{SingleCell(B),{Stone,2}}};
		Check(F.ApplyOperations(Reset) && F.GetValue(B,0)==0 && F.GetValue(B,1)==0);
		Reject([&]{F.UndoChannelInsertion(Device);});
		auto Broken=Encode(Saved); Broken.back()=255; Reject([&]{(void)Decode(Broken);});
		Check(Fill(F,SingleCell(C),{Brick,0}) && F.GetValue(C,1)==0);
		Check(F.GetOverrideCount()==0);
		Reject([&]{(void)F.GetValue(A,0);});
	}
	Field Layer(Region Bounds, bool Heavy) {
		Field Grid;
		Check(Grid.DefineChannel({"wear", ChannelKind::UInt8, 11, true, true, true}));
		Check(Grid.DefineChannel({"reserve", ChannelKind::Int32, 42, true, false, true}));
		PackedStateWrite Input{Bounds};
		for (std::size_t I = 0; I < Volume(Bounds); ++I) {
			const bool Marked = Heavy && I % 2 == 0;
			Input.Values.push_back({{Stone}, {Marked ? 71u : 11u, Marked ? 35u : 42u}});
		}
		const Operation Seed[]{std::move(Input)};
		Check(Grid.ApplyOperations(Seed));
		return Grid;
	}

	void TestChannelEdits() {
		const Region R{{-10, -12, -1}, {9, 5, 2}};
		// Overrides outside R share its boundary leaves on every axis.
		const auto Source = Layer({{-13, -13, -3}, {12, 7, 4}}, true);
		const auto Snapshot = Encode(Source);
		std::mt19937 Random(0x6d696e65);
		for (int Step = 0; Step < 24; ++Step) {
			auto Grid = Source, Reference = Source;
			PackedWrite Image{R};
			for (std::size_t I = 0; I < Volume(R); ++I) {
				const auto Key = static_cast<std::uint16_t>(Random() % 3);
				Image.Values.push_back({Key, static_cast<std::uint8_t>(Key ? Random() % 24 : 0)});
			}
			Operation Command = std::move(Image);
			if (Step % 3 == 0) Command = Write{R, {static_cast<std::uint16_t>((Step / 3) % 3), 0}};
			const auto Commands = std::span(&Command, 1);
			const auto Changes = Reference.PlanOperations(Commands);
			int Calls{};
			const auto Admit = [&](const Field::Candidate &Next, std::span<const Write> Delta) {
				++Calls;
				Check(Delta.size() == Changes.size());
				for (std::size_t I = 0; I < Delta.size(); ++I) {
					const auto &D = Changes[I];
					Check(Delta[I].Bounds == SingleCell(D.Position) && Delta[I].Value == D.After.Value);
					Check(Next.Get(D.Position) == D.After.Value);
				}
				return Calls > 1;
			};
			if (!Changes.empty()) Reject([&] { (void)Grid.ApplyOperations(Commands, Admit); });
			Check(Encode(Grid) == Snapshot && Grid.GetRevision() == Source.GetRevision());
			Check(Grid.ApplyOperations(Commands, Admit) == Reference.ApplyChanges(Changes));
			Check(Calls == (Changes.empty() ? 0 : 2));
			for (const auto Profile : {DataProfile::RelevantPeers, DataProfile::ClientPersistent, DataProfile::Clone})
				Check(Encode(Grid, Profile) == Encode(Reference, Profile));
			Check(Encode(Grid) == Encode(Reference) && Grid.GetPublicRevision() == Reference.GetPublicRevision());
			Check(Grid.GetOverrideCount() == Reference.GetOverrideCount() && Encode(Source) == Snapshot);
			Check(Grid.GetRevision() == Reference.GetRevision() && Grid.GetGeometryRevision() == Reference.GetGeometryRevision());
			Check(!Grid.ApplyOperations(Commands, Admit));
		}
		auto Target = Source;
		Operation Bad = PackedWrite{R, std::vector<Block>(Volume(R), {Brick})};
		auto &Values = std::get<PackedWrite>(Bad).Values;
		Values.back() = {Stone, 24};
		Reject([&] { (void)Target.ApplyOperations(std::span(&Bad, 1)); });
		Values.pop_back();
		Reject([&] { (void)Target.ApplyOperations(std::span(&Bad, 1)); });
		Check(Target.GetRevision() == Source.GetRevision() && Encode(Target) == Snapshot);

		// Long strips address many signed leaves. An oversized request must
		// fail without erasing an override at the supported coordinate edge.
		const Cell First{-CoordinateLimit, -3, 7};
		const Region Strip{First, {First.X + static_cast<int>(MaximumEditVisits), -2, 8}};
		auto Edge = Layer(SingleCell(First), true);
		Operation Clear = Write{Strip, {}};
		++std::get<Write>(Clear).Bounds.MaxExclusive.X;
		Reject([&] { (void)Edge.ApplyOperations(std::span(&Clear, 1)); });
		Check(Edge.GetOverrideCount() == 2);
		Clear = Write{Strip, {}};
		Check(Edge.ApplyOperations(std::span(&Clear, 1)) && !Edge.GetOverrideCount());
	}

	// Restore the identical channel population outside every timed interval.
	// Repainting the same field in a loop would erase the very state under test.
	void ProfileChannels() {
		using Clock = std::chrono::steady_clock;
		for (int Size : {16, 128}) for (bool Heavy : {false, true}) {
			const Region Bounds{{-8,-8,0}, {Size-8,Size-8,1}};
			const auto Base = Layer(Bounds, Heavy);
			const auto Measure = [&](const char *Name, Operation Command, bool Changed = true) {
				std::vector<std::int64_t> Times;
				for (int I = 0; I < 44; ++I) {
					Field Grid = Base;
					const auto Begin = Clock::now();
					const bool Result = Grid.ApplyOperations(std::span(&Command, 1));
					const auto End = Clock::now();
					Check(Result == Changed);
					if (I >= 4) Times.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(End - Begin).count());
				}
				std::ranges::sort(Times);
				std::cout << "[BlockGrid:Channels] side=" << Size << " overrides=" << Base.GetOverrideCount()
					<< " op=" << Name << " p50=" << Times[19] << " p95=" << Times[37] << '\n';
			};
			const auto Count = Volume(Bounds);
			Measure("point", Write{SingleCell(Bounds.Min), {Brick}});
			Measure("value", ValueWrite{Bounds.Min, 0, 90});
			Measure("fill", Write{Bounds, {Brick}});
			Measure("replace", PackedWrite{Bounds, std::vector<Block>(Count, {Brick})});
			Measure("rotate", PackedWrite{Bounds, std::vector<Block>(Count, {Stone, 1})});
			PackedWrite Sparse{Bounds, std::vector<Block>(Count, {Stone})};
			Measure("same", Sparse, false);
			for (std::size_t I = 0; I < Count; I += 67) Sparse.Values[I] = {Brick};
			Measure("sparse", std::move(Sparse));
		}
	}

	void TestPackedOperations() {
		Field Grid, Reference;
		Check(Grid.DefineChannel({"signal", ChannelKind::Bool, 1, true, true, true}));
		Reference = Grid;
		std::mt19937 Random(0x50495845);
		for (int Step = 0; Step < 48; ++Step) {
			const Cell Origin{int(Random() % 19) - 14, int(Random() % 11) - 8, int(Random() % 7) - 3};
			const Region R{Origin, {Origin.X + 17, Origin.Y + 9, Origin.Z + 3}};
			PackedWrite Packed{R};
			for (std::size_t I = 0; I < Volume(R); ++I) {
				const auto Id = static_cast<std::uint16_t>(Random() % 3);
				Packed.Values.push_back({Id, static_cast<std::uint8_t>(Id ? Random() % 24 : 0)});
			}
			const Operation Ops[]{std::move(Packed)};
			const auto Changes = Reference.PlanOperations(Ops);
			const auto Snapshot = Grid;
			const auto Prior = Encode(Grid);
			int Admissions = 0;
			const auto Admit = [&](const Field::Candidate &Next, std::span<const Write> Writes) {
				++Admissions;
				Check(Writes.size() == Changes.size());
				for (std::size_t I = 0; I < Writes.size(); ++I) {
					const auto &D = Changes[I];
					Check(Writes[I].Bounds == SingleCell(D.Position) && Writes[I].Value == D.After.Value);
					Check(Next.Get(D.Position) == D.After.Value);
				}
				return true;
			};
			Check(Grid.ApplyOperations(Ops, Admit) == Reference.ApplyChanges(Changes));
			Check(Encode(Grid) == Encode(Reference) && Grid.GetRevision() == Reference.GetRevision());
			Check(Grid.GetGeometryRevision() == Reference.GetGeometryRevision() && Grid.GetPublicRevision() == Reference.GetPublicRevision());
			Check(Encode(Snapshot) == Prior);
			Check(!Grid.ApplyOperations(Ops, Admit) && Admissions == 1);
		}
		const auto Before = Encode(Grid);
		const auto Revision = Grid.GetRevision();
		const Region R{{-7, 17, 0}, {249, 145, 1}};
		Operation Max[]{PackedWrite{R, std::vector<Block>(MaximumEditVisits, {Brick, 7})}};
		bool Denied = false;
		Reject([&] {
			(void)Grid.ApplyOperations(Max, [&](const Field::Candidate &, std::span<const Write> Writes) {
				Denied = Writes.size() == MaximumEditVisits;
				return false;
			});
		});
		Check(Denied);
		auto &Packed = std::get<PackedWrite>(Max[0]);
		Packed.Values.back() = {Stone, 24};
		Reject([&] { (void)Grid.ApplyOperations(Max); });
		Packed.Values.pop_back();
		Reject([&] { (void)Grid.ApplyOperations(Max); });
		Packed.Destination.MaxExclusive.X++;
		Reject([&] { (void)Grid.ApplyOperations(Max); });
		Check(Encode(Grid) == Before && Grid.GetRevision() == Revision);

		const Cell P{29, 6, 1};
		const Operation Setup[]{Write{SingleCell(P), {Stone}}, ValueWrite{P, 0, 0}};
		Check(Grid.ApplyOperations(Setup));
		const Operation Rotate[]{PackedWrite{SingleCell(P), {{Stone, 5}}}};
		Check(Grid.ApplyOperations(Rotate) && Grid.GetValue(P, 0) == 0);
		const Operation Replace[]{PackedWrite{SingleCell(P), {{Brick}}}};
		Check(Grid.ApplyOperations(Replace) && Grid.GetValue(P, 0) == 1);
	}
	void TestTraversal() {
		Field F;
		Check(F.Define({"project:wire",Shape::Cube,{1,1,1},true,true,3}));
		Check(F.DefineChannel({"running",ChannelKind::Bool,0,false,false,true}));
		const Region Site{{-1,-1,-1},{9,3,3}};
		Check(Fill(F,{{0,0,0},{4,1,1}},{3,0}) && Fill(F,SingleCell({4,0,0}),{Brick,0}));
		const std::array<Operation,2> Values{ValueWrite{{1,0,0},0,1},ValueWrite{{3,0,0},0,1}};
		Check(F.ApplyOperations(Values));
		const std::array Seeds{Cell{0,0,0}};
		TraversalOptions Options{Site}; Options.UsePorts=true; Options.StopAt={Brick}; Options.MaxVisited=5;
		auto Pin=std::make_shared<const Field>(F);
		Traversal Old(Pin,Seeds,Options);
		Check(Fill(F,SingleCell({2,0,0}),{3,OrientationIndex(2,0)}));
		const auto Drain=[](Traversal& C) {
			std::set<Cell,CellOrder> Cells;
			Page P;
			do {
				P=C.Step(2);Check(P.Cells.size()<=2);
				for (auto V:P.Cells) Check(Cells.insert(V).second);
			} while (P.Status==PageStatus::More);
			Check(C.Step(1).Cells.empty());
			return std::pair{P,std::move(Cells)};
		};
		const auto [Found,All]=Drain(Old);
		Check(Found.Status==PageStatus::Found && Found.Match==Cell{4,0,0} && All.size()==5);
		Traversal Gap(std::make_shared<const Field>(F),Seeds,Options);
		const auto [Stopped,Two]=Drain(Gap);
		Check(Stopped.Status==PageStatus::Complete && Two.size()==2);
		Options.StopAt={};Options.MaxVisited=4;
		Traversal Limited(Pin,Seeds,Options);Check(Drain(Limited).first.Status==PageStatus::Limit);
		Options.MaxVisited=5;Traversal Exact(Pin,Seeds,Options);Check(Drain(Exact).first.Status==PageStatus::Complete);
		Traversal Active(Pin,0,Site);
		const auto [Completed,Members]=Drain(Active);
		Check(Completed.Status==PageStatus::Complete && Members==std::set<Cell,CellOrder>{{1,0,0},{3,0,0}});
		Options.UsePorts=false; Options.Select.Where=ValueTest{0,1};
		Traversal Filtered(Pin,Seeds,Options);Check(Drain(Filtered).second.empty());
		Options.UsePorts=true;Options.Neighbors=Adjacency::Edge;
		Reject([&]{Traversal Invalid(Pin,Seeds,Options);});
	}
}
int main(int Argc, char **Args) try {
	if (Argc == 2 && std::string_view(Args[1]) == "--profile-channels") {
		ProfileChannels();
		return 0;
	}
	TestDefinitions();
	TestAssetPins();
	TestFaceMaterialCodec();
	TestBilateralTransfer(); TestReplicaPages();
	TestState();
	TestPackedOperations();
	TestChannelEdits();
	TestTraversal();
	Field Grid;
	Check(!Grid.GetOccupiedCount() && !Grid.GetLeafCount() && Grid.Get({-1,-1,-1}) == Block{});
	Check(Fill(Grid,{{-8,-8,-8},{0,0,0}},{Stone,0}) && Grid.GetOccupiedCount() == LeafVolume);
	unsigned Uniform = 0;
	Grid.ForEachLeaf([&](Cell Base, const Leaf& L){ Check(Base==Cell{-8,-8,-8} && L.GetUniform()==Block{Stone,0}); ++Uniform; });
	Check(Uniform == 1);
	const auto Original = Encode(Grid);
	Check(Original.size() == 25);
	const auto Snapshot = Grid;
	const auto Revision = Grid.GetRevision();
	Check(Fill(Grid,SingleCell({-3,-5,-4}),{Brick,23}));
	Check(Snapshot.Get({-3,-5,-4}) == Block{Stone,0} && Decode(Encode(Grid)).Get({-3,-5,-4}) == Block{Brick,23});
	const std::array UndoPair{Write{SingleCell({-1,-1,-1}),{}},Write{SingleCell({-1,-1,-1}),{Stone,0}}};
	Check(!Grid.Apply(UndoPair) && Grid.GetRevision() == Revision+1);
	Reject([&]{ (void)Grid.Apply(UndoPair,Revision); });
	const auto Prior = Encode(Grid);
	std::array Bad{Write{SingleCell({0,0,0}),{Brick,0}},Write{SingleCell({1,0,0}),{65535,0}}};
	Reject([&]{ (void)Grid.Apply(Bad); });
	const Write Capacity{SingleCell({0,0,0}),{Stone,1}};
	Reject([&]{ (void)Grid.Apply(std::span(&Capacity,1),{},[](const Field::Candidate& Next,auto){
		Check(Next.Get({0,0,0})==Block{Stone,1} && Next.GetOccupiedCount()==LeafVolume+1);
		unsigned Changed=0, Pages=0;
		Next.ForEachChangedLeaf([&](Cell P,const Leaf* L){ Check(P==Cell{} && L && L->GetOccupiedCount()==1); ++Changed; });
		Next.ForEachLeaf([&](Cell,const Leaf&){ ++Pages; });
		Check(Changed==1 && Pages==2);
		return false;
	}); });
	Check(Prior==Encode(Grid) && Grid.GetRevision()==Revision+1);
	Reject([&]{ (void)Fill(Grid,{{-CoordinateLimit,0,0},{CoordinateLimit,CoordinateLimit,CoordinateLimit}},{Stone,0}); });
	Check(Fill(Grid,{{-8,-8,-8},{0,0,0}},{}) && Grid.GetLeafCount()==0);
	std::mt19937 Random(218735);
	std::map<Cell,Block,CellOrder> Oracle;
	for (unsigned I=0; I<1000; ++I) {
		const Cell Pos{static_cast<int>(Random()%23)-11, static_cast<int>(Random()%5)-2, static_cast<int>(Random()%11)-5};
		const auto Kind = static_cast<std::uint16_t>(Random()%3);
		const Block B{Kind,static_cast<std::uint8_t>(Kind ? Random()%24 : 0)};
		(void)Fill(Grid,SingleCell(Pos),B);
		if (Kind) Oracle[Pos]=B; else Oracle.erase(Pos);
	}
	auto Bytes = Encode(Grid);
	auto Restored = Decode(Bytes);
	Check(Encode(Restored)==Bytes && Restored.GetOccupiedCount()==Oracle.size());
	std::map<Cell,Block,CellOrder> Observed;
	Restored.ForEachOccupied([&](Cell Pos,Block B){ Check(Observed.emplace(Pos,B).second); });
	Check(Observed==Oracle);
	for (std::size_t Cut : {std::size_t{0},std::size_t{8},Bytes.size()-1})
		Reject([&]{ (void)Decode(std::span(Bytes).first(Cut)); });
	auto Corrupt = Original;
	Corrupt[4]=9; Reject([&]{ (void)Decode(Corrupt); });
	Corrupt=Original; Corrupt[24]=24; Reject([&]{ (void)Decode(Corrupt); });
	Corrupt=Original; Corrupt[9]=255; Reject([&]{ (void)Decode(Corrupt); });
	Corrupt=Original; Corrupt.push_back(0); Reject([&]{ (void)Decode(Corrupt); });
	Corrupt=Original; Corrupt.insert(Corrupt.end(),Original.begin()+9,Original.end()); Corrupt[5]=2;
	Reject([&]{ (void)Decode(Corrupt); });
	Field Pick;
	Check(Fill(Pick,SingleCell({-2,0,0}),{Stone,0}));
	auto Face=Cast(Pick,{-1,.25,.25},{-2,0,0});
	Check(Face && Face->Position==Cell{-2,0,0} && Face->Fraction==0 && Face->Normal==std::array<double,3>{1,0,0});
	auto Inside=Cast(Pick,{-1.75,.25,.25},{2,0,0});
	Check(Inside && Inside->Fraction==.375 && Inside->Normal==std::array<double,3>{1,0,0});
	auto Corner=Cast(Pick,{-3,-1,-1},{2,2,2});
	Check(Corner && Corner->Fraction==.5 && Corner->Normal==std::array<double,3>{-1,0,0});
	Check(!Cast(Pick,{-3,1,.5},{2,0,0}));
	Reject([&]{ (void)Cast(Pick,{.5,3,.5},{32,0,0},2); });
	Check(Fill(Pick,SingleCell({-3,0,0}),{Brick,2}));
	auto Tie=Cast(Pick,{-1.5,.5,.5},{-2,0,0});
	Check(Tie && Tie->Position==Cell{-3,0,0} && Tie->Fraction==.25 && Tie->Normal==std::array<double,3>{1,0,0});
	Check(Fill(Pick,SingleCell({CoordinateLimit-1,0,0}),{Stone,0}));
	Check(Cast(Pick,{CoordinateLimit+2.,.5,.5},{-4,0,0})->Position==Cell{CoordinateLimit-1,0,0});
	Field Recorded;
	const Write Whole{{{-16,0,-16},{16,2,16}},{Brick,3}};
	const auto Delta=CapturePatch(Recorded,std::span(&Whole,1));
	Check(Delta->Cells.size()==2048 && Recorded.Apply(std::span(&Whole,1)));
	const auto Saved=Encode(Recorded);
	const auto Undo=ReplayWrites(Recorded,*Delta,false);
	Check(Recorded.ApplyCellPatch(Undo) && !Recorded.GetOccupiedCount());
	const auto Redo=ReplayWrites(Recorded,*Delta,true);
	Check(Recorded.ApplyCellPatch(Redo) && Encode(Recorded)==Saved);
	Check(Fill(Recorded,SingleCell({0,0,0}),{Stone,0}));
	const auto Diverged=Encode(Recorded);
	Reject([&]{ (void)ReplayWrites(Recorded,*Delta,false); });
	Check(Encode(Recorded)==Diverged);
	std::cout << "[BlockGrid:FieldTest] Storage, admission, codec and oracle passed\n";
} catch (const std::exception& Error) { std::cerr<<Error.what()<<'\n'; return 1; }
