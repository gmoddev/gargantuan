// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "assets/PreparedTextureArtifact.hpp"
#include <algorithm>
#include <bit>
#include <stdexcept>

namespace gargantuan {
    namespace {
        constexpr std::array<std::uint8_t,8> Magic{'G','A','R','G','T','E','X','1'};
        struct Writer {
            std::vector<std::uint8_t> Bytes;
            void U32(std::uint32_t Value) { for (unsigned I=0;I<4;++I) Bytes.push_back(static_cast<std::uint8_t>(Value>>(I*8))); }
            void U64(std::uint64_t Value) { U32(static_cast<std::uint32_t>(Value)); U32(static_cast<std::uint32_t>(Value>>32)); }
            void Digest(const RenderTextureDigest &Value) { Bytes.insert(Bytes.end(),Value.begin(),Value.end()); }
        };
        struct Reader {
            std::span<const std::uint8_t> Bytes;
            std::size_t Position=0;
            std::span<const std::uint8_t> Take(std::size_t Count) {
                if (Count>Bytes.size()-Position) throw std::invalid_argument("Truncated prepared texture artifact");
                auto Value=Bytes.subspan(Position,Count);Position+=Count;return Value;
            }
            std::uint32_t U32() { auto Value=Take(4);std::uint32_t Result=0;for(unsigned I=0;I<4;++I) Result|=std::uint32_t(Value[I])<<(I*8);return Result; }
            std::uint64_t U64() { const auto Low=U32();return Low|(std::uint64_t(U32())<<32); }
            RenderTextureDigest Digest() { RenderTextureDigest Result;auto Value=Take(Result.size());std::ranges::copy(Value,Result.begin());return Result; }
        };
        AssetDiagnostic Failure(std::string Message) { return {"PreparedTextureArtifact",std::move(Message)}; }
    }
    std::expected<std::shared_ptr<const std::vector<std::uint8_t>>,AssetDiagnostic>
    EncodePreparedTextureArtifact(const RenderPreparedTextureViews &Views,const AssetContentId &Source,
        std::uint32_t Width,std::uint32_t Height) {
        if (!Source.IsValid() || !ValidateRenderPreparedTextureViews(Views,Width,Height))
            return std::unexpected(Failure("Prepared texture layout or source identity is invalid"));
        Writer Out;Out.Bytes.insert(Out.Bytes.end(),Magic.begin(),Magic.end());
        Out.U32(1);Out.Digest(Source.Bytes);Out.U32(Width);Out.U32(Height);Out.U32(static_cast<std::uint32_t>(Views.size()));
        for (const auto &View:Views) {
            if(View.Recipe.SourceSha256!=Source.Bytes) return std::unexpected(Failure("Prepared texture recipe source differs"));
            Out.U32(static_cast<std::uint32_t>(View.Key.Semantic));Out.U32(static_cast<std::uint32_t>(View.Key.Alpha));
            Out.U32(std::bit_cast<std::uint32_t>(View.Key.AlphaCutoff));Out.U32(std::bit_cast<std::uint32_t>(View.Key.FinalConstantAlpha));
            Out.U32(View.Key.WrapU);Out.U32(View.Key.WrapV);Out.Digest(View.Recipe.SourceSha256);
            Out.Digest(View.Recipe.CodecSha256);Out.Digest(View.Recipe.SettingsSha256);
            Out.U32(static_cast<std::uint32_t>(View.Recipe.Codec));Out.U32(View.Recipe.PreparationVersion);
            Out.U32(View.Recipe.CodecVersion);Out.U32(View.Recipe.Quality);Out.U32(static_cast<std::uint32_t>(View.Storage));
            Out.U32(static_cast<std::uint32_t>(View.Mips.size()));
            for(const auto &Mip:View.Mips) { Out.U32(Mip.Width);Out.U32(Mip.Height);Out.U64(Mip.Offset);Out.U64(Mip.Size); }
            Out.U64(View.Bytes->size());Out.Bytes.insert(Out.Bytes.end(),View.Bytes->begin(),View.Bytes->end());
        }
        if(Out.Bytes.size()>AssetLimits::MaximumArtifactBytes) return std::unexpected(Failure("Prepared artifact exceeds bounded artifact size"));
        return std::make_shared<const std::vector<std::uint8_t>>(std::move(Out.Bytes));
    }
    std::expected<std::shared_ptr<const RenderPreparedTextureViews>,AssetDiagnostic>
    DecodePreparedTextureArtifact(std::span<const std::uint8_t> Encoded,const AssetContentId &Content,
        const AssetContentId &Source,std::uint32_t Width,std::uint32_t Height) {
        if(!Content.IsValid() || !Source.IsValid() || Encoded.size()>AssetLimits::MaximumArtifactBytes || AssetContentId::Hash(Encoded)!=Content)
            return std::unexpected(Failure("Prepared artifact hash, source or size is invalid"));
        try {
            Reader In{Encoded};auto Header=In.Take(Magic.size());
            if(!std::ranges::equal(Header,Magic) || In.U32()!=1 || In.Digest()!=Source.Bytes || In.U32()!=Width || In.U32()!=Height)
                return std::unexpected(Failure("Prepared artifact header or source binding differs"));
            const auto Count=In.U32();if(Count==0 || Count>MaximumRenderPreparedTextureViews) return std::unexpected(Failure("Prepared variant count is invalid"));
            auto Views=std::make_shared<RenderPreparedTextureViews>();Views->reserve(Count);
            std::uint64_t Total=0;
            for(std::uint32_t I=0;I<Count;++I) {
                RenderPreparedTextureView View;View.Width=Width;View.Height=Height;
                const auto Semantic=In.U32(),Alpha=In.U32();
                if(Semantic>2 || Alpha>1) return std::unexpected(Failure("Prepared semantic is unsupported"));
                View.Key.Semantic=static_cast<RenderPreparedTextureSemantic>(Semantic);View.Key.Alpha=static_cast<RenderPreparedTextureAlpha>(Alpha);
                View.Key.AlphaCutoff=std::bit_cast<float>(In.U32());View.Key.FinalConstantAlpha=std::bit_cast<float>(In.U32());
                const auto WrapU=In.U32(),WrapV=In.U32();if(WrapU>2 || WrapV>2) return std::unexpected(Failure("Prepared wrap is invalid"));
                View.Key.WrapU=static_cast<std::uint8_t>(WrapU);View.Key.WrapV=static_cast<std::uint8_t>(WrapV);
                View.Recipe.SourceSha256=In.Digest();View.Recipe.CodecSha256=In.Digest();View.Recipe.SettingsSha256=In.Digest();
                const auto Codec=In.U32();if(Codec>2) return std::unexpected(Failure("Prepared codec is unsupported"));
                View.Recipe.Codec=static_cast<RenderPreparedTextureCodec>(Codec);View.Recipe.PreparationVersion=In.U32();
                View.Recipe.CodecVersion=In.U32();View.Recipe.Quality=In.U32();const auto Storage=In.U32();
                if(Storage>7 || View.Recipe.SourceSha256!=Source.Bytes) return std::unexpected(Failure("Prepared source or storage differs"));
                View.Storage=static_cast<RenderPreparedTextureStorage>(Storage);
                const auto Mips=In.U32();if(Mips==0 || Mips>13) return std::unexpected(Failure("Prepared mip count is invalid"));
                for(std::uint32_t M=0;M<Mips;++M) { auto W=In.U32(),H=In.U32();auto Offset=In.U64(),Size=In.U64();View.Mips.push_back({W,H,Offset,Size}); }
                const auto Size=In.U64();if(Size>MaximumRenderPreparedTextureBytes-Total) return std::unexpected(Failure("Prepared payload exceeds bounded total"));
                Total+=Size;auto Bytes=In.Take(static_cast<std::size_t>(Size));
                View.Bytes=std::make_shared<const std::vector<std::uint8_t>>(Bytes.begin(),Bytes.end());Views->push_back(std::move(View));
            }
            if(In.Position!=Encoded.size() || !ValidateRenderPreparedTextureViews(*Views,Width,Height)) return std::unexpected(Failure("Prepared artifact layout or trailing data is invalid"));
            return std::shared_ptr<const RenderPreparedTextureViews>(std::move(Views));
        } catch(const std::invalid_argument &Error) { return std::unexpected(Failure(Error.what())); }
    }
}
