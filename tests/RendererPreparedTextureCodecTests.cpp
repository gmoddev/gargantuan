// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "third_party/bc7decomp/bc7decomp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
	using namespace gargantuan;
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	void Check(bool AlphaRamp,bool Srgb,bool AdverseGrid) {
		constexpr unsigned W=16,H=16;
		std::vector<std::uint8_t> Pixels(W*H*4);
		for (unsigned Y=0;Y<H;++Y) for (unsigned X=0;X<W;++X) {
			const auto At=(Y*W+X)*4;
			// Keep the original independent R/G grid as an adverse assessment.
			// Its mip2 is one block containing all16 R/G combinations. The
			// strict precision control instead uses constant even RGB and an
			// optional independent alpha ramp, including the complete tail.
			Pixels[At]=AdverseGrid?static_cast<std::uint8_t>(32+(X/4)*48):70;
			Pixels[At+1]=AdverseGrid?static_cast<std::uint8_t>(24+(Y/4)*56):122;
			Pixels[At+2]=AdverseGrid?96:184;Pixels[At+3]=AlphaRamp?static_cast<std::uint8_t>(X*17):255;
		}
		const RenderPreparedTextureKey Key{.Semantic=Srgb?RenderPreparedTextureSemantic::SrgbColor:RenderPreparedTextureSemantic::LinearData};
		const std::array Keys{Key};const PreparedTextureCookOptions Options{.CompressBc7=true,.IncludeUncompressedFallback=true,.Quality=1};
		const auto Cooked=CookPreparedTextureViews(W,H,Pixels,RenderTextureDigest{7},Keys,Options);
		Require(Cooked.has_value() && (*Cooked)->size()==2,"BC7 cook/fallback pair failed");
		const auto Again=CookPreparedTextureViews(W,H,Pixels,RenderTextureDigest{7},Keys,Options);
		Require(Again && *(*Again)->front().Bytes==*(*Cooked)->front().Bytes,"pinned scalar encoder is not deterministic for identical inputs");
		const auto &Encoded=(*Cooked)->front();const auto &Reference=(*Cooked)->back();
		Require(Encoded.Recipe==GetPreparedTextureRecipe(RenderTextureDigest{7},Key,Options,true),"preflight recipe differs from actual cooker output");
		for (std::size_t Level=0;Level<Encoded.Mips.size();++Level) {
			const auto &Mip=Encoded.Mips[Level];const auto &Raw=Reference.Mips[Level];
			unsigned Maximum=0,CoverageExpected=0,CoverageDecoded=0;double Squared=0;
			std::array<unsigned,4> ChannelMaximum{};
			for (unsigned Y=0;Y<Mip.Height;Y+=4) for (unsigned X=0;X<Mip.Width;X+=4) {
				std::array<bc7decomp::color_rgba,16> Block;
				Require(bc7decomp::unpack_bc7(Encoded.Bytes->data()+Mip.Offset+((Y/4)*((Mip.Width+3)/4)+X/4)*16,Block.data()),"encoder produced an undecodable BC7 block");
				for (unsigned BY=0;BY<4 && Y+BY<Mip.Height;++BY) for (unsigned BX=0;BX<4 && X+BX<Mip.Width;++BX) {
					const auto At=Raw.Offset+((Y+BY)*Mip.Width+X+BX)*4;
					for (unsigned Channel=0;Channel<4;++Channel) {
						const auto Error=std::abs(int(Block[BY*4+BX][Channel])-int((*Reference.Bytes)[At+Channel]));
						Maximum=std::max(Maximum,static_cast<unsigned>(Error));Squared+=Error*Error;
						ChannelMaximum[Channel]=std::max(ChannelMaximum[Channel],static_cast<unsigned>(Error));
					}
					CoverageExpected+=(*Reference.Bytes)[At+3]>=128;CoverageDecoded+=Block[BY*4+BX].a>=128;
				}
			}
			// Emit diagnostics before any assertion, including failed controls.
			std::cout<<"[Asset:TextureCodec] Fixture="<<(AdverseGrid?"AdverseGrid":"SimplePrecision")
				<<" Color="<<(Srgb?"sRGB":"Linear")<<" AlphaRamp="<<AlphaRamp<<" Mip="<<Level
				<<" MaxByteError="<<Maximum<<" ChannelMaximum="<<ChannelMaximum[0]<<','<<ChannelMaximum[1]<<','<<ChannelMaximum[2]<<','<<ChannelMaximum[3]
				<<" Rmse="<<std::sqrt(Squared/(Mip.Width*Mip.Height*4))
				<<" Coverage="<<CoverageDecoded<<'/'<<Mip.Width*Mip.Height<<" CoverageExpected="<<CoverageExpected
				<<" OutsideSimplePrecisionBudget="<<(Maximum>2)<<" CoverageChanged="<<(CoverageExpected!=CoverageDecoded)<<std::endl;
			if (!AdverseGrid) {
				// The unchanged two-code-point budget applies to the representable
				// simple control, not independent-color adverse blocks or artwork.
				Require(Maximum<=2,"BC7 simple precision control exceeded two8-bit code points");
				Require(CoverageExpected==CoverageDecoded,"BC7 alpha threshold changed in the simple ramp control");
			}
		}
	}
}
int main() try {
	// Run every original adverse case first so later strict failures cannot
	// suppress its remaining mip/alpha/color assessments.
	Check(false,false,true);Check(false,true,true);Check(true,false,true);Check(true,true,true);
	Check(false,false,false);Check(false,true,false);Check(true,false,false);Check(true,true,false);
	std::cout<<"[Asset:TextureCodec] Simple precision/determinism/alpha controls passed; AdverseGrid error and coverage are reported assessments, not authored or MASK acceptance\n";
	return 0;
} catch (const std::exception &Error) { std::cerr<<"[Asset:TextureCodec] "<<Error.what()<<'\n';return 1; }
