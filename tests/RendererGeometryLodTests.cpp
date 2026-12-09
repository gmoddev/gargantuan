#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/RenderGeometrySelection.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
	};
}
using namespace gargantuan;
namespace {
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	RenderFrameState Frame(float Distance=16, unsigned Size=256, float Fov=90, bool Enabled=true) {
		RenderFrameState Result{.ViewportWidth=Size,.ViewportHeight=Size};
		Result.MeshLodEnabled=Enabled;
		auto &Camera=Result.Camera;
		Camera.Position={0,0,Distance}; Camera.LookDirection={0,0,-1};
		Camera.RightDirection={1,0,0}; Camera.UpDirection={0,1,0};
		Camera.VerticalFieldOfView=Fov; Camera.FarPlane=256;
		Camera.ViewMatrix=glm::lookAtRH(Camera.Position,glm::vec3(0),Camera.UpDirection);
		Camera.ProjectionMatrix=glm::perspectiveRH_ZO(glm::radians(Fov),1.f,Camera.NearPlane,Camera.FarPlane);
		Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
		Result.Environment.AmbientColor=glm::vec3(.7f); Result.Environment.SunIntensity=0;
		return Result;
	}
	void ProjectionControls() {
		const RenderBounds Bounds{{-1,-1,-.1f},{1,1,.1f}};
		const auto Camera=Frame(10,720,60).Camera;
		const auto Matrix=Camera.ViewProjectionMatrix;
		const auto Base=EstimateRenderGeometryErrorPixels(Bounds,Matrix,720,720,.01f);
		const auto Double=EstimateRenderGeometryErrorPixels(Bounds,Matrix,1440,1440,.01f);
		Require(Base && Double && std::abs(*Double-2**Base)<1e-10,"resize did not scale the projected error");
		const auto Narrow=EstimateRenderGeometryErrorPixels(Bounds,Frame(10,720,30).Camera.ViewProjectionMatrix,720,720,.01f);
		Require(Narrow && *Narrow>2**Base,"narrower FOV did not increase error");
		const auto VerifyEnvelope=[&](const glm::mat4 &Model) {
			const auto Transform=Matrix*Model;
			const auto Estimate=EstimateRenderGeometryErrorPixels(Bounds,Transform,720,720,.01f);
			Require(bool(Estimate),"valid transformed error was denied");
			const auto Project=[&](glm::dvec3 Position) {
				const auto Clip=glm::dmat4(Transform)*glm::dvec4(Position,1);
				return glm::dvec2(Clip)/Clip.w*360.0;
			};
			for (int Corner=0;Corner<8;++Corner) for (int Direction=0;Direction<64;++Direction) {
				const glm::dvec3 Position(Corner&1?Bounds.Maximum.x:Bounds.Minimum.x,
					Corner&2?Bounds.Maximum.y:Bounds.Minimum.y,Corner&4?Bounds.Maximum.z:Bounds.Minimum.z);
				const auto Offset=glm::normalize(glm::dvec3(std::sin(Direction+1.),std::cos(Direction*1.7+1),std::sin(Direction*.7+2)))*double(.01f);
				Require(glm::length(Project(Position+Offset)-Project(Position))<=*Estimate+1e-6,
					"projected sample escaped the homogeneous error envelope");
			}
		};
		VerifyEnvelope(glm::mat4(1));
		VerifyEnvelope(glm::scale(glm::mat4(1),glm::vec3(-4,1,2)));
		auto Shear=glm::mat4(1); Shear[1][0]=3; VerifyEnvelope(Shear);
		Require(!EstimateRenderGeometryErrorPixels(Bounds,Frame(.1f).Camera.ViewProjectionMatrix,256,256,.01f),"near-plane crossing admitted");
		Require(!EstimateRenderGeometryErrorPixels(Bounds,Frame(.3f).Camera.ViewProjectionMatrix,256,256,.3f),"error envelope crossed near plane");
		auto Invalid=Matrix; Invalid[0][0]=std::numeric_limits<float>::quiet_NaN();
		Require(!EstimateRenderGeometryErrorPixels(Bounds,Invalid,256,256,.01f),"nonfinite view admitted");
		RenderProjectedObject Object; Object.Item.Object={19,1}; Object.Mesh=RenderMeshIdentity{20,1};
		auto Levels=std::make_shared<std::vector<RenderGeometryVariant>>();
		Levels->push_back({{21,1},1,1,nullptr,10,8,1,1,.01f,true}); Object.GeometryVariants=Levels;
		RenderGeometrySelectionState State;
		const auto Ready=[](const auto &) {return true;};
		Require(!SelectRenderGeometryVariant(Object,1,16,true,Ready,State),"legacy distance call accepted projected mode");
		const auto Error=[](const auto &,bool) {return true;};
		Require(!SelectRenderGeometryVariant(Object,1,16,true,[](const auto &){return false;},State,Error),"unready choice admitted");
		Require(!SelectRenderGeometryVariant(Object,1,9,true,Ready,State,Error),"unready choice granted retained hysteresis");
		Require(SelectRenderGeometryVariant(Object,1,16,true,Ready,State,Error),"ready choice denied");
		Require(SelectRenderGeometryVariant(Object,1,9,true,Ready,State,Error),"valid hysteresis lost");
		Require(!SelectRenderGeometryVariant(Object,2,9,true,Ready,State,Error),"view lifetime inherited hysteresis");
		std::cout<<"[Render:GeometryLOD] projection envelopes, resize/FOV/shear/near-plane and readiness hysteresis passed\n";
	}
	struct Fixture {
		RenderMeshCreate Fine,Coarse;
		RenderObjectCreate Object;
		Fixture() {
			auto Vertices=std::make_shared<std::vector<RenderVertex>>();
			auto Indices=std::make_shared<std::vector<std::uint32_t>>();
			constexpr unsigned Grid=32;
			for (unsigned Y=0;Y<=Grid;++Y) for (unsigned X=0;X<=Grid;++X)
				Vertices->push_back({.Position={float(X)/Grid*2-1,float(Y)/Grid*2-1,0},.Normal={0,0,1}});
			for (unsigned Y=0;Y<Grid;++Y) for (unsigned X=0;X<Grid;++X) {
				const auto A=Y*(Grid+1)+X,B=A+1,C=A+Grid+2,D=A+Grid+1;
				for (auto Index:{A,B,C,A,C,D}) Indices->push_back(Index);
			}
			const RenderBounds Bounds{{-1,-1,0},{1,1,0}};
			Fine={{901,1},1,1,Vertices,Indices,Bounds};
			auto Reduced=std::make_shared<std::vector<RenderVertex>>();
			for (auto Index:{0u,Grid,Grid*(Grid+1)+Grid,Grid*(Grid+1)}) Reduced->push_back(Vertices->at(Index));
			Coarse={{902,1},1,1,Reduced,std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2,0,2,3}),Bounds};
			Object.Item.Object={903,1}; Object.Item.CastShadow=false; Object.Mesh=Fine.Mesh;
			Object.Material.BaseColorFactor={.7f,.3f,.2f,1};
			Object.Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::vector<RenderPrimitiveMaterialState>{{0,std::uint32_t(Indices->size()),Object.Material}});
			auto Ranges=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
				std::vector<RenderPrimitiveMaterialState>{{0,6,Object.Material}});
			Object.GeometryVariants=std::make_shared<const std::vector<RenderGeometryVariant>>(
				std::vector<RenderGeometryVariant>{{Coarse.Mesh,1,1,Ranges,10,8,1,1,.02f,true}});
		}
		std::shared_ptr<RenderPublication> Packet() const {
			auto Result=std::make_shared<RenderPublication>(); Result->Id=1; Result->FullResync=true; Result->EnvironmentChanged=true;
			Result->Frame=Frame(); Result->MeshCreates={Fine,Coarse}; Result->Creates={Object}; return Result;
		}
	};
	void ClosureControls(const Fixture &Data) {
		RenderProjection Projection; (void)Projection.Apply(*Data.Packet());
		const auto Deny=[&](RenderPublication Input,const char *Message) {
			bool Denied=false; try {(void)Projection.Apply(Input);} catch (const std::invalid_argument &) {Denied=true;}
			Require(Denied && Projection.GetLastPublicationId()==1,Message);
		};
		RenderPublication Update; Update.Id=2; Update.BaseId=1; Update.Frame=Frame();
		Update.MeshVertexUpdates.push_back({Data.Fine.Mesh,2,0,Data.Fine.Vertices,Data.Fine.Bounds});
		Deny(Update,"stale fine witness did not reject atomically");
		auto Remove=Update; Remove.MeshVertexUpdates.clear(); Remove.MeshRemoves={{Data.Coarse.Mesh}};
		Deny(Remove,"retained alternate mesh removal admitted");
		auto Bad=*Data.Packet(); Bad.Id=2;
		auto Variants=std::make_shared<std::vector<RenderGeometryVariant>>(*Data.Object.GeometryVariants);
		Variants->front().FineVertexRevision=2; Bad.Creates.front().GeometryVariants=Variants;
		Deny(Bad,"wrong fine source revision admitted");
		Bad=*Data.Packet(); Bad.Id=2; Bad.MeshCreates[1].Bounds.Maximum.x=2;
		Deny(Bad,"coarse geometry outside fine culling bounds admitted");
		Bad=*Data.Packet();Bad.Id=2;
		Bad.MeshCreates[1].Mesh={Data.Fine.Mesh.Slot,1,RenderMeshDomain::PreparedMesh0};
		auto Typed=std::make_shared<std::vector<RenderGeometryVariant>>(*Data.Object.GeometryVariants);Typed->front().Mesh=Bad.MeshCreates[1].Mesh;
		Bad.Creates.front().GeometryVariants=Typed;
		{RenderProjection Positive;(void)Positive.Apply(Bad);Require(Positive.GetLastPublicationId()==2,"typed same-slot source closure denied");}
		Bad.Creates.front().Mesh=Bad.MeshCreates[1].Mesh;Bad.Creates.front().GeometryVariants.reset();Bad.Creates.front().Primitives=Typed->front().Primitives;
		Deny(Bad,"typed optional domain became canonical fine authority");
		Bad=*Data.Packet();Bad.Id=2;Bad.MeshCreates[1].Mesh={Data.Fine.Mesh.Slot+1,1,RenderMeshDomain::PreparedMesh0};
		Typed=std::make_shared<std::vector<RenderGeometryVariant>>(*Data.Object.GeometryVariants);Typed->front().Mesh=Bad.MeshCreates[1].Mesh;Bad.Creates.front().GeometryVariants=Typed;
		Deny(Bad,"typed optional domain accepted unrelated fine slot");
		for (int Mode=0;Mode<3;++Mode) {
			Bad=*Data.Packet();Bad.Id=2;
			Bad.MeshCreates[1].Indices=std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{0,1,2,0,2,3,0,1,2,0,2,3});
			std::vector<RenderPrimitiveMaterialState> Ranges;
			if (Mode==0) Ranges={{3,9,Data.Object.Material}};
			if (Mode==1) Ranges={{0,3,Data.Object.Material},{6,6,Data.Object.Material}};
			if (Mode==2) Ranges={{0,9,Data.Object.Material}};
			auto Variants=std::make_shared<std::vector<RenderGeometryVariant>>(*Data.Object.GeometryVariants);
			Variants->front().Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(Ranges);Bad.Creates.front().GeometryVariants=Variants;
			Deny(Bad,"projected optional primitive partition has a hole");
			Variants->front().UsesProjectedError=false;Variants->front().FineTopologyRevision=0;Variants->front().FineVertexRevision=0;
			{RenderProjection Legacy;(void)Legacy.Apply(Bad);}
			Variants->front().UsesProjectedError=true;Variants->front().FineTopologyRevision=1;Variants->front().FineVertexRevision=1;
			Variants->front().Primitives.reset();{RenderProjection Implicit;(void)Implicit.Apply(Bad);}
			Variants->front().Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(std::vector<RenderPrimitiveMaterialState>{{0,6,Data.Object.Material},{6,6,Data.Object.Material}});
			{RenderProjection Partition;(void)Partition.Apply(Bad);}
		}
		for (int Mode=0;Mode<3;++Mode) {
			RenderViewportScene Scene;Scene.Width=256;Scene.Height=256;Scene.Camera=Frame().Camera;Scene.Objects.push_back({Data.Object,{}});
			const RenderMeshIdentity Prepared{Data.Fine.Mesh.Slot,1,RenderMeshDomain::PreparedMesh0};
			if (!Mode) Scene.Objects.front().Visual.Mesh=Prepared;
			else {Scene.Objects.front().Pose=RenderAnimationPoseUpdate{};
				if (Mode==1) Scene.Objects.front().Pose->SourceMesh=Prepared;else Scene.Objects.front().Pose->PosedMesh=Prepared;}
			bool Denied=false;try{Projection.ApplyViewportScene(Scene,Projection);}catch(const std::invalid_argument &){Denied=true;}
			Require(Denied && Projection.GetLastPublicationId()==1 && Projection.GetObjects().size()==1,"direct viewport optional promotion was not denied before retirement");
		}
		auto Clear=Data.Object; Clear.GeometryVariants.reset();
		Update.Updates.push_back({Clear.Item.Object,RenderUpdateDomain::Geometry,Clear.Item,Clear.Mesh,Clear.Material,true,Clear.Primitives,nullptr});
		(void)Projection.Apply(Update);
		Require(Projection.GetLastPublicationId()==2,"removing optional binding did not permit fine update");
		std::cout<<"[Render:GeometryLOD] fine/coarse currentness, bounds, atomic denial and fine-update fallback passed\n";
	}
	void Write(const std::filesystem::path &File,const EditorViewportFrame &Image) {
		std::ofstream Stream(File,std::ios::binary); Stream<<"P6\n"<<Image.Width<<' '<<Image.Height<<"\n255\n";
		Stream.write(reinterpret_cast<const char *>(Image.RgbPixels.data()),Image.RgbPixels.size());
		Require(bool(Stream),"capture write failed");
	}
	void NativeControls(const Fixture &Data,const std::filesystem::path &Output) {
		Require(SDL_InitSubSystem(SDL_INIT_VIDEO),"SDL video initialization failed");
		struct Guard {~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} Video;
		EditorViewportRenderer Candidate(256,256),Reference(256,256);
		std::cout<<"[Render:GeometryLOD] adapter="<<Candidate.GetGpuAdapter()<<" backend="<<Candidate.GetGpuBackend()<<'\n';
		RenderPublicationId Sequence=0;
		const auto Compare=[&](const char *Name,float Distance,bool Enabled,float Fov,unsigned Size,bool Selected,bool Depth=false,bool Nonaffine=false) {
			Candidate.Resize(Size,Size); Reference.Resize(Size,Size);
			auto Input=Data.Packet(); Input->Id=++Sequence; Input->Frame=Frame(Distance,Size,Fov,Enabled);
			Input->Frame.Environment.Occlusion.Enabled=Depth;
			if (Nonaffine) {Input->Creates.front().Item.ModelMatrix[0][3]=.1f;
				Input->Creates.front().Item.InverseModelMatrix=glm::inverse(Input->Creates.front().Item.ModelMatrix);}
			auto Control=std::make_shared<RenderPublication>(*Input); Control->Creates.front().GeometryVariants.reset();
			const auto Before=EditorViewportRendererTestAccess::Metrics(Candidate);
			const auto Actual=Candidate.Capture(Input),Expected=Reference.Capture(Control);
			const auto After=EditorViewportRendererTestAccess::Metrics(Candidate);
			Require(Actual.RgbPixels==Expected.RgbPixels,"planar LOD changed native pixels");
			const auto Triangles=After.CameraIndexedTriangles-Before.CameraIndexedTriangles;
			const auto DepthTriangles=After.DepthIndexedTriangles-Before.DepthIndexedTriangles;
			Require(Triangles==(Selected?2u:Data.Fine.GetIndexCount()/3),"actual camera command triangle count did not follow selected LOD");
			Require((After.GeometryVariantIndexedTriangles>Before.GeometryVariantIndexedTriangles)==Selected,"selected command witness missing");
			Require(DepthTriangles==(Depth?Triangles:0),"depth and camera selected different geometry");
			if (!Output.empty()) {Write(Output/(std::string(Name)+"-candidate.ppm"),Actual);Write(Output/(std::string(Name)+"-fine.ppm"),Expected);}
			std::cout<<"[Render:GeometryLOD] "<<Name<<" pixels=exact cameraTriangles="<<Triangles<<" depthTriangles="<<DepthTriangles<<'\n';
		};
		Compare("near",4,true,90,256,false);
		Compare("far",16,true,90,256,true);
		Compare("return-near",4,true,90,256,false);
		Compare("off-far",16,false,90,256,false);
		Compare("narrow-fov",16,true,10,256,false);
		Compare("resize-large",16,true,90,2048,false);
		Compare("resize-return",16,true,90,256,true);
		Compare("depth-far",16,true,90,256,true,true);
		Compare("nonaffine-fallback",16,true,90,256,false,true,true);
	}
	void MixedCapacityControls(const Fixture &Data) {
		Require(SDL_InitSubSystem(SDL_INIT_VIDEO),"SDL initialization failed");struct Guard{~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} Video;
		EditorViewportRenderer Candidate(64,64,true,true),Reference(64,64);
		auto Input=Data.Packet();Input->Frame=Frame(16,64);Input->Frame.BoundedVisualPreparation=true;Input->Creates.clear();
		constexpr unsigned Ordinary=4092,GridCount=8;
		for(unsigned I=0;I<Ordinary;++I){auto Object=Data.Object;Object.Item.Object={1000+I,1};Input->Creates.push_back(std::move(Object));}
		auto Draws=std::make_shared<RenderTerrainDraws>();
		for(unsigned I=0;I<GridCount;++I){
			auto GridFine=Data.Fine,GridCoarse=Data.Coarse;GridFine.Mesh={910+I*2,1,RenderMeshDomain::BlockGrid};GridCoarse.Mesh={911+I*2,1,RenderMeshDomain::BlockGrid};
			Input->MeshCreates.push_back(GridFine);Input->MeshCreates.push_back(GridCoarse);
			auto Object=Data.Object;Object.Item.Object={6000,1};Object.Mesh=GridFine.Mesh;
			auto Variant=Data.Object.GeometryVariants->front();Variant.Mesh=GridCoarse.Mesh;Variant.UsesProjectedError=false;Variant.FineTopologyRevision=0;Variant.FineVertexRevision=0;
			Object.GeometryVariants=std::make_shared<const std::vector<RenderGeometryVariant>>(std::vector<RenderGeometryVariant>{Variant});Draws->push_back(std::move(Object));}
		Input->BlockGridDraws=Draws;
		for(unsigned Round=0;Round<2;++Round){
			if(Round){Input=std::make_shared<RenderPublication>();Input->Id=2;Input->BaseId=1;Input->Frame=Frame(16,64);Input->Frame.BoundedVisualPreparation=true;}
			auto Control=std::make_shared<RenderPublication>(*Input);if(!Round){for(auto &Object:Control->Creates) Object.GeometryVariants.reset();
				auto FineDraws=std::make_shared<RenderTerrainDraws>(*Draws);for(auto &Object:*FineDraws) Object.GeometryVariants.reset();Control->BlockGridDraws=FineDraws;}
			const auto Before=EditorViewportRendererTestAccess::Metrics(Candidate);const auto Actual=Candidate.Capture(Input),Expected=Reference.Capture(Control);
			const auto After=EditorViewportRendererTestAccess::Metrics(Candidate);
			Require(Actual.RgbPixels==Expected.RgbPixels,"mixed selection storage/capacity changed exact planar pixels");
			Require(After.CameraIndexedTriangles-Before.CameraIndexedTriangles==4096*2+4*(Data.Fine.GetIndexCount()/3),"shared 4096 limit did not preserve remaining fine draws");
			Require(After.InstancedObjects==Before.InstancedObjects,"variant object entered cold/warm ordinary instancing");
		}
		std::cout<<"[Render:GeometryLOD] mixed 4092 ordinary+8 BlockGrid, shared4096 storage, fine overflow and cold/warm instancing exclusion passed\n";
	}
}
int main(int Argc,char **Argv) {
	try {
		bool CpuOnly=false; std::filesystem::path Output;
		for (int I=1;I<Argc;++I) {const std::string Argument=Argv[I];
			if (Argument=="--cpu-only") CpuOnly=true;
			else if (Argument.starts_with("--output=")) Output=Argument.substr(9);
			else throw std::invalid_argument("unknown geometry LOD test argument");}
		if (!Output.empty()) std::filesystem::create_directories(Output);
		ProjectionControls(); Fixture Data; ClosureControls(Data);
		if (!CpuOnly) {NativeControls(Data,Output);MixedCapacityControls(Data);}
		return 0;
	} catch (const std::exception &Error) {std::cerr<<"[Render:GeometryLOD] "<<Error.what()<<'\n';return 1;}
}
