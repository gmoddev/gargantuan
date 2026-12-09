#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/PrimitiveMeshes.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace gargantuan;
namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static SDLRendererMetrics Metrics(const EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
	};
}
namespace {
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	void CheckPlanarWitnessCounterexample() {
		// Two shallow parallel surfaces can fit a four-corner ramp exactly.
		// This scalar counterexample establishes why external slope witnesses
		// are required; native mask/geometry controls test actual GPU behavior.
		const auto Depth=[](double Distance) { return 1000.0/999.9-100.0/(999.9*Distance); };
		const auto Near=Depth(10), Far=Depth(10.08);
		const auto CrossResidual=std::abs(Near+Far-Far-Near);
		const auto SlopeResidual=std::abs(Near+Far-2*Near);
		Require(CrossResidual<2e-7 && .08<.16,"Shallow depth-step counterexample no longer exercises a false planar ramp");
		Require(SlopeResidual>2e-7,"External slope witness failed to reject a shallow disconnected depth step");
		std::cout << "[Renderer:ContactPlaneWitness] shallowStepCrossResidual=" << CrossResidual
			<< " externalSlopeResidual=" << SlopeResidual << " scalarCounterexample=true\n";
	}
	void WriteFrame(const std::filesystem::path &Path, const EditorViewportFrame &Frame) {
		std::ofstream Stream(Path, std::ios::binary);
		Stream << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
		Stream.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
		Require(bool(Stream), "Could not write occlusion evidence image");
	}

	// Geometric oracle: intersect the floor's sunlight ray with an inset caster
	// box. It does not reproduce screen-depth sampling or the shader hit test.
	bool SunHitsBox(glm::vec3 Origin, glm::vec3 Direction, glm::vec3 Minimum,
		glm::vec3 Maximum, float Length) {
		float Enter = 0, Exit = Length;
		for (unsigned Axis = 0; Axis < 3; ++Axis) {
			if (std::abs(Direction[Axis]) < 1e-6f) {
				if (Origin[Axis] < Minimum[Axis] || Origin[Axis] > Maximum[Axis]) return false;
				continue;
			}
			const auto A = (Minimum[Axis] - Origin[Axis]) / Direction[Axis];
			const auto B = (Maximum[Axis] - Origin[Axis]) / Direction[Axis];
			Enter = std::max(Enter, std::min(A, B));
			Exit = std::min(Exit, std::max(A, B));
		}
		return Exit > Enter && Exit > 0;
	}

	// Convex native Gallery wedge, expressed as box halfspaces plus its slant.
	// This oracle intersects world geometry; it never samples projected depth.
	bool SunHitsGalleryWedge(glm::vec3 Origin, glm::vec3 Direction, float Length, float Inset = 0) {
		const glm::vec3 Minimum(-.525f+Inset,.05f+Inset,-.525f+Inset);
		const glm::vec3 Maximum(.525f-Inset,1.35f-Inset,.525f-Inset);
		float Enter=0, Exit=Length;
		for (unsigned Axis=0;Axis<3;++Axis) {
			if (std::abs(Direction[Axis])<1e-6f) {
				if (Origin[Axis]<Minimum[Axis] || Origin[Axis]>Maximum[Axis]) return false;
				continue;
			}
			const auto A=(Minimum[Axis]-Origin[Axis])/Direction[Axis];
			const auto B=(Maximum[Axis]-Origin[Axis])/Direction[Axis];
			Enter=std::max(Enter,std::min(A,B)); Exit=std::min(Exit,std::max(A,B));
		}
		const glm::vec3 Normal(0,1,1.3f/1.05f);
		const auto Plane=.7f-Inset*glm::length(Normal)-glm::dot(Normal,Origin);
		const auto Denominator=glm::dot(Normal,Direction);
		if (std::abs(Denominator)<1e-6f) {
			if (Plane<0) return false;
		} else if (Denominator<0) Enter=std::max(Enter,Plane/Denominator);
		else Exit=std::min(Exit,Plane/Denominator);
		return Exit>Enter && Exit>0;
	}

