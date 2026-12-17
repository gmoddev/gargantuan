#pragma once

#include "render/sdl/SDLInstanceGpuCache.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include <SDL3/SDL.h>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace gargantuan::instance_upload_test {
	inline void Require(bool Value, const char *Message) {
		if (!Value) throw std::runtime_error(std::string("[Renderer:InstanceUploadTest] ") + Message);
	}
	inline void Gpu() {
		struct VideoOwner {
			VideoOwner() { Require(SDL_InitSubSystem(SDL_INIT_VIDEO), "SDL video startup failed"); }
			~VideoOwner() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
		} Video;
		std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> Device(
			SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB,
				false, nullptr), SDL_DestroyGPUDevice);
		Require(bool(Device), "GPU device unavailable");
		for (const bool Bounded : {false,true}) {
			SDLInstanceGpuCache Cache(Device.get(),1.f,Bounded);
			SDLRendererMetrics Metrics;
			const auto Upload = [&](bool Abort=false) {
				auto *Commands=SDL_AcquireGPUCommandBuffer(Device.get());
				Require(Commands,"copy command unavailable");
				try { Cache.Upload(Commands,&Metrics); }
				catch (...) { SDL_CancelGPUCommandBuffer(Commands); Cache.OnFrameAborted(); throw; }
				if (Abort) { SDL_CancelGPUCommandBuffer(Commands); Cache.OnFrameAborted(); return; }
				Require(SDL_SubmitGPUCommandBuffer(Commands),"upload submit failed");
				Cache.OnFrameSubmitted();
			};
			const auto Verify = [&] {
				const auto Size=static_cast<std::uint32_t>(Cache.GetRecords().SlotCount()*sizeof(SDLInstanceRecord));
				const SDL_GPUTransferBufferCreateInfo Info{.usage=SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,.size=Size};
				auto Release=[&](SDL_GPUTransferBuffer *Value){SDL_ReleaseGPUTransferBuffer(Device.get(),Value);};
				std::unique_ptr<SDL_GPUTransferBuffer,decltype(Release)> Download(SDL_CreateGPUTransferBuffer(Device.get(),&Info),Release);
				Require(bool(Download),"download allocation failed");
				auto *Commands=SDL_AcquireGPUCommandBuffer(Device.get()); Require(Commands,"download command unavailable");
				auto *Copy=SDL_BeginGPUCopyPass(Commands);
				if (!Copy) { SDL_CancelGPUCommandBuffer(Commands); Require(false,"download pass unavailable"); }
				const SDL_GPUBufferRegion Source{.buffer=Cache.GetBuffer(),.size=Size};
				const SDL_GPUTransferBufferLocation Target{.transfer_buffer=Download.get()};
				SDL_DownloadFromGPUBuffer(Copy,&Source,&Target); SDL_EndGPUCopyPass(Copy);
				auto *Fence=SDL_SubmitGPUCommandBufferAndAcquireFence(Commands); Require(Fence,"download submission failed");
				const auto Complete=SDL_WaitForGPUFences(Device.get(),true,&Fence,1); SDL_ReleaseGPUFence(Device.get(),Fence);
				Require(Complete,"download fence failed");
				const auto *Bytes=static_cast<const std::byte *>(SDL_MapGPUTransferBuffer(Device.get(),Download.get(),false));
				Require(Bytes,"completed download map failed");
				bool Equal=true;
				for (std::uint32_t Slot=0;Slot<Cache.GetRecords().SlotCount();++Slot)
					if (const auto *Record=Cache.GetRecords().Get(Slot))
						Equal &= std::memcmp(Bytes+std::size_t(Slot)*sizeof(SDLInstanceRecord),Record,sizeof(SDLInstanceRecord))==0;
				SDL_UnmapGPUTransferBuffer(Device.get(),Download.get());
				Require(Equal,"current active records differ from actual GPU bytes");
			};
			RenderPublication Full{.Id=1,.FullResync=true};
			for (std::uint32_t Slot=1;Slot<=50'000;++Slot) {
				RenderObjectCreate Create; Create.Item.Object={Slot,1}; Full.Creates.push_back(Create);
			}
			Require(Cache.Apply(Full),"full publication failed");
			Upload(true); Require(Cache.GetRecords().PlanUpload().Full,"cancelled initial upload lost full recovery");
			Upload(); Verify();
			const auto Before=Metrics.InstanceUploadBytes;
			RenderPublication Delta{.Id=2,.BaseId=1};
			for (std::uint32_t Slot=1;Slot<=50'000;Slot+=100) {
				RenderObjectUpdate Update; Update.Object=Update.Item.Object={Slot,1};
				Update.Item.ModelMatrix[3].x=3.f; Delta.Updates.push_back(Update);
			}
			Require(Cache.Apply(Delta),"fragmented delta failed"); Upload(); Verify();
			Require(Metrics.InstanceUploadBytes-Before==(Bounded?112'000u:11'200'000u),"fragmented upload traffic mismatch");
			const auto Quiet=Metrics.InstanceUploadBytes; Upload();
			Require(Metrics.InstanceUploadBytes==Quiet,"quiet cache uploaded bytes");
			RenderPublication Reuse{.Id=3,.BaseId=2};
			Reuse.Removes.push_back({{101,1}}); auto Create=Full.Creates[100]; Create.Item.Object.Generation=2;
			Reuse.Creates.push_back(Create);
			Require(Cache.Apply(Reuse) && !Cache.Find({101,1}) && Cache.Find({101,2}),"generation replacement failed");
			Upload(true); Require(Cache.GetRecords().PlanUpload().Full,"aborted sparse upload lost complete recovery");
			Upload(); Verify();
			Cache.Destroy(); Require(Cache.Apply(Full),"recreated owner rejected full resync"); Upload(); Verify();
			Require(SDL_WaitForGPUIdle(Device.get()),"owned GPU work did not finish");
		}
		std::cout<<"[Renderer:InstanceUploadTest] Full/sparse bytes, unchanged slots, quiet, generation reuse, abort and recreation PASS\n";
	}
}
