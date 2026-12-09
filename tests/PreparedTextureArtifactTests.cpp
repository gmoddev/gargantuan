#include "assets/PreparedTextureArtifact.hpp"
#include <iostream>
#include <stdexcept>

using namespace gargantuan;
namespace {
    void Require(bool Value,const char *Message) { if(!Value) throw std::runtime_error(Message); }
    RenderPreparedTextureViews Fixture(const AssetContentId &Source) {
        RenderPreparedTextureView View;
        View.Width=5;View.Height=3;View.Storage=RenderPreparedTextureStorage::Bc7RgbaUnorm;
        View.Recipe.SourceSha256=Source.Bytes;View.Recipe.Codec=RenderPreparedTextureCodec::Bc7enc;
        View.Recipe.CodecVersion=1;View.Recipe.Quality=1;
        View.Mips={{5,3,0,32},{2,1,32,16},{1,1,48,16}};
        View.Bytes=std::make_shared<const std::vector<std::uint8_t>>(64,19);
        return {View};
    }
}
int main() try {
    const std::vector<std::uint8_t> Original{1,2,3,4};
    const auto Source=AssetContentId::Hash(Original);
    const auto Views=Fixture(Source);
    auto Encoded=EncodePreparedTextureArtifact(Views,Source,5,3);
    Require(bool(Encoded),"valid odd-size complete BC7 chain must encode");
    const auto Content=AssetContentId::Hash(**Encoded);
    auto Decoded=DecodePreparedTextureArtifact(**Encoded,Content,Source,5,3);
    Require(bool(Decoded) && (**Decoded).size()==1 && *(**Decoded)[0].Bytes==*Views[0].Bytes &&
        (**Decoded)[0].Mips==Views[0].Mips && (**Decoded)[0].Recipe==Views[0].Recipe,"prepared roundtrip must preserve exact immutable values");
    auto Reencoded=EncodePreparedTextureArtifact(**Decoded,Source,5,3);
    Require(bool(Reencoded) && **Reencoded==**Encoded,"prepared encoding must be deterministic");
    for(std::size_t End=0;End<(*Encoded)->size();++End) {
        auto Prefix=std::span(**Encoded).first(End);
        Require(!DecodePreparedTextureArtifact(Prefix,AssetContentId::Hash(Prefix),Source,5,3),"every rehashed truncated prefix must reject");
    }
    auto Corrupt=**Encoded;Corrupt.back()^=1;
    Require(!DecodePreparedTextureArtifact(Corrupt,Content,Source,5,3),"payload corruption must fail content identity");
    Corrupt=**Encoded;Corrupt.push_back(0);
    Require(!DecodePreparedTextureArtifact(Corrupt,AssetContentId::Hash(Corrupt),Source,5,3),"rehashed trailing data must reject");
    auto ChangedSource=Source;ChangedSource.Bytes[0]^=1;
    Require(!DecodePreparedTextureArtifact(**Encoded,Content,ChangedSource,5,3),"stale canonical source must reject");
    Require(!DecodePreparedTextureArtifact(**Encoded,Content,Source,4,3),"changed source dimensions must reject");
    for(auto Offset: {8u,52u,56u,68u,72u,192u}) {
        Corrupt=**Encoded;for(unsigned I=0;I<4;++I) Corrupt[Offset+I]=255;
        Require(!DecodePreparedTextureArtifact(Corrupt,AssetContentId::Hash(Corrupt),Source,5,3),"rehashed invalid version/count/semantic/wrap/storage must reject");
    }
    auto Bad=Views;Bad.push_back(Bad.front());
    Require(!EncodePreparedTextureArtifact(Bad,Source,5,3),"duplicate key and storage must reject");
    Bad=Views;Bad[0].Mips[1].Offset=31;
    Require(!EncodePreparedTextureArtifact(Bad,Source,5,3),"overlapping mip payload must reject");
    Bad=Views;Bad[0].Mips.pop_back();
    Require(!EncodePreparedTextureArtifact(Bad,Source,5,3),"incomplete chain must reject");
    Bad=Views;Bad[0].Recipe.SourceSha256=ChangedSource.Bytes;
    Require(!EncodePreparedTextureArtifact(Bad,Source,5,3),"source recipe mismatch must reject");
    std::cout<<"[Assets:PreparedTexture] Deterministic roundtrip, every truncated prefix, corruption, source binding and malformed complete mip layouts passed\n";
    return 0;
} catch(const std::exception &Error) {std::cerr<<"[Assets:PreparedTexture] "<<Error.what()<<'\n';return 1;}