	void CheckGalleryContactGeometry(const std::filesystem::path &Output) {
		auto Game=std::make_shared<DataModel>();
		auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		const std::array<glm::vec3,4> Centers{{{0,-.45f,0},{-1.5f,.7f,0},{0,.7f,0},{1.5f,.7f,0}}};
		const std::array<glm::vec3,4> Sizes{{{4.5f,.9f,2.4f},{1.05f,1.3f,1.05f},{1.05f,1.3f,1.05f},{1.05f,1.3f,1.05f}}};
		for(unsigned Index=0;Index<Centers.size();++Index) {
			auto Value=std::make_shared<Part>();
			Value->SetAnchored(true); Value->SetSize(Sizes[Index]); Value->SetCFrame(CFrame(Centers[Index]));
			if(Index==2) Value->SetShape(Enums::PartType::Wedge);
			Value->SetColor(Color3(.65f,.65f,.65f)); Value->SetParent(World);
		}
		// Exact creator geometry/camera translated by (-5.3,.95,3.4), with the
		// actual ClockTime 13.6 sun. The neighboring left box legitimately casts
		// the small shadow on the lower-left wedge face; it must be retained.
		constexpr unsigned Width=1024, Height=640;
		const auto Light=glm::normalize(glm::vec3(-.40673664f,.91354546f,0));
		RenderPublisher Publisher;
		RenderPublicationId Sequence=0;
		EditorViewportRenderer Renderer(Width,Height);
		const auto Packet=[&](float Offset,bool Contacts) {
			Publisher.RequestFullResync();
			const auto Camera=MakeLookAtRenderCameraInput({1.6f+Offset,2.25f,3.7f},{Offset,.55f,0},{0,1,0},44);
			auto Value=std::make_shared<RenderPublication>(*Publisher.Publish(*World,Camera,Width,Height));
			Value->Id=++Sequence; Value->BaseId=0; Value->FullResync=true;
			auto &Environment=Value->Frame.Environment;
			Environment.AmbientColor={0,0,0}; Environment.SunDirection=Light; Environment.SunIntensity=1;
			Environment.DirectionalShadows={.CascadeCount=1,.Resolution=512,.Distance=1};
			Environment.Occlusion={.Enabled=false,.Radius=1.8f,.Strength=.85f,.Bias=.03f,
				.ContactShadowsEnabled=Contacts,.ContactShadowDistance=2,.ContactShadowStrength=1};
			return Value;
		};
		std::ofstream Evidence;
		if(!Output.empty()) {
			Evidence.open(Output/"contact-gallery-geometry.csv");
			Evidence << "Samples,CameraOffset,ExpectedFloor,CoveredFloor,OpenFloor,FalseFloor,ExpectedNeighborShadow,CoveredNeighborShadow,ExpectedGrazingStrip,CoveredGrazingStrip\n";
		}
		for(const unsigned Samples:{4u,8u,16u}) {
			RenderEffectsQuality Quality;
			Quality.ContactShadowSamples=Samples; Quality.ContactShadowResolutionDivisor=Samples==16?1:2;
			Renderer.SetEffectsQuality(Quality);
			for(const float Offset:{0.0f,.0175f,.035f,.50f,.65f}) {
				const auto ClearInput=Packet(Offset,false);
				const auto Clear=Renderer.Capture(ClearInput);
				const auto Shadow=Renderer.Capture(Packet(Offset,true));
				const auto Eye=ClearInput->Frame.Camera.Position;
				const auto Inverse=glm::inverse(ClearInput->Frame.Camera.ViewProjectionMatrix);
				std::size_t Expected=0,Covered=0,Open=0,FalseHits=0,NeighborExpected=0,NeighborCovered=0;
				std::size_t StripExpected=0,StripCovered=0;
				for(unsigned Y=0;Y<Height;++Y) for(unsigned X=0;X<Width;++X) {
					const auto Far=Inverse*glm::vec4(2*(X+.5f)/Width-1,1-2*(Y+.5f)/Height,1,1);
					const auto Ray=glm::normalize(glm::vec3(Far)/Far.w-Eye);
					const auto Pixel=(Y*Width+X)*3;
					int Darkening=0;
					for(unsigned Channel=0;Channel<3;++Channel)
						Darkening+=int(Clear.RgbPixels[Pixel+Channel])-int(Shadow.RgbPixels[Pixel+Channel]);
					if(Ray.y<-.001f) {
						const auto Distance=-Eye.y/Ray.y;
						const auto Position=Eye+Ray*Distance;
						const bool Visible=Position.x>.525f && Position.x<.97f && std::abs(Position.z)<.5f &&
							!SunHitsGalleryWedge(Eye,Ray,Distance-.001f) &&
							!SunHitsBox(Eye,Ray,{.975f,.05f,-.525f},{2.025f,1.35f,.525f},Distance-.001f);
						if(Visible) {
							const auto Origin=Position+glm::vec3(0,.03f,0);
							if(SunHitsGalleryWedge(Origin,Light,2,.015f)) { ++Expected; Covered+=Darkening>6; }
							else if(!SunHitsGalleryWedge(Origin,Light,2,-.03f)) { ++Open; FalseHits+=Darkening>6; }
						}
						if(Position.x>2.06f && Position.x<2.20f && std::abs(Position.z)<.48f &&
							!SunHitsBox(Eye,Ray,{.975f,.05f,-.525f},{2.025f,1.35f,.525f},Distance-.001f) &&
							SunHitsBox(Position+glm::vec3(0,.03f,0),Light,{.99f,.065f,-.51f},{2.01f,1.335f,.51f},2)) {
							++StripExpected; StripCovered+=Darkening>6;
						}
					}
					const glm::vec3 Normal(0,1,1.3f/1.05f);
					const auto Denominator=glm::dot(Normal,Ray);
					if(Denominator<-.001f) {
						const auto Distance=(.7f-glm::dot(Normal,Eye))/Denominator;
						const auto Position=Eye+Ray*Distance;
						if(Distance>0 && std::abs(Position.x)<.51f && std::abs(Position.z)<.51f &&
							SunHitsBox(Position+glm::normalize(Normal)*.03f,Light,{-2.01f,.065f,-.51f},{-.99f,1.335f,.51f},2)) {
							++NeighborExpected; NeighborCovered+=Darkening>6;
						}
					}
				}
				std::cout << "[Renderer:ContactGallery] samples=" << Samples << " cameraOffset=" << Offset
					<< " covered=" << Covered << '/' << Expected << " openFalseHits=" << FalseHits << '/' << Open
					<< " neighborShadow=" << NeighborCovered << '/' << NeighborExpected
					<< " grazingStrip=" << StripCovered << '/' << StripExpected << '\n';
				if(!Output.empty()) {
					const auto Suffix=std::to_string(Samples)+"-"+std::to_string(Offset);
					WriteFrame(Output/("contact-gallery-off-"+Suffix+".ppm"),Clear);
					WriteFrame(Output/("contact-gallery-on-"+Suffix+".ppm"),Shadow);
					Evidence << Samples << ',' << Offset << ',' << Expected << ',' << Covered << ',' << Open << ',' << FalseHits
						<< ',' << NeighborExpected << ',' << NeighborCovered << ',' << StripExpected << ',' << StripCovered << '\n'; Evidence.flush();
				}
				Require(Expected>100 && Open>100 && NeighborExpected>20,"Gallery contact oracle selected insufficient geometry");
				Require(Samples==4 ? Covered*3>=Expected*2 : Covered*4>=Expected*3,"Gallery contact shadow has excessive geometric gaps");
				Require(FalseHits*100<=Open,"Gallery contact trace extruded visible fingers beyond the caster shadow");
				Require(NeighborCovered*2>=NeighborExpected,"Gallery contact trace removed the physically valid neighboring-box shadow");
				if(Offset>=.5f) {
					Require(StripExpected>100,"Gallery grazing-strip oracle selected insufficient visible geometry");
					Require(Samples==4 ? StripCovered*3>=StripExpected*2 : StripCovered*100>=StripExpected*95,
						"Gallery grazing strip has excessive holes in its geometric shadow");
				}
				Require(Renderer.Capture(Packet(Offset,true)).RgbPixels==Shadow.RgbPixels,"Held Gallery contacts changed without motion");
				Require(Renderer.Capture(Packet(Offset,false)).RgbPixels==Clear.RgbPixels,"Gallery contacts Off failed exact restoration");
			}
		}
		Game->Destroy();
	}

