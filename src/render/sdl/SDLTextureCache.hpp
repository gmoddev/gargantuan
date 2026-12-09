#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include "gargantuan/render/RenderResourceInventory.hpp"
#include "render/sdl/SDLMaterialMips.hpp"
#include "render/sdl/SDLAlphaCoverageMips.hpp"
#include "render/sdl/SDLVisualUploadBudget.hpp"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace gargantuan {
	struct SDLRendererMetrics;
	struct SDLMaterialTextureBinding {
		SDL_GPUTexture *Texture = nullptr;
		bool NativeSrgb = false;
		bool HasMipmaps = false;
		std::optional<RenderPreparedTextureStorage> PreparedStorage;
		std::uint64_t PreparedBytes = 0;
	};
	using SDLPreparedTextureReadyAccounting = RenderPreparedTextureInventory;
	struct SDLTerrainBlendBinding {
		std::array<SDL_GPUTexture *, 5> Textures{};
		std::array<RenderSamplerState, 5> Samplers{};
	};

	class SDLTextureCache final {
	  public:
		explicit SDLTextureCache(SDL_GPUDevice *GpuDevice, SDLRendererMetrics *MetricsValue = nullptr,
			std::uint64_t MaterialBudget = 128ull * 1024 * 1024,
			std::uint64_t SourceBudget = 128ull * 1024 * 1024)
			: Gpu(GpuDevice), Metrics(MetricsValue),
			  MaterialViewBudget(MaterialBudget <= 128ull * 1024 * 1024 ? MaterialBudget : 128ull * 1024 * 1024),
			  MaterialSourceBudget(SourceBudget <= 128ull * 1024 * 1024 ? SourceBudget : 128ull * 1024 * 1024) {}

		SDLTextureCache(const SDLTextureCache &) = delete;
		SDLTextureCache &operator=(const SDLTextureCache &) = delete;

		void ApplyPublication(const RenderPublication &Publication, SDLVisualUploadBudget *Budget = nullptr);
		void Destroy();
		[[nodiscard]] SDL_GPUTexture *Find(RenderTextureIdentity Texture) const;
		[[nodiscard]] RenderTextureFormat GetFormat(RenderTextureIdentity Texture) const;
		[[nodiscard]] SDLMaterialTextureBinding FindMaterialTexture(RenderTextureIdentity Texture, bool Srgb);
		[[nodiscard]] SDLMaterialTextureBinding FindMaskedMaterialTexture(RenderTextureIdentity Texture, bool Srgb,
			float AlphaCutoff, float FinalConstantAlpha, const RenderSamplerState &Sampler, bool ConstantVertexAlphaSupported);
		// Once per actual view draw, before applying its publication. Resource-only
		// ApplyPublication calls must not age visible mask demands/preparations.
		void BeginMaskDraw() { ++MaskDrawEpoch; }
		[[nodiscard]] std::uint64_t GetMaskViewGeneration() const { return MaskViewGeneration; }
		// Native sampling representation, independently of canonical source revision.
		[[nodiscard]] std::uint64_t GetMaterialViewGeneration() const { return MaterialViewGeneration; }
		[[nodiscard]] SDL_GPUTexture *GetWhiteTexture();
		[[nodiscard]] std::optional<SDLTerrainBlendBinding> FindTerrainBlendPalette(
			const std::shared_ptr<const RenderTerrainBlendPalette> &Palette);
		[[nodiscard]] std::uint64_t GetResidencyGeneration() const { return ResidencyGeneration; }
		[[nodiscard]] std::uint64_t GetMaterialViewBytes() const { return MaterialViewBytes; }
		[[nodiscard]] std::uint64_t GetMaterialSourceBytes() const { return MaterialSourceBytes + TerrainPaletteSourceBytes + PreparedSourceHoldBytes; }
		[[nodiscard]] std::uint64_t GetMaterialPreparationBytes() const { return MaterialPreparationBytes; }
		[[nodiscard]] std::uint64_t GetPreparedSourceHoldBytes() const { return PreparedSourceHoldBytes; }
		[[nodiscard]] SDLPreparedTextureReadyAccounting GetReadyPreparedAccounting() const {
			SDLPreparedTextureReadyAccounting Result;
			const auto Count=[&](const auto &Value) {
				if (Value.Texture) { ++Result.BaseTextureCount;
					Result.BaseTextureLogicalBytes+=std::uint64_t(Value.Width)*Value.Height*GetRenderTexturePixelBytes(Value.Format); }
				for (const auto &View:Value.Views) {
					if (View.Preparing && View.Preparing->Texture) { ++Result.PreparingTextureCount;
						Result.PreparingTextureLogicalBytes+=View.Preparing->UploadLayout.Bytes; }
					if (!View.Texture || !View.ReadyPublishedStorage) continue;
					const auto Index=static_cast<std::size_t>(*View.ReadyPublishedStorage);
					++Result.ReadyCounts[Index];Result.ReadyBytes[Index]+=View.ReadyPreparedBytes;
					if (View.ReadyRevision==Value.Revision) {
						++Result.CurrentReadyCounts[Index];Result.CurrentReadyBytes[Index]+=View.ReadyPreparedBytes;
					}
				}
			};
			for (const auto &[Identity,Value]:Textures) { (void)Identity;Count(Value); }
			Count(White);
			Result.PreparedSourceHoldLogicalBytes=PreparedSourceHoldBytes;
			Result.MaterialViewLedgerLogicalBytes=MaterialViewBytes;
			Result.BaseUploadStagingCapacityBytes=BaseUploadStagingBytes;
			Result.MaterialUploadRetainedCapacityBytes=MaterialUploadCapacity;
			return Result;
		}
		void VisitPreparedBackings(const std::function<void(const void*,std::uint64_t,std::uint64_t,const char*)> &Visitor) const {
			for (const auto &[Identity,Value]:Textures) {
				(void)Identity;
				for (const auto &View:Value.Views) if (View.Preparing && View.Preparing->PublishedBytes) {
					const auto &Bytes=View.Preparing->PublishedBytes;
					Visitor(Bytes.get(),Bytes->size(),Bytes->capacity(),"BackendPreparedTextureHold");
				}
			}
		}
		[[nodiscard]] std::uint64_t GetTerrainBlendReadyCount() const {
			return std::ranges::count_if(TerrainPalettes, [](const auto &View) { return View.Ready.Textures[0] != nullptr; });
		}
		[[nodiscard]] std::uint64_t GetTerrainBlendUnsupportedCount() const {
			return std::ranges::count_if(TerrainPalettes, [](const auto &View) { return View.Unsupported; });
		}
		[[nodiscard]] std::uint64_t GetTerrainBlendBytes() const {
			std::uint64_t Bytes = 0;
			for (const auto &View : TerrainPalettes) Bytes += View.ReadyBytes + (View.Preparing ? View.Preparing->TextureBytes : 0);
			return Bytes;
		}
		[[nodiscard]] std::uint64_t GetMaterialSourceEvictions() const { return MaterialSourceEvictions; }
		[[nodiscard]] std::uint64_t GetMaterialSourceRehydrates() const { return MaterialSourceRehydrates; }
		[[nodiscard]] std::uint64_t GetMaterialSourceBudget() const { return MaterialSourceBudget; }
		[[nodiscard]] std::uint64_t GetMaterialViewFallbacks() const { return MaterialViewFallbacks; }
		[[nodiscard]] std::uint64_t GetMaterialViewEvictions() const { return MaterialViewEvictions; }
		[[nodiscard]] std::uint64_t GetDeferredMaterialViewUploads() const { return DeferredMaterialViewUploads; }
		[[nodiscard]] std::uint64_t GetMaterialViewBudget() const { return MaterialViewBudget; }
		[[nodiscard]] std::uint32_t GetMaterialUploadStagingBytes() const { return MaterialUploadCapacity; }
		[[nodiscard]] std::uint64_t GetBaseUploadStagingBytes() const { return BaseUploadStagingBytes; }
		[[nodiscard]] std::uint64_t GetBaseUploadStagingEvictions() const { return BaseUploadStagingEvictions; }

	  private:
		struct TerrainLayerSource {
			std::optional<RenderTextureIdentity> Texture;
			std::uint64_t Revision = 0;
			std::shared_ptr<const std::vector<std::uint8_t>> Pixels;
		};
		struct TerrainPalettePreparation {
			std::array<SDL_GPUTexture *, 5> Textures{};
			std::array<SDLMaterialMipLayout, 5> Layouts;
			std::array<RenderSamplerState, 5> Samplers;
			std::array<std::vector<TerrainLayerSource>, 5> Sources;
			std::uint64_t SourceBytes = 0;
			std::uint64_t TextureBytes = 0;
			std::unique_ptr<std::uint8_t[]> Pixels;
			std::uint32_t CpuBytes = 0;
			std::uint32_t PreparedPixels = 0;
			std::uint32_t UploadLevel = 0;
			std::uint32_t UploadPixel = 0;
			unsigned Channel = 0;
			unsigned Layer = 0;
		};
		struct TerrainPaletteView {
			std::shared_ptr<const RenderTerrainBlendPalette> Palette;
			SDLTerrainBlendBinding Ready;
			std::array<std::vector<std::uint64_t>, 5> ReadyRevisions;
			std::unique_ptr<TerrainPalettePreparation> Preparing;
			std::uint64_t ReadyBytes = 0;
			std::uint64_t LastDemandEpoch = 0;
			bool Unsupported = false;
		};
		struct MaterialPreparation {
			SDL_GPUTexture *Texture = nullptr;
			std::unique_ptr<std::uint8_t[]> Pixels;
			SDLMaterialMipLayout Layout;
			SDLMaterialMipLayout UploadLayout;
			std::uint64_t Revision = 0;
			std::uint32_t PreparedPixels = 0;
			std::uint32_t UploadLevel = 0;
			std::uint32_t UploadPixel = 0;
			SDLAlphaCoveragePreparation Coverage;
			std::shared_ptr<const std::vector<std::uint8_t>> PublishedBytes;
			RenderPreparedTextureStorage PublishedStorage = RenderPreparedTextureStorage::Rgba8Unorm;
		};
		struct MaterialView {
			SDL_GPUTexture *Texture = nullptr;
			std::uint64_t AttemptedRevision = 0;
			std::uint32_t Bytes = 0;
			std::uint32_t Levels = 0;
			std::uint64_t LastUsedEpoch = 0;
			std::uint64_t LastMaskDrawEpoch = 0;
			std::uint64_t ReadyRevision = 0;
			std::optional<RenderPreparedTextureStorage> ReadyPublishedStorage;
			std::uint64_t ReadyPreparedBytes = 0;
			std::optional<SDLAlphaCoverageKey> Coverage;
			std::unique_ptr<MaterialPreparation> Preparing;
		};
		struct MaskDemand {
			std::optional<SDLAlphaCoverageKey> Key;
			std::uint64_t DrawEpoch = 0;
		};

		struct Entry {
			SDL_GPUTexture *Texture = nullptr;
			SDL_GPUTransferBuffer *TransferBuffer = nullptr;
			std::uint64_t Revision = 0;
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm;
			std::shared_ptr<const std::vector<std::uint8_t>> Source;
			std::weak_ptr<const std::vector<std::uint8_t>> SourceBacking;
			std::uint64_t SourceBackingRevision = 0;
			std::weak_ptr<const RenderPreparedTextureViews> PreparedBacking;
			std::unique_ptr<std::vector<std::uint8_t>> PatchedSource;
			// Ordinary linear/sRGB derivatives retain their original slots. Mask
			// variants have a distinct purpose and a hard four-per-source cap.
			std::array<MaterialView, 6> Views;
			std::array<MaskDemand, 4> MaskDemands;
			std::uint8_t RequestedViews = 0;
			std::uint8_t PendingViews = 0;
			std::uint8_t DeferredViews = 0;
			std::uint64_t LastDemandEpoch = 0;
			std::uint64_t LastUploadSerial = 0;
			[[nodiscard]] const std::vector<std::uint8_t> *GetSource() const {
				return PatchedSource ? PatchedSource.get() : Source.get();
			}
		};

		Entry CreateEntry(std::uint32_t Width, std::uint32_t Height, std::uint64_t Revision,
			RenderTextureFormat Format = RenderTextureFormat::Rgba8Unorm);
		void DestroyView(MaterialView &View);
		void BumpMaterialViewGeneration() noexcept {
			if (MaterialViewGeneration != ~std::uint64_t{0}) ++MaterialViewGeneration;
		}
		void DropRetainedSource(Entry &Value);
		void ForgetSource(Entry &Value);
		void RetainSource(Entry &Value, const std::shared_ptr<const std::vector<std::uint8_t>> &Pixels,
			std::uint64_t Revision);
		[[nodiscard]] bool TryRetainSource(Entry &Value, std::uint64_t Revision);
		[[nodiscard]] bool EvictRetainedSources(std::uint64_t RequiredBytes, Entry &Except);
		void UpdateSource(Entry &Value, const RenderTextureUpdate &Update);
		void QueueMaterialViews(Entry &Value, std::uint8_t Requested);
		void QueueMaterial(const RenderMaterialState &Material);
		void QueueMaskedDemands();
		void QueueDeferredMaterialViews();
		bool EvictMaterialViews(std::uint32_t RequiredBytes, Entry &Except);
		[[nodiscard]] SDL_GPUTransferBuffer *GetMaterialTransfer(std::uint32_t Bytes, bool Reuse);
		void UploadMaterialView(Entry &Value, unsigned Index, SDL_GPUCopyPass *CopyPass, bool &UsedReusableTransfer);
		void PrepareMaterialView(Entry &Value, unsigned Index, SDL_GPUCopyPass *CopyPass, SDLVisualUploadBudget &Budget);
		bool PreparePublishedMaterialView(Entry &Value,unsigned Index,SDL_GPUCopyPass *CopyPass,SDLVisualUploadBudget &Budget);
		void CancelPreparation(MaterialView &View);
		void PrepareTerrainPalettes(SDL_GPUCopyPass *CopyPass, SDLVisualUploadBudget &Budget);
		void FinishTerrainPalettes(bool Failed);
		void CancelTerrainPalette(TerrainPaletteView &View);
		void DestroyTerrainPalette(TerrainPaletteView &View);
		[[nodiscard]] bool EvictStaleTerrainPalette();
		void DestroyEntry(Entry &Value);
		[[nodiscard]] bool CanReuseFullResyncTextures(const RenderPublication &Publication) const;
		void DestroyResident();
		void TrimBaseUploadStaging();
		void Upload(
			Entry &Value,
			SDL_GPUCopyPass *CopyPass,
			std::uint32_t X,
			std::uint32_t Y,
			std::uint32_t Width,
			std::uint32_t Height,
			const std::vector<std::uint8_t> &Pixels,
			bool Initial
		);

		SDL_GPUDevice *Gpu = nullptr;
		SDLRendererMetrics *Metrics = nullptr;
		std::unordered_map<RenderTextureIdentity, Entry, RenderTextureIdentityHash> Textures;
		std::uint64_t ResidencyGeneration = 0;
		std::uint64_t MaskViewGeneration = 0;
		std::uint64_t MaterialViewGeneration = 0;
		std::uint64_t MaterialViewBytes = 0;
		std::uint64_t MaterialSourceBytes = 0;
		std::uint64_t MaterialSourceEvictions = 0;
		std::uint64_t MaterialSourceRehydrates = 0;
		std::uint64_t MaterialViewFallbacks = 0;
		std::uint64_t MaterialViewEvictions = 0;
		std::uint64_t DeferredMaterialViewUploads = 0;
		std::uint64_t MaterialViewBudget = 128ull * 1024 * 1024;
		std::uint64_t MaterialSourceBudget = 128ull * 1024 * 1024;
		std::uint64_t MaterialEpoch = 0;
		std::uint64_t MaskDrawEpoch = 0;
		std::uint64_t MaterialPreparationBytes = 0;
		std::uint64_t PreparedSourceHoldBytes = 0;
		std::uint64_t TerrainPaletteSourceBytes = 0;
		std::vector<TerrainPaletteView> TerrainPalettes;
		bool BoundedPreparation = false;
		std::vector<Entry *> PendingMaterialEntries;
		std::vector<SDL_GPUTransferBuffer *> MaterialStaging;
		SDL_GPUTransferBuffer *MaterialUploadBuffer = nullptr;
		std::uint32_t MaterialUploadCapacity = 0;
		std::uint64_t BaseUploadStagingBytes = 0;
		std::uint64_t BaseUploadStagingEvictions = 0;
		std::uint64_t BaseUploadSerial = 0;
		Entry White;
	};
}
