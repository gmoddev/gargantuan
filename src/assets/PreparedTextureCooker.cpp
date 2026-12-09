// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include <bit>
#include <cmath>
#include <mutex>
#include <new>
#include <string_view>
#if defined(GARGANTUAN_WITH_BC7_ENCODER) && GARGANTUAN_WITH_BC7_ENCODER
#include <bc7enc.h>
#endif

namespace gargantuan {
	namespace {
		using Semantic=RenderPreparedTextureSemantic;
		using Storage=RenderPreparedTextureStorage;
		double DecodeColor(double Value) { return Value<=.04045?Value/12.92:std::pow((Value+.055)/1.055,2.4); }
		double EncodeColor(double Value) { return Value<=.0031308?Value*12.92:1.055*std::pow(Value,1/2.4)-.055; }
		std::uint8_t Byte(double Value) { return static_cast<std::uint8_t>(std::clamp(std::lround(Value*255),0l,255l)); }
		void Append(std::vector<std::uint8_t> &Bytes,std::uint32_t Value) {
			for (unsigned Shift=0;Shift<32;Shift+=8) Bytes.push_back(static_cast<std::uint8_t>(Value>>Shift));
		}
		RenderTextureDigest SettingsDigest(const RenderPreparedTextureKey &Key,const PreparedTextureCookOptions &Options) {
			std::vector<std::uint8_t> Bytes{1,static_cast<std::uint8_t>(Key.Semantic),static_cast<std::uint8_t>(Key.Alpha),Key.WrapU,Key.WrapV};
			Append(Bytes,std::bit_cast<std::uint32_t>(Key.AlphaCutoff));Append(Bytes,std::bit_cast<std::uint32_t>(Key.FinalConstantAlpha));
			Append(Bytes,Options.Quality);Append(Bytes,1); // semantic area-filter version
			return AssetContentId::Hash(Bytes).Bytes;
		}
		RenderTextureDigest CodecDigest() {
			constexpr std::string_view Identity="bc7enc_rdo/b9438627eef73a1157e84201b6fa6eb2ffd6d9f0/scalar-bc7enc/MIT";
			return AssetContentId::Hash({reinterpret_cast<const std::uint8_t*>(Identity.data()),Identity.size()}).Bytes;
		}
		bool Cancelled(const PreparedTextureCookOptions &Options) { return Options.Cancelled && Options.Cancelled(); }
		std::expected<std::vector<std::vector<std::uint8_t>>,std::string> Mips(std::uint32_t Width,std::uint32_t Height,
			std::span<const std::uint8_t> Source,Semantic Meaning,const PreparedTextureCookOptions &Options) {
			std::vector<std::vector<std::uint8_t>> Result;
			Result.emplace_back(Source.begin(),Source.end());
			while (Width!=1 || Height!=1) {
				if (Cancelled(Options)) return std::unexpected("[Asset:TextureCook] Cancelled");
				const auto NextWidth=std::max(1u,Width/2),NextHeight=std::max(1u,Height/2);
				std::vector<std::uint8_t> Next(std::size_t(NextWidth)*NextHeight*4);
				const auto &Previous=Result.back();
				for (std::uint64_t Y=0;Y<NextHeight;++Y) {
					if (Cancelled(Options)) return std::unexpected("[Asset:TextureCook] Cancelled");
					const auto Top=Y*Height,Bottom=(Y+1)*Height;
					for (std::uint64_t X=0;X<NextWidth;++X) {
						const auto Left=X*Width,Right=(X+1)*Width;
						std::array<double,4> Sum{};double Weight=0;
						for (auto SrcY=Top/NextHeight;SrcY<=(Bottom-1)/NextHeight;++SrcY) {
							const auto WY=std::min(Bottom,(SrcY+1)*NextHeight)-std::max(Top,SrcY*NextHeight);
							for (auto SrcX=Left/NextWidth;SrcX<=(Right-1)/NextWidth;++SrcX) {
								const double W=WY*(std::min(Right,(SrcX+1)*NextWidth)-std::max(Left,SrcX*NextWidth));
								const auto At=(SrcY*Width+SrcX)*4;
								for (unsigned Channel=0;Channel<4;++Channel) {
									double V=Previous[At+Channel]/255.;
									if (Channel<3 && Meaning==Semantic::SrgbColor) V=DecodeColor(V);
									if (Channel<3 && Meaning==Semantic::NormalRgb) V=V*2-1;
									Sum[Channel]+=W*V;
								}
								Weight+=W;
							}
						}
						for (auto &Value:Sum) Value/=Weight;
						if (Meaning==Semantic::NormalRgb) {
							const auto Length=std::sqrt(Sum[0]*Sum[0]+Sum[1]*Sum[1]+Sum[2]*Sum[2]);
							for (unsigned Channel=0;Channel<3;++Channel)
								Sum[Channel]=((Length>1e-12?Sum[Channel]/Length:(Channel==2?1.:0.))+1)*.5;
						}
						for (unsigned Channel=0;Channel<4;++Channel)
							Next[(Y*NextWidth+X)*4+Channel]=Byte(Channel<3 && Meaning==Semantic::SrgbColor?EncodeColor(Sum[Channel]):Sum[Channel]);
					}
				}
				Result.push_back(std::move(Next));Width=NextWidth;Height=NextHeight;
			}
			return Result;
		}
	}
	RenderPreparedTextureRecipe GetPreparedTextureRecipe(const RenderTextureDigest &SourceSha256,
		const RenderPreparedTextureKey &Key,const PreparedTextureCookOptions &Options,bool Compressed) {
		return {SourceSha256,Compressed?CodecDigest():RenderTextureDigest{},SettingsDigest(Key,Options),
			Compressed?RenderPreparedTextureCodec::Bc7enc:RenderPreparedTextureCodec::None,1,Compressed?1u:0u,Options.Quality};
	}
	std::expected<std::shared_ptr<const RenderPreparedTextureViews>,std::string> CookPreparedTextureViews(
		std::uint32_t Width,std::uint32_t Height,std::span<const std::uint8_t> BaseRgba,
		const RenderTextureDigest &SourceSha256,std::span<const RenderPreparedTextureKey> Keys,const PreparedTextureCookOptions &Options) try {
		if (!Width || !Height || Width>MaximumRenderPreparedTextureDimension || Height>MaximumRenderPreparedTextureDimension ||
			BaseRgba.size()!=std::uint64_t(Width)*Height*4 || Keys.empty() || Keys.size()>MaximumRenderPreparedTextureViews || Options.Quality>4)
			return std::unexpected("[Asset:TextureCook] Invalid bounded source/quality/role request");
#if !(defined(GARGANTUAN_WITH_BC7_ENCODER) && GARGANTUAN_WITH_BC7_ENCODER)
		if (Options.CompressBc7) return std::unexpected("[Asset:TextureCook] BC7 encoder is not enabled in this build");
#endif
		const auto VariantCount=Keys.size()*(Options.CompressBc7 && Options.IncludeUncompressedFallback?2:1);
		if (VariantCount>MaximumRenderPreparedTextureViews) return std::unexpected("[Asset:TextureCook] Prepared variant limit exceeded");
		if (Cancelled(Options)) return std::unexpected("[Asset:TextureCook] Cancelled");
		auto Result=std::make_shared<RenderPreparedTextureViews>();
		std::uint64_t Total=0;
		for (std::size_t KeyIndex=0;KeyIndex<Keys.size();++KeyIndex) {
			const auto &Key=Keys[KeyIndex];
			if (!IsValidRenderPreparedTextureKey(Key) || Key.Alpha!=RenderPreparedTextureAlpha::Unmodified)
				return std::unexpected("[Asset:TextureCook] MASK keeps the existing validated coverage path");
			for (std::size_t Previous=0;Previous<KeyIndex;++Previous) if (Keys[Previous]==Key)
				return std::unexpected("[Asset:TextureCook] Duplicate semantic role request");
			auto Chain=Mips(Width,Height,BaseRgba,Key.Semantic,Options);
			if (!Chain) return std::unexpected(Chain.error());
			const unsigned Variants=Options.CompressBc7 && Options.IncludeUncompressedFallback?2:1;
			for (unsigned Variant=0;Variant<Variants;++Variant) {
				const bool Compressed=Options.CompressBc7 && Variant==0;
				const bool Srgb=Key.Semantic==Semantic::SrgbColor;
				RenderPreparedTextureView View;
				View.Key=Key;View.Width=Width;View.Height=Height;
				View.Storage=Compressed?(Srgb?Storage::Bc7RgbaSrgb:Storage::Bc7RgbaUnorm):(Srgb?Storage::Rgba8Srgb:Storage::Rgba8Unorm);
				View.Recipe=GetPreparedTextureRecipe(SourceSha256,Key,Options,Compressed);
				auto Bytes=std::make_shared<std::vector<std::uint8_t>>();
				std::uint32_t W=Width,H=Height;
				for (const auto &Pixels:*Chain) {
					const auto Size=*GetRenderPreparedTextureMipBytes(W,H,View.Storage);
					if (Size>MaximumRenderPreparedTextureBytes-Total) return std::unexpected("[Asset:TextureCook] Prepared payload limit exceeded");
					Total+=Size;const auto Offset=Bytes->size();Bytes->resize(Offset+Size);
					View.Mips.push_back({W,H,Offset,Size});
					if (!Compressed) std::copy(Pixels.begin(),Pixels.end(),Bytes->begin()+Offset);
#if defined(GARGANTUAN_WITH_BC7_ENCODER) && GARGANTUAN_WITH_BC7_ENCODER
					else {
						static std::once_flag Initialized;std::call_once(Initialized,bc7enc_compress_block_init);
						bc7enc_compress_block_params Parameters;bc7enc_compress_block_params_init(&Parameters);
						Parameters.m_uber_level=Options.Quality;
						if (!Srgb) bc7enc_compress_block_params_init_linear_weights(&Parameters);
						for (std::uint32_t Y=0;Y<H;Y+=4) {
							if (Cancelled(Options)) return std::unexpected("[Asset:TextureCook] Cancelled");
							for (std::uint32_t X=0;X<W;X+=4) {
								std::array<std::uint8_t,64> Block{};
								for (unsigned BY=0;BY<4;++BY) for (unsigned BX=0;BX<4;++BX)
									std::copy_n(Pixels.data()+(std::size_t(std::min(Y+BY,H-1))*W+std::min(X+BX,W-1))*4,4,Block.data()+(BY*4+BX)*4);
								bc7enc_compress_block(Bytes->data()+Offset+((std::size_t(Y/4)*((W+3)/4))+X/4)*16,Block.data(),&Parameters);
							}
						}
					}
#endif
					W=std::max(1u,W/2);H=std::max(1u,H/2);
				}
				View.Bytes=std::move(Bytes);Result->push_back(std::move(View));
			}
		}
		if (!ValidateRenderPreparedTextureViews(*Result,Width,Height)) return std::unexpected("[Asset:TextureCook] Prepared layout validation failed");
		return std::shared_ptr<const RenderPreparedTextureViews>(std::move(Result));
	} catch (const std::bad_alloc &) { return std::unexpected("[Asset:TextureCook] Preparation allocation failed"); }
}
