// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "render/sdl/SDLPipelineBuilder.hpp"
#include "PreparedTextureTestShaders.hpp"
#include "third_party/bc7decomp/bc7decomp.h"
#include <SDL3/SDL.h>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
	using namespace gargantuan;
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	struct SamplerReadback;
	SamplerReadback *SamplingOracle=nullptr;
	struct SamplerReadback {
		SDL_GPUDevice *Gpu=nullptr;SDL_GPUShader *Vertex=nullptr,*Fragment=nullptr;
		SDL_GPUSampler *Sampler=nullptr;SDL_GPUGraphicsPipeline *Linear=nullptr,*Srgb=nullptr;
		explicit SamplerReadback(SDL_GPUDevice *Device):Gpu(Device) {
			try {
				Require(std::string_view(SDL_GetGPUDeviceDriver(Gpu))=="vulkan","test sampler oracle is Vulkan/SPIR-V only");
				const auto Shader=[&](const auto &Code,SDL_GPUShaderStage Stage,unsigned Samplers,unsigned Uniforms) {
					const SDL_GPUShaderCreateInfo Info{.code_size=Code.size(),.code=Code.data(),.entrypoint="main",.format=SDL_GPU_SHADERFORMAT_SPIRV,
						.stage=Stage,.num_samplers=Samplers,.num_uniform_buffers=Uniforms};
					auto *Value=SDL_CreateGPUShader(Gpu,&Info);Require(Value!=nullptr,SDL_GetError());return Value;
				};
				Vertex=Shader(PreparedTextureTestShaders::Vertex,SDL_GPU_SHADERSTAGE_VERTEX,0,0);
				Fragment=Shader(PreparedTextureTestShaders::Fragment,SDL_GPU_SHADERSTAGE_FRAGMENT,1,1);
				const SDL_GPUSamplerCreateInfo SamplerInfo{.min_filter=SDL_GPU_FILTER_NEAREST,.mag_filter=SDL_GPU_FILTER_NEAREST,
					.mipmap_mode=SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,.address_mode_u=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
					.address_mode_v=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.address_mode_w=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.max_lod=32};
				Sampler=SDL_CreateGPUSampler(Gpu,&SamplerInfo);Require(Sampler!=nullptr,SDL_GetError());
				const auto Pipeline=[&](SDL_GPUTextureFormat Format) {
					Require(SDL_GPUTextureSupportsFormat(Gpu,Format,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_COLOR_TARGET),"test RGBA target format unsupported");
					SDLPipelineBuilder Builder;Builder.SetVertexShader(Vertex).SetFragmentShader(Fragment).SetColorEnabled(true).SetColorFormat(Format).SetDepthEnabled(false);
					auto Info=Builder.BuildInfo();Info.vertex_input_state={};Info.rasterizer_state.cull_mode=SDL_GPU_CULLMODE_NONE;
					auto *Value=SDL_CreateGPUGraphicsPipeline(Gpu,&Info);Require(Value!=nullptr,SDL_GetError());return Value;
				};
				Linear=Pipeline(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);Srgb=Pipeline(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB);
			} catch (...) {Destroy();throw;}
		}
		SamplerReadback(const SamplerReadback&)=delete;SamplerReadback &operator=(const SamplerReadback&)=delete;
		void Destroy() {
			if (SamplingOracle==this) SamplingOracle=nullptr;
			if (Linear) SDL_ReleaseGPUGraphicsPipeline(Gpu,Linear);if (Srgb) SDL_ReleaseGPUGraphicsPipeline(Gpu,Srgb);
			if (Sampler) SDL_ReleaseGPUSampler(Gpu,Sampler);if (Vertex) SDL_ReleaseGPUShader(Gpu,Vertex);if (Fragment) SDL_ReleaseGPUShader(Gpu,Fragment);
			Linear=nullptr;Srgb=nullptr;Sampler=nullptr;Vertex=nullptr;Fragment=nullptr;
		}
		~SamplerReadback(){Destroy();}
	};
	std::vector<std::uint8_t> Sample(SDL_GPUDevice *Gpu,SDL_GPUTexture *Texture,unsigned Level,unsigned Width,unsigned Height,bool Srgb=false) {
		Require(SamplingOracle && SamplingOracle->Gpu==Gpu,"test sampler oracle is not initialized for this device");
		const auto ReleaseTexture=[&](SDL_GPUTexture *Value){if(Value) SDL_ReleaseGPUTexture(Gpu,Value);};
		const auto ReleaseTransfer=[&](SDL_GPUTransferBuffer *Value){if(Value) SDL_ReleaseGPUTransferBuffer(Gpu,Value);};
		const auto ReleaseFence=[&](SDL_GPUFence *Value){if(Value) SDL_ReleaseGPUFence(Gpu,Value);};
		const SDL_GPUTextureCreateInfo TargetInfo{.type=SDL_GPU_TEXTURETYPE_2D,
			.format=Srgb?SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB:SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
			.usage=SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,.width=Width,.height=Height,.layer_count_or_depth=1,.num_levels=1};
		const std::unique_ptr<SDL_GPUTexture,decltype(ReleaseTexture)> Target(SDL_CreateGPUTexture(Gpu,&TargetInfo),ReleaseTexture);Require(Target!=nullptr,SDL_GetError());
		const SDL_GPUTransferBufferCreateInfo TransferInfo{.usage=SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,.size=Width*Height*4};
		const std::unique_ptr<SDL_GPUTransferBuffer,decltype(ReleaseTransfer)> Transfer(SDL_CreateGPUTransferBuffer(Gpu,&TransferInfo),ReleaseTransfer);Require(Transfer!=nullptr,SDL_GetError());
		auto *Commands=SDL_AcquireGPUCommandBuffer(Gpu);Require(Commands!=nullptr,SDL_GetError());
		try {
			const SDL_GPUColorTargetInfo Color{.texture=Target.get(),.load_op=SDL_GPU_LOADOP_DONT_CARE,.store_op=SDL_GPU_STOREOP_STORE};
			auto *Pass=SDL_BeginGPURenderPass(Commands,&Color,1,nullptr);Require(Pass!=nullptr,SDL_GetError());
			SDL_BindGPUGraphicsPipeline(Pass,Srgb?SamplingOracle->Srgb:SamplingOracle->Linear);
			const SDL_GPUViewport Viewport{.x=0,.y=0,.w=static_cast<float>(Width),.h=static_cast<float>(Height),.min_depth=0,.max_depth=1};
			const SDL_Rect Scissor{0,0,static_cast<int>(Width),static_cast<int>(Height)};SDL_SetGPUViewport(Pass,&Viewport);SDL_SetGPUScissor(Pass,&Scissor);
			const SDL_GPUTextureSamplerBinding Binding{Texture,SamplingOracle->Sampler};SDL_BindGPUFragmentSamplers(Pass,0,&Binding,1);
			const std::array<std::int32_t,4> Parameters{static_cast<std::int32_t>(Level),0,0,0};SDL_PushGPUFragmentUniformData(Commands,0,Parameters.data(),sizeof(Parameters));
			SDL_DrawGPUPrimitives(Pass,3,1,0,0);SDL_EndGPURenderPass(Pass);
			auto *Copy=SDL_BeginGPUCopyPass(Commands);Require(Copy!=nullptr,SDL_GetError());
			const SDL_GPUTextureRegion Source{.texture=Target.get(),.w=Width,.h=Height,.d=1};
			const SDL_GPUTextureTransferInfo Destination{.transfer_buffer=Transfer.get(),.pixels_per_row=Width,.rows_per_layer=Height};
			SDL_DownloadFromGPUTexture(Copy,&Source,&Destination);SDL_EndGPUCopyPass(Copy);
			auto *Submitted=SDL_SubmitGPUCommandBufferAndAcquireFence(Commands);Commands=nullptr;
			const std::unique_ptr<SDL_GPUFence,decltype(ReleaseFence)> Fence(Submitted,ReleaseFence);Require(Fence!=nullptr,SDL_GetError());
			auto *FenceValue=Fence.get();Require(SDL_WaitForGPUFences(Gpu,true,&FenceValue,1),SDL_GetError());
			std::vector<std::uint8_t> Result(std::size_t(Width)*Height*4);auto *Mapped=SDL_MapGPUTransferBuffer(Gpu,Transfer.get(),false);Require(Mapped!=nullptr,SDL_GetError());
			std::memcpy(Result.data(),Mapped,Result.size());SDL_UnmapGPUTransferBuffer(Gpu,Transfer.get());return Result;
		} catch (...) {if(Commands) SDL_CancelGPUCommandBuffer(Commands);throw;}
	}
	unsigned CheckSampled(std::span<const std::uint8_t> Actual,std::span<const std::uint8_t> Expected,
		std::optional<RenderPreparedTextureStorage> Storage,unsigned Level,unsigned Width,unsigned Height,unsigned Tolerance,const char *Context) {
		Require(Actual.size()==Expected.size() && Actual.size()==std::size_t(Width)*Height*4,"shader sample/readback shape mismatch");
		unsigned Maximum=0;std::size_t First=Actual.size();
		for (std::size_t At=0;At<Actual.size();++At) {
			const auto Error=static_cast<unsigned>(std::abs(int(Actual[At])-int(Expected[At])));Maximum=std::max(Maximum,Error);if(Error>Tolerance && First==Actual.size()) First=At;
		}
		std::cout<<"[Render:PreparedTextureSample] Oracle=FragmentTexelFetch Storage="<<(Storage?static_cast<int>(*Storage):-1)<<" Level="<<Level
			<<" Width="<<Width<<" Height="<<Height<<" MaximumByteError="<<Maximum<<" Tolerance="<<Tolerance<<" FirstMismatchByte="<<(First==Actual.size()?-1:static_cast<std::int64_t>(First))
			<<" FirstX="<<(First==Actual.size()?-1:static_cast<std::int64_t>((First/4)%Width))<<" FirstY="<<(First==Actual.size()?-1:static_cast<std::int64_t>((First/4)/Width))
			<<" FirstChannel="<<(First==Actual.size()?-1:static_cast<int>(First%4))
			<<" FirstActual="<<(First==Actual.size()?-1:int(Actual[First]))<<" FirstExpected="<<(First==Actual.size()?-1:int(Expected[First]))<<" Context="<<Context<<std::endl;
		Require(Maximum<=Tolerance,Context);return Maximum;
	}
	void CheckConstant(const std::vector<std::uint8_t> &Actual,std::uint8_t Expected,std::optional<RenderPreparedTextureStorage> Storage,
		unsigned Width,unsigned Height,unsigned Tolerance,const char *Context) {
		const std::vector<std::uint8_t> Reference(Actual.size(),Expected);(void)CheckSampled(Actual,Reference,Storage,0,Width,Height,Tolerance,Context);
	}
	std::vector<std::uint8_t> DecodeMip(const RenderPreparedTextureView &View,unsigned Level) {
		const auto &Mip=View.Mips.at(Level);
		if (View.Storage<=RenderPreparedTextureStorage::Rgba8Srgb)
			return {View.Bytes->begin()+Mip.Offset,View.Bytes->begin()+Mip.Offset+Mip.Size};
		Require(View.Storage==RenderPreparedTextureStorage::Bc7RgbaUnorm,"unexpected native test decoder format");
		std::vector<std::uint8_t> Result(Mip.Width*Mip.Height*4);
		for (unsigned Y=0;Y<Mip.Height;Y+=4) for (unsigned X=0;X<Mip.Width;X+=4) {
			std::array<bc7decomp::color_rgba,16> Block;
			Require(bc7decomp::unpack_bc7(View.Bytes->data()+Mip.Offset+((Y/4)*((Mip.Width+3)/4)+X/4)*16,Block.data()),"invalid native fixture block");
			for (unsigned BY=0;BY<4 && Y+BY<Mip.Height;++BY) for (unsigned BX=0;BX<4 && X+BX<Mip.Width;++BX)
				std::copy_n(Block[BY*4+BX].m_comps,4,Result.data()+((Y+BY)*Mip.Width+X+BX)*4);
		}
		return Result;
	}
	void Check(SDL_GPUDevice *Gpu,bool RgbaOnly=false) {
		constexpr unsigned W=7,H=5;
		const RenderTextureIdentity Id{993,1};
		auto Pixels=std::make_shared<const std::vector<std::uint8_t>>(W*H*4,255);
		auto Mutable=std::make_shared<std::vector<std::uint8_t>>(*Pixels);
		for (unsigned Y=0;Y<H;++Y) for (unsigned X=0;X<W;++X) {
			const auto At=(Y*W+X)*4;
			(*Mutable)[At]=static_cast<std::uint8_t>(40+X*9);(*Mutable)[At+1]=static_cast<std::uint8_t>(20+Y*13);
			(*Mutable)[At+2]=X<4?180:60;
		}
		Pixels=Mutable;
		const std::array Keys{RenderPreparedTextureKey{}};
		const auto Cooked=CookPreparedTextureViews(W,H,*Pixels,RenderTextureDigest{1},Keys,{.CompressBc7=!RgbaOnly,.IncludeUncompressedFallback=!RgbaOnly});
		Require(Cooked.has_value(),"native fixture cook failed");
		RenderPublication Initial{.FullResync=true};Initial.TextureCreates.push_back({Id,1,W,H,RenderTextureFormat::Rgba8Unorm,Pixels,*Cooked});
		SDLRendererMetrics Metrics;SDLTextureCache Cache(Gpu,&Metrics);
		struct Cleanup { SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();} } CleanupValue{Cache};
		Cache.ApplyPublication(Initial);
		auto *Base=Cache.Find(Id);Require(Base!=nullptr,"required base residency missing");
		(void)CheckSampled(Sample(Gpu,Base,0,W,H),*Pixels,std::nullopt,0,W,H,0,"required nonuniform raw base shader readback differs from original bytes");
		Require(Cache.GetReadyPreparedAccounting().BaseTextureLogicalBytes==Pixels->size(),"base logical payload accounting changed");
		(void)Cache.FindMaterialTexture(Id,false);
		bool Ready=false;
		for (unsigned Frame=0;Frame<32;++Frame) {
			SDLVisualUploadBudget Budget;Budget.Reset(true);Budget.Bytes=32;Budget.Resources=2;
			const auto Before=Metrics.UploadedBytes;
			Cache.ApplyPublication(RenderPublication{},&Budget);
			Require(Metrics.UploadedBytes-Before<=32,"prepared upload exceeded the shared byte service allowance");
			const auto Binding=Cache.FindMaterialTexture(Id,false);
			if (Binding.HasMipmaps) { Ready=true;break; }
			Require(Binding.Texture==Base,"incomplete prepared chain replaced valid base content");
			const auto Accounting=Cache.GetReadyPreparedAccounting();
			Require(std::ranges::all_of(Accounting.ReadyCounts,[](auto Count){return Count==0;}),"candidate counted as a ready prepared resource");
		}
		Require(Ready && Cache.GetPreparedSourceHoldBytes()==0,"complete prepared chain did not become ready or retained upload hold");
		const auto Binding=Cache.FindMaterialTexture(Id,false);
		Require(!Binding.NativeSrgb && Binding.Texture!=Base,"linear prepared chain has wrong binding semantics");
		const bool Bc7=!RgbaOnly && SDL_GPUTextureSupportsFormat(Gpu,SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER);
		const auto &Chosen=(*Cooked)->at(Bc7 || RgbaOnly?0:1);
		Require(Cache.GetMaterialViewBytes()==Chosen.Bytes->size(),"prepared device-payload accounting is inconsistent");
		Require(Binding.PreparedStorage==Chosen.Storage && Binding.PreparedBytes==Chosen.Bytes->size(),"selected binding lost prepared storage metadata");
		const auto Accounting=Cache.GetReadyPreparedAccounting();const auto StorageIndex=static_cast<unsigned>(Chosen.Storage);
		Require(Accounting.CurrentReadyCounts[StorageIndex]==1 && Accounting.CurrentReadyBytes[StorageIndex]==Chosen.Bytes->size() &&
			Accounting.PreparingTextureCount==0,"ready resource accounting does not match successful complete submission");
		for (unsigned Level=0;Level<Chosen.Mips.size();++Level) {
			const auto &Mip=Chosen.Mips[Level];const auto Readback=Sample(Gpu,Binding.Texture,Level,Mip.Width,Mip.Height);
			const auto Expected=DecodeMip(Chosen,Level);
			(void)CheckSampled(Readback,Expected,Chosen.Storage,Level,Mip.Width,Mip.Height,1,"sampled nonuniform prepared mip differs from its exact uploaded decoded subresource");
		}
		const auto Creates=Metrics.TextureCreations,Uploaded=Metrics.UploadedBytes;
		auto Invalid=Initial;auto Broken=std::make_shared<RenderPreparedTextureViews>(**Cooked);Broken->front().Mips[0].Offset=1;
		Invalid.TextureCreates[0].PreparedViews=Broken;
		bool Rejected=false;try {Cache.ApplyPublication(Invalid);}catch(const std::invalid_argument&){Rejected=true;}
		Require(Rejected && Metrics.TextureCreations==Creates && Metrics.UploadedBytes==Uploaded && Cache.Find(Id)==Base,
			"malformed chain allocated/uploaded or destroyed accepted residency");
		Cache.ApplyPublication(Initial);
		Require(Metrics.TextureCreations==Creates && Metrics.UploadedBytes==Uploaded,"identical complete prepared owner unnecessarily rebuilt during full resync");
		RenderPublication Patch;Patch.TextureUpdates.push_back({Id,2,0,0,1,1,std::make_shared<const std::vector<std::uint8_t>>(4,255)});
		Cache.ApplyPublication(Patch);
		Require(Cache.Find(Id)==Base,"partial raw update destroyed required base identity");
		const auto Patched=Cache.FindMaterialTexture(Id,false);
		Require(!Patched.PreparedStorage && Patched.PreparedBytes==0 && Patched.HasMipmaps,"generated raw refresh retained a prepared storage claim");
		const auto PatchedPixels=Sample(Gpu,Patched.Texture,0,W,H);
		auto PatchedExpected=*Pixels;std::fill_n(PatchedExpected.begin(),4,255);
		(void)CheckSampled(PatchedPixels,PatchedExpected,std::nullopt,0,W,H,0,"prepared-to-raw partial update sampled the wrong native storage");
		RenderPublication Remove;Remove.TextureRemoves.push_back({Id});Cache.ApplyPublication(Remove);
		Require(!Cache.Find(Id) && Cache.GetMaterialViewBytes()==0 && Cache.GetPreparedSourceHoldBytes()==0,"removal leaked prepared identity/payload holds");
		Require(std::ranges::all_of(Cache.GetReadyPreparedAccounting().ReadyCounts,[](auto Count){return Count==0;}),"removal retained ready storage counts");
		SDLTextureCache Denied(Gpu,nullptr,0,0);Denied.ApplyPublication(Initial);(void)Denied.FindMaterialTexture(Id,false);
		SDLVisualUploadBudget Budget;Budget.Reset(true);Denied.ApplyPublication(RenderPublication{},&Budget);
		Require(!Denied.FindMaterialTexture(Id,false).HasMipmaps && Denied.Find(Id),"optional budget denial dropped valid canonical base");Denied.Destroy();
	}
	void CheckFormatTransitions(SDL_GPUDevice *Gpu) {
		constexpr unsigned W=8,H=8;const RenderTextureIdentity Id{994,1};
		auto Pixels=std::make_shared<const std::vector<std::uint8_t>>(W*H*4,128);
		const std::array ColorKey{RenderPreparedTextureKey{.Semantic=RenderPreparedTextureSemantic::SrgbColor}};
		const auto Color=CookPreparedTextureViews(W,H,*Pixels,RenderTextureDigest{2},ColorKey,{.CompressBc7=false});
		Require(Color.has_value(),"prepared sRGB fixture failed");
		RenderPublication Initial{.FullResync=true};Initial.TextureCreates.push_back({Id,1,W,H,RenderTextureFormat::Rgba8Unorm,Pixels,*Color});
		SDLTextureCache Cache(Gpu);struct Cleanup{SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();}} CleanupValue{Cache};
		Cache.ApplyPublication(Initial);(void)Cache.FindMaterialTexture(Id,true);
		const auto Warm=[&](bool Srgb) {
			for (unsigned Frame=0;Frame<64;++Frame) {
				SDLVisualUploadBudget Budget;Budget.Reset(true);Budget.Bytes=32;
				Cache.ApplyPublication(RenderPublication{},&Budget);
				const auto Binding=Cache.FindMaterialTexture(Id,Srgb);
				if (Binding.HasMipmaps && Binding.PreparedStorage) return Binding;
			}
			throw std::runtime_error("prepared transition chain did not become ready");
		};
		const auto First=Warm(true);
		Require(First.PreparedStorage==RenderPreparedTextureStorage::Rgba8Srgb && First.NativeSrgb,"prepared RGBA sRGB role failed");
		RenderPublication Raw;Raw.TextureUpdates.push_back({Id,2,0,0,W,H,Pixels});Cache.ApplyPublication(Raw);
		const auto RawColor=Cache.FindMaterialTexture(Id,true);
		Require(!RawColor.PreparedStorage && RawColor.NativeSrgb && RawColor.HasMipmaps,"preparedRGBA-to-generated sRGB transition kept stale metadata");
		CheckConstant(Sample(Gpu,RawColor.Texture,0,W,H,true),128,RawColor.PreparedStorage,W,H,1,"generated sRGB round-trip semantics changed");
		(void)Cache.FindMaterialTexture(Id,false);Cache.ApplyPublication(RenderPublication{});
		const auto RawData=Cache.FindMaterialTexture(Id,false);
		Require(!RawData.PreparedStorage && !RawData.NativeSrgb && RawData.HasMipmaps,"generated linear role shared an sRGB view");
		CheckConstant(Sample(Gpu,RawData.Texture,0,W,H),128,RawData.PreparedStorage,W,H,0,"generated linear data was incorrectly decoded as color");
		const std::array BothKeys{RenderPreparedTextureKey{},ColorKey.front()};
		const auto Again=CookPreparedTextureViews(W,H,*Pixels,RenderTextureDigest{3},BothKeys,{.CompressBc7=true,.IncludeUncompressedFallback=true});
		Require(Again.has_value(),"reimport prepared roles failed");
		RenderPublication Reimport;Reimport.TextureUpdates.push_back({Id,3,0,0,W,H,Pixels,*Again});
		SDLVisualUploadBudget Blocked;Blocked.Reset(true);Blocked.Resources=0;Cache.ApplyPublication(Reimport,&Blocked);
		Require(std::ranges::all_of(Cache.GetReadyPreparedAccounting().CurrentReadyCounts,[](auto Count){return Count==0;}),
			"reimport candidate became current before any prepared upload");
		const auto ReimportedColor=Warm(true),ReimportedData=Warm(false);
		Require(ReimportedColor.PreparedStorage && ReimportedData.PreparedStorage && ReimportedColor.NativeSrgb && !ReimportedData.NativeSrgb,
			"reimport failed distinct prepared color/data semantics");
		CheckConstant(Sample(Gpu,ReimportedColor.Texture,0,W,H,true),128,ReimportedColor.PreparedStorage,W,H,2,"reimported prepared color failed sampled precision");
		CheckConstant(Sample(Gpu,ReimportedData.Texture,0,W,H),128,ReimportedData.PreparedStorage,W,H,2,"reimported prepared data failed sampled precision");
		auto Replacement=std::make_shared<const std::vector<std::uint8_t>>(W*H*4,64);
		RenderPublication RawFull;RawFull.TextureUpdates.push_back({Id,4,0,0,W,H,Replacement});Cache.ApplyPublication(RawFull);
		const auto FullColor=Cache.FindMaterialTexture(Id,true),FullData=Cache.FindMaterialTexture(Id,false);
		Require(!FullColor.PreparedStorage && !FullData.PreparedStorage && FullColor.NativeSrgb && !FullData.NativeSrgb,
			"compressed-to-full-raw transition retained a native prepared format");
		CheckConstant(Sample(Gpu,FullColor.Texture,0,W,H,true),64,FullColor.PreparedStorage,W,H,1,"full raw color sampled a stale compressed allocation");
		CheckConstant(Sample(Gpu,FullData.Texture,0,W,H),64,FullData.PreparedStorage,W,H,0,"full raw linear data sampled a stale compressed allocation");
		Require(std::ranges::all_of(Cache.GetReadyPreparedAccounting().ReadyCounts,[](auto Count){return Count==0;}),"ordinary generated views retained prepared residency metadata");
	}
	void CheckPreparedWithoutRawHold(SDL_GPUDevice *Gpu) {
		if (!SDL_GPUTextureSupportsFormat(Gpu,SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
			std::cout<<"[Render:PreparedTextureGpu] Compressed weak-raw control unavailable on this format profile\n";return;
		}
		constexpr unsigned W=7,H=5;const RenderTextureIdentity Id{995,1};
		auto Pixels=std::make_shared<const std::vector<std::uint8_t>>(W*H*4,255);
		const std::array Keys{RenderPreparedTextureKey{}};
		const auto Prepared=CookPreparedTextureViews(W,H,*Pixels,RenderTextureDigest{4},Keys);
		Require(Prepared.has_value(),"weak raw source fixture failed");
		SDLTextureCache Cache(Gpu,nullptr,1024,120);struct Cleanup{SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();}} CleanupValue{Cache};
		RenderPublication Initial{.FullResync=true};Initial.TextureCreates.push_back({Id,1,W,H,RenderTextureFormat::Rgba8Unorm,Pixels,*Prepared});
		Cache.ApplyPublication(Initial);Initial.TextureCreates[0].Pixels.reset();Pixels.reset();
		(void)Cache.FindMaterialTexture(Id,false);
		for (unsigned Frame=0;Frame<16;++Frame) {
			SDLVisualUploadBudget Budget;Budget.Reset(true);Cache.ApplyPublication(RenderPublication{},&Budget);
			const auto Binding=Cache.FindMaterialTexture(Id,false);
			if (Binding.PreparedStorage) { Require(Binding.HasMipmaps,"prepared weak-source result lacks its complete chain");return; }
		}
		throw std::runtime_error("valid prepared bytes incorrectly require an expired raw backing");
	}
	void CheckPreparedPressure(SDL_GPUDevice *Gpu) {
		if (!SDL_GPUTextureSupportsFormat(Gpu,SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
			std::cout<<"[Render:PreparedTexturePressure] Unavailable_BC7SamplerUnsupported; eviction/reentry not qualified\n";return;
		}
		const RenderTextureIdentity IdA{997,1},IdB{998,1};
		const auto Pixels=[](unsigned Width,unsigned Height,unsigned Offset) {
			auto Result=std::make_shared<std::vector<std::uint8_t>>(Width*Height*4,255);
			for (unsigned Y=0;Y<Height;++Y) for (unsigned X=0;X<Width;++X) {
				const auto At=(Y*Width+X)*4;
				(*Result)[At]=static_cast<std::uint8_t>(Offset+X*11);(*Result)[At+1]=static_cast<std::uint8_t>(25+Y*17);
				(*Result)[At+2]=static_cast<std::uint8_t>(((X/4+Y/4)&1)?190:60);
			}
			return Result;
		};
		const auto PixelsA=Pixels(7,5,30),PixelsB=Pixels(8,8,80);
		const std::array Keys{RenderPreparedTextureKey{}};
		// Exactly two setup cooks. Service and reentry below receive only these
		// retained immutable payloads; they never invoke the asset cooker.
		const auto PreparedA=CookPreparedTextureViews(7,5,*PixelsA,RenderTextureDigest{10},Keys);
		const auto PreparedB=CookPreparedTextureViews(8,8,*PixelsB,RenderTextureDigest{11},Keys);
		Require(PreparedA && PreparedB,"pressure fixture setup cook failed");
		const auto &ViewA=(*PreparedA)->front(),&ViewB=(*PreparedB)->front();
		Require(ViewA.Bytes->size()==96 && ViewB.Bytes->size()==112,"pressure fixture block-tail byte math changed");
		const auto SealedA=*ViewA.Bytes,SealedB=*ViewB.Bytes;
		constexpr std::uint64_t ViewBudget=112,SourceBudget=512;
		SDLRendererMetrics Metrics;SDLTextureCache Cache(Gpu,&Metrics,ViewBudget,SourceBudget);
		struct Cleanup{SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();}} CleanupValue{Cache};
		RenderPublication Initial{.FullResync=true};
		Initial.TextureCreates.push_back({IdA,1,7,5,RenderTextureFormat::Rgba8Unorm,PixelsA,*PreparedA});
		Initial.TextureCreates.push_back({IdB,1,8,8,RenderTextureFormat::Rgba8Unorm,PixelsB,*PreparedB});
		Cache.ApplyPublication(Initial);
		auto *BaseA=Cache.Find(IdA),*BaseB=Cache.Find(IdB);Require(BaseA && BaseB,"pressure fixture lacks mandatory raw bases");
		std::uint64_t PeakView=0,PeakHold=0;unsigned ServiceCalls=0,SampledMips=0;
		const auto Account=[&] {
			const auto A=Cache.GetReadyPreparedAccounting();std::uint64_t ReadyBytes=0,ReadyCount=0;
			for (unsigned Storage=0;Storage<A.ReadyCounts.size();++Storage) {
				ReadyBytes+=A.ReadyBytes[Storage];ReadyCount+=A.ReadyCounts[Storage];
				Require(A.ReadyCounts[Storage]==A.CurrentReadyCounts[Storage] && A.ReadyBytes[Storage]==A.CurrentReadyBytes[Storage],"pressure retained stale ready revision");
			}
			Require(A.BaseTextureCount==2 && A.BaseTextureLogicalBytes==396,"pressure changed required raw base residency");
			Require(A.MaterialViewLedgerLogicalBytes<=ViewBudget && A.PreparingTextureLogicalBytes+ReadyBytes==A.MaterialViewLedgerLogicalBytes,
				"pressure candidate/ready bytes exceed view budget or disagree with ledger");
			Require(ReadyCount+A.PreparingTextureCount<=1 && A.PreparedSourceHoldLogicalBytes<=ViewBudget && Cache.GetMaterialSourceBytes()<=SourceBudget,
				"pressure source hold or simultaneous native candidates exceed private bounds");
			Require(Cache.GetMaterialPreparationBytes()==0,"prepared pressure entered generated CPU mip preparation");
			std::uint64_t Visited=0;
			Cache.VisitPreparedBackings([&](const void *Identity,std::uint64_t Logical,std::uint64_t Capacity,const char *) {
				Require((Identity==ViewA.Bytes.get() && Logical==ViewA.Bytes->size()) || (Identity==ViewB.Bytes.get() && Logical==ViewB.Bytes->size()),
					"pressure service lost exact retained prepared payload identity");
				Require(Capacity>=Logical,"prepared hold capacity is smaller than logical payload");Visited+=Logical;
			});
			Require(Visited==A.PreparedSourceHoldLogicalBytes,"pressure backing visitor disagrees with strong source gauge");
			PeakView=std::max(PeakView,A.MaterialViewLedgerLogicalBytes);PeakHold=std::max(PeakHold,A.PreparedSourceHoldLogicalBytes);
		};
		const auto Service=[&](std::uint64_t Bytes=32,unsigned Resources=2) {
			SDLVisualUploadBudget Budget;Budget.Reset(true);Budget.Bytes=Bytes;Budget.Resources=Resources;
			const auto BeforeBytes=Metrics.UploadedBytes,BeforeOps=Metrics.UploadOperations,BeforeCreates=Metrics.TextureCreations;
			Cache.ApplyPublication(RenderPublication{},&Budget);++ServiceCalls;
			Require(Metrics.UploadedBytes-BeforeBytes<=Bytes && Metrics.UploadOperations-BeforeOps+Metrics.TextureCreations-BeforeCreates<=Resources,
				"pressure exceeded shared optional byte/resource service allowance");Account();
		};
		const auto Warm=[&](RenderTextureIdentity Id,SDL_GPUTexture *Base) {
			for (unsigned Frame=0;Frame<16;++Frame) {
				Service();const auto Binding=Cache.FindMaterialTexture(Id,false);
				if (Binding.PreparedStorage) return Binding;
				Require(Binding.Texture==Base && !Binding.HasMipmaps,"denied/incomplete pressure view lost valid raw fallback");
			}
			throw std::runtime_error("idle prepared pressure victim never allowed complete replacement");
		};
		const auto SampleAll=[&](const RenderPreparedTextureView &View,const SDLMaterialTextureBinding &Binding) {
			Require(Binding.PreparedStorage==RenderPreparedTextureStorage::Bc7RgbaUnorm && Binding.PreparedBytes==View.Bytes->size() && Binding.HasMipmaps,
				"pressure selected binding is not its complete actual BC7 chain");
			for (unsigned Level=0;Level<View.Mips.size();++Level) {
				const auto &Mip=View.Mips[Level];const auto Expected=DecodeMip(View,Level),Actual=Sample(Gpu,Binding.Texture,Level,Mip.Width,Mip.Height);
				Require(Actual.size()==Expected.size(),"pressure sampled mip shape mismatch");
				(void)CheckSampled(Actual,Expected,View.Storage,Level,Mip.Width,Mip.Height,1,"pressure/reentry sampled wrong prepared payload or mip");
				++SampledMips;
			}
		};
		Account();(void)Cache.FindMaterialTexture(IdA,false);const auto FirstA=Warm(IdA,BaseA);SampleAll(ViewA,FirstA);
		const auto SharedCreates=Metrics.TextureCreations,SharedUploaded=Metrics.UploadedBytes,SharedOps=Metrics.UploadOperations;
		for (unsigned Consumer=0;Consumer<16;++Consumer) Require(Cache.FindMaterialTexture(IdA,false).Texture==FirstA.Texture,"shared consumers changed prepared binding");
		Service();Require(Cache.FindMaterialTexture(IdA,false).Texture==FirstA.Texture && Metrics.TextureCreations==SharedCreates &&
			Metrics.UploadedBytes==SharedUploaded && Metrics.UploadOperations==SharedOps,"shared repeated demand reallocated or reuploaded prepared resource");
		(void)Cache.FindMaterialTexture(IdB,false);Service();
		const auto DeniedB=Cache.FindMaterialTexture(IdB,false);
		Require(DeniedB.Texture==BaseB && !DeniedB.PreparedStorage && !DeniedB.HasMipmaps && Cache.GetMaterialViewEvictions()==0 &&
			Metrics.TextureCreations==SharedCreates && Metrics.UploadedBytes==SharedUploaded,"recently used pressure victim was evicted or denial lost base");
		(void)CheckSampled(Sample(Gpu,BaseA,0,7,5),*PixelsA,std::nullopt,0,7,5,0,"pressure denial damaged mandatory raw A pixels");
		(void)CheckSampled(Sample(Gpu,BaseB,0,8,8),*PixelsB,std::nullopt,0,8,8,0,"pressure denial damaged mandatory raw B pixels");
		(void)Cache.FindMaterialTexture(IdA,false);Service(0,0);Service(0,0); // existing idle eligibility; no victim demand refresh
		Service(16,2);Require(Cache.GetMaterialViewEvictions()==1 && Cache.GetReadyPreparedAccounting().PreparingTextureCount==1 &&
			Cache.GetReadyPreparedAccounting().ReadyCounts[static_cast<unsigned>(RenderPreparedTextureStorage::Bc7RgbaUnorm)]==0,
			"idle A was not evicted into one bounded incomplete B candidate");
		const auto ReadyB=Warm(IdB,BaseB);SampleAll(ViewB,ReadyB);
		Require(Metrics.UploadedBytes==SharedUploaded+ViewB.Bytes->size() && Cache.GetPreparedSourceHoldBytes()==0,"B pressure completion traffic/hold mismatch");
		const auto BeforeReturnCreates=Metrics.TextureCreations,BeforeReturnUploaded=Metrics.UploadedBytes;
		(void)Cache.FindMaterialTexture(IdA,false);Service();
		Require(Cache.FindMaterialTexture(IdA,false).Texture==BaseA && Cache.GetMaterialViewEvictions()==1 &&
			Metrics.TextureCreations==BeforeReturnCreates && Metrics.UploadedBytes==BeforeReturnUploaded,"returning A displaced recently used B or failed fallback");
		(void)Cache.FindMaterialTexture(IdB,false);Service(0,0);Service(0,0);
		Service(16,2);const auto ReturnedA=Warm(IdA,BaseA);SampleAll(ViewA,ReturnedA);
		Require(Cache.GetMaterialViewEvictions()==2 && Metrics.TextureCreations==BeforeReturnCreates+1 &&
			Metrics.UploadedBytes==BeforeReturnUploaded+ViewA.Bytes->size(),"prepared reentry did not perform exactly one fresh native chain transfer");
		Require(*ViewA.Bytes==SealedA && *ViewB.Bytes==SealedB && Cache.GetPreparedSourceHoldBytes()==0,"prepared bytes changed or remained strongly held after reentry");
		RenderPublication Remove;Remove.TextureRemoves.push_back({IdA});Remove.TextureRemoves.push_back({IdB});Cache.ApplyPublication(Remove);
		const auto Gone=Cache.GetReadyPreparedAccounting();
		Require(!Cache.Find(IdA) && !Cache.Find(IdB) && Cache.GetMaterialViewBytes()==0 && Cache.GetPreparedSourceHoldBytes()==0 && Cache.GetMaterialSourceBytes()==0 &&
			Gone.BaseTextureCount==0 && Gone.PreparingTextureCount==0 && std::ranges::all_of(Gone.ReadyCounts,[](auto Count){return Count==0;}),"pressure removal did not drain cache-owned prepared/raw resources");
		std::cout<<"[Render:PreparedTexturePressure] SetupCookCalls=2 ViewBudget="<<ViewBudget<<" SourceBudget="<<SourceBudget
			<<" AChainBytes="<<ViewA.Bytes->size()<<" BChainBytes="<<ViewB.Bytes->size()<<" PeakViewBytes="<<PeakView<<" PeakPreparedHoldBytes="<<PeakHold
			<<" Evictions="<<Cache.GetMaterialViewEvictions()<<" ServiceCalls="<<ServiceCalls<<" SampledMips="<<SampledMips
			<<" Scope=PrivateBC7Cache_ExistingIdlePolicy_NoCookInService_NoPhysicalVRAM\n";
	}
	void CheckPreparedCatalog(SDL_GPUDevice *Gpu) {
		if (!SDL_GPUTextureSupportsFormat(Gpu,SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
			std::cout<<"[Render:PreparedTextureCatalog] Unavailable_BC7SamplerUnsupported; resource benefit not qualified\n";return;
		}
		using Clock=std::chrono::steady_clock;constexpr unsigned Extent=512,Count=8;
		const auto Milliseconds=[](auto Begin,auto End){return std::chrono::duration<double,std::milli>(End-Begin).count();};
		std::array<std::shared_ptr<const std::vector<std::uint8_t>>,Count> Pixels;
		std::array<std::shared_ptr<const RenderPreparedTextureViews>,Count> Prepared;
		std::array<std::vector<std::uint8_t>,Count> RawReference;
		const auto RawLayout=GetMaterialMipLayout(Extent,Extent,8*1024*1024);Require(RawLayout.has_value(),"catalog raw reference layout failed");
		std::uint64_t ProducerBaseBytes=0,ProducerBc7Bytes=0,ProducerCookerRgbaBytes=0,ProducerRuntimeReferenceBytes=0;
		double SetupCookMs=0,SetupRuntimeReferenceMs=0;
		for (unsigned Index=0;Index<Count;++Index) {
			auto Data=std::make_shared<std::vector<std::uint8_t>>(Extent*Extent*4,255);
			for (unsigned Y=0;Y<Extent;++Y) for (unsigned X=0;X<Extent;++X) {
				const auto At=(std::size_t(Y)*Extent+X)*4;
				(*Data)[At]=static_cast<std::uint8_t>((X*3+Y+Index*23)&255);
				(*Data)[At+1]=static_cast<std::uint8_t>((X+Y*5+Index*31)&255);
				(*Data)[At+2]=static_cast<std::uint8_t>(((X/16+Y/16+Index)&1)?192:48);
			}
			Pixels[Index]=Data;const std::array Keys{RenderPreparedTextureKey{}};
			const auto Source=AssetContentId::Hash(*Data);const auto CookStart=Clock::now();
			const auto Cooked=CookPreparedTextureViews(Extent,Extent,*Data,Source.Bytes,Keys,{.CompressBc7=true,.IncludeUncompressedFallback=true,.Quality=1});
			SetupCookMs+=Milliseconds(CookStart,Clock::now());Require(Cooked && (*Cooked)->size()==2,"catalog BC7/reference setup cook failed");Prepared[Index]=*Cooked;
			RawReference[Index].resize(RawLayout->Bytes);const auto ReferenceStart=Clock::now();
			Require(BuildMaterialMipPixels(RawReference[Index],*Data,*RawLayout,false),"catalog exact runtime raw reference generation failed");
			SetupRuntimeReferenceMs+=Milliseconds(ReferenceStart,Clock::now());
			const auto &Bc7=Prepared[Index]->front(),&Rgba=Prepared[Index]->back();std::uint64_t RoundingDifferences=0;
			Require(Bc7.Bytes->size()==349552 && Rgba.Bytes->size()==RawLayout->Bytes,"catalog complete chain byte math changed");
			for (std::size_t At=0;At<RawReference[Index].size();++At) RoundingDifferences+=RawReference[Index][At]!=(*Rgba.Bytes)[At];
			ProducerBaseBytes+=Data->size();ProducerBc7Bytes+=Bc7.Bytes->size();ProducerCookerRgbaBytes+=Rgba.Bytes->size();ProducerRuntimeReferenceBytes+=RawReference[Index].size();
			std::cout<<"[Render:PreparedTextureCatalogSource] Texture="<<Index<<" PatternVersion=1 DecodedFixtureSha256="<<Source.ToString()
				<<" Bc7Sha256="<<AssetContentId::Hash(*Bc7.Bytes).ToString()<<" RawRuntimeReferenceSha256="<<AssetContentId::Hash(RawReference[Index]).ToString()
				<<" CookerRgbaReferenceSha256="<<AssetContentId::Hash(*Rgba.Bytes).ToString()<<" RawReferenceRoundingDifferenceBytes="<<RoundingDifferences<<'\n';
		}
		const auto Run=[&](const char *Arm,bool Compressed,std::uint64_t ViewBudget,bool RequireAll) {
			SDLRendererMetrics Metrics;SDLTextureCache Cache(Gpu,&Metrics,ViewBudget);
			struct Cleanup{SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();}} CleanupValue{Cache};
			RenderPublication Initial{.FullResync=true};
			for (unsigned Index=0;Index<Count;++Index) Initial.TextureCreates.push_back({{1100+Index,1},1,Extent,Extent,RenderTextureFormat::Rgba8Unorm,Pixels[Index],Compressed?Prepared[Index]:nullptr});
			const auto BaseStart=Clock::now();Cache.ApplyPublication(Initial);const auto BaseUploadHostMs=Milliseconds(BaseStart,Clock::now());
			Require(Metrics.UploadedBytes==ProducerBaseBytes,"catalog mandatory base upload did not match identical raw content");
			std::array<SDLMaterialTextureBinding,Count> Bindings;std::array<unsigned,Count> FirstReadyOpportunity{};
			std::vector<double> ServiceTimes;std::uint64_t PeakSource=0,PeakHold=0,PeakView=0,PeakCpuPreparation=0,PeakCandidate=0,DeniedServiceOpportunities=0;
			unsigned Ready=0,Candidates=0,Stable=0;std::uint64_t PreviousUploaded=Metrics.UploadedBytes,PreviousView=0,PreviousPreparation=0,PreviousHold=0;
			double DemandQueryHostMs=0;const auto Demand=[&] {
				const auto Start=Clock::now();Ready=0;
				for (unsigned Index=0;Index<Count;++Index) {Bindings[Index]=Cache.FindMaterialTexture({1100+Index,1},false);Ready+=Bindings[Index].HasMipmaps;}
				DemandQueryHostMs+=Milliseconds(Start,Clock::now());
			};
			Demand();
			for (unsigned Opportunity=1;Opportunity<=192;++Opportunity) {
				SDLVisualUploadBudget Budget;Budget.Reset(true);const auto BeforeUploaded=Metrics.UploadedBytes;
				const auto Start=Clock::now();Cache.ApplyPublication(RenderPublication{},&Budget);const auto ServiceMs=Milliseconds(Start,Clock::now());ServiceTimes.push_back(ServiceMs);
				Require(Metrics.UploadedBytes-BeforeUploaded<=SDLVisualUploadBudget::MaximumBytes,"catalog service exceeded optional transfer-byte allowance");
				Demand();const auto A=Cache.GetReadyPreparedAccounting();Candidates=static_cast<unsigned>(A.PreparingTextureCount);std::uint64_t ReadyLogical=0;
				for (unsigned Index=0;Index<Count;++Index) if (Bindings[Index].HasMipmaps) {
					if (!FirstReadyOpportunity[Index]) FirstReadyOpportunity[Index]=Opportunity;
					ReadyLogical+=Compressed?Bindings[Index].PreparedBytes:RawLayout->Bytes;
					Require(Compressed?Bindings[Index].PreparedStorage==RenderPreparedTextureStorage::Bc7RgbaUnorm:!Bindings[Index].PreparedStorage,"catalog selected view has wrong actual storage");
				}
				Require(A.BaseTextureCount==Count && A.BaseTextureLogicalBytes==ProducerBaseBytes && Cache.GetMaterialViewBytes()<=ViewBudget &&
					ReadyLogical+A.PreparingTextureLogicalBytes==Cache.GetMaterialViewBytes(),"catalog base/view/candidate inventory disagrees with actual selections");
				Require(Cache.GetMaterialSourceBytes()<=Cache.GetMaterialSourceBudget(),"catalog source holds exceeded existing private bound");
				std::uint64_t VisitedHolds=0;Cache.VisitPreparedBackings([&](const void *Identity,std::uint64_t Logical,std::uint64_t Capacity,const char *) {
					bool Found=false;for (const auto &Value:Prepared) if (Identity==Value->front().Bytes.get() && Logical==Value->front().Bytes->size()) Found=true;
					Require(Compressed && Found && Capacity>=Logical,"catalog service lost exact immutable prepared backing");VisitedHolds+=Logical;
				});
				Require(VisitedHolds==Cache.GetPreparedSourceHoldBytes(),"catalog source visitor disagrees with actual prepared hold gauge");
				PeakSource=std::max(PeakSource,Cache.GetMaterialSourceBytes());PeakHold=std::max(PeakHold,Cache.GetPreparedSourceHoldBytes());
				PeakView=std::max(PeakView,Cache.GetMaterialViewBytes());PeakCpuPreparation=std::max(PeakCpuPreparation,Cache.GetMaterialPreparationBytes());PeakCandidate=std::max(PeakCandidate,A.PreparingTextureLogicalBytes);
				const bool NoProgress=PreviousUploaded==Metrics.UploadedBytes && PreviousView==Cache.GetMaterialViewBytes() &&
					PreviousPreparation==Cache.GetMaterialPreparationBytes() && PreviousHold==Cache.GetPreparedSourceHoldBytes();
				Stable=NoProgress?Stable+1:0;if (NoProgress && Ready<Count && !Candidates) ++DeniedServiceOpportunities;
				PreviousUploaded=Metrics.UploadedBytes;PreviousView=Cache.GetMaterialViewBytes();PreviousPreparation=Cache.GetMaterialPreparationBytes();PreviousHold=Cache.GetPreparedSourceHoldBytes();
				std::cout<<"[Render:PreparedTextureCatalogService] Arm="<<Arm<<" Opportunity="<<Opportunity<<" ServiceHostMs="<<ServiceMs
					<<" CurrentReadyViews="<<Ready<<" CandidateViews="<<Candidates<<" FallbackViews="<<Count-Ready<<" ViewLogicalBytes="<<Cache.GetMaterialViewBytes()
					<<" CandidateLogicalBytes="<<A.PreparingTextureLogicalBytes<<" SourceHoldBytes="<<Cache.GetMaterialSourceBytes()<<" PreparedHoldBytes="<<Cache.GetPreparedSourceHoldBytes()
					<<" GeneratedCpuPreparationBytes="<<Cache.GetMaterialPreparationBytes()<<" UploadedBytes="<<Metrics.UploadedBytes<<'\n';
				if (Ready==Count && !Candidates) break;
				if (!RequireAll && !Candidates && Opportunity>=32 && Stable>=16) break;
			}
			if (RequireAll) Require(Ready==Count && Candidates==0,"default catalog did not complete all eight actual views");
			const auto SharedCreates=Metrics.TextureCreations,SharedUploads=Metrics.UploadedBytes,SharedOps=Metrics.UploadOperations;
			for (unsigned Consumer=0;Consumer<16;++Consumer) Demand();
			SDLVisualUploadBudget SharedBudget;SharedBudget.Reset(true);const auto SharedStart=Clock::now();Cache.ApplyPublication(RenderPublication{},&SharedBudget);
			const auto SharedVerificationHostMs=Milliseconds(SharedStart,Clock::now());Demand();
			Require(Metrics.TextureCreations==SharedCreates && Metrics.UploadedBytes==SharedUploads && Metrics.UploadOperations==SharedOps,"shared repeated catalog consumers caused allocation/transfer work after stable ready inventory");
			const auto SampleStart=Clock::now();std::uint64_t SampledPixels=0;unsigned SampledMips=0,MaximumDecodedError=0;
			for (unsigned Index=0;Index<Count;++Index) {
				const auto Id=RenderTextureIdentity{1100+Index,1};const auto &Binding=Bindings[Index];
				if (!Binding.HasMipmaps) {
					Require(Binding.Texture==Cache.Find(Id) && !Binding.PreparedStorage,"denied catalog lost mandatory raw fallback");
					(void)CheckSampled(Sample(Gpu,Binding.Texture,0,Extent,Extent),*Pixels[Index],std::nullopt,0,Extent,Extent,0,"denied catalog fallback sampled wrong raw pixels");SampledPixels+=std::uint64_t(Extent)*Extent;++SampledMips;
				} else for (unsigned Level=0;Level<RawLayout->Count;++Level) {
					const auto &Mip=RawLayout->Levels[Level];const auto Actual=Sample(Gpu,Binding.Texture,Level,Mip.Width,Mip.Height);
					std::vector<std::uint8_t> Expected;if (Compressed) Expected=DecodeMip(Prepared[Index]->front(),Level);
					else Expected.assign(RawReference[Index].begin()+Mip.Offset,RawReference[Index].begin()+Mip.Offset+Mip.Width*Mip.Height*4);
					Require(Actual.size()==Expected.size(),"catalog sampled mip shape mismatch");
					MaximumDecodedError=std::max(MaximumDecodedError,CheckSampled(Actual,Expected,Binding.PreparedStorage,Level,Mip.Width,Mip.Height,Compressed?1u:0u,"catalog sampled wrong reference mip or native backing"));
					SampledPixels+=std::uint64_t(Mip.Width)*Mip.Height;++SampledMips;
				}
				std::cout<<"[Render:PreparedTextureCatalogSelection] Arm="<<Arm<<" Texture="<<Index<<" CurrentCompleteReady="<<Binding.HasMipmaps
					<<" FirstReadyOpportunity="<<FirstReadyOpportunity[Index]<<" PreparedStorage="<<(Binding.PreparedStorage?static_cast<int>(*Binding.PreparedStorage):-1)
					<<" PreparedBytes="<<Binding.PreparedBytes<<'\n';
			}
			const auto SampleHostMs=Milliseconds(SampleStart,Clock::now());
			const auto A=Cache.GetReadyPreparedAccounting();auto Ordered=ServiceTimes;std::ranges::sort(Ordered);double Total=0;for(const auto Value:Ordered) Total+=Value;
			const auto P=[&](unsigned Percent){return Ordered[std::min(Ordered.size()-1,(Ordered.size()*Percent+99)/100-1)];};
			const auto Median=Ordered.size()%2?Ordered[Ordered.size()/2]:(Ordered[Ordered.size()/2-1]+Ordered[Ordered.size()/2])*.5;
			std::cout<<"[Render:PreparedTextureCatalogResult] Arm="<<Arm<<" Compressed="<<Compressed<<" ViewBudget="<<ViewBudget
				<<" CurrentCompleteReadyViews="<<Ready<<" CandidateViews="<<Candidates<<" FallbackViews="<<Count-Ready<<" BaseLogicalBytes="<<A.BaseTextureLogicalBytes
				<<" ViewLogicalBytes="<<Cache.GetMaterialViewBytes()<<" PreparingLogicalBytes="<<A.PreparingTextureLogicalBytes<<" SourceHoldBytes="<<Cache.GetMaterialSourceBytes()
				<<" PreparedHoldBytes="<<Cache.GetPreparedSourceHoldBytes()<<" BaseStagingCapacityBytes="<<A.BaseUploadStagingCapacityBytes
				<<" MaterialStagingCapacityBytes="<<A.MaterialUploadRetainedCapacityBytes<<" PeakSourceBytes="<<PeakSource<<" PeakPreparedHoldBytes="<<PeakHold
				<<" PeakViewBytes="<<PeakView<<" PeakCandidateBytes="<<PeakCandidate<<" PeakGeneratedCpuPreparationBytes="<<PeakCpuPreparation
				<<" UploadedBytes="<<Metrics.UploadedBytes<<" OptionalUploadedBytes="<<Metrics.UploadedBytes-ProducerBaseBytes<<" UploadOperations="<<Metrics.UploadOperations
				<<" TextureCreations="<<Metrics.TextureCreations<<" MaterialEvictions="<<Cache.GetMaterialViewEvictions()<<" DeferredServiceCounter="<<Cache.GetDeferredMaterialViewUploads()
				<<" FallbackCounter="<<Cache.GetMaterialViewFallbacks()<<" ObservedNoProgressDeniedOpportunities="<<DeniedServiceOpportunities<<" ServiceOpportunities="<<ServiceTimes.size()
				<<" ServiceHostTotalMs="<<Total<<" ServiceHostMeanMs="<<Total/Ordered.size()<<" ServiceHostMedianMs="<<Median<<" ServiceHostP95Ms="<<P(95)<<" ServiceHostP99Ms="<<P(99)
				<<" ServiceHostMaxMs="<<Ordered.back()<<" BaseUploadHostMs="<<BaseUploadHostMs<<" DemandQueryHostMs="<<DemandQueryHostMs
				<<" SharedVerificationExtraService=1 SharedVerificationHostMs="<<SharedVerificationHostMs<<" SampleAndReadbackHostMs="<<SampleHostMs
				<<" SampledMips="<<SampledMips<<" SampledPixels="<<SampledPixels<<" MaximumDecodedError="<<MaximumDecodedError
				<<" Scope=DirectCache_LinearRGBA_ExistingBudget_NoCreatorDefault_NoPhysicalVRAM_NoGpuPassTime\n";
			RenderPublication Remove;for (unsigned Index=0;Index<Count;++Index) Remove.TextureRemoves.push_back({{1100+Index,1}});Cache.ApplyPublication(Remove);
			Require(Cache.GetMaterialViewBytes()==0 && Cache.GetMaterialSourceBytes()==0 && Cache.GetPreparedSourceHoldBytes()==0,"catalog removal did not drain cache-owned views/sources");
		};
		std::cout<<"[Render:PreparedTextureCatalogSetup] Extent="<<Extent<<" DistinctSources="<<Count<<" PatternVersion=1 SetupCookCalls=8 SetupCookMs="<<SetupCookMs
			<<" SetupRuntimeReferenceMs="<<SetupRuntimeReferenceMs<<" ProducerBaseBytes="<<ProducerBaseBytes<<" ProducerBc7Bytes="<<ProducerBc7Bytes
			<<" ProducerCookerRgbaReferenceBytes="<<ProducerCookerRgbaBytes<<" ProducerRuntimeReferenceBytes="<<ProducerRuntimeReferenceBytes
			<<" Scope=CommonFixtureProducerHolds_AllArms_NoPeakProcessRamClaim\n";
		Run("RawDefault",false,128ull*1024*1024,true);Run("Bc7Default",true,128ull*1024*1024,true);
		Run("RawPressure",false,4ull*1024*1024,false);Run("Bc7Pressure",true,4ull*1024*1024,false);
	}
	void CheckExtent(SDL_GPUDevice *Gpu,unsigned Extent) {
		using Clock=std::chrono::steady_clock;
		Require(SDL_GPUTextureSupportsFormat(Gpu,SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM,SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER),
			"direct extent probe requires actual BC7 sampler support");
		auto Pixels=std::make_shared<std::vector<std::uint8_t>>(std::size_t(Extent)*Extent*4);
		for (unsigned Y=0;Y<Extent;++Y) for (unsigned X=0;X<Extent;++X) {
			const auto At=(std::size_t(Y)*Extent+X)*4;
			(*Pixels)[At]=static_cast<std::uint8_t>((X*7+Y*3)&255);
			(*Pixels)[At+1]=static_cast<std::uint8_t>((X*3+Y*11)&255);
			(*Pixels)[At+2]=static_cast<std::uint8_t>(((X/4+Y/4)&1)?192:48);(*Pixels)[At+3]=255;
		}
		const std::array Keys{RenderPreparedTextureKey{}};
		const auto CookStart=Clock::now();const auto Prepared=CookPreparedTextureViews(Extent,Extent,*Pixels,RenderTextureDigest{9},Keys);
		const auto CookEnd=Clock::now();Require(Prepared.has_value(),"bounded direct extent cook failed");
		const auto &View=(*Prepared)->front();const RenderTextureIdentity Id{996,1};
		RenderPublication Initial{.Id=1,.FullResync=true,.Frame={.ViewportWidth=64,.ViewportHeight=64}};
		Initial.TextureCreates.push_back({Id,1,Extent,Extent,RenderTextureFormat::Rgba8Unorm,Pixels,*Prepared});
		bool PublicationAdmitted=true;RenderProjection Projection;
		try {(void)Projection.Apply(Initial);}catch(const std::invalid_argument&){PublicationAdmitted=false;}
		catch(const std::length_error&){PublicationAdmitted=false;}
		Require(PublicationAdmitted==(Extent!=4096),"direct extent publication boundary changed unexpectedly");
		Require(PublicationAdmitted || Projection.GetTextureCount()==0,"denied extent retained partial neutral texture state");
		SDLRendererMetrics Metrics;SDLTextureCache Cache(Gpu,&Metrics);
		struct Cleanup{SDLTextureCache &Cache;~Cleanup(){Cache.Destroy();}} CleanupValue{Cache};
		const auto UploadStart=Clock::now();Cache.ApplyPublication(Initial);(void)Cache.FindMaterialTexture(Id,false);
		unsigned Opportunities=0;std::uint64_t PeakHold=0;
		for (;Opportunities<128;++Opportunities) {
			SDLVisualUploadBudget Budget;Budget.Reset(true);const auto Before=Metrics.UploadedBytes;
			Cache.ApplyPublication(RenderPublication{},&Budget);
			Require(Metrics.UploadedBytes-Before<=SDLVisualUploadBudget::MaximumBytes,"direct extent exceeded upload service bytes");
			PeakHold=std::max(PeakHold,Cache.GetPreparedSourceHoldBytes());
			const auto Binding=Cache.FindMaterialTexture(Id,false);
			if (Binding.PreparedStorage) break;
		}
		const auto UploadEnd=Clock::now();const auto Binding=Cache.FindMaterialTexture(Id,false);
		Require(Opportunities<128 && Binding.PreparedStorage==RenderPreparedTextureStorage::Bc7RgbaUnorm,"direct extent did not complete actual BC7 binding");
		Require(Metrics.UploadedBytes==Pixels->size()+View.Bytes->size(),"direct extent actual upload accounting mismatch");
		std::uint64_t SampledPixels=0;unsigned MaximumError=0;
		for (unsigned Level=0;Level<View.Mips.size();++Level) {
			const auto &Mip=View.Mips[Level];const auto Expected=DecodeMip(View,Level);
			const auto Actual=Sample(Gpu,Binding.Texture,Level,Mip.Width,Mip.Height);Require(Actual.size()==Expected.size(),"direct extent sample size mismatch");
			MaximumError=std::max(MaximumError,CheckSampled(Actual,Expected,View.Storage,Level,Mip.Width,Mip.Height,1,"direct extent shader decoding/subresource sampling differs from exact decoder"));
			SampledPixels+=std::uint64_t(Mip.Width)*Mip.Height;
		}
		Require(MaximumError<=1,"direct extent GPU decoding/subresource sampling differs from the exact decoder");
		const auto A=Cache.GetReadyPreparedAccounting();const auto Ms=[](auto Start,auto End){return std::chrono::duration<double,std::milli>(End-Start).count();};
		std::cout<<"[Render:PreparedTextureExtent] Extent="<<Extent<<" PatternVersion=1 RawBaseLogicalBytes="<<A.BaseTextureLogicalBytes
			<<" ReadyPreparedLogicalBytes="<<Binding.PreparedBytes<<" UploadedBytes="<<Metrics.UploadedBytes<<" UploadOperations="<<Metrics.UploadOperations
			<<" UploadOpportunities="<<Opportunities+1<<" PeakObservedPreparedHoldBytes="<<PeakHold<<" CookMs="<<Ms(CookStart,CookEnd)
			<<" CacheUploadHostMs="<<Ms(UploadStart,UploadEnd)<<" Mips="<<View.Mips.size()<<" SampledPixels="<<SampledPixels
			<<" MaximumDecodedByteError="<<MaximumError<<" OrdinaryNeutralPublicationAdmitted="<<PublicationAdmitted
			<<" Scope=DirectSDLCache_NoCreatorAdmission_NoPhysicalVRAM_NoGpuPassTime\n";
	}
}
int main(int Count,char **Arguments) try {
	unsigned Extent=0;bool Catalog=false;
	if (Count!=1) {
		Require(Count==2,"expected no arguments or one bounded --extent/--catalog selector");
		const std::string_view Argument=Arguments[1];Catalog=Argument=="--catalog=512";
		Require(Catalog || Argument=="--extent=512" || Argument=="--extent=1024" || Argument=="--extent=2048" || Argument=="--extent=4096","unsupported direct extent/catalog selector");
		if (!Catalog) Extent=static_cast<unsigned>(std::stoul(std::string(Argument.substr(9))));
	}
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
#endif
	Require(SDL_InitSubSystem(SDL_INIT_VIDEO),SDL_GetError());
	const std::unique_ptr<SDL_GPUDevice,decltype(&SDL_DestroyGPUDevice)> Gpu(
		SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV,false,"vulkan"),SDL_DestroyGPUDevice);
	Require(Gpu!=nullptr,SDL_GetError());SamplerReadback Readback(Gpu.get());SamplingOracle=&Readback;
	Check(Gpu.get(),true);Check(Gpu.get());CheckFormatTransitions(Gpu.get());CheckPreparedWithoutRawHold(Gpu.get());CheckPreparedPressure(Gpu.get());
	if (Extent) CheckExtent(Gpu.get(),Extent);
	if (Catalog) CheckPreparedCatalog(Gpu.get());
	std::cout<<"[Render:PreparedTextureGpu] Bounded subresources, sampled mips, denial, fallback, resync and removal passed\n";
	return 0;
} catch (const std::exception &Error) { std::cerr<<"[Render:PreparedTextureGpu] "<<Error.what()<<'\n';return 1; }
