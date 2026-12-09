// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
	using namespace gargantuan;
	void Require(bool Value,const char *Message) { if (!Value) throw std::runtime_error(Message); }
	std::shared_ptr<const RenderPreparedTextureViews> Cook(unsigned Width,unsigned Height,std::span<const std::uint8_t> Pixels,
		RenderPreparedTextureSemantic Semantic=RenderPreparedTextureSemantic::LinearData) {
		const std::array Keys{RenderPreparedTextureKey{.Semantic=Semantic}};
		auto Result=CookPreparedTextureViews(Width,Height,Pixels,RenderTextureDigest{1},Keys,{.CompressBc7=false});
		Require(Result.has_value(),"uncompressed semantic cooker failed");return *Result;
	}
	void Layouts() {
		using S=RenderPreparedTextureStorage;
		Require(GetRenderPreparedTextureMipBytes(1,1,S::Bc7RgbaUnorm)==16 && GetRenderPreparedTextureMipBytes(5,3,S::Bc1RgbaUnorm)==16,
			"block-ceil byte calculation lost tiny or odd extents");
		Require(!GetRenderPreparedTextureMipBytes(0,1,S::Bc7RgbaUnorm) &&
			!GetRenderPreparedTextureMipBytes(UINT32_MAX,UINT32_MAX,S::Bc7RgbaUnorm),"oversize dimensions bypassed bounded arithmetic");
		std::array<std::uint8_t,60> Source{};Source[56]=Source[59]=255;
		const auto Good=Cook(5,3,Source);
		Require(Good->front().Mips.size()==3 && Good->front().Bytes->size()==72 &&
			(*Good->front().Bytes)[64]==34 && (*Good->front().Bytes)[68]==17,"odd-footprint filter dropped trailing coverage");
		const auto Reject=[&](auto Mutation) {
			auto Broken=*Good;Mutation(Broken);Require(!ValidateRenderPreparedTextureViews(Broken,5,3),"malformed prepared layout was accepted");
		};
		Reject([](auto &V){V[0].Mips.pop_back();});
		Reject([](auto &V){V[0].Mips.push_back(V[0].Mips.back());});
		Reject([](auto &V){V[0].Mips[1].Offset++;});
		Reject([](auto &V){V[0].Mips[1].Size++;});
		Reject([](auto &V){V[0].Mips[1].Width++;});
		Reject([](auto &V){V[0].Mips[0].Offset=UINT64_MAX;});
		Reject([](auto &V){V[0].Bytes.reset();});
		Reject([](auto &V){auto B=std::make_shared<std::vector<std::uint8_t>>(*V[0].Bytes);B->push_back(0);V[0].Bytes=B;});
		Reject([](auto &V){V[0].Storage=static_cast<S>(255);});
		Reject([](auto &V){V[0].Key.Semantic=RenderPreparedTextureSemantic::SrgbColor;});
		Reject([](auto &V){V[0].Key.FinalConstantAlpha=std::numeric_limits<float>::quiet_NaN();});
		Reject([](auto &V){V.push_back(V.front());});
		Reject([](auto &V){V.resize(7,V.front());});
		Reject([](auto &V){V[0].Recipe.PreparationVersion=2;});
		Reject([](auto &V){V[0].Recipe.Codec=static_cast<RenderPreparedTextureCodec>(255);});
	}
	void Semantics() {
		const std::array<std::uint8_t,8> Pixels{0,0,0,0,255,255,255,255};
		const auto Linear=Cook(2,1,Pixels),Color=Cook(2,1,Pixels,RenderPreparedTextureSemantic::SrgbColor);
		Require((*Linear->front().Bytes)[8]==128 && (*Color->front().Bytes)[8]==188 &&
			(*Color->front().Bytes)[11]==128,"color transfer or alpha filtering semantics changed");
		Require(Linear->front().Recipe.SettingsSha256!=Color->front().Recipe.SettingsSha256 &&
			Linear->front().Recipe.SourceSha256==Color->front().Recipe.SourceSha256,"semantic recipe aliases distinct filtering roles");
		const std::array<std::uint8_t,8> Normals{255,128,128,255,128,255,128,255};
		const auto Normal=Cook(2,1,Normals,RenderPreparedTextureSemantic::NormalRgb);
		Require((*Normal->front().Bytes)[8]>210 && (*Normal->front().Bytes)[9]>210,"normal semantic failed vector filtering/normalization");
		const std::array Keys{RenderPreparedTextureKey{}};
		Require(!CookPreparedTextureViews(2,1,Pixels,RenderTextureDigest{1},Keys,{.CompressBc7=false,.Cancelled=[] { return true; }}),
			"cancelled cook still performed work");
		auto Mask=Keys;Mask[0].Alpha=RenderPreparedTextureAlpha::MaskCoverage;Mask[0].AlphaCutoff=.5f;
		Require(!CookPreparedTextureViews(2,1,Pixels,RenderTextureDigest{1},Mask,{.CompressBc7=false}),"unqualified full MASK chain replaced the coverage default");
	}
	void Lifecycle() {
		const RenderTextureIdentity Texture{771,1};
		auto Source=std::make_shared<const std::vector<std::uint8_t>>(std::initializer_list<std::uint8_t>{1,2,3,255,4,5,6,255});
		const auto Prepared=Cook(2,1,*Source);
		RenderPublication Initial{.Id=1,.FullResync=true,.Frame={.ViewportWidth=64,.ViewportHeight=64}};
		Initial.TextureCreates.push_back({Texture,1,2,1,RenderTextureFormat::Rgba8Unorm,Source,Prepared});
		RenderProjection Projection;(void)Projection.Apply(Initial);
		Require(Projection.GetTexturePreparedViews(Texture)==Prepared,"projection did not retain immutable prepared ownership");
		auto Invalid=Initial;Invalid.Id=2;
		auto Broken=std::make_shared<RenderPreparedTextureViews>(*Prepared);Broken->front().Mips.pop_back();Invalid.TextureCreates[0].PreparedViews=Broken;
		bool Rejected=false;try {(void)Projection.Apply(Invalid);}catch (const std::invalid_argument&){Rejected=true;}
		Require(Rejected && Projection.GetLastPublicationId()==1 && Projection.GetTexturePreparedViews(Texture)==Prepared,
			"malformed prepared publication changed the accepted projection");
		RenderPublication Partial{.Id=2,.BaseId=1,.Frame=Initial.Frame};
		Partial.TextureUpdates.push_back({Texture,2,0,0,1,1,std::make_shared<const std::vector<std::uint8_t>>(4),Prepared});
		Rejected=false;try {(void)Projection.Apply(Partial);}catch (const std::invalid_argument&){Rejected=true;}
		Require(Rejected && Projection.GetTexturePreparedViews(Texture)==Prepared,"partial prepared attachment was accepted");
		Partial.TextureUpdates[0].PreparedViews.reset();(void)Projection.Apply(Partial);
		Require(!Projection.GetTexturePreparedViews(Texture),"raw patch retained stale prepared content");
		RenderPublication Remove{.Id=3,.BaseId=2,.Frame=Initial.Frame};Remove.TextureRemoves.push_back({Texture});(void)Projection.Apply(Remove);
		Initial.Id=4;Initial.TextureCreates[0].Texture.Generation=2;(void)Projection.Apply(Initial);
		Require(!Projection.GetTexturePreparedViews(Texture) && Projection.GetTexturePreparedViews({771,2})==Prepared,"generation replacement aliases stale derived ownership");
		Projection.Clear();Require(!Projection.GetTexturePreparedViews({771,2}),"clear retained prepared content");
	}
}
int main() try { Layouts();Semantics();Lifecycle();std::cout<<"[Render:PreparedTexture] Layout, semantic, denial and lifecycle controls passed\n";return 0; }
catch (const std::exception &Error) { std::cerr<<"[Render:PreparedTexture] "<<Error.what()<<'\n';return 1; }