	void CheckSlantedContactReceiver(const std::filesystem::path &Output) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Floor = std::make_shared<Part>();
		Floor->SetAnchored(true); Floor->SetCastShadow(false); Floor->SetSize({8,1,8});
		Floor->SetCFrame(CFrame(glm::vec3(0,-.5f,0))); Floor->SetParent(World);
		auto Receiver = std::make_shared<Part>();
		Receiver->SetAnchored(true); Receiver->SetShape(Enums::PartType::Wedge);
		Receiver->SetSize({1.05f,1.3f,1.05f}); Receiver->SetCFrame(CFrame(glm::vec3(0,.65f,0)));
		Receiver->SetColor(Color3(.65f,.65f,.65f)); Receiver->SetParent(World);
		constexpr unsigned Width = 512, Height = 320;
		const auto Light = glm::normalize(glm::vec3(.25f,1,-.6f));
		RenderPublisher Publisher;
		RenderPublicationId Sequence = 0;
		EditorViewportRenderer Renderer(Width,Height), Independent(Width,Height);
		const auto Packet = [&](float Offset, bool Contacts) {
			Publisher.RequestFullResync();
			const auto Camera = MakeLookAtRenderCameraInput({1.6f+Offset,2.2f,3.7f},{Offset,.5f,0},{0,1,0},44);
			auto Value = std::make_shared<RenderPublication>(*Publisher.Publish(*World,Camera,Width,Height));
			Value->Id=++Sequence; Value->BaseId=0; Value->FullResync=true;
			auto &Environment=Value->Frame.Environment;
			Environment.AmbientColor={0,0,0}; Environment.SunDirection=Light; Environment.SunIntensity=1;
			Environment.DirectionalShadows={.CascadeCount=1,.Resolution=512,.Distance=1};
			Environment.Occlusion={.Enabled=false,.Radius=3,.Strength=1,.Bias=.03f,
				.ContactShadowsEnabled=Contacts,.ContactShadowDistance=2,.ContactShadowStrength=1};
			return Value;
		};
		std::ofstream Evidence;
		if (!Output.empty()) {
			Evidence.open(Output / "contact-slanted-receiver.csv");
			Evidence << "Samples,CameraOffset,ReceiverPixels,FalseDarkenedPixels,MaximumRgbDarkening,OcclusionPasses,TargetBytes\n";
		}
		for (const unsigned Samples : {4u,8u,16u}) {
			RenderEffectsQuality Quality;
			Quality.ContactShadowSamples=Samples; Quality.ContactShadowResolutionDivisor=Samples==16?1:2;
			Renderer.SetEffectsQuality(Quality); Independent.SetEffectsQuality(Quality);
			for (const float Offset : {0.0f,.0175f,.035f}) {
				const auto ClearInput=Packet(Offset,false);
				const auto Clear=Renderer.Capture(ClearInput);
				const auto ShadowInput=Packet(Offset,true);
				const auto Shadow=Renderer.Capture(ShadowInput);
				const auto Inverse=glm::inverse(ClearInput->Frame.Camera.ViewProjectionMatrix);
				const auto Eye=ClearInput->Frame.Camera.Position;
				const glm::vec3 PlaneNormal(0,1,1.3f/1.05f);
				std::size_t Selected=0, FalseHits=0;
				int MaximumDarkening=0;
				for (unsigned Y=0;Y<Height;++Y) for(unsigned X=0;X<Width;++X) {
					const auto Far=Inverse*glm::vec4(2*(X+.5f)/Width-1,1-2*(Y+.5f)/Height,1,1);
					const auto Ray=glm::normalize(glm::vec3(Far)/Far.w-Eye);
					const auto Denominator=glm::dot(PlaneNormal,Ray);
					if (Denominator>=-1e-5f) continue;
					const auto Distance=(.65f-glm::dot(PlaneNormal,Eye))/Denominator;
					const auto Position=Eye+Distance*Ray;
					// Analytic top plane of the native wedge, inset .015 world units
					// to avoid raster silhouette ties. A sun ray leaving this convex
					// plane cannot hit the wedge itself or the noncasting floor.
					if (Distance<=0 || std::abs(Position.x)>.51f || std::abs(Position.z)>.51f) continue;
					const auto Pixel=(Y*Width+X)*3;
					int Darkening=0;
					for(unsigned Channel=0;Channel<3;++Channel)
						Darkening+=int(Clear.RgbPixels[Pixel+Channel])-int(Shadow.RgbPixels[Pixel+Channel]);
					++Selected; FalseHits+=Darkening>6; MaximumDarkening=std::max(MaximumDarkening,Darkening);
				}
				const auto Metrics=EditorViewportRendererTestAccess::Metrics(Renderer);
				std::cout << "[Renderer:ContactSlantedReceiver] samples=" << Samples << " cameraOffset=" << Offset
					<< " falseDarkened=" << FalseHits << '/' << Selected << " maximumRgbDarkening=" << MaximumDarkening << '\n';
				if (!Output.empty()) {
					const auto Suffix=std::to_string(Samples)+"-"+std::to_string(Offset);
					WriteFrame(Output/("contact-slanted-off-"+Suffix+".ppm"),Clear);
					WriteFrame(Output/("contact-slanted-on-"+Suffix+".ppm"),Shadow);
					Evidence << Samples << ',' << Offset << ',' << Selected << ',' << FalseHits << ',' << MaximumDarkening
						<< ',' << Metrics.OcclusionPasses << ',' << Metrics.OcclusionTargetBytes << '\n';
					Evidence.flush();
				}
				Require(Selected>1000,"Slanted receiver oracle selected insufficient geometry");
				Require(FalseHits*100<=Selected,"Contact shadows invented a visible patch on a convex sunlit slanted receiver");
				Require(Independent.Capture(ShadowInput).RgbPixels==Shadow.RgbPixels,
					"Slanted contact receiver inherited another camera's visibility");
				Require(Renderer.Capture(Packet(Offset,true)).RgbPixels==Shadow.RgbPixels,"Held slanted contacts changed without motion");
				Require(Renderer.Capture(Packet(Offset,false)).RgbPixels==Clear.RgbPixels,"Disabling slanted contacts did not restore exact light");
			}
		}
		Game->Destroy();
	}

	void CheckContactRefinement(const std::filesystem::path &Output) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Floor = std::make_shared<Part>();
		Floor->SetAnchored(true); Floor->SetSize({64,1,64});
		Floor->SetCFrame(CFrame(glm::vec3(0,-.5f,0))); Floor->SetColor(Color3(.7f,.7f,.7f)); Floor->SetParent(World);
		auto Caster = std::make_shared<Part>();
		Caster->SetAnchored(true); Caster->SetSize({1.8f,1.5f,.12f});
		Caster->SetCFrame(CFrame(glm::vec3(0,.75f,0))); Caster->SetColor(Color3(.4f,.4f,.4f)); Caster->SetParent(World);
		constexpr unsigned Width = 256, Height = 192;
		const auto Light = glm::normalize(glm::vec3(.25f,1,-.8f));
		RenderPublisher Publisher;
		RenderPublicationId Sequence = 0;
		EditorViewportRenderer Renderer(Width,Height), Independent(Width,Height);
		const auto Packet = [&](float Offset, bool Contacts, bool Ao, bool PlaneOnly) {
			const auto Camera = MakeLookAtRenderCameraInput({2+Offset,3.5f,6},{Offset,.35f,0},{0,1,0},50);
			auto Value = std::make_shared<RenderPublication>(*Publisher.Publish(*World, Camera, Width, Height));
			// Full resync lets a fresh renderer supply the same independent oracle.
			Publisher.RequestFullResync();
			Value->Id = ++Sequence; Value->BaseId = 0; Value->FullResync = true;
			auto &Environment = Value->Frame.Environment;
			Environment.AmbientColor = Ao ? glm::vec3(.6f) : glm::vec3(0);
			Environment.SunDirection = Light; Environment.SunIntensity = Ao ? 0 : 1;
			Environment.DirectionalShadows = {.CascadeCount=1,.Resolution=512,.Distance=1};
			Environment.Occlusion = {.Enabled=Ao,.Radius=3,.Strength=1,.Bias=.03f,
				.ContactShadowsEnabled=Contacts,.ContactShadowDistance=2,.ContactShadowStrength=1};
			if (PlaneOnly) std::erase_if(Value->Creates, [&](const auto &Object) {
				return Object.Item.Object == Caster->GetObjectId();
			});
			return Value;
		};
		for (const unsigned Samples : {4u,8u,16u}) {
			RenderEffectsQuality Quality;
			Quality.ContactShadowSamples = Samples;
			Quality.ContactShadowResolutionDivisor = Samples == 16 ? 1 : 2;
			Renderer.SetEffectsQuality(Quality); Independent.SetEffectsQuality(Quality);
			for (const float Offset : {0.0f,.007f,.014f,.021f,.028f,.035f}) {
				const auto Input = Packet(Offset,false,false,false);
				const auto Clear = Renderer.Capture(Input);
				const auto ShadowInput = Packet(Offset,true,false,false);
				const auto Shadow = Renderer.Capture(ShadowInput);
				Require(Independent.Capture(ShadowInput).RgbPixels == Shadow.RgbPixels,
					"Contact motion inherited stale state from a previous camera");
				const auto Inverse = glm::inverse(Input->Frame.Camera.ViewProjectionMatrix);
				const auto Eye = Input->Frame.Camera.Position;
				std::size_t Expected = 0, Covered = 0, Open = 0, FalseHits = 0;
				for (unsigned Y = 0; Y < Height; ++Y) for (unsigned X = 0; X < Width; ++X) {
					const auto Clip = glm::vec4(2*(X+.5f)/Width-1,1-2*(Y+.5f)/Height,1,1);
					const auto Far = Inverse * Clip;
					const auto Ray = glm::normalize(glm::vec3(Far)/Far.w-Eye);
					if (Ray.y >= -.001f) continue;
					const auto Position = Eye + Ray * (-Eye.y/Ray.y);
					if (Position.z < .2f || Position.z > 1.0f || std::abs(Position.x) > 2.5f) continue;
					const auto Pixel = (Y*Width+X)*3;
					int Darkening = 0;
					for (unsigned Channel=0;Channel<3;++Channel)
						Darkening += int(Clear.RgbPixels[Pixel+Channel])-int(Shadow.RgbPixels[Pixel+Channel]);
					if (SunHitsBox(Position,Light,{-.86f,.04f,-.04f},{.86f,1.46f,.04f},1.8f)) {
						++Expected; Covered += Darkening > 6;
					} else if (std::abs(Position.x) > 1.8f) {
						++Open; FalseHits += Darkening > 6;
					}
				}
				std::cout << "[Renderer:ContactCoverage] samples=" << Samples << " cameraOffset=" << Offset
					<< " covered=" << Covered << '/' << Expected << " openFalseHits=" << FalseHits << '/' << Open << '\n';
				Require(Expected > 30 && Open > 30, "Contact coverage oracle did not select sufficient visible floor pixels");
				// Four samples intentionally retain a cheaper quality ceiling. The
				// independent CPU depth fixture covers 72% at four versus 100% at
				// eight/sixteen; sparse screen samples cannot guarantee every card.
				Require(Samples == 4 ? Covered * 3 >= Expected * 2 : Covered * 4 >= Expected * 3,
					"Contact trace leaves excessive gaps across a geometric thin-caster shadow");
				Require(FalseHits * 100 <= Open, "Contact intervals darkened an unrelated open floor");
				if (!Output.empty()) {
					const auto Suffix = std::to_string(Samples) + "-" + std::to_string(Offset);
					WriteFrame(Output / ("contact-refinement-off-"+Suffix+".ppm"), Clear);
					WriteFrame(Output / ("contact-refinement-on-"+Suffix+".ppm"), Shadow);
				}
			}
		}
		Renderer.SetEffectsQuality({});
		const auto Plane = Renderer.Capture(Packet(0,false,false,true));
		Require(Renderer.Capture(Packet(0,true,false,true)).RgbPixels == Plane.RgbPixels,
			"Contact intervals shadowed the receiver's own plane");
		const auto AmbientPlane = Renderer.Capture(Packet(0,false,true,true));
		const auto AoDisabled = [&] {
			auto Value = Packet(0,false,true,true); Value->Frame.Environment.Occlusion.Enabled = false; return Value;
		}();
		const auto AmbientClear = Renderer.Capture(AoDisabled);
		// Interior receiver pixels avoid the finite floor's real silhouette/edge.
		for (unsigned Y=Height/2;Y<Height-8;++Y) for(unsigned X=Width/4;X<3*Width/4;++X) {
			const auto Pixel=(Y*Width+X)*3;
			for(unsigned Channel=0;Channel<3;++Channel)
				Require(std::abs(int(AmbientPlane.RgbPixels[Pixel+Channel])-int(AmbientClear.RgbPixels[Pixel+Channel]))<=1,
					"Nearest AO depth reconstruction invented occlusion on a planar receiver");
		}
		Game->Destroy();
		CheckSlantedContactReceiver(Output);
		CheckGalleryContactGeometry(Output);
	}

	void CheckMixedTransparentDepthQueue(const std::filesystem::path &Output) {
		constexpr unsigned Width = 192, Height = 128;
		const RenderMeshIdentity Mesh{700, 1};
		const RenderTextureIdentity Mask{700, 1};
		auto Vertices = std::make_shared<std::vector<RenderVertex>>();
		auto Indices = std::make_shared<std::vector<std::uint32_t>>();
		const auto AddQuad = [&](float Left, float Right) {
			const auto First = static_cast<std::uint32_t>(Vertices->size());
			Vertices->push_back({.Position={Left,-.6f,0},.Normal={0,0,1},.TextureCoordinate={0,1}});
			Vertices->push_back({.Position={Right,-.6f,0},.Normal={0,0,1},.TextureCoordinate={1,1}});
			Vertices->push_back({.Position={Right,.6f,0},.Normal={0,0,1},.TextureCoordinate={1,0}});
			Vertices->push_back({.Position={Left,.6f,0},.Normal={0,0,1},.TextureCoordinate={0,0}});
			for (const auto Index : {0u,1u,2u,0u,2u,3u}) Indices->push_back(First+Index);
		};
		AddQuad(-1.1f,-.45f); AddQuad(-.35f,.35f); AddQuad(.45f,1.1f);
		RenderMaterialState Opaque;
		Opaque.DoubleSided = true; Opaque.BaseColorFactor = {.8f,.2f,.2f,1};
		auto Masked = Opaque; Masked.BaseColorFactor = {.2f,.8f,.2f,1};
		Masked.OpacityMode = RenderOpacityMode::Masked; Masked.BaseColorTexture = Mask;
		Masked.TextureSamplers[0] = {RenderTextureMinFilter::Nearest,RenderTextureMagFilter::Nearest,
			RenderTextureWrap::ClampToEdge,RenderTextureWrap::ClampToEdge};
		auto Blended = Opaque; Blended.BaseColorFactor = {.2f,.3f,.8f,.5f};
		Blended.OpacityMode = RenderOpacityMode::Transparent;
		const auto Ranges = std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(
			std::initializer_list<RenderPrimitiveMaterialState>{{0,6,Opaque},{6,6,Masked},{12,6,Blended}});
		const auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(
			std::initializer_list<std::uint8_t>{255,255,255,255,255,255,255,0});
		RenderPublicationId Sequence = 0;
		const auto Packet = [&](unsigned Mode, bool Split) {
			auto Value = std::make_shared<RenderPublication>();
			Value->Id = ++Sequence; Value->FullResync = true;
			auto &Frame = Value->Frame; Frame.ViewportWidth = Width; Frame.ViewportHeight = Height;
			auto &Camera = Frame.Camera; Camera.NearPlane = .1f; Camera.FarPlane = 100;
			Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(70.0f), float(Width)/Height,.1f,100.0f);
			Camera.ViewProjectionMatrix = Camera.ProjectionMatrix;
			auto &Environment = Frame.Environment;
			Environment.AmbientColor = glm::vec3(.4f); Environment.SunIntensity = 1;
			Environment.SunDirection = glm::normalize(glm::vec3(.3f,.6f,1));
			Environment.Occlusion = {.Enabled=bool(Mode&1),.Radius=1.8f,.Strength=.65f,.Bias=.03f,
				.ContactShadowsEnabled=bool(Mode&2),.ContactShadowDistance=.8f,.ContactShadowStrength=.7f};
			Value->MeshCreates.push_back({Mesh,1,1,Vertices,Indices,{{-1.1f,-.6f,0},{1.1f,.6f,0}}});
			Value->TextureCreates.push_back({Mask,1,2,1,RenderTextureFormat::Rgba8Unorm,Pixels});
			RenderObjectCreate Receiver; Receiver.Item.Object={700,1}; Receiver.Item.CastShadow=false;
			Receiver.Item.ModelMatrix = glm::scale(glm::translate(glm::mat4(1),{0,0,-4.05f}),{5,3,.1f});
			Receiver.Item.InverseModelMatrix = glm::inverse(Receiver.Item.ModelMatrix);
			Receiver.Material.BaseColorFactor = {.5f,.5f,.5f,1}; Value->Creates.push_back(Receiver);
			RenderObjectCreate Object; Object.Item.Object={701,1}; Object.Mesh=Mesh; Object.Material=Opaque;
			Object.Item.ModelMatrix[3].z=-3; Object.Item.InverseModelMatrix[3].z=3;
			if (!Split) { Object.Primitives=Ranges; Value->Creates.push_back(Object); }
			else for (const auto &Range : *Ranges) {
				Object.Primitives=std::make_shared<const std::vector<RenderPrimitiveMaterialState>>(1,Range);
				Value->Creates.push_back(Object); ++Object.Item.Object.Slot;
			}
			return Value;
		};
		EditorViewportRenderer Renderer(Width,Height);
		PlayerGraphicsSettings Quality; Quality.RenderQuality="Custom"; Quality.ShadowQuality="Off";
		Quality.Antialiasing="Off"; Quality.ReflectionQuality="Off";
		Quality.AmbientOcclusionQuality="High"; Quality.ContactShadowQuality="High";
		Renderer.SetGraphicsQuality(Quality);
		const std::array Names{"off","ao","contact","both"};
		for (unsigned Mode=0;Mode<Names.size();++Mode) {
			const auto Capture = [&](bool Split) {
				const auto Before = EditorViewportRendererTestAccess::Metrics(Renderer);
				const auto Frame = Renderer.Capture(Packet(Mode,Split));
				const auto After = EditorViewportRendererTestAccess::Metrics(Renderer);
				Require(After.TransparentQueueObjects-Before.TransparentQueueObjects==1,
					"Depth-only recording queued transparent ranges in addition to the color-pass object");
				Require(After.OcclusionDepthDraws-Before.OcclusionDepthDraws==(Mode?3u:0u),
					"Mixed opaque/MASK/BLEND depth must retain opaque and masked ranges and omit blended ranges");
				if (!Output.empty()) WriteFrame(Output/(std::string("transparent-depth-")+Names[Mode]+(Split?"-split.ppm":"-mixed.ppm")),Frame);
				return Frame;
			};
			const auto Mixed=Capture(false), Split=Capture(true);
			Require(Mixed.RgbPixels==Split.RgbPixels,
				"Mixed primitive ranges differ from equivalent split objects under AO/contact controls");
			std::cout << "[Renderer:TransparentDepthQueue] mode=" << Names[Mode]
				<< " queuedPerCapture=1 depthDraws=" << (Mode?3:0) << " mixedSplitPixels=exact\n";
		}
	}
}

