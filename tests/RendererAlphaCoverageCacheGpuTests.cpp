#include "gargantuan/render/SDLRenderer.hpp"
#include "render/sdl/SDLTextureCache.hpp"
#include "BenchmarkAllocationProbe.hpp"

#include <SDL3/SDL.h>
#include <cstring>
#include <iostream>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
	using namespace gargantuan;
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
	constexpr RenderTextureIdentity Identity{7101, 1};
	struct VideoGuard {
		VideoGuard() { Require(SDL_InitSubSystem(SDL_INIT_VIDEO), SDL_GetError()); }
		~VideoGuard() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
	};

	struct Fixture {
		SDLRendererMetrics Metrics;
		SDLTextureCache Cache;
		explicit Fixture(SDL_GPUDevice *Gpu) : Cache(Gpu, &Metrics) {}
		~Fixture() { Cache.Destroy(); }
		void Step(std::uint64_t Bytes = SDLVisualUploadBudget::MaximumBytes, unsigned Resources = 2, bool Draw = true) {
			if (Draw) Cache.BeginMaskDraw();
			SDLVisualUploadBudget Budget; Budget.Reset(true); Budget.Bytes = Bytes; Budget.Resources = Resources;
			Cache.ApplyPublication(RenderPublication{}, &Budget);
		}
		SDLMaterialTextureBinding Get(float Cutoff = .5f, float Factor = 1, bool Srgb = true,
			RenderTextureMinFilter Filter = RenderTextureMinFilter::Default, bool Constant = true) {
			RenderSamplerState Sampler; Sampler.MinFilter = Filter;
			return Cache.FindMaskedMaterialTexture(Identity, Srgb, Cutoff, Factor, Sampler, Constant);
		}
	};

	RenderPublication Source(std::uint64_t Revision = 1, bool Full = true, unsigned Size = 8) {
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Size * Size * 4, 129);
		RenderPublication Publication{.FullResync = Full};
		Publication.TextureCreates.push_back({Identity, Revision, Size, Size, RenderTextureFormat::Rgba8Unorm, Pixels});
		return Publication;
	}
	constexpr RenderTextureIdentity HdrIdentity{7201,1};
	void AddHdr(RenderPublication &Publication, std::uint64_t Revision = 1, unsigned Width = 4, unsigned Height = 4) {
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Width*Height*16);
		const float Value = 1;
		for (std::size_t At=0;At<Pixels->size();At+=4) std::memcpy(Pixels->data()+At,&Value,4);
		Publication.TextureCreates.push_back({HdrIdentity,Revision,Width,Height,RenderTextureFormat::Rgba32Float,Pixels});
	}

	void Warm(Fixture &Value, float Cutoff = .5f, float Factor = 1, bool Srgb = true) {
		(void)Value.Get(Cutoff, Factor, Srgb);
		for (unsigned Attempt = 0; Attempt < 32; ++Attempt) {
			Value.Step();
			if (Value.Get(Cutoff, Factor, Srgb).HasMipmaps) return;
		}
		throw std::runtime_error("Coverage view did not become ready within the bounded fixture");
	}

	void CheckDeferredAllocations(SDL_GPUDevice *Gpu) {
		BenchmarkAllocationProbe::Counts EmptyCache;
		for (const unsigned Count : {0u, 1u, 32u, 512u}) {
			Fixture Value(Gpu);
			RenderPublication Initial{.FullResync = true};
			auto Pixels = std::make_shared<const std::vector<std::uint8_t>>(4, 255);
			for (unsigned Index = 0; Index < Count; ++Index)
				Initial.TextureCreates.push_back({{8100 + Index, 1}, 1, 1, 1, RenderTextureFormat::Rgba8Unorm, Pixels});
			Value.Cache.ApplyPublication(Initial);
			RenderPublication Empty;
			BenchmarkAllocationProbe::Counts Idle;
			{
				BenchmarkAllocationProbe::Scope Scope(Idle);
				Value.Cache.ApplyPublication(Empty);
			}
			if (!Count) EmptyCache = Idle;
			// Debug standard libraries may allocate empty-container proxies. The
			// resident case must match the same empty-cache preparation baseline.
			Require(Idle.Calls == EmptyCache.Calls && Idle.Bytes == EmptyCache.Bytes,
				"resident textures without deferred views must not add empty-queue scratch allocations");
			if (!Count) continue;
			const RenderTextureIdentity Requested{8100 + Count - 1, 1};
			Require(!Value.Cache.FindMaterialTexture(Requested, true).NativeSrgb, "requested view starts deferred");
			SDLVisualUploadBudget Budget;
			Budget.Reset(true); Budget.Resources = 0;
			BenchmarkAllocationProbe::Counts Pending;
			{
				BenchmarkAllocationProbe::Scope Scope(Pending);
				Value.Cache.ApplyPublication(Empty, &Budget);
			}
			Require(Pending.Calls > Idle.Calls && !Value.Cache.FindMaterialTexture(Requested, true).NativeSrgb,
				"a nonempty deferred queue still reserves scratch and preserves a resource-denied request");
			Budget.Reset(true);
			Value.Cache.ApplyPublication(Empty, &Budget);
			Require(Value.Cache.FindMaterialTexture(Requested, true).NativeSrgb,
				"a deferred request retries and completes after its resource budget is restored");
			// Drain the acknowledged candidate's already-queued retry marker.
			Value.Cache.ApplyPublication(Empty, &Budget);
			BenchmarkAllocationProbe::Counts Ready;
			{
				BenchmarkAllocationProbe::Scope Scope(Ready);
				Value.Cache.ApplyPublication(Empty);
			}
			Require(Ready.Calls == EmptyCache.Calls && Ready.Bytes == EmptyCache.Bytes,
				"a completed deferred queue returns to the empty-cache allocation baseline");
			std::cout << "[Renderer:AlphaCoverageCache] textures=" << Count << " idleCalls=" << Idle.Calls
				<< " idleBytes=" << Idle.Bytes << " pendingCalls=" << Pending.Calls
				<< " pendingBytes=" << Pending.Bytes << " readyCalls=" << Ready.Calls
				<< " readyBytes=" << Ready.Bytes << '\n';
		}
	}

	void CheckCache(SDL_GPUDevice *Gpu) {
		Fixture Value(Gpu);
		Value.Cache.ApplyPublication(Source());
		(void)Value.Cache.FindMaterialTexture(Identity, true);
		for (unsigned At = 0; At < 12 && !Value.Cache.FindMaterialTexture(Identity, true).HasMipmaps; ++At) Value.Step();
		Require(Value.Cache.FindMaterialTexture(Identity, true).HasMipmaps, "ordinary sRGB baseline must be complete");
		const auto Generation = Value.Cache.GetMaskViewGeneration(), Textures = Value.Metrics.TextureCreations;
		for (const auto Filter : {RenderTextureMinFilter::Nearest, RenderTextureMinFilter::Linear})
			Require(!Value.Get(.5f, 1, true, Filter).HasMipmaps, "authored unmipped filter must opt out");
		Require(!Value.Get(.5f, 1, true, RenderTextureMinFilter::Default, false).HasMipmaps &&
			!Value.Get(0).HasMipmaps && !Value.Get(.8f, .5f).HasMipmaps, "unsupported/trivial alpha must keep level zero");
		Value.Step();
		Require(Value.Metrics.TextureCreations == Textures && Value.Cache.GetMaskViewGeneration() == Generation,
			"opt-outs must not allocate coverage views or alter the mask epoch");
		(void)Value.Get();
		for (unsigned At = 0; At < 3; ++At) {
			Value.Step(16, 1);
			Require(!Value.Get().HasMipmaps && Value.Cache.GetMaskViewGeneration() == Generation,
				"partially uploaded coverage candidates must remain invisible and must not commit an epoch");
		}
		Require(Value.Cache.GetMaterialPreparationBytes() != 0, "partial fixture must hold an actual candidate");
		const auto PartialBytes = Value.Cache.GetMaterialPreparationBytes();
		for (unsigned At = 0; At < 3; ++At) {
			Value.Step(8, 1, false);
			Require(Value.Cache.GetMaterialPreparationBytes() == PartialBytes && Value.Cache.GetMaskViewGeneration() == Generation,
				"publication-only partial uploads must retain the candidate without aging actual draw demand");
		}
		Warm(Value);
		const auto Ready = Value.Get();
		const auto Epoch = Value.Cache.GetMaskViewGeneration();
		Require(Ready.HasMipmaps && Ready.NativeSrgb && Epoch > Generation &&
			Ready.Texture != Value.Cache.FindMaterialTexture(Identity, true).Texture,
			"coverage view must be a distinct, committed material-purpose representation");
		Warm(Value, .5f, .5f);
		Require(Value.Get(.5f, .5f).Texture != Ready.Texture, "constant-factor variants must not alias");
		Warm(Value, .4f); Warm(Value, .3f);
		for (unsigned At = 0; At < 5; ++At) {
			(void)Value.Get(); (void)Value.Get(.5f, .5f); (void)Value.Get(.4f); (void)Value.Get(.3f); (void)Value.Get(.2f);
			Value.Step();
		}
		Require(!Value.Get(.2f).HasMipmaps, "fifth simultaneous variant must use the bounded level-zero fallback");
		for (unsigned At = 0; At < 32 && !Value.Get(.2f, 1, false).HasMipmaps; ++At) {
			(void)Value.Get(.5f, .5f); (void)Value.Get(.4f); (void)Value.Get(.3f);
			Value.Step();
		}
		Require(Value.Get(.2f, 1, false).HasMipmaps && !Value.Get(.2f, 1, false).NativeSrgb,
			"retired variants must make room for a distinct linear-color coverage view");
		const auto Layout = *GetMaterialMipLayout(8, 8, 1024);
		Require(Value.Cache.GetMaterialViewBytes() <= Layout.Bytes * 6,
			"two ordinary views and four coverage views must bound steady per-source memory");

		const auto PriorEpoch = Value.Cache.GetMaskViewGeneration();
		RenderPublication Update;
		Update.TextureUpdates.push_back({Identity, 2, 0, 0, 8, 8,
			std::make_shared<const std::vector<std::uint8_t>>(8 * 8 * 4, 255)});
		SDLVisualUploadBudget Budget; Budget.Reset(true);
		Value.Cache.ApplyPublication(Update, &Budget);
		for (const auto Srgb : {false, true}) {
			const auto Fallback = Value.Get(.2f, 1, Srgb);
			Require(!Fallback.HasMipmaps && !Fallback.NativeSrgb && Fallback.Texture == Value.Cache.Find(Identity),
				"pending coverage must bind the current raw source for both color-space keys");
			for (const auto Filter : {RenderTextureMinFilter::Nearest,RenderTextureMinFilter::Linear}) {
				const auto Unmipped = Value.Get(.2f,1,Srgb,Filter);
				Require(Unmipped.Texture==Value.Cache.Find(Identity) && !Unmipped.NativeSrgb && !Unmipped.HasMipmaps,
					"authored opt-out must never expose a stale ordinary alpha revision");
			}
			const auto Disabled=Value.Get(.2f,1,Srgb,RenderTextureMinFilter::Default,false);
			Require(Disabled.Texture==Value.Cache.Find(Identity) && !Disabled.NativeSrgb && !Disabled.HasMipmaps,
				"local Off/unsupported vertex fallback must use current base alpha for both color spaces");
		}
		Warm(Value, .2f, 1, false);
		Require(Value.Cache.GetMaskViewGeneration() > PriorEpoch, "new coverage revision must invalidate mask-shadow reuse");
		const auto BeforeRemove = Value.Cache.GetMaskViewGeneration();
		RenderPublication Remove; Remove.TextureRemoves.push_back({Identity});
		Value.Cache.ApplyPublication(Remove);
		Require(!Value.Cache.Find(Identity) && Value.Cache.GetMaterialViewBytes() == 0 &&
			Value.Cache.GetMaterialPreparationBytes() == 0 && Value.Cache.GetMaskViewGeneration() > BeforeRemove,
			"source removal must release ready/candidate coverage state and advance its epoch");
		Value.Cache.ApplyPublication(Source(3)); Warm(Value);
		const auto BeforeResync = Value.Cache.GetMaskViewGeneration();
		Value.Cache.ApplyPublication(Source(4));
		Require(!Value.Get().HasMipmaps && Value.Cache.GetMaskViewGeneration() > BeforeResync,
			"full resync must retire previous-scope corrected views before new admission");
		SDL_WaitForGPUIdle(Gpu);
	}

	void CheckPublicationOnlyProgress(SDL_GPUDevice *Gpu) {
		Fixture Value(Gpu);
		Value.Cache.ApplyPublication(Source(1, true, 256));
		(void)Value.Get();
		bool Ready = false;
		for (unsigned Draw = 0; Draw < 16 && !Ready; ++Draw) {
			Value.Step();
			(void)Value.Get();
			// Gameplay can publish several immutable snapshots between captures.
			// These are preparation opportunities, not unused camera draws.
			for (unsigned Publication = 0; Publication < 4; ++Publication)
				Value.Step(SDLVisualUploadBudget::MaximumBytes, 2, false);
			Ready = Value.Get().HasMipmaps;
		}
		Require(Ready && Value.Cache.GetMaskViewGeneration() != 0,
			"256-square coverage preparation must complete across multiple publications between actual draws");
		// A different pending variant must still cancel after genuinely unused draws.
		(void)Value.Get(.4f);
		Value.Step(8, 1);
		Require(Value.Cache.GetMaterialPreparationBytes() != 0, "unused-draw cancellation needs an actual candidate");
		Value.Step(8, 1);
		Value.Step(8, 1);
		Require(Value.Cache.GetMaterialPreparationBytes() == 0,
			"bounded pending coverage work must retire after more than one actual unused draw");
		SDL_WaitForGPUIdle(Gpu);
	}

	void CheckFilteredAllocation(SDL_GPUDevice *Gpu, bool BaseOnly) {
		Fixture Value(Gpu);
		const unsigned Size = BaseOnly ? 8 : 64;
		auto Publication = Source(1,true,Size);
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(Size*Size*4,0);
		if (BaseOnly) (*Pixels)[(3*Size+3)*4+3]=255;
		else for (unsigned Y=16;Y<48;++Y) for(unsigned X=16;X<48;++X) (*Pixels)[(Y*Size+X)*4+3]=255;
		Publication.TextureCreates.front().Pixels = Pixels;
		Value.Cache.ApplyPublication(Publication);
		for (unsigned At=0;At<32 && !Value.Cache.FindMaterialTexture(Identity,true).HasMipmaps;++At) Value.Step();
		Require(Value.Cache.FindMaterialTexture(Identity,true).HasMipmaps,"ordinary baseline must warm before allocation accounting");
		const auto BaselineBytes=Value.Cache.GetMaterialViewBytes(), BaselineCreates=Value.Metrics.TextureCreations;
		(void)Value.Get();
		Value.Step(SDLVisualUploadBudget::MaximumBytes,1);
		if (!BaseOnly) Require(Value.Cache.GetMaterialPreparationBytes()==GetMaterialMipLayout(Size,Size,65536)->Bytes &&
			Value.Cache.GetMaterialViewBytes()==BaselineBytes && Value.Metrics.TextureCreations==BaselineCreates,
			"coverage CPU allocation must retain full-chain accounting without allocating an unvalidated GPU chain");
		for(unsigned At=0;At<32;++At) { (void)Value.Get(); Value.Step(); }
		if (BaseOnly) Require(!Value.Get().HasMipmaps && Value.Metrics.TextureCreations==BaselineCreates &&
			Value.Cache.GetMaterialViewBytes()==BaselineBytes && Value.Cache.GetMaskViewGeneration()==0,
			"a base-only valid prefix must retain the cheap fallback without coverage GPU allocation");
		else Require(Value.Get().HasMipmaps && Value.Cache.GetMaterialViewBytes()>BaselineBytes &&
			Value.Cache.GetMaterialViewBytes()-BaselineBytes<GetMaterialMipLayout(Size,Size,65536)->Bytes,
			"GPU coverage backing must contain only the validated prefix, excluding the invalid coarse tail");
		Require(Value.Cache.GetMaterialPreparationBytes()==0,"full CPU allocation ledger must clear after completion/fallback");
		RenderPublication Remove;Remove.TextureRemoves.push_back({Identity});Value.Cache.ApplyPublication(Remove);
		Require(Value.Cache.GetMaterialViewBytes()==0 && Value.Cache.GetMaterialPreparationBytes()==0,
			"truncated GPU and full CPU ledgers must both clear on removal");
		SDL_WaitForGPUIdle(Gpu);
	}

	void CheckExactFullResync(SDL_GPUDevice *Gpu) {
		Fixture Value(Gpu);
		auto Initial=Source(); AddHdr(Initial);
		Value.Cache.ApplyPublication(Initial); Warm(Value);
		const auto Raw=Value.Cache.Find(Identity), Hdr=Value.Cache.Find(HdrIdentity), Mask=Value.Get().Texture;
		const auto Generation=Value.Cache.GetResidencyGeneration(), MaskGeneration=Value.Cache.GetMaskViewGeneration();
		const auto ViewBytes=Value.Cache.GetMaterialViewBytes(), SourceBytes=Value.Cache.GetMaterialSourceBytes();
		const auto Creates=Value.Metrics.TextureCreations, Uploaded=Value.Metrics.UploadedBytes;
		Require(SourceBytes==8*8*4,"weak HDR proof must not retain or charge Float CPU pixels");
		auto Equal=Source(); AddHdr(Equal);
		Require(Equal.TextureCreates.back().Pixels!=Initial.TextureCreates.back().Pixels,"positive proof needs distinct but equal HDR vectors");
		Value.Cache.ApplyPublication(Equal);
		Require(Value.Cache.Find(Identity)==Raw && Value.Cache.Find(HdrIdentity)==Hdr && Value.Get().Texture==Mask &&
			Value.Cache.GetResidencyGeneration()==Generation && Value.Cache.GetMaskViewGeneration()==MaskGeneration &&
			Value.Metrics.TextureCreations==Creates && Value.Metrics.UploadedBytes==Uploaded &&
			Value.Cache.GetMaterialViewBytes()==ViewBytes && Value.Cache.GetMaterialSourceBytes()==SourceBytes &&
			Value.Cache.GetMaterialPreparationBytes()==0,
			"exact complete RGBA8/HDR resync must preserve raw/private backings, epochs, uploads and byte ledgers");
		Initial.TextureCreates.clear();
		auto Again=Source(); AddHdr(Again); Value.Cache.ApplyPublication(Again);
		Require(Value.Cache.GetResidencyGeneration()==Generation && Value.Metrics.TextureCreations==Creates,
			"reuse must refresh weak witnesses to the incoming immutable source ownership");
		// Full Float replacements are proof-capable; a partial Float patch is not.
		RenderPublication Update;
		Update.TextureUpdates.push_back({HdrIdentity,2,0,0,4,4,Again.TextureCreates.back().Pixels});
		Value.Cache.ApplyPublication(Update);
		auto Updated=Source();AddHdr(Updated,2);const auto BeforeUpdated=Value.Metrics.UploadedBytes;
		Value.Cache.ApplyPublication(Updated);
		Require(Value.Cache.GetResidencyGeneration()==Generation && Value.Metrics.UploadedBytes==BeforeUpdated &&
			Value.Cache.GetMaterialSourceBytes()==SourceBytes,"full Float upload must refresh a weak, uncharged complete-source witness");
		RenderPublication Remove;Remove.TextureRemoves={{Identity},{HdrIdentity}};Value.Cache.ApplyPublication(Remove);
		Require(Value.Cache.GetMaterialViewBytes()==0 && Value.Cache.GetMaterialSourceBytes()==0 &&
			Value.Cache.GetMaterialPreparationBytes()==0,"reuse must preserve normal removal ledger cleanup");
		SDL_WaitForGPUIdle(Gpu);
	}

	void CheckRejectedFullResync(SDL_GPUDevice *Gpu, unsigned Reason) {
		Fixture Value(Gpu);
		auto Initial=Source();AddHdr(Initial);Value.Cache.ApplyPublication(Initial);
		auto Changed=Source();AddHdr(Changed);
		if(Reason==0) {
			auto Pixels=std::make_shared<std::vector<std::uint8_t>>(*Changed.TextureCreates.front().Pixels);
			(*Pixels)[0]^=1;Changed.TextureCreates.front().Pixels=Pixels;
		} else if(Reason==1) { Changed.TextureCreates.back().Width=8;Changed.TextureCreates.back().Height=2; }
		else if(Reason==2) Changed.TextureCreates.front().Revision=2;
		else if(Reason==3) Changed.TextureCreates.pop_back();
		else if(Reason==4) { auto Added=Changed.TextureCreates.back();Added.Texture={7202,1};Changed.TextureCreates.push_back(Added); }
		else if(Reason==5) Initial.TextureCreates.back().Pixels.reset();
		else if(Reason==6) {
			auto Patch=std::make_shared<std::vector<std::uint8_t>>(Initial.TextureCreates.back().Pixels->begin(),Initial.TextureCreates.back().Pixels->begin()+16);
			const float Component=2;std::memcpy(Patch->data(),&Component,4);
			RenderPublication Update;Update.TextureUpdates.push_back({HdrIdentity,2,0,0,1,1,Patch});Value.Cache.ApplyPublication(Update);
			auto Complete=std::make_shared<std::vector<std::uint8_t>>(*Changed.TextureCreates.back().Pixels);
			std::copy(Patch->begin(),Patch->end(),Complete->begin());Changed.TextureCreates.back().Pixels=Complete;Changed.TextureCreates.back().Revision=2;
		}
		else { Changed.TextureCreates.back().Format=RenderTextureFormat::Rgba8Unorm;Changed.TextureCreates.back().Width=8;Changed.TextureCreates.back().Height=8; }
		const auto Generation=Value.Cache.GetResidencyGeneration(),Creates=Value.Metrics.TextureCreations,Uploaded=Value.Metrics.UploadedBytes;
		std::uint64_t ExpectedSourceBytes=0;
		for(const auto &Create:Changed.TextureCreates) if(Create.Format==RenderTextureFormat::Rgba8Unorm) ExpectedSourceBytes+=Create.Pixels->size();
		Value.Cache.ApplyPublication(Changed);
		Require(Value.Cache.GetResidencyGeneration()>Generation &&
			Value.Metrics.TextureCreations==Creates+Changed.TextureCreates.size() && Value.Metrics.UploadedBytes>Uploaded &&
			Value.Cache.GetMaterialSourceBytes()==ExpectedSourceBytes && Value.Cache.GetMaterialPreparationBytes()==0,
			"changed bytes/metadata/set or missing complete HDR witness must retain ordinary full-clear/recreate semantics");
		SDL_WaitForGPUIdle(Gpu);
	}
}

int main() try {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	VideoGuard Video;
	const auto Formats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB;
	{
		const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Gpu(
			SDL_CreateGPUDevice(Formats, false, nullptr), SDL_DestroyGPUDevice);
		Require(Gpu != nullptr, SDL_GetError());
		CheckDeferredAllocations(Gpu.get());
		CheckCache(Gpu.get());
		CheckPublicationOnlyProgress(Gpu.get());
		CheckFilteredAllocation(Gpu.get(),false);
		CheckFilteredAllocation(Gpu.get(),true);
		CheckExactFullResync(Gpu.get());
		for(unsigned Reason=0;Reason<8;++Reason) CheckRejectedFullResync(Gpu.get(),Reason);
	}
	std::cout << "[Renderer:AlphaCoverageCache] Partial upload, identities, cap, update/removal and epoch lifecycle passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Renderer:AlphaCoverageCache] " << Error.what() << '\n';
	return 1;
}
