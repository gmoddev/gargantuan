#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;
namespace {
    void Require(bool Value,const char *Message) {if(!Value) throw std::runtime_error(Message);}
    template<class Work> void Denied(Work Action) {
        bool Rejected=false;try {Action();} catch(const std::invalid_argument &) {Rejected=true;}
        Require(Rejected,"malformed prepared publication must reject atomically");
    }
}
int main() try {
    auto Pixels=std::make_shared<const std::vector<std::uint8_t>>(64,255);
    RenderPreparedTextureView View;View.Width=View.Height=4;View.Storage=RenderPreparedTextureStorage::Bc7RgbaUnorm;
    View.Mips={{4,4,0,16},{2,2,16,16},{1,1,32,16}};
    View.Bytes=std::make_shared<const std::vector<std::uint8_t>>(48,64);
    auto Prepared=std::make_shared<const RenderPreparedTextureViews>(RenderPreparedTextureViews{View});
    RenderTextureCreate Create{{77,1},1,4,4,RenderTextureFormat::Rgba8Unorm,Pixels,Prepared};
    RenderPublisher Publisher;
    Publisher.SetUiTextureChanges({Create},{},{});
    auto Initial=Publisher.PublishPresentation(64,64);
    Require(Initial->TextureCreates.size()==1 && Initial->TextureCreates[0].PreparedViews==Prepared,"initial publication lost immutable prepared backing");
    Publisher.RequestFullResync();
    auto Full=Publisher.PublishPresentation(64,64);
    Require(Full->TextureCreates.size()==1 && Full->TextureCreates[0].PreparedViews==Prepared,"full recovery lost current prepared chain");
    RenderTextureUpdate Partial{{77,1},2,0,0,1,1,std::make_shared<const std::vector<std::uint8_t>>(4,127),Prepared};
    Denied([&]{Publisher.SetUiTextureChanges({}, {Partial},{});});
    Partial.PreparedViews.reset();Publisher.SetUiTextureChanges({}, {Partial},{});
    (void)Publisher.PublishPresentation(64,64);
    Publisher.RequestFullResync();Full=Publisher.PublishPresentation(64,64);
    Require(!Full->TextureCreates[0].PreparedViews,"partial source mutation retained stale prepared recipe");
    RenderTextureUpdate Complete{{77,1},3,0,0,4,4,Pixels,Prepared};
    Publisher.SetUiTextureChanges({}, {Complete},{});(void)Publisher.PublishPresentation(64,64);
    Publisher.RequestFullResync();Full=Publisher.PublishPresentation(64,64);
    Require(Full->TextureCreates[0].PreparedViews==Prepared,"full replacement failed to preserve prepared backing");
    auto Broken=std::make_shared<RenderPreparedTextureViews>(*Prepared);(*Broken)[0].Mips[1].Offset=0;
    Complete.Revision=4;Complete.PreparedViews=Broken;
    Denied([&]{Publisher.SetUiTextureChanges({}, {Complete},{});});
    Publisher.RequestFullResync();Full=Publisher.PublishPresentation(64,64);
    Require(Full->TextureCreates[0].Revision==3 && Full->TextureCreates[0].PreparedViews==Prepared,"rejected prepared update mutated prior state");
    RenderDirtyLimits Limits;Limits.MaximumPublicationBytes=sizeof(RenderPublication)+sizeof(RenderTextureCreate)+64;
    RenderDirtyAccumulator PlainDirty(Limits);RenderPublisher Plain(&PlainDirty);
    auto Raw=Create;Raw.PreparedViews.reset();Plain.SetUiTextureChanges({Raw},{},{});
    Require(Plain.PublishPresentation(64,64)->TextureCreates.size()==1,"same decoded base without prepared bytes must fit the control allowance");
    RenderDirtyAccumulator Dirty(Limits);RenderPublisher Bounded(&Dirty);
    Bounded.SetUiTextureChanges({Create},{},{});
    auto Fallback=Bounded.PublishPresentation(64,64);
    Require(Fallback->TextureCreates.size()==1 && !Fallback->TextureCreates[0].PreparedViews && Bounded.GetPreparedTextureFallbacks()>0,
        "optional bytes must consume publication allowance and fall back to the admissible canonical source");
    Limits.MaximumPublicationBytes=sizeof(RenderPublication)+sizeof(RenderTextureCreate)+63;
    RenderDirtyAccumulator TooSmallDirty(Limits);RenderPublisher TooSmall(&TooSmallDirty);
    TooSmall.SetUiTextureChanges({Create},{},{});
    bool Limited=false;try {(void)TooSmall.PublishPresentation(64,64);}catch(const std::length_error&){Limited=true;}
    Require(Limited,"intrinsically oversized canonical source must retain ordinary denial");
    // Slight optional overflow retains a fitting whole bundle. The decoded
    // source and mandatory UI/publication bounds are identical in both cases.
    const auto BundleBytes=sizeof(RenderPreparedTextureView)+View.Mips.size()*sizeof(RenderPreparedTextureMip)+View.Bytes->size();
    auto Other=Create;Other.Texture={79,1};
    for (bool UiLimit : {false,true}) {
        RenderDirtyLimits PartialLimits;
        if (UiLimit) PartialLimits.MaximumUiBytes=128+BundleBytes;
        else PartialLimits.MaximumPublicationBytes=sizeof(RenderPublication)+2*sizeof(RenderTextureCreate)+128+BundleBytes;
        RenderDirtyAccumulator PartialDirty(PartialLimits);RenderPublisher PartialPublisher(&PartialDirty);
        PartialPublisher.SetUiTextureChanges({Create,Other},{},{});
        const auto PartialFit=PartialPublisher.PublishPresentation(64,64);
        Require(PartialFit->TextureCreates.size()==2 &&
            std::ranges::count_if(PartialFit->TextureCreates,[](const auto &Value){return bool(Value.PreparedViews);})==1 &&
            PartialPublisher.GetPreparedTextureFallbacks()==1,"one overflowing bundle discarded all fitting prepared work");
    }
    auto ColorView=View;ColorView.Key.Semantic=RenderPreparedTextureSemantic::SrgbColor;
    ColorView.Storage=RenderPreparedTextureStorage::Bc7RgbaSrgb;
    auto Bigger=Create;Bigger.PreparedViews=std::make_shared<const RenderPreparedTextureViews>(RenderPreparedTextureViews{View,ColorView});
    RenderUiFrame FinalUi;FinalUi.ViewportWidth=FinalUi.ViewportHeight=64;
    RenderUiBatch UiBatch;UiBatch.Vertices.resize(3);UiBatch.Indices={0,1,2};FinalUi.Batches.push_back(UiBatch);
    const auto UiBytes=sizeof(RenderUiBatch)+3*sizeof(RenderUiVertex)+3*sizeof(std::uint32_t);
    Require(UiBytes>0 && UiBytes<=BundleBytes,"UI order fixture needs a final one-small-bundle allowance");
    for (bool UiFirst : {false,true}) {
        RenderDirtyLimits FinalLimits;FinalLimits.MaximumUiBytes=128+2*BundleBytes;
        RenderDirtyAccumulator FinalDirty(FinalLimits);RenderPublisher FinalPublisher(&FinalDirty);
        if (UiFirst) FinalPublisher.SetUiFrame(FinalUi,{99,1},1);
        FinalPublisher.SetUiTextureChanges({Bigger,Other},{},{});
        if (!UiFirst) FinalPublisher.SetUiFrame(FinalUi,{99,1},1);
        const auto FinalFit=FinalPublisher.PublishPresentation(64,64);
        Require(!FinalFit->TextureCreates[0].PreparedViews && FinalFit->TextureCreates[1].PreparedViews==Prepared,
            "provisional UI call order discarded the fitting later small bundle");
        FinalPublisher.RequestFullResync();
        const auto Recovery=FinalPublisher.PublishPresentation(64,64);
        Require(!Recovery->TextureCreates[0].PreparedViews && Recovery->TextureCreates[1].PreparedViews==Prepared,
            "selective omission changed the wrong persistent texture revision");
    }
    RenderPreparedTextureView Large;Large.Width=Large.Height=1024;
    std::uint64_t Offset=0;
    for(std::uint32_t Size=1024;;Size=std::max(1u,Size/2)) {
        const auto Bytes=std::uint64_t(Size)*Size*4;Large.Mips.push_back({Size,Size,Offset,Bytes});Offset+=Bytes;
        if(Size==1) break;
    }
    Large.Bytes=std::make_shared<const std::vector<std::uint8_t>>(static_cast<std::size_t>(Offset),255);
    auto Many=std::make_shared<RenderPreparedTextureViews>();
    for(unsigned I=1;I<=6;++I) {
        auto Variant=Large;Variant.Key.Alpha=RenderPreparedTextureAlpha::MaskCoverage;Variant.Key.AlphaCutoff=float(I)/10;
        Many->push_back(std::move(Variant));
    }
    Require(ValidateRenderPreparedTextureViews(*Many,1024,1024),"valid conservative six-view fixture must satisfy neutral bounds");
    RenderTextureCreate LargeCreate{{78,1},1,1024,1024,RenderTextureFormat::Rgba8Unorm,
        std::make_shared<const std::vector<std::uint8_t>>(4*1024*1024,255),Many};
    RenderPublisher UiBounded;UiBounded.SetUiTextureChanges({LargeCreate},{},{});
    auto UiFallback=UiBounded.PublishPresentation(64,64);
    Require(!UiFallback->TextureCreates[0].PreparedViews && UiFallback->TextureCreates[0].Pixels==LargeCreate.Pixels &&
        UiBounded.GetPreparedTextureFallbacks()>0,"optional chain overflow of UI32 must preserve admissible raw identity and bytes");
    std::cout<<"[Renderer:PreparedTexture] Publisher full recovery, partial invalidation, atomic denial and combined byte bounds passed\n";
    return 0;
} catch(const std::exception &Error) {std::cerr<<"[Renderer:PreparedTexture] "<<Error.what()<<'\n';return 1;}