int main(int Argc, char **Argv) {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	try {
		std::filesystem::path Output;
		const bool RefinementOnly = Argc >= 2 && std::string_view(Argv[1]) == "--contact-refinement";
		const bool TransparentDepthOnly = Argc >= 2 && std::string_view(Argv[1]) == "--transparent-depth-queue";
		if ((RefinementOnly || TransparentDepthOnly) && Argc == 3) Output = Argv[2];
		else if (!RefinementOnly && !TransparentDepthOnly && Argc == 2) Output = Argv[1];
		if (!Output.empty()) std::filesystem::create_directories(Output);
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
		struct VideoGuard { ~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); } } Video;
		BootstrapNativeRuntimeSchema();
		CheckPlanarWitnessCounterexample();
		if (TransparentDepthOnly) { CheckMixedTransparentDepthQueue(Output); return 0; }
		if (RefinementOnly) { CheckContactRefinement(Output); return 0; }
		CheckMixedTransparentDepthQueue(Output);
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		const std::array<glm::vec3, 4> Centers{{{0,-.5f,0},{0,1.5f,0},{0,3,-4},{-3,1.5f,1}}};
		const std::array<glm::vec3, 4> Sizes{{{16,1,16},{3,3,3},{16,6,.5f},{.12f,3,2}}};
		for (unsigned Index = 0; Index < Centers.size(); ++Index) {
			auto Value = std::make_shared<Part>();
			Value->SetAnchored(true); Value->SetCastShadow(false);
			Value->SetSize(Sizes[Index]); Value->SetCFrame(CFrame(Centers[Index]));
			Value->SetColor(Color3(.65f,.65f,.65f)); Value->SetParent(World);
		}
		RenderPublisher Publisher;
		const auto Base = Publisher.Publish(*World, MakeLookAtRenderCameraInput({7,5,9},{0,1,0},{0,1,0},60), 256, 192);
		EditorViewportRenderer Renderer(256,192), Independent(256,192);
		RenderPublicationId Sequence = 0;
		const auto Packet = [&](bool Ao, bool Contacts, bool Direct = false, bool Emissive = false, bool Casters = false) {
			auto Value = std::make_shared<RenderPublication>(*Base);
			Value->Id = ++Sequence; Value->BaseId = 0; Value->FullResync = true;
			auto &Environment = Value->Frame.Environment;
			Environment.AmbientColor = Direct || Emissive ? glm::vec3(0) : glm::vec3(.6f);
			Environment.SunIntensity = Direct ? 1.0f : 0.0f;
			Environment.SunDirection = glm::normalize(glm::vec3(.8f,1,.6f));
			// Keep normal shadow-map coverage before the visible geometry, so
			// the sunlit caster control isolates screen contact visibility.
			if (Casters) Environment.DirectionalShadows = {.CascadeCount=1,.Resolution=512,.Distance=1};
			for (auto &Object : Value->Creates) Object.Item.CastShadow = Casters;
			Environment.Occlusion = {.Enabled=Ao,.Radius=3,.Strength=3,.Bias=.03f,
				.ContactShadowsEnabled=Contacts,.ContactShadowDistance=2,.ContactShadowStrength=1};
			if (Emissive) for (auto &Object : Value->Creates) {
				Object.Material.ShadingModel = RenderShadingModel::MetallicRoughness;
				Object.Material.EmissiveFactor = {1,.5f,.2f};
			}
			return Value;
		};
		const auto Off = Renderer.Capture(Packet(false,false));
		auto Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Metrics.OcclusionPasses == 0 && Metrics.OcclusionTargetBytes == 0 && Metrics.OcclusionTargetAllocations == 0,
			"Disabled occlusion allocated targets or executed its pass");
		const auto Ao = Renderer.Capture(Packet(true,false));
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Metrics.OcclusionPasses == 1 && Metrics.OcclusionDepthDraws >= Centers.size(), "AO did not execute depth and visibility passes");
		Require(Metrics.OcclusionTargetBytes == 128u*96u*16u, "AO did not use reduced-resolution targets");
		std::size_t Darker = 0;
		for (std::size_t Index = 0; Index < Ao.RgbPixels.size(); ++Index) {
			Require(Ao.RgbPixels[Index] <= Off.RgbPixels[Index] + 1, "Ambient occlusion brightened scene color");
			Darker += Ao.RgbPixels[Index] + 1 < Off.RgbPixels[Index];
		}
		Require(Darker > 64, "AO changed no meaningful geometry coverage");
		Require(Renderer.Capture(Packet(true,false)).RgbPixels == Ao.RgbPixels, "Static AO is temporally unstable");
		Require(Independent.Capture(Packet(false,false)).RgbPixels == Off.RgbPixels, "Independent view inherited another view's AO");
		const auto DirectOff = Renderer.Capture(Packet(false,false,true));
		Require(Renderer.Capture(Packet(true,false,true)).RgbPixels == DirectOff.RgbPixels, "AO darkened direct-only lighting");
		const auto EmissiveOff = Renderer.Capture(Packet(false,false,false,true));
		Require(Renderer.Capture(Packet(true,false,false,true)).RgbPixels == EmissiveOff.RgbPixels, "AO darkened emissive-only lighting");
		Require(Renderer.Capture(Packet(false,true,true)).RgbPixels == DirectOff.RgbPixels,
			"CastShadow=false geometry contributed contact shadows");
		Require(Renderer.Capture(Packet(true,false,false,false,true)).RgbPixels == Ao.RgbPixels,
			"CastShadow flag incorrectly removed geometry from ambient occlusion");
		const auto DirectCasterOff = Renderer.Capture(Packet(false,false,true,false,true));
		const auto Contact = Renderer.Capture(Packet(false,true,true,false,true));
		Require(Contact.RgbPixels != DirectCasterOff.RgbPixels, "Independent contact shadows changed no direct lighting pixels");
		const auto BeforeNight = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Renderer.Capture(Packet(false,true)).RgbPixels == Off.RgbPixels, "Contact-only night scene changed ambient light");
		const auto NightMetrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(NightMetrics.OcclusionPasses == BeforeNight.OcclusionPasses && NightMetrics.OcclusionTargetBytes == 0,
			"Contact-only night scene retained targets or recorded unnecessary visibility passes");
		const auto BeforeDisable = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Renderer.Capture(Packet(false,false)).RgbPixels == Off.RgbPixels, "Disable did not restore baseline pixels");
		Metrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		Require(Metrics.OcclusionTargetBytes == 0 && Metrics.OcclusionTargetReleases >= 3 &&
			Metrics.OcclusionPasses == BeforeDisable.OcclusionPasses, "Disable retained targets or executed visibility work");
		static_cast<void>(Renderer.Capture(Packet(false,false)));
		Require(EditorViewportRendererTestAccess::Metrics(Renderer).OcclusionTargetAllocations == Metrics.OcclusionTargetAllocations,
			"Disabled steady state recreated optional resources");

		// The alpha shader must discard in the optional depth pass too. Compare
		// a mask's large hole with equivalent absent geometry, and a half mask
		// with a geometrically clipped opaque plane under enabled AO.
		const RenderMeshIdentity MaskMesh{900,1};
		const RenderTextureIdentity MaskTexture{900,1};
		auto Quad = std::make_shared<std::vector<RenderVertex>>(4);
		(*Quad)[0] = {.Position={-2,0,2},.Normal={0,0,1},.TextureCoordinate={0,1}};
		(*Quad)[1] = {.Position={2,0,2},.Normal={0,0,1},.TextureCoordinate={1,1}};
		(*Quad)[2] = {.Position={2,4,2},.Normal={0,0,1},.TextureCoordinate={1,0}};
		(*Quad)[3] = {.Position={-2,4,2},.Normal={0,0,1},.TextureCoordinate={0,0}};
		const auto QuadIndices = std::make_shared<const std::vector<std::uint32_t>>(
			std::vector<std::uint32_t>{0,1,2,0,2,3});
		const auto MaskPacket = [&](bool HalfVisible, bool GeometricControl) {
			auto Value = Packet(true,false);
			auto Pixels = std::make_shared<std::vector<std::uint8_t>>(8,255);
			(*Pixels)[3] = HalfVisible ? 255 : 0; (*Pixels)[7] = 0;
			auto Vertices = std::make_shared<std::vector<RenderVertex>>(*Quad);
			if (GeometricControl) { (*Vertices)[1].Position.x=0; (*Vertices)[2].Position.x=0; }
			Value->MeshCreates.push_back({MaskMesh,1,1,Vertices,QuadIndices,{{-2,0,2},{2,4,2}}});
			Value->TextureCreates.push_back({MaskTexture,1,2,1,RenderTextureFormat::Rgba8Unorm,Pixels});
			RenderObjectCreate Plane; Plane.Item.Object={9000,1}; Plane.Item.CastShadow=false; Plane.Mesh=MaskMesh;
			Plane.Material.DoubleSided=true; Plane.Material.BaseColorFactor={.65f,.65f,.65f,1};
			if (!GeometricControl) {
				Plane.Material.BaseColorTexture=MaskTexture; Plane.Material.OpacityMode=RenderOpacityMode::Masked;
				Plane.Material.AlphaCutoff=.5f;
				Plane.Material.TextureSamplers[0]={RenderTextureMinFilter::Nearest,RenderTextureMagFilter::Nearest,
					RenderTextureWrap::ClampToEdge,RenderTextureWrap::ClampToEdge};
			}
			Value->Creates.push_back(Plane); return Value;
		};
		Require(Renderer.Capture(MaskPacket(false,false)).RgbPixels == Ao.RgbPixels,
			"Masked holes contributed invisible occluders to AO");
		const auto HalfMask = Renderer.Capture(MaskPacket(true,false));
		const auto HalfGeometry = Independent.Capture(MaskPacket(true,true));
		Require(HalfMask.RgbPixels != Ao.RgbPixels, "Half-mask fixture has no visible coverage");
		std::size_t MaskEdgeDifferences = 0;
		for (std::size_t Index=0; Index<HalfMask.RgbPixels.size(); ++Index)
			MaskEdgeDifferences += std::abs(int(HalfMask.RgbPixels[Index])-int(HalfGeometry.RgbPixels[Index])) > 1;
		// Rasterized boundary ties may differ by a few pixels; broad differences
		// expose an alpha/depth mismatch rather than harmless cut-edge rounding.
		Require(MaskEdgeDifferences <= 64, "Masked AO differs from equivalent clipped geometry beyond the cut edge");

		// Contact's planar proposal must independently authorize its actual hit.
		// A clear alpha hole cannot become a bridge across the fitted plane.
		const auto ContactMaskPacket=[&](bool HalfVisible,bool GeometricControl) {
			auto Value=MaskPacket(HalfVisible,GeometricControl);
			Value->Frame.Environment.AmbientColor={0,0,0}; Value->Frame.Environment.SunIntensity=1;
			Value->Frame.Environment.DirectionalShadows={.CascadeCount=1,.Resolution=512,.Distance=1};
			Value->Frame.Environment.Occlusion.Enabled=false;
			Value->Frame.Environment.Occlusion.ContactShadowsEnabled=true;
			Value->Creates.back().Item.CastShadow=true;
			return Value;
		};
		Require(Renderer.Capture(ContactMaskPacket(false,false)).RgbPixels==DirectOff.RgbPixels,
			"Masked clear hole authorized an invisible contact caster");
		const auto ContactMask=Renderer.Capture(ContactMaskPacket(true,false));
		const auto ContactGeometry=Independent.Capture(ContactMaskPacket(true,true));
		std::size_t ContactMaskDifferences=0;
		for(std::size_t Index=0;Index<ContactMask.RgbPixels.size();++Index)
			ContactMaskDifferences+=std::abs(int(ContactMask.RgbPixels[Index])-int(ContactGeometry.RgbPixels[Index]))>1;
		if(!Output.empty()) {
			WriteFrame(Output/"contact-mask-half.ppm",ContactMask);
			WriteFrame(Output/"contact-mask-clipped-geometry.ppm",ContactGeometry);
		}
		std::cout << "[Renderer:ContactMask] differences=" << ContactMaskDifferences << '\n';
		Require(ContactMaskDifferences<=64,"Masked contact differs from equivalent clipped geometry beyond the cut edge");

		// OPAQUE ignores texture alpha in both color and signed depth, while
		// MASK must still cut the same geometry. Exercise both material paths.
		for (const auto Shading : {RenderShadingModel::Legacy, RenderShadingModel::MetallicRoughness}) {
			const auto OpaquePacket = [&](bool Textured, bool Contacts, bool CastShadow) {
				auto Value = Contacts ? ContactMaskPacket(false,false) : MaskPacket(false,false);
				auto &Plane = Value->Creates.back();
				Plane.Item.CastShadow = CastShadow;
				Plane.Material.ShadingModel = Shading;
				Plane.Material.OpacityMode = RenderOpacityMode::Opaque;
				if (!Textured) Plane.Material.BaseColorTexture.reset();
				return Value;
			};
			const auto OpaqueGeometry = Renderer.Capture(OpaquePacket(false,false,false));
			Require(OpaqueGeometry.RgbPixels != Ao.RgbPixels,
				"Opaque alpha-control plane has no visible geometry");
			Require(Renderer.Capture(OpaquePacket(true,false,false)).RgbPixels == OpaqueGeometry.RgbPixels,
				"Zero texture alpha removed opaque geometry from AO depth");
			Require(Renderer.Capture(OpaquePacket(true,false,true)).RgbPixels == OpaqueGeometry.RgbPixels,
				"CastShadow changed opaque zero-alpha AO coverage");
			const auto OpaqueContact = Renderer.Capture(OpaquePacket(false,true,true));
			Require(Renderer.Capture(OpaquePacket(true,true,true)).RgbPixels == OpaqueContact.RgbPixels,
				"Zero texture alpha changed opaque contact-caster coverage");
			const auto NoCaster = Renderer.Capture(OpaquePacket(true,true,false));
			Require(NoCaster.RgbPixels != OpaqueContact.RgbPixels,
				"Opaque alpha-control plane does not exercise CastShadow contact participation");

			const auto MaskedPacket = [&](bool GeometricControl, bool Enabled) {
				auto Value = MaskPacket(true,GeometricControl);
				Value->Creates.back().Material.ShadingModel = Shading;
				Value->Frame.Environment.Occlusion.Enabled = Enabled;
				return Value;
			};
			for (const bool Enabled : {false,true}) {
				const auto Masked = Renderer.Capture(MaskedPacket(false,Enabled));
				const auto Geometry = Independent.Capture(MaskedPacket(true,Enabled));
				std::size_t Differences = 0;
				for (std::size_t Index = 0; Index < Masked.RgbPixels.size(); ++Index)
					Differences += std::abs(int(Masked.RgbPixels[Index])-int(Geometry.RgbPixels[Index])) > 1;
				Require(Differences <= 64,
					"Material MASK coverage differs from clipped geometry after toggling visibility");
			}
		}

		// Stable topology publication: the dynamic update must match freshly
		// created current geometry, then restore exactly without an AO history.
		auto Dynamic = Packet(true,false);
		const auto DynamicObject = std::ranges::find_if(Dynamic->Creates, [](const auto &Object) {
			return Object.Item.ModelMatrix[3].x == 0 && Object.Item.ModelMatrix[3].y == 1.5f;
		});
		Require(DynamicObject != Dynamic->Creates.end(), "Dynamic occlusion fixture lost its center box");
		const RenderMeshIdentity DynamicMesh{901,1};
		const auto Primitive = PrimitiveMeshes::Block();
		auto OriginalVertices = std::make_shared<std::vector<RenderVertex>>();
		for (const auto &Vertex : Primitive.Vertices)
			OriginalVertices->push_back({Vertex.Position,Vertex.Normal,Vertex.Tangent,Vertex.UV,Vertex.Tint});
		const auto DynamicIndices = std::make_shared<const std::vector<std::uint32_t>>(Primitive.Indices);
		const RenderBounds OriginalBounds{{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
		Dynamic->MeshCreates.push_back({DynamicMesh,1,1,OriginalVertices,DynamicIndices,OriginalBounds});
		DynamicObject->Mesh=DynamicMesh;
		const auto BeforeDeform = Renderer.Capture(Dynamic);
		const auto BeforeDeformMetrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		auto DeformedVertices = std::make_shared<std::vector<RenderVertex>>(*OriginalVertices);
		for (auto &Vertex : *DeformedVertices) {
			Vertex.Position.x += .7f*(Vertex.Position.y+.5f);
			Vertex.Normal=glm::normalize(glm::vec3(Vertex.Normal.x,Vertex.Normal.y-.7f*Vertex.Normal.x,Vertex.Normal.z));
		}
		const RenderBounds DeformedBounds{{-.5f,-.5f,-.5f},{1.2f,.5f,.5f}};
		auto Deform = std::make_shared<RenderPublication>();
		Deform->Id=++Sequence; Deform->BaseId=Dynamic->Id; Deform->Frame=Dynamic->Frame;
		Deform->MeshVertexUpdates.push_back({DynamicMesh,2,0,DeformedVertices,DeformedBounds});
		const auto ChangedDeform = Renderer.Capture(Deform);
		Require(ChangedDeform.RgbPixels != BeforeDeform.RgbPixels, "Changing deformable vertices changed no AO scene pixels");
		auto Recreated = std::make_shared<RenderPublication>(*Dynamic); Recreated->Id=++Sequence;
		Recreated->MeshCreates.front().VertexRevision=2; Recreated->MeshCreates.front().Vertices=DeformedVertices;
		Recreated->MeshCreates.front().Bounds=DeformedBounds;
		Require(Independent.Capture(Recreated).RgbPixels == ChangedDeform.RgbPixels,
			"AO with current deformable vertices differs from freshly created current geometry");
		const auto AfterDeformMetrics = EditorViewportRendererTestAccess::Metrics(Renderer);
		const auto ExpectedVertexBytes = DeformedVertices->size()*sizeof(gargantuan::Vertex);
		std::cout << "[Renderer:OcclusionDeformation] vertexBuffers=" << BeforeDeformMetrics.VertexBufferCreations
			<< "->" << AfterDeformMetrics.VertexBufferCreations << " indexBuffers=" << BeforeDeformMetrics.IndexBufferCreations
			<< "->" << AfterDeformMetrics.IndexBufferCreations << " uploadedBytes=" << BeforeDeformMetrics.UploadedBytes
			<< "->" << AfterDeformMetrics.UploadedBytes << " uploadOperations=" << BeforeDeformMetrics.UploadOperations
			<< "->" << AfterDeformMetrics.UploadOperations << " cycleRequests=" << BeforeDeformMetrics.BufferCycleRequests
			<< "->" << AfterDeformMetrics.BufferCycleRequests << " expectedVertexBytes=" << ExpectedVertexBytes << std::endl;
		Require(BeforeDeformMetrics.VertexBufferCreations > 0 && BeforeDeformMetrics.IndexBufferCreations > 0 &&
			AfterDeformMetrics.VertexBufferCreations == BeforeDeformMetrics.VertexBufferCreations &&
			AfterDeformMetrics.IndexBufferCreations == BeforeDeformMetrics.IndexBufferCreations &&
			AfterDeformMetrics.UploadedBytes >= BeforeDeformMetrics.UploadedBytes+ExpectedVertexBytes,
			"Stable topology deformation did not reuse geometry buffers and upload current vertices");
		auto Restore = std::make_shared<RenderPublication>();
		Restore->Id=++Sequence; Restore->BaseId=Deform->Id; Restore->Frame=Dynamic->Frame;
		Restore->MeshVertexUpdates.push_back({DynamicMesh,3,0,OriginalVertices,OriginalBounds});
		Require(Renderer.Capture(Restore).RgbPixels == BeforeDeform.RgbPixels, "AO retained stale deformable occlusion after restoration");

		// Camera movement through silhouettes and a near surface. Independently
		// published views must agree regardless of their preceding scene.
		RenderExtractor CameraExtractor;
		unsigned CameraFrameIndex = 0;
		for (const auto &Position : std::array<glm::vec3,3>{{{9,4,5},{-7,3,8},{0,3,1.2f}}}) {
			auto Moved = Packet(true,false);
			Moved->Frame.Camera=CameraExtractor.Extract(*World,MakeLookAtRenderCameraInput(Position,{0,1,0},{0,1,0},60),256,192)->Camera;
			const auto MovedFrame = Renderer.Capture(Moved);
			Require(MovedFrame.RgbPixels.size()==256u*192u*3u &&
				std::ranges::any_of(MovedFrame.RgbPixels,[](auto Value){return Value>0;}), "Camera edge movement produced an invalid or empty display image");
			Require(Independent.Capture(Moved).RgbPixels==MovedFrame.RgbPixels, "Camera movement inherited stale screen visibility");
			Require(Renderer.Capture(Packet(true,false)).RgbPixels==Ao.RgbPixels, "Returning the camera did not restore exact static AO pixels");
			if (!Output.empty()) WriteFrame(Output / ("camera-edge-"+std::to_string(CameraFrameIndex)+".ppm"),MovedFrame);
			++CameraFrameIndex;
		}
		if (!Output.empty()) {
			WriteFrame(Output / "occlusion-disabled.ppm", Off); WriteFrame(Output / "occlusion-enabled.ppm", Ao);
			WriteFrame(Output / "contact-disabled.ppm", DirectCasterOff); WriteFrame(Output / "contact-enabled.ppm", Contact);
			WriteFrame(Output / "mask-enabled.ppm", HalfMask); WriteFrame(Output / "mask-geometric-control.ppm", HalfGeometry);
			WriteFrame(Output / "deformable-before.ppm", BeforeDeform); WriteFrame(Output / "deformable-after.ppm", ChangedDeform);
		}
		RenderEffectsQuality ContactQuality;
		ContactQuality.OcclusionSamples = 16; ContactQuality.OcclusionResolutionDivisor = 1;
		ContactQuality.ContactShadowSamples = 4; ContactQuality.ContactShadowResolutionDivisor = 2;
		Renderer.SetEffectsQuality(ContactQuality);
		static_cast<void>(Renderer.Capture(Packet(false,true,true)));
		Require(EditorViewportRendererTestAccess::Metrics(Renderer).OcclusionTargetBytes == 128u*96u*16u,
			"Inactive authored AO forced contact-only full-resolution targets");
		static_cast<void>(Renderer.Capture(Packet(true,true,true)));
		Require(EditorViewportRendererTestAccess::Metrics(Renderer).OcclusionTargetBytes == 256u*192u*16u,
			"Active high-quality AO did not select the shared full-resolution targets");
		Renderer.SetEffectsQuality({});
		Renderer.Resize(257,193);
		auto Resized = Packet(true,false); Resized->Frame.ViewportWidth=257; Resized->Frame.ViewportHeight=193;
		static_cast<void>(Renderer.Capture(Resized));
		Require(EditorViewportRendererTestAccess::Metrics(Renderer).OcclusionTargetBytes == 129u*97u*16u, "Odd resize did not recreate bounded AO targets");
		Game->Destroy();
		CheckContactRefinement(Output);
		std::cout << "[Renderer:Occlusion] backend=" << Renderer.GetGpuBackend() << " adapter=" << Renderer.GetGpuAdapter()
			<< " darkenedBytes=" << Darker << " maskEdgeDifferences=" << MaskEdgeDifferences
			<< " indirectOnly=true emissionPreserved=true independentViews=true disableResize=true masks=true deformation=true cameraMotion=true nightSkip=true\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Renderer:Occlusion] " << Error.what() << '\n'; return 1;
	}
}
