#include "render/sdl/SDLTextureCache.hpp"
#include "render/sdl/SDLMaterialMips.hpp"

#include "gargantuan/render/SDLRenderer.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <limits>
#include <new>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace gargantuan {
	namespace {
		constexpr std::uint32_t MATERIAL_CHAIN_LIMIT = 8u * 1024 * 1024;
		constexpr std::uint8_t LINEAR_VIEW = 1u;
		constexpr std::uint8_t SRGB_VIEW = 2u;
		SDL_GPUTextureFormat PreparedFormat(RenderPreparedTextureStorage Storage) {
			using S=RenderPreparedTextureStorage;
			switch (Storage) {
			case S::Rgba8Unorm:return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			case S::Rgba8Srgb:return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
			case S::Bc1RgbaUnorm:return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM;
			case S::Bc1RgbaSrgb:return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM_SRGB;
			case S::Bc3RgbaUnorm:return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
			case S::Bc3RgbaSrgb:return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM_SRGB;
			case S::Bc7RgbaUnorm:return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
			case S::Bc7RgbaSrgb:return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM_SRGB;
			default:return SDL_GPU_TEXTUREFORMAT_INVALID;
			}
		}
	}
	SDLTextureCache::Entry SDLTextureCache::CreateEntry(
		std::uint32_t Width, std::uint32_t Height, std::uint64_t Revision, RenderTextureFormat Format
	) {
		const auto PixelCount = static_cast<std::uint64_t>(Width) * Height;
		const auto PixelBytes = GetRenderTexturePixelBytes(Format);
		if (PixelBytes == 0 || PixelCount > std::numeric_limits<std::uint32_t>::max() / PixelBytes)
			throw std::length_error("Texture exceeds the SDL GPU transfer-buffer size limit");
		const auto NativeFormat = Format == RenderTextureFormat::Rgba32Float
			? SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
		if (!SDL_GPUTextureSupportsFormat(Gpu, NativeFormat, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER))
			throw std::runtime_error("[Render:Texture] Required source texture format is unavailable");
		const SDL_GPUTextureCreateInfo TextureInfo{
			.type = SDL_GPU_TEXTURETYPE_2D,
			.format = NativeFormat,
			.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
			.width = Width,
			.height = Height,
			.layer_count_or_depth = 1,
			.num_levels = 1,
		};
		Entry Value{
			.Texture = SDL_CreateGPUTexture(Gpu, &TextureInfo),
			.Revision = Revision,
			.Width = Width,
			.Height = Height,
			.Format = Format,
		};
		if (!Value.Texture)
			throw std::runtime_error(std::format("Failed to create resident texture: {}", SDL_GetError()));
		if (Metrics) ++Metrics->TextureCreations;
		const SDL_GPUTransferBufferCreateInfo TransferInfo{
			.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
			.size = static_cast<std::uint32_t>(PixelCount * PixelBytes),
		};
		Value.TransferBuffer = SDL_CreateGPUTransferBuffer(Gpu, &TransferInfo);
		if (!Value.TransferBuffer) {
			DestroyEntry(Value);
			throw std::runtime_error(std::format("Failed to create texture transfer buffer: {}", SDL_GetError()));
		}
		BaseUploadStagingBytes += static_cast<std::uint32_t>(PixelCount * PixelBytes);
		if (Metrics) ++Metrics->TransferBufferCreations;
		return Value;
	}

	void SDLTextureCache::DestroyView(MaterialView &View) {
		const auto Coverage = View.Coverage;
		CancelPreparation(View);
		if (View.Texture) {
			BumpMaterialViewGeneration();
			if (Coverage) ++MaskViewGeneration;
			SDL_ReleaseGPUTexture(Gpu, View.Texture);
			MaterialViewBytes -= View.Bytes;
			if (Metrics) ++Metrics->TextureReleases;
		}
		View = {};
		View.Coverage = Coverage;
	}

	void SDLTextureCache::CancelPreparation(MaterialView &View) {
		if (!View.Preparing) return;
		if (View.Preparing->Texture) {
			SDL_ReleaseGPUTexture(Gpu, View.Preparing->Texture);
			MaterialViewBytes -= View.Preparing->UploadLayout.Bytes;
			if (Metrics) ++Metrics->TextureReleases;
		}
		if (View.Preparing->PublishedBytes) PreparedSourceHoldBytes-=View.Preparing->PublishedBytes->size();
		else MaterialPreparationBytes -= View.Preparing->Layout.Bytes;
		View.Preparing.reset();
	}

	void SDLTextureCache::DropRetainedSource(Entry &Value) {
		if (const auto *Source = Value.GetSource()) MaterialSourceBytes -= Source->size();
		Value.Source.reset();
		Value.PatchedSource.reset();
	}

	void SDLTextureCache::ForgetSource(Entry &Value) {
		DropRetainedSource(Value);
		Value.SourceBacking.reset();
		Value.SourceBackingRevision = 0;
	}

	bool SDLTextureCache::EvictRetainedSources(std::uint64_t RequiredBytes, Entry &Except) {
		if (RequiredBytes > MaterialSourceBudget) return false;
		if (PreparedSourceHoldBytes>MaterialSourceBudget-RequiredBytes) return false;
		RequiredBytes+=PreparedSourceHoldBytes;
		while (RequiredBytes > MaterialSourceBudget - TerrainPaletteSourceBytes)
			if (!EvictStaleTerrainPalette()) return false;
		while (MaterialSourceBytes > MaterialSourceBudget - TerrainPaletteSourceBytes - RequiredBytes) {
			Entry *Oldest = nullptr;
			RenderTextureIdentity OldestId{};
			for (auto &[Identity, Candidate] : Textures) {
				if (&Candidate == &Except || !Candidate.GetSource() || Candidate.PendingViews ||
					(Candidate.LastDemandEpoch != 0 && Candidate.LastDemandEpoch >=
					 (MaterialEpoch > 1 ? MaterialEpoch - 1 : MaterialEpoch))) continue;
				if (!Oldest || Candidate.LastDemandEpoch < Oldest->LastDemandEpoch ||
					(Candidate.LastDemandEpoch == Oldest->LastDemandEpoch && Identity < OldestId)) {
					Oldest = &Candidate;
					OldestId = Identity;
				}
			}
			if (!Oldest) {
				if (EvictStaleTerrainPalette()) continue;
				return false;
			}
			DropRetainedSource(*Oldest);
			++MaterialSourceEvictions;
		}
		return true;
	}

	bool SDLTextureCache::TryRetainSource(Entry &Value, std::uint64_t Revision) {
		if (Value.GetSource()) return true;
		if (Value.Format != RenderTextureFormat::Rgba8Unorm || Value.SourceBackingRevision != Revision)
			return false;
		auto Backing = Value.SourceBacking.lock();
		if (!Backing || Backing->size() > MATERIAL_CHAIN_LIMIT ||
			Backing->size() != static_cast<std::uint64_t>(Value.Width) * Value.Height * 4u ||
			!EvictRetainedSources(Backing->size(), Value)) return false;
		MaterialSourceBytes += Backing->size();
		Value.Source = std::move(Backing);
		++MaterialSourceRehydrates;
		return true;
	}

	void SDLTextureCache::RetainSource(Entry &Value, const std::shared_ptr<const std::vector<std::uint8_t>> &Pixels,
		std::uint64_t Revision) {
		ForgetSource(Value);
		Value.SourceBacking = Pixels;
		Value.SourceBackingRevision = Revision;
		// All formats may prove an unchanged complete source while its producer
		// still owns the immutable bytes. Only RGBA8 participates in CPU retention.
		if (Value.Format != RenderTextureFormat::Rgba8Unorm) return;
		if (Pixels->size() > MATERIAL_CHAIN_LIMIT)
			return;
		if (Pixels->size() <= MaterialSourceBudget - GetMaterialSourceBytes()) {
			Value.Source = Pixels;
			MaterialSourceBytes += Pixels->size();
		} else if (Value.LastDemandEpoch != 0 && EvictRetainedSources(Pixels->size(), Value)) {
			Value.Source = Pixels;
			MaterialSourceBytes += Pixels->size();
		}
	}

	void SDLTextureCache::UpdateSource(Entry &Value, const RenderTextureUpdate &Update) {
		if (Update.X == 0 && Update.Y == 0 && Update.Width == Value.Width && Update.Height == Value.Height) {
			RetainSource(Value, Update.Pixels, Update.Revision);
			return;
		}
		if (!Value.GetSource() && !TryRetainSource(Value, Value.Revision)) {
			ForgetSource(Value);
			return;
		}
		if (!Value.PatchedSource) {
			try {
				Value.PatchedSource = std::make_unique<std::vector<std::uint8_t>>(*Value.Source);
			} catch (const std::bad_alloc &) {
				ForgetSource(Value);
				return;
			}
			Value.Source.reset();
			Value.SourceBacking.reset();
			Value.SourceBackingRevision = 0;
		}
		const auto PatchStride = static_cast<std::size_t>(Update.Width) * 4;
		for (std::size_t Y = 0; Y < Update.Height; ++Y) {
			const auto Offset = ((Update.Y + Y) * Value.Width + Update.X) * 4;
			std::memcpy(Value.PatchedSource->data() + Offset, Update.Pixels->data() + Y * PatchStride, PatchStride);
		}
	}

	void SDLTextureCache::QueueMaterialViews(Entry &Value, std::uint8_t Requested) {
		if (Value.Format != RenderTextureFormat::Rgba8Unorm) return;
		Value.RequestedViews |= Requested;
		for (unsigned Index = 0; Index < Value.Views.size(); ++Index) {
			const auto Flag = static_cast<std::uint8_t>(1u << Index);
			if (!(Requested & Flag) || (Value.PendingViews & Flag)) continue;
			auto &View = Value.Views[Index];
			if (View.AttemptedRevision == Value.Revision || (Index == 0 && Value.Width == 1 && Value.Height == 1)) continue;
			const auto Fallback = [&] {
				if (BoundedPreparation) CancelPreparation(View); else DestroyView(View);
				View.AttemptedRevision = Value.Revision;
				++MaterialViewFallbacks;
			};
			if (!Value.GetSource() && Value.PreparedBacking.expired() && (Value.SourceBackingRevision != Value.Revision ||
				Value.SourceBacking.expired())) {
				Fallback();
				continue;
			}
			if (!Value.PendingViews) {
				try {
					PendingMaterialEntries.push_back(&Value);
				} catch (const std::bad_alloc &) {
					Fallback();
					continue;
				}
			}
			Value.PendingViews |= Flag;
		}
	}

	void SDLTextureCache::QueueMaskedDemands() {
		for (auto &[Identity, Value] : Textures) {
			(void)Identity;
			for (unsigned Index = 2; Index < Value.Views.size(); ++Index) {
				auto &View = Value.Views[Index];
				if (MaskDrawEpoch <= 1 || View.LastMaskDrawEpoch >= MaskDrawEpoch - 1) continue;
				CancelPreparation(View);
				const auto Flag = static_cast<std::uint8_t>(1u << Index);
				Value.RequestedViews &= ~Flag; Value.DeferredViews &= ~Flag;
			}
			for (auto &Demand : Value.MaskDemands) {
				if (!Demand.Key) continue;
				if (MaskDrawEpoch > 1 && Demand.DrawEpoch < MaskDrawEpoch - 1) { Demand = {}; continue; }
				unsigned Selected = static_cast<unsigned>(Value.Views.size());
				for (unsigned Index = 2; Index < Value.Views.size(); ++Index)
					if (Value.Views[Index].Coverage == Demand.Key) { Selected = Index; break; }
				if (Selected == Value.Views.size()) {
					for (unsigned Index = 2; Index < Value.Views.size(); ++Index) {
						const auto &View = Value.Views[Index];
						if (!View.Coverage) { Selected = Index; break; }
						if (!View.Preparing && !(Value.PendingViews & (1u << Index)) &&
							(MaskDrawEpoch <= 1 || View.LastMaskDrawEpoch < MaskDrawEpoch - 1) &&
							(Selected == Value.Views.size() || View.LastMaskDrawEpoch < Value.Views[Selected].LastMaskDrawEpoch))
							Selected = Index;
					}
					if (Selected == Value.Views.size()) continue;
					DestroyView(Value.Views[Selected]);
					const auto Flag = static_cast<std::uint8_t>(1u << Selected);
					Value.RequestedViews &= ~Flag; Value.DeferredViews &= ~Flag;
					Value.Views[Selected].Coverage = Demand.Key;
				}
				Value.Views[Selected].LastUsedEpoch = MaterialEpoch;
				Value.Views[Selected].LastMaskDrawEpoch = Demand.DrawEpoch;
				Value.LastDemandEpoch = MaterialEpoch;
				QueueMaterialViews(Value, static_cast<std::uint8_t>(1u << Selected));
				Demand = {};
			}
		}
	}

	void SDLTextureCache::QueueMaterial(const RenderMaterialState &Material) {
		const auto Queue = [&](const auto &Texture, std::uint8_t View) {
			if (!Texture) return;
			const auto Found = Textures.find(*Texture);
			if (Found != Textures.end()) {
				Found->second.LastDemandEpoch = MaterialEpoch;
				QueueMaterialViews(Found->second, View);
			}
		};
		const auto QueueData = [&](const auto &Texture, RenderMaterialTextureSlot Slot) {
			const auto Filter = Material.TextureSamplers[static_cast<std::size_t>(Slot)].MinFilter;
			if (Filter != RenderTextureMinFilter::Nearest && Filter != RenderTextureMinFilter::Linear)
				Queue(Texture, LINEAR_VIEW);
		};
		if (Material.ShadingModel != RenderShadingModel::MetallicRoughness) {
			if (Material.OpacityMode != RenderOpacityMode::Masked) QueueData(Material.BaseColorTexture, RenderMaterialTextureSlot::BaseColor);
			return;
		}
		Queue(Material.BaseColorTexture, SRGB_VIEW);
		Queue(Material.EmissiveTexture, SRGB_VIEW);
		QueueData(Material.NormalTexture, RenderMaterialTextureSlot::Normal);
		QueueData(Material.MetallicRoughnessTexture, RenderMaterialTextureSlot::MetallicRoughness);
		QueueData(Material.OcclusionTexture, RenderMaterialTextureSlot::Occlusion);
	}

	void SDLTextureCache::QueueDeferredMaterialViews() {
		struct Demand {
			RenderTextureIdentity Identity;
			Entry *Value;
		};
		std::vector<Demand> Ordered;
		try {
			for (auto &[Identity, Value] : Textures)
				if (Value.DeferredViews) {
					if (Ordered.empty()) Ordered.reserve(Textures.size());
					Ordered.push_back({Identity, &Value});
				}
		} catch (const std::bad_alloc &) {
			++MaterialViewFallbacks;
			return;
		}
		std::ranges::sort(Ordered, [](const Demand &Left, const Demand &Right) {
			if (Left.Value->LastDemandEpoch != Right.Value->LastDemandEpoch)
				return Left.Value->LastDemandEpoch > Right.Value->LastDemandEpoch;
			return Left.Identity < Right.Identity;
		});
		for (const auto &DemandValue : Ordered) {
			const auto Requested = std::exchange(DemandValue.Value->DeferredViews, 0);
			QueueMaterialViews(*DemandValue.Value, Requested);
		}
	}

	bool SDLTextureCache::EvictMaterialViews(std::uint32_t RequiredBytes, Entry &Except) {
		if (RequiredBytes > MaterialViewBudget) return false;
		while (MaterialViewBytes > MaterialViewBudget - RequiredBytes) {
			MaterialView *Oldest = nullptr;
			RenderTextureIdentity OldestId{};
			for (auto &[Identity, Value] : Textures) {
				if (&Value == &Except) continue;
				for (unsigned Index = 0; Index < Value.Views.size(); ++Index) {
					auto &View = Value.Views[Index];
					if (!View.Texture || (Value.PendingViews & (1u << Index)) ||
						MaterialEpoch <= 1 || View.LastUsedEpoch >= MaterialEpoch - 1) continue;
					if (!Oldest || View.LastUsedEpoch < Oldest->LastUsedEpoch ||
						(View.LastUsedEpoch == Oldest->LastUsedEpoch && Identity < OldestId)) {
						Oldest = &View;
						OldestId = Identity;
					}
				}
			}
			if (!Oldest) {
				if (EvictStaleTerrainPalette()) continue;
				return false;
			}
			DestroyView(*Oldest);
			++MaterialViewEvictions;
		}
		return true;
	}

	SDL_GPUTransferBuffer *SDLTextureCache::GetMaterialTransfer(std::uint32_t Bytes, bool Reuse) {
		if (Reuse && MaterialUploadCapacity >= Bytes) return MaterialUploadBuffer;
		const auto Capacity = Reuse ? std::bit_ceil(Bytes) : Bytes;
		const SDL_GPUTransferBufferCreateInfo Info{
			.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Capacity,
		};
		auto *Transfer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
		if (!Transfer) return nullptr;
		if (Metrics) ++Metrics->TransferBufferCreations;
		if (Reuse) {
			if (MaterialUploadBuffer) SDL_ReleaseGPUTransferBuffer(Gpu, MaterialUploadBuffer);
			MaterialUploadBuffer = Transfer;
			MaterialUploadCapacity = Capacity;
		} else {
			try {
				MaterialStaging.push_back(Transfer);
			} catch (const std::bad_alloc &) {
				SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
				return nullptr;
			}
		}
		return Transfer;
	}

	void SDLTextureCache::UploadMaterialView(Entry &Value, unsigned Index, SDL_GPUCopyPass *CopyPass,
		bool &UsedReusableTransfer) {
		auto &View = Value.Views[Index];
		// The legacy refresh below writes RGBA bytes. A previously published
		// texture may be compressed, so its native storage cannot be reused.
		if (View.ReadyPublishedStorage) DestroyView(View);
		const auto Fallback = [&] {
			DestroyView(View);
			View.AttemptedRevision = Value.Revision;
			++MaterialViewFallbacks;
		};
		const auto Layout = GetMaterialMipLayout(Value.Width, Value.Height, MATERIAL_CHAIN_LIMIT);
		if (!Layout || Layout->Bytes > MaterialViewBudget) {
			Fallback();
			return;
		}
		if (!Value.GetSource() && !TryRetainSource(Value, Value.Revision)) {
			DestroyView(View);
			View.AttemptedRevision = Value.SourceBackingRevision == Value.Revision &&
				!Value.SourceBacking.expired() ? 0 : Value.Revision;
			++MaterialViewFallbacks;
			return;
		}
		const auto Needed = Layout->Bytes > View.Bytes ? Layout->Bytes - View.Bytes : 0u;
		if (!EvictMaterialViews(Needed, Value)) {
			DestroyView(View);
			View.AttemptedRevision = 0;
			++MaterialViewFallbacks;
			return;
		}
		const bool Srgb = View.Coverage ? View.Coverage->Srgb : Index != 0;
		const bool Refresh = View.Texture != nullptr;
		if (!Refresh) {
			const auto Format = Srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			if (!SDL_GPUTextureSupportsFormat(Gpu, Format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
				Fallback();
				return;
			}
			const SDL_GPUTextureCreateInfo Info{
				.type = SDL_GPU_TEXTURETYPE_2D, .format = Format, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
				.width = Value.Width, .height = Value.Height, .layer_count_or_depth = 1, .num_levels = Layout->Count,
			};
			View.Texture = SDL_CreateGPUTexture(Gpu, &Info);
			if (View.Texture) BumpMaterialViewGeneration();
			if (!View.Texture) {
				Fallback();
				return;
			}
			View.Bytes = Layout->Bytes;
			View.Levels = Layout->Count;
			MaterialViewBytes += View.Bytes;
			if (Metrics) ++Metrics->TextureCreations;
		}
		// Limit retained cycling backings to one refresh per publication. First
		// admission and bulk updates release their temporary staging after submission.
		const bool Reuse = Refresh && !UsedReusableTransfer;
		auto *Transfer = GetMaterialTransfer(Layout->Bytes, Reuse);
		if (!Transfer) {
			Fallback();
			return;
		}
		UsedReusableTransfer |= Reuse;
		auto *Mapped = static_cast<std::uint8_t *>(SDL_MapGPUTransferBuffer(Gpu, Transfer, Reuse));
		if (!Mapped) {
			Fallback();
			return;
		}
		const bool Built = BuildMaterialMipPixels({Mapped, Layout->Bytes}, *Value.GetSource(), *Layout, Srgb);
		SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
		if (!Built) {
			Fallback();
			return;
		}
		for (std::uint32_t Level = 0; Level < Layout->Count; ++Level) {
			const auto &Mip = Layout->Levels[Level];
			const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .offset = Mip.Offset,
				.pixels_per_row = Mip.Width, .rows_per_layer = Mip.Height};
			const SDL_GPUTextureRegion Destination{.texture = View.Texture, .mip_level = Level,
				.w = Mip.Width, .h = Mip.Height, .d = 1};
			// Cycle once for a complete replacement. Later levels populate that same backing.
			SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, Refresh && Level == 0);
		}
		View.AttemptedRevision = Value.Revision;
		View.ReadyRevision = Value.Revision;
		if (Metrics) {
			Metrics->UploadOperations += Layout->Count;
			Metrics->UploadedBytes += Layout->Bytes;
			if (Refresh) {
				++Metrics->TextureUpdates;
				++Metrics->BufferCycleRequests;
			}
		}
	}

	bool SDLTextureCache::PreparePublishedMaterialView(Entry &Value,unsigned Index,SDL_GPUCopyPass *CopyPass,
		SDLVisualUploadBudget &Budget) {
		auto &View=Value.Views[Index];
		if (View.Preparing && !View.Preparing->PublishedBytes) return false;
		if (!View.Preparing) {
			const auto Published=Value.PreparedBacking.lock();
			if (!Published) return false;
			const auto Meaning=Index?RenderPreparedTextureSemantic::SrgbColor:RenderPreparedTextureSemantic::LinearData;
			const RenderPreparedTextureView *Selected=nullptr;
			for (const auto &Candidate:*Published) {
				if (Candidate.Key.Semantic!=Meaning || Candidate.Key.Alpha!=RenderPreparedTextureAlpha::Unmodified) continue;
				if (!SDL_GPUTextureSupportsFormat(Gpu,PreparedFormat(Candidate.Storage),SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_SAMPLER)) continue;
				if (!Selected || Candidate.Storage>Selected->Storage) Selected=&Candidate;
			}
			if (!Selected) return false; // native capability/semantic fallback preserves the ordinary path
			const auto Bytes=static_cast<std::uint32_t>(Selected->Bytes->size());
			if (Bytes>MaterialViewBudget) return false;
			if (!Budget.Resources || !EvictMaterialViews(Bytes,Value) || !EvictRetainedSources(Bytes,Value)) return true;
			std::unique_ptr<MaterialPreparation> Work;
			try { Work=std::make_unique<MaterialPreparation>(); }
			catch (const std::bad_alloc &) { ++MaterialViewFallbacks;return false; }
			Work->Revision=Value.Revision;Work->PublishedBytes=Selected->Bytes;Work->PublishedStorage=Selected->Storage;
			Work->Layout.Count=static_cast<std::uint32_t>(Selected->Mips.size());Work->Layout.Bytes=Bytes;
			for (std::size_t Level=0;Level<Selected->Mips.size();++Level) {
				const auto &Mip=Selected->Mips[Level];
				Work->Layout.Levels[Level]={Mip.Width,Mip.Height,static_cast<std::uint32_t>(Mip.Offset)};
			}
			Work->UploadLayout=Work->Layout;
			if (!Budget.Claim(0,1)) return true;
			const SDL_GPUTextureCreateInfo Info{.type=SDL_GPU_TEXTURETYPE_2D,.format=PreparedFormat(Selected->Storage),
				.usage=SDL_GPU_TEXTUREUSAGE_SAMPLER,.width=Value.Width,.height=Value.Height,.layer_count_or_depth=1,.num_levels=Work->Layout.Count};
			Work->Texture=SDL_CreateGPUTexture(Gpu,&Info);
			if (!Work->Texture) { ++MaterialViewFallbacks;return false; }
			MaterialViewBytes+=Bytes;PreparedSourceHoldBytes+=Bytes;
			if (Metrics) ++Metrics->TextureCreations;
			View.Preparing=std::move(Work);
		}
		auto &Work=*View.Preparing;
		const bool Compressed=Work.PublishedStorage>RenderPreparedTextureStorage::Rgba8Srgb;
		const std::uint32_t BlockExtent=Compressed?4:1;
		const std::uint32_t BlockBytes=Compressed?(Work.PublishedStorage<=RenderPreparedTextureStorage::Bc1RgbaSrgb?8:16):4;
		while (Work.UploadLevel<Work.UploadLayout.Count && Budget.Resources && Budget.Bytes>=BlockBytes) {
			const auto &Mip=Work.UploadLayout.Levels[Work.UploadLevel];
			const auto Columns=(Mip.Width+BlockExtent-1)/BlockExtent,Rows=(Mip.Height+BlockExtent-1)/BlockExtent;
			const auto X=Work.UploadPixel%Columns,Y=Work.UploadPixel/Columns;
			const auto Available=static_cast<std::uint32_t>(Budget.Bytes/BlockBytes);
			const auto CopyColumns=std::min(Columns-X,Available);
			const auto CopyRows=X==0 && CopyColumns==Columns?std::min(Rows-Y,Available/Columns):1u;
			const auto Bytes=CopyColumns*CopyRows*BlockBytes;
			if (!Budget.Claim(Bytes,1)) return true;
			auto *Transfer=GetMaterialTransfer(Bytes,false);
			if (!Transfer) { CancelPreparation(View);++MaterialViewFallbacks;return true; }
			auto *Mapped=SDL_MapGPUTransferBuffer(Gpu,Transfer,false);
			if (!Mapped) { CancelPreparation(View);++MaterialViewFallbacks;return true; }
			std::memcpy(Mapped,Work.PublishedBytes->data()+Mip.Offset+Work.UploadPixel*BlockBytes,Bytes);
			SDL_UnmapGPUTransferBuffer(Gpu,Transfer);
			const SDL_GPUTextureTransferInfo Source{.transfer_buffer=Transfer,
				.pixels_per_row=CopyColumns*BlockExtent,.rows_per_layer=CopyRows*BlockExtent};
			const SDL_GPUTextureRegion Destination{.texture=Work.Texture,.mip_level=Work.UploadLevel,.x=X*BlockExtent,.y=Y*BlockExtent,
				.w=std::min(CopyColumns*BlockExtent,Mip.Width-X*BlockExtent),.h=std::min(CopyRows*BlockExtent,Mip.Height-Y*BlockExtent),.d=1};
			SDL_UploadToGPUTexture(CopyPass,&Source,&Destination,false);
			if (Metrics) { ++Metrics->UploadOperations;Metrics->UploadedBytes+=Bytes; }
			Work.UploadPixel+=CopyColumns*CopyRows;
			if (Work.UploadPixel==Columns*Rows) { ++Work.UploadLevel;Work.UploadPixel=0; }
		}
		return true;
	}

	void SDLTextureCache::PrepareMaterialView(Entry &Value, unsigned Index, SDL_GPUCopyPass *CopyPass,
		SDLVisualUploadBudget &Budget) {
		auto &View = Value.Views[Index];
		if (View.Preparing && View.Preparing->Revision != Value.Revision) CancelPreparation(View);
		if (Index<2 && PreparePublishedMaterialView(Value,Index,CopyPass,Budget)) return;
		const auto Unsupported = [&] {
			CancelPreparation(View);
			View.AttemptedRevision = Value.Revision;
			++MaterialViewFallbacks;
		};
		if (!View.Preparing) {
			const auto Layout = GetMaterialMipLayout(Value.Width, Value.Height, MATERIAL_CHAIN_LIMIT);
			if (!Layout || (!View.Coverage && Layout->Bytes > MaterialViewBudget)) { Unsupported(); return; }
			// Candidate CPU chains have a separate, fixed bound; GPU candidates use
			// the existing derived-view ledger alongside their still-visible predecessors.
			constexpr std::uint64_t PreparationLimit = 16ull * 1024 * 1024;
			if (MaterialPreparationBytes > PreparationLimit - Layout->Bytes || !Budget.Resources ||
				(!View.Coverage && !EvictMaterialViews(Layout->Bytes, Value))) return;
			if (!Value.GetSource() && !TryRetainSource(Value, Value.Revision)) return;
			const bool Srgb = View.Coverage ? View.Coverage->Srgb : Index != 0;
			const auto Format = Srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
			if (!SDL_GPUTextureSupportsFormat(Gpu, Format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
				Unsupported(); return;
			}
			std::unique_ptr<MaterialPreparation> Work;
			try {
				Work = std::make_unique<MaterialPreparation>();
				// The chain is filled in increasing pixel order before any upload.
				// Avoid a hidden full-chain zero fill on the renderer thread.
				Work->Pixels.reset(new std::uint8_t[Layout->Bytes]);
			} catch (const std::bad_alloc &) { ++MaterialViewFallbacks; return; }
			if (!Budget.Claim(0, 1)) return;
			Work->Layout = *Layout;
			Work->UploadLayout = *Layout;
			Work->Revision = Value.Revision;
			if (!View.Coverage) {
				const SDL_GPUTextureCreateInfo Info{
					.type = SDL_GPU_TEXTURETYPE_2D, .format = Format, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
					.width = Value.Width, .height = Value.Height, .layer_count_or_depth = 1, .num_levels = Layout->Count,
				};
				Work->Texture = SDL_CreateGPUTexture(Gpu, &Info);
				if (!Work->Texture) { ++MaterialViewFallbacks; return; }
				MaterialViewBytes += Layout->Bytes;
				if (Metrics) ++Metrics->TextureCreations;
			}
			MaterialPreparationBytes += Layout->Bytes;
			View.Preparing = std::move(Work);
		}
		auto &Work = *View.Preparing;
		const auto TotalPixels = Work.Layout.Bytes / 4;
		if (Work.PreparedPixels < TotalPixels) {
			const auto Count = std::min(Budget.MipPixels, TotalPixels - Work.PreparedPixels);
			if (!Count || !Budget.Claim(0, 0, Count)) return;
			if (!Value.GetSource() && !TryRetainSource(Value, Value.Revision)) { CancelPreparation(View); return; }
			if (!BuildMaterialMipPixels({Work.Pixels.get(), Work.Layout.Bytes}, *Value.GetSource(), Work.Layout,
				View.Coverage ? View.Coverage->Srgb : Index != 0, Work.PreparedPixels, Count)) { Unsupported(); return; }
			Work.PreparedPixels += Count;
		}
		if (Work.PreparedPixels < TotalPixels) return;
		if (View.Coverage) {
			auto Visits = Budget.MipPixels;
			const auto Available = Visits;
			if (!AdvanceAlphaCoverageMips({Work.Pixels.get(), Work.Layout.Bytes}, Work.Layout,
				*View.Coverage, Work.Coverage, Visits)) { Unsupported(); return; }
			if (!Budget.Claim(0, 0, Available - Visits)) { Unsupported(); return; }
			if (Work.Coverage.Stage != SDLAlphaCoveragePreparation::Phase::Complete) return;
			if (Work.Coverage.ValidLevels <= 1) { Unsupported(); return; }
			if (!Work.Texture) {
				Work.UploadLayout.Count = Work.Coverage.ValidLevels;
				const auto &Last = Work.UploadLayout.Levels[Work.UploadLayout.Count - 1];
				Work.UploadLayout.Bytes = Last.Offset + Last.Width * Last.Height * 4;
				if (Work.UploadLayout.Bytes > MaterialViewBudget) { Unsupported(); return; }
				if (!Budget.Resources || !EvictMaterialViews(Work.UploadLayout.Bytes, Value)) return;
				if (!Budget.Claim(0, 1)) return;
				const SDL_GPUTextureCreateInfo Info{
					.type = SDL_GPU_TEXTURETYPE_2D,
					.format = View.Coverage->Srgb ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
					.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = Value.Width, .height = Value.Height,
					.layer_count_or_depth = 1, .num_levels = Work.UploadLayout.Count,
				};
				Work.Texture = SDL_CreateGPUTexture(Gpu, &Info);
				if (!Work.Texture) { ++MaterialViewFallbacks; return; }
				MaterialViewBytes += Work.UploadLayout.Bytes;
				if (Metrics) ++Metrics->TextureCreations;
			}
		}
		const auto &Upload = Work.UploadLayout;
		if (!Work.UploadLevel && !Work.UploadPixel && Upload.Bytes <= Budget.Bytes && Budget.Resources &&
			Budget.Claim(Upload.Bytes, 1)) {
			auto *Transfer = GetMaterialTransfer(Upload.Bytes, false);
			if (!Transfer) return;
			auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Transfer, false);
			if (!Mapped) return;
			std::memcpy(Mapped, Work.Pixels.get(), Upload.Bytes);
			SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
			for (std::uint32_t Level = 0; Level < Upload.Count; ++Level) {
				const auto &Mip = Upload.Levels[Level];
				const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .offset = Mip.Offset,
					.pixels_per_row = Mip.Width, .rows_per_layer = Mip.Height};
				const SDL_GPUTextureRegion Destination{.texture = Work.Texture, .mip_level = Level, .w = Mip.Width, .h = Mip.Height, .d = 1};
				SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, false);
			}
			if (Metrics) { Metrics->UploadOperations += Upload.Count; Metrics->UploadedBytes += Upload.Bytes; }
			Work.UploadLevel = Upload.Count;
		}
		while (Work.UploadLevel < Upload.Count && Budget.Resources && Budget.Bytes >= 4) {
			const auto &Mip = Upload.Levels[Work.UploadLevel];
			const auto X = Work.UploadPixel % Mip.Width;
			const auto Y = Work.UploadPixel / Mip.Width;
			const auto AvailablePixels = static_cast<std::uint32_t>(Budget.Bytes / 4);
			const auto Width = std::min(Mip.Width - X, AvailablePixels);
			const auto Height = X == 0 && Width == Mip.Width ? std::min(Mip.Height - Y, AvailablePixels / Width) : 1u;
			const auto Bytes = Width * Height * 4;
			if (!Budget.Claim(Bytes, 1)) return;
			auto *Transfer = GetMaterialTransfer(Bytes, false);
			if (!Transfer) { CancelPreparation(View); ++MaterialViewFallbacks; return; }
			auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Transfer, false);
			if (!Mapped) { CancelPreparation(View); ++MaterialViewFallbacks; return; }
			std::memcpy(Mapped, Work.Pixels.get() + Mip.Offset + Work.UploadPixel * 4, Bytes);
			SDL_UnmapGPUTransferBuffer(Gpu, Transfer);
			const SDL_GPUTextureTransferInfo Source{.transfer_buffer = Transfer, .pixels_per_row = Width, .rows_per_layer = Height};
			const SDL_GPUTextureRegion Destination{.texture = Work.Texture, .mip_level = Work.UploadLevel,
				.x = X, .y = Y, .w = Width, .h = Height, .d = 1};
			SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, false);
			if (Metrics) { ++Metrics->UploadOperations; Metrics->UploadedBytes += Bytes; }
			Work.UploadPixel += Width * Height;
			if (Work.UploadPixel == Mip.Width * Mip.Height) { ++Work.UploadLevel; Work.UploadPixel = 0; }
		}
	}

	void SDLTextureCache::DestroyEntry(Entry &Value) {
		for (auto &View : Value.Views) DestroyView(View);
		ForgetSource(Value);
		if (Value.Texture) {
			SDL_ReleaseGPUTexture(Gpu, Value.Texture);
			Value.Texture = nullptr;
			if (Metrics) ++Metrics->TextureReleases;
		}
		if (Value.TransferBuffer) {
			SDL_ReleaseGPUTransferBuffer(Gpu, Value.TransferBuffer);
			Value.TransferBuffer = nullptr;
			BaseUploadStagingBytes -= static_cast<std::uint64_t>(Value.Width) * Value.Height *
				GetRenderTexturePixelBytes(Value.Format);
		}
	}

	void SDLTextureCache::TrimBaseUploadStaging() {
		constexpr std::uint64_t Budget = 16ull * 1024 * 1024;
		while (BaseUploadStagingBytes > Budget) {
			Entry *Oldest = nullptr;
			for (auto &[Identity, Value] : Textures) {
				(void)Identity;
				if (Value.TransferBuffer && (!Oldest || Value.LastUploadSerial < Oldest->LastUploadSerial))
					Oldest = &Value;
			}
			if (!Oldest) break;
			SDL_ReleaseGPUTransferBuffer(Gpu, std::exchange(Oldest->TransferBuffer, nullptr));
			BaseUploadStagingBytes -= static_cast<std::uint64_t>(Oldest->Width) * Oldest->Height *
				GetRenderTexturePixelBytes(Oldest->Format);
			++BaseUploadStagingEvictions;
		}
	}

	void SDLTextureCache::Destroy() {
		if (!Gpu) return;
		DestroyResident();
		DestroyEntry(White);
		if (MaterialUploadBuffer) SDL_ReleaseGPUTransferBuffer(Gpu, MaterialUploadBuffer);
		MaterialUploadBuffer = nullptr;
		MaterialUploadCapacity = 0;
	}

	void SDLTextureCache::DestroyResident() {
		for (auto &Palette : TerrainPalettes) DestroyTerrainPalette(Palette);
		TerrainPalettes.clear();
		for (auto &[Texture, Value] : Textures) {
			(void)Texture;
			DestroyEntry(Value);
		}
		Textures.clear();
		++ResidencyGeneration;
	}

	bool SDLTextureCache::CanReuseFullResyncTextures(const RenderPublication &Publication) const {
		if (!Publication.FullResync || !Publication.TextureUpdates.empty() || !Publication.TextureRemoves.empty() ||
			Publication.TextureCreates.size() != Textures.size()) return false;
		constexpr std::uint64_t MaximumComparedBytes = 64ull * 1024 * 1024;
		std::uint64_t Bytes = 0;
		// Bound the entire proof before scanning any pixel bytes or allocating its
		// duplicate-identity set. No retention/eviction or GPU state changes here.
		for (const auto &Create : Publication.TextureCreates) {
			const auto Found = Textures.find(Create.Texture);
			if (Found == Textures.end() || !Create.Pixels) return false;
			const auto &Value = Found->second;
			// Prepared recipe/storage changes require their own complete upload.
			// The canonical byte-equality witness alone cannot prove derived reuse.
			if (Value.PreparedBacking.lock()!=Create.PreparedViews) return false;
			const auto PixelBytes = GetRenderTexturePixelBytes(Create.Format);
			const auto Pixels = static_cast<std::uint64_t>(Create.Width) * Create.Height;
			if (!Value.Texture || !Create.Width || !Create.Height || !PixelBytes ||
				Pixels > (MaximumComparedBytes - Bytes) / PixelBytes || Value.Revision != Create.Revision ||
				Value.Width != Create.Width || Value.Height != Create.Height || Value.Format != Create.Format) return false;
			const auto Required = Pixels * PixelBytes;
			if (Create.Pixels->size() != Required) return false;
			Bytes += Required;
		}
		try {
			std::unordered_set<RenderTextureIdentity, RenderTextureIdentityHash> Seen;
			Seen.reserve(Publication.TextureCreates.size());
			for (const auto &Create : Publication.TextureCreates) {
				if (!Seen.insert(Create.Texture).second) return false;
				const auto &Value = Textures.at(Create.Texture);
				std::shared_ptr<const std::vector<std::uint8_t>> Backing;
				const auto *Source = Value.GetSource();
				if (!Source) {
					if (Value.SourceBackingRevision != Value.Revision) return false;
					Backing = Value.SourceBacking.lock(); Source = Backing.get();
				}
				if (!Source || Source->size() != Create.Pixels->size() ||
					!std::ranges::equal(*Source, *Create.Pixels)) return false;
			}
		} catch (const std::bad_alloc &) { return false; }
		return true;
	}

	SDL_GPUTexture *SDLTextureCache::GetWhiteTexture() {
		if (White.Texture) return White.Texture;
		static const std::vector<std::uint8_t> Pixels{255, 255, 255, 255};
		auto Value = CreateEntry(1, 1, 0);
		auto *Commands = SDL_AcquireGPUCommandBuffer(Gpu);
		if (!Commands) {
			DestroyEntry(Value);
			throw std::runtime_error(std::format("Failed to acquire white texture commands: {}", SDL_GetError()));
		}
		auto *CopyPass = SDL_BeginGPUCopyPass(Commands);
		try {
			if (!CopyPass)
				throw std::runtime_error(std::format("Failed to begin white texture upload: {}", SDL_GetError()));
			Upload(Value, CopyPass, 0, 0, 1, 1, Pixels, true);
		} catch (...) {
			if (CopyPass) SDL_EndGPUCopyPass(CopyPass);
			SDL_CancelGPUCommandBuffer(Commands);
			DestroyEntry(Value);
			throw;
		}
		SDL_EndGPUCopyPass(CopyPass);
		if (!SDL_SubmitGPUCommandBuffer(Commands)) {
			DestroyEntry(Value);
			throw std::runtime_error(std::format("Failed to submit white texture upload: {}", SDL_GetError()));
		}
		White = std::move(Value);
		return White.Texture;
	}

	void SDLTextureCache::Upload(
		Entry &Value,
		SDL_GPUCopyPass *CopyPass,
		std::uint32_t X,
		std::uint32_t Y,
		std::uint32_t Width,
		std::uint32_t Height,
		const std::vector<std::uint8_t> &Pixels,
		bool Initial
	) {
		bool NewBuffer = false;
		if (!Value.TransferBuffer) {
			const auto Size = static_cast<std::uint32_t>(static_cast<std::uint64_t>(Value.Width) * Value.Height *
				GetRenderTexturePixelBytes(Value.Format));
			const SDL_GPUTransferBufferCreateInfo Info{.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Size};
			Value.TransferBuffer = SDL_CreateGPUTransferBuffer(Gpu, &Info);
			if (!Value.TransferBuffer)
				throw std::runtime_error(std::format("Failed to create texture upload staging: {}", SDL_GetError()));
			BaseUploadStagingBytes += Size;
			NewBuffer = true;
			if (Metrics) ++Metrics->TransferBufferCreations;
		}
		auto *Mapped = SDL_MapGPUTransferBuffer(Gpu, Value.TransferBuffer, !Initial && !NewBuffer);
		if (!Mapped) throw std::runtime_error(std::format("Failed to map texture transfer buffer: {}", SDL_GetError()));
		std::memcpy(Mapped, Pixels.data(), Pixels.size());
		SDL_UnmapGPUTransferBuffer(Gpu, Value.TransferBuffer);

		SDL_GPUTextureTransferInfo Source{
			.transfer_buffer = Value.TransferBuffer,
			.offset = 0,
			.pixels_per_row = Width,
			.rows_per_layer = Height,
		};
		SDL_GPUTextureRegion Destination{
			.texture = Value.Texture,
			.x = X,
			.y = Y,
			.w = Width,
			.h = Height,
			.d = 1,
		};
		const bool FullReplacement = !Initial && X == 0 && Y == 0 && Width == Value.Width && Height == Value.Height;
		SDL_UploadToGPUTexture(CopyPass, &Source, &Destination, FullReplacement && !NewBuffer);
		Value.LastUploadSerial = ++BaseUploadSerial;
		if (Metrics) {
			++Metrics->UploadOperations;
			Metrics->UploadedBytes += Pixels.size();
			if (!Initial) {
				++Metrics->TextureUpdates;
				if (!NewBuffer) {
					++Metrics->BufferCycleRequests;
					if (FullReplacement) ++Metrics->BufferCycleRequests;
				}
			}
		}
	}

	void SDLTextureCache::ApplyPublication(const RenderPublication &Publication, SDLVisualUploadBudget *Budget) {
		terrain::trace::Scope Trace("TextureCacheApply", Publication.Id, 0,
			Publication.FullResync, Publication.TextureCreates.size(), Publication.TextureUpdates.size());
		if (!Gpu) throw std::logic_error("Cannot apply textures without an SDL GPU device");
		// The cache can be exercised directly by native controls as well as behind
		// RenderProjection. Reject malformed optional data before native mutation.
		for (const auto &Create:Publication.TextureCreates) if (Create.PreparedViews &&
			(Create.Format!=RenderTextureFormat::Rgba8Unorm || !ValidateRenderPreparedTextureViews(*Create.PreparedViews,Create.Width,Create.Height)))
			throw std::invalid_argument("[Render:Texture] Invalid prepared creation");
		for (const auto &Update:Publication.TextureUpdates) if (Update.PreparedViews) {
			const auto At=Textures.find(Update.Texture);
			if (At==Textures.end() || At->second.Format!=RenderTextureFormat::Rgba8Unorm || Update.X || Update.Y ||
				At->second.Width!=Update.Width || At->second.Height!=Update.Height ||
				!ValidateRenderPreparedTextureViews(*Update.PreparedViews,Update.Width,Update.Height))
				throw std::invalid_argument("[Render:Texture] Invalid prepared update");
		}
		BoundedPreparation = Budget && Budget->Enabled;
		++MaterialEpoch;
		const bool ReuseTextures = CanReuseFullResyncTextures(Publication);
		if (Publication.FullResync && !ReuseTextures) DestroyResident();
		for (const auto &Remove : Publication.TextureRemoves) {
			std::erase_if(TerrainPalettes, [&](auto &Palette) {
				const bool UsesTexture = std::ranges::any_of(Palette.Palette->Layers, [&](const auto &Layer) {
					const auto &Material = Layer.Material;
					return Material.BaseColorTexture == Remove.Texture || Material.NormalTexture == Remove.Texture ||
						Material.MetallicRoughnessTexture == Remove.Texture || Material.EmissiveTexture == Remove.Texture ||
						Material.OcclusionTexture == Remove.Texture;
				});
				if (UsesTexture) DestroyTerrainPalette(Palette);
				return UsesTexture;
			});
			auto Found = Textures.find(Remove.Texture);
			if (Found == Textures.end()) continue;
			DestroyEntry(Found->second);
			Textures.erase(Found);
		}
		const bool BaseUpload = (!ReuseTextures && !Publication.TextureCreates.empty()) || !Publication.TextureUpdates.empty();
		SDL_GPUCommandBuffer *Commands = nullptr;
		SDL_GPUCopyPass *CopyPass = nullptr;
		const auto BeginCopy = [&] {
			if (CopyPass) return true;
			Commands = SDL_AcquireGPUCommandBuffer(Gpu);
			if (!Commands) return false;
			CopyPass = SDL_BeginGPUCopyPass(Commands);
			if (CopyPass) return true;
			SDL_CancelGPUCommandBuffer(Commands);
			Commands = nullptr;
			return false;
		};
		const auto ReleaseStaging = [&] {
			for (auto *Transfer : MaterialStaging) SDL_ReleaseGPUTransferBuffer(Gpu, Transfer);
			MaterialStaging.clear();
		};
		const auto FinishPending = [&](bool Failed) {
			for (auto *Value : PendingMaterialEntries) {
				for (unsigned Index = 0; Index < Value->Views.size(); ++Index) {
					auto &View = Value->Views[Index];
					if (!(Value->PendingViews & (1u << Index))) continue;
					if (BoundedPreparation || View.Coverage || View.Preparing) {
						if (!View.Preparing) continue;
						if (Failed) {
							CancelPreparation(View);
							Value->DeferredViews |= static_cast<std::uint8_t>(1u << Index);
							++MaterialViewFallbacks;
						} else if (View.Preparing->Texture && View.Preparing->UploadLevel == View.Preparing->UploadLayout.Count) {
							auto Ready = std::move(View.Preparing);
							const auto LastMaskDrawEpoch = View.LastMaskDrawEpoch;
							// Keep the complete old backing until the replacement submission succeeds.
							DestroyView(View);
							View.LastMaskDrawEpoch = LastMaskDrawEpoch;
							View.Texture = std::exchange(Ready->Texture, nullptr);
							BumpMaterialViewGeneration();
							View.Bytes = Ready->UploadLayout.Bytes;
							View.Levels = Ready->UploadLayout.Count;
							View.AttemptedRevision = Ready->Revision;
							View.ReadyRevision = Ready->Revision;
							View.ReadyPublishedStorage=Ready->PublishedBytes?std::optional(Ready->PublishedStorage):std::nullopt;
							View.ReadyPreparedBytes=Ready->PublishedBytes?Ready->PublishedBytes->size():0;
							if (View.Coverage) ++MaskViewGeneration;
							if (Ready->PublishedBytes) PreparedSourceHoldBytes-=Ready->PublishedBytes->size();
							else MaterialPreparationBytes -= Ready->Layout.Bytes;
						}
					} else if (Failed) {
						if (View.Texture || View.AttemptedRevision != Value->Revision) ++MaterialViewFallbacks;
						DestroyView(View);
						View.AttemptedRevision = Value->Revision;
					}
				}
				Value->PendingViews = 0;
			}
			PendingMaterialEntries.clear();
		};
		try {
			if (BaseUpload && !BeginCopy())
				throw std::runtime_error(std::format("Failed to begin texture upload: {}", SDL_GetError()));
			for (const auto &Create : Publication.TextureCreates) {
				if (ReuseTextures) {
					auto &Value = Textures.at(Create.Texture);
					Value.SourceBacking = Create.Pixels;
					Value.SourceBackingRevision = Create.Revision;
					continue;
				}
				auto Value = CreateEntry(Create.Width, Create.Height, Create.Revision, Create.Format);
				try {
					Upload(Value, CopyPass, 0, 0, Create.Width, Create.Height, *Create.Pixels, true);
					const auto [Position, Inserted] = Textures.try_emplace(Create.Texture, std::move(Value));
					if (!Inserted) throw std::logic_error("Texture publication attempted duplicate SDL residency");
					RetainSource(Position->second, Create.Pixels, Create.Revision);
					Position->second.PreparedBacking=Create.PreparedViews;
				} catch (...) {
					DestroyEntry(Value);
					throw;
				}
			}
			for (const auto &Create : Publication.MeshCreates)
				if (Create.TerrainBlend) (void)FindTerrainBlendPalette(Create.TerrainBlend->Palette);
			for (const auto &Update : Publication.TextureUpdates) {
				auto &Value = Textures.at(Update.Texture);
				Upload(Value, CopyPass, Update.X, Update.Y, Update.Width, Update.Height, *Update.Pixels, false);
				UpdateSource(Value, Update);
				Value.Revision = Update.Revision;
				Value.PreparedBacking=Update.PreparedViews; // raw partial patches retire every old prepared witness
				// Mask requests are renewed by actual draw demand. Do not prepare
				// obsolete threshold variants solely because this source updates.
				QueueMaterialViews(Value, static_cast<std::uint8_t>(Value.RequestedViews & (LINEAR_VIEW | SRGB_VIEW)));
			}
			const auto QueueObject = [&](const auto &Object) {
				if (!Object.Visible) return;
				if (Object.Primitives) {
					for (const auto &Primitive : *Object.Primitives) QueueMaterial(Primitive.Material);
				} else QueueMaterial(Object.Material);
			};
			// Previously visible demand is admitted before newly published objects.
			QueueMaskedDemands();
			QueueDeferredMaterialViews();
			if (!Textures.empty()) {
				for (const auto &Object : Publication.Creates) QueueObject(Object);
				for (const auto &Object : Publication.Updates) QueueObject(Object);
				if (Publication.TerrainDraws)
					for (const auto &Object : *Publication.TerrainDraws) QueueObject(Object);
				if (Publication.BlockGridDraws)
					for (const auto &Object : *Publication.BlockGridDraws) QueueObject(Object);
			}
			if (!PendingMaterialEntries.empty() && BeginCopy()) {
				// New mask derivatives always retain a bounded incremental path,
				// including otherwise-unbounded legacy compatibility publications.
				SDLVisualUploadBudget MaskBudget;
				MaskBudget.Reset(true);
				bool UsedReusableTransfer = false;
				std::uint32_t Uploads = 0;
				std::uint64_t UploadBytes = 0;
				for (auto *Value : PendingMaterialEntries) {
					for (unsigned Index = 0; Index < Value->Views.size(); ++Index) {
						const auto Flag = static_cast<std::uint8_t>(1u << Index);
						if (!(Value->PendingViews & Flag)) continue;
						if (BoundedPreparation || Value->Views[Index].Coverage || !Value->PreparedBacking.expired()) {
							PrepareMaterialView(*Value, Index, CopyPass, BoundedPreparation ? *Budget : MaskBudget);
							if (Value->Views[Index].Preparing || Value->Views[Index].AttemptedRevision != Value->Revision) {
								Value->DeferredViews |= Flag;
								++DeferredMaterialViewUploads;
							}
							continue;
						}
						CancelPreparation(Value->Views[Index]);
						const auto Layout = GetMaterialMipLayout(Value->Width, Value->Height, MATERIAL_CHAIN_LIMIT);
						if (Layout && (Uploads >= 32 || UploadBytes + Layout->Bytes > 32ull * 1024 * 1024)) {
							Value->PendingViews &= ~Flag;
							Value->DeferredViews |= Flag;
							++DeferredMaterialViewUploads;
							continue;
						}
						UploadMaterialView(*Value, Index, CopyPass, UsedReusableTransfer);
						++Uploads;
						if (Layout) UploadBytes += Layout->Bytes;
					}
				}
			}
			if (!TerrainPalettes.empty() && Budget && Budget->Enabled && BeginCopy())
				PrepareTerrainPalettes(CopyPass, *Budget);
			bool OptionalFailure = !CopyPass && (!PendingMaterialEntries.empty() || !TerrainPalettes.empty());
			if (CopyPass) {
				SDL_EndGPUCopyPass(CopyPass);
				CopyPass = nullptr;
				const bool Submitted = SDL_SubmitGPUCommandBuffer(std::exchange(Commands, nullptr));
				if (!Submitted && BaseUpload)
					throw std::runtime_error(std::format("Failed to submit texture upload: {}", SDL_GetError()));
				OptionalFailure = !Submitted;
			}
			FinishPending(OptionalFailure);
			FinishTerrainPalettes(OptionalFailure);
			ReleaseStaging();
			TrimBaseUploadStaging();
		} catch (...) {
			if (CopyPass) SDL_EndGPUCopyPass(CopyPass);
			if (Commands) SDL_CancelGPUCommandBuffer(Commands);
			PendingMaterialEntries.clear();
			ReleaseStaging();
			DestroyResident();
			throw;
		}
	}

	SDL_GPUTexture *SDLTextureCache::Find(RenderTextureIdentity Texture) const {
		const auto Found = Textures.find(Texture);
		return Found == Textures.end() ? nullptr : Found->second.Texture;
	}

	RenderTextureFormat SDLTextureCache::GetFormat(RenderTextureIdentity Texture) const {
		const auto Found = Textures.find(Texture);
		if (Found == Textures.end()) throw std::out_of_range("[Render:Texture] Texture has no SDL residency");
		return Found->second.Format;
	}

	SDLMaterialTextureBinding SDLTextureCache::FindMaterialTexture(RenderTextureIdentity Texture, bool Srgb) {
		const auto Found = Textures.find(Texture);
		if (Found == Textures.end()) return {};
		auto &Value = Found->second;
		if (Value.Format == RenderTextureFormat::Rgba32Float) return {Value.Texture, Srgb, false};
		Value.LastDemandEpoch = MaterialEpoch;
		auto &View = Value.Views[Srgb ? 1 : 0];
		if (!View.Texture || View.AttemptedRevision != Value.Revision) {
			if (View.AttemptedRevision != Value.Revision &&
				(!Value.PreparedBacking.expired() || Value.GetSource() || (Value.SourceBackingRevision == Value.Revision &&
				 !Value.SourceBacking.expired()))) {
				Value.DeferredViews |= Srgb ? SRGB_VIEW : LINEAR_VIEW;
			}
			if (BoundedPreparation && View.Texture) {
				View.LastUsedEpoch = MaterialEpoch;
				return {View.Texture, Srgb, View.Levels > 1,View.ReadyPublishedStorage,View.ReadyPreparedBytes};
			}
			return {Value.Texture, false, false};
		}
		View.LastUsedEpoch = MaterialEpoch;
		return {View.Texture, Srgb, View.Levels > 1,View.ReadyPublishedStorage,View.ReadyPreparedBytes};
	}

	SDLMaterialTextureBinding SDLTextureCache::FindMaskedMaterialTexture(RenderTextureIdentity Texture, bool Srgb,
		float AlphaCutoff, float FinalConstantAlpha, const RenderSamplerState &Sampler, bool ConstantVertexAlphaSupported) {
		// Preserve baseline ordinary demand, but every mask fallback must use
		// current source alpha. Ordinary-view completion has no mask epoch.
		(void)FindMaterialTexture(Texture, Srgb);
		const auto Found = Textures.find(Texture);
		if (Found == Textures.end()) return {};
		const auto &Source = Found->second;
		// Float sources already contain scene-linear RGB; preserve their existing
		// bypass of sRGB decoding even though they have no native sRGB format.
		const SDLMaterialTextureBinding Fallback{Source.Texture,
			Srgb && Source.Format == RenderTextureFormat::Rgba32Float, false};
		using Min = RenderTextureMinFilter;
		if (!ConstantVertexAlphaSupported || Sampler.MinFilter == Min::Nearest || Sampler.MinFilter == Min::Linear)
			return Fallback;
		const auto Key = SDLAlphaCoverageKey::Make(AlphaCutoff, FinalConstantAlpha, Srgb,
			static_cast<std::uint8_t>(Sampler.WrapU), static_cast<std::uint8_t>(Sampler.WrapV));
		if (!Key) return Fallback;
		if (Source.Format != RenderTextureFormat::Rgba8Unorm) return Fallback;
		auto &Value = Found->second;
		Value.LastDemandEpoch = MaterialEpoch;
		for (unsigned Index = 2; Index < Value.Views.size(); ++Index) {
			auto &View = Value.Views[Index];
			if (View.Coverage != Key) continue;
			View.LastUsedEpoch = MaterialEpoch;
			View.LastMaskDrawEpoch = MaskDrawEpoch;
			if (View.Texture && View.ReadyRevision == Value.Revision)
				return {View.Texture, Srgb, View.Levels > 1};
			if (View.AttemptedRevision != Value.Revision) Value.DeferredViews |= static_cast<std::uint8_t>(1u << Index);
			return Fallback;
		}
		for (auto &Demand : Value.MaskDemands) if (Demand.Key == Key) {
			Demand.DrawEpoch = MaskDrawEpoch;
			return Fallback;
		}
		for (auto &Demand : Value.MaskDemands) if (!Demand.Key) {
			Demand.Key = Key; Demand.DrawEpoch = MaskDrawEpoch;
			return Fallback;
		}
		++MaterialViewFallbacks;
		return Fallback;
	}
}
