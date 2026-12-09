#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"

#include <SDL3/SDL.h>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>

using namespace gargantuan;

namespace gargantuan {
struct EditorViewportRendererTestAccess {
    static SDLRendererMetrics Metrics(EditorViewportRenderer &Renderer) { return Renderer.GetMetricsForTesting(); }
    static glm::vec2 Jitter(EditorViewportRenderer &Renderer) { return Renderer.GetTemporalJitterForTesting(); }
    static void FailRecord(EditorViewportRenderer &Renderer) { Renderer.InjectPostResolveFailureForTesting(); }
    static void FailDepth(EditorViewportRenderer &Renderer) { Renderer.InjectTemporalDepthFailureForTesting(); }
    static std::uint64_t MaterialGeneration(EditorViewportRenderer &Renderer) { return Renderer.GetTemporalMaterialGenerationForTesting(); }
};
}

namespace {
void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
PlayerGraphicsSettings Quality(const char *Aa) {
    PlayerGraphicsSettings Result;
    Result.RenderQuality = "Custom"; Result.Antialiasing = Aa; Result.ShadowQuality = "Off";
    return Result;
}
std::shared_ptr<RenderPublication> Scene(std::uint32_t Width, std::uint32_t Height, std::uint64_t Id, float CameraX = 0) {
    auto Result = std::make_shared<RenderPublication>();
    Result->Id = Id; Result->FullResync = true; Result->EnvironmentChanged = true;
    auto &Frame = Result->Frame;
    Frame.ViewportWidth = Width; Frame.ViewportHeight = Height;
    Frame.Camera.Position = {CameraX, 0, 5};
    Frame.Camera.ViewMatrix = glm::lookAt(Frame.Camera.Position, glm::vec3(CameraX, 0, 0), glm::vec3(0, 1, 0));
    Frame.Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(54.f), float(Width)/Height, .1f, 100.f);
    Frame.Camera.ViewProjectionMatrix = Frame.Camera.ProjectionMatrix * Frame.Camera.ViewMatrix;
    Frame.Camera.VerticalFieldOfView = 54; Frame.Camera.NearPlane = .1f; Frame.Camera.FarPlane = 100;
    Frame.Environment.EnvironmentColor = {.03f, .05f, .08f};
    RenderObjectCreate Box;
    Box.Item.Object = {101, 1}; Box.Item.CastShadow = false;
    Box.Item.ModelMatrix = glm::scale(glm::mat4(1), glm::vec3(2, 2, .3f));
    Box.Item.InverseModelMatrix = glm::inverse(Box.Item.ModelMatrix);
    Box.Item.Color = {.9f, .4f, .15f, 1}; Box.Material.BaseColorFactor = Box.Item.Color;
    Result->Creates.push_back(Box);
    return Result;
}
void Drain(EditorViewportRenderer &Renderer) {
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (Renderer.GetReadbackMetrics().Pending) {
        (void)Renderer.TakeLatestPresentation();
        Require(std::chrono::steady_clock::now() < Deadline, "[Renderer:TemporalLifecycle] async drain timed out");
        SDL_Delay(1);
    }
}
}

int main() {
    try {
        EditorViewportRenderer Renderer(96, 64);
        auto First = Scene(96, 64, 1);
        (void)Renderer.CaptureBgra(First);
        const auto Off = EditorViewportRendererTestAccess::Metrics(Renderer);
        Require(Off.TemporalPasses == 0 && Off.TemporalSubmittedSequence == 0 && Off.TemporalHistoryBytes == 0 &&
            Off.TemporalDepthAllocations == 0 && Off.TemporalCpuCapacityBytes == 0,
            "[Renderer:TemporalLifecycle] never-enabled Off performed temporal work");
        Renderer.SetGraphicsQuality(Quality("TAA"));
        const auto A = Renderer.TrySubmitPresentation(Scene(96, 64, 2));
        const auto B = Renderer.TrySubmitPresentation(Scene(96, 64, 3));
        const auto C = Renderer.TrySubmitPresentation(Scene(96, 64, 4));
        const auto BeforeBusy = EditorViewportRendererTestAccess::Metrics(Renderer);
        const auto BeforeJitter = EditorViewportRendererTestAccess::Jitter(Renderer);
        Require(A && B && C && Renderer.GetReadbackMetrics().Pending == 3 &&
            BeforeBusy.TemporalSubmittedSequence == 3 && Renderer.GetEffectiveAntialiasing() == "TAA",
            "[Renderer:TemporalLifecycle] three accepted native renders did not advance history");
        Require(!Renderer.TrySubmitPresentation(Scene(96, 64, 5)), "[Renderer:TemporalLifecycle] full ring admitted fourth frame");
        const auto Busy = EditorViewportRendererTestAccess::Metrics(Renderer);
        Require(Busy.TemporalSubmittedSequence == BeforeBusy.TemporalSubmittedSequence &&
            Busy.TemporalPasses == BeforeBusy.TemporalPasses && EditorViewportRendererTestAccess::Jitter(Renderer) == BeforeJitter,
            "[Renderer:TemporalLifecycle] skipped native frame consumed jitter/history");
        // An explicit capture is an actual fourth ordered render and deterministic
        // fixture fence, not normal presentation's completion mechanism.
        (void)Renderer.CaptureBgra(Scene(96, 64, 6));
        const auto Latest = Renderer.TakeLatestPresentation();
        Require(Latest && Latest->Ticket.Sequence == C->Sequence && Renderer.GetReadbackMetrics().Pending == 0 &&
            Renderer.GetReadbackMetrics().Dropped >= 2 && EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == 4,
            "[Renderer:TemporalLifecycle] superseded images changed actual submission history");
        const auto Pick = Renderer.Pick(48, 32);
        Require(Pick && Pick->Object == ObjectId{101,1}, "[Renderer:TemporalLifecycle] canonical output camera lost center pick");
        const auto BeforeAbort = EditorViewportRendererTestAccess::Metrics(Renderer);
        EditorViewportRendererTestAccess::FailRecord(Renderer);
        bool Rejected = false;
        try { (void)Renderer.TrySubmitPresentation(Scene(96, 64, 7)); } catch (const std::runtime_error &) { Rejected = true; }
        Require(Rejected && EditorViewportRendererTestAccess::Metrics(Renderer).FramesSubmitted == BeforeAbort.FramesSubmitted &&
            EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == BeforeAbort.TemporalSubmittedSequence,
            "[Renderer:TemporalLifecycle] aborted recording committed candidate");
        const auto InvalidBefore = EditorViewportRendererTestAccess::Metrics(Renderer);
        auto Invalid = Scene(96, 64, 8); Invalid->FullResync = false; Invalid->BaseId = 9000;
        Rejected = false;
        try { (void)Renderer.TrySubmitPresentation(Invalid); } catch (const std::exception &) { Rejected = true; }
        Require(Rejected && EditorViewportRendererTestAccess::Metrics(Renderer).FramesSubmitted == InvalidBefore.FramesSubmitted,
            "[Renderer:TemporalLifecycle] rejected publication rendered");
        (void)Renderer.CaptureBgra(Scene(96, 64, 9));
        Renderer.ResetTemporalHistory();
        Require(EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == 0,
            "[Renderer:TemporalLifecycle] owner epoch did not retire history");
        (void)Renderer.CaptureBgra(Scene(96, 64, 1)); // New owner can restart publication identities.
        Require(EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == 1,
            "[Renderer:TemporalLifecycle] new owner reused old sequence");
        const auto BeforeCamera = EditorViewportRendererTestAccess::Metrics(Renderer).TemporalValidHistoryFrames;
        (void)Renderer.CaptureBgra(Scene(96, 64, 2, .05f));
        Require(EditorViewportRendererTestAccess::Metrics(Renderer).TemporalValidHistoryFrames > BeforeCamera,
            "[Renderer:TemporalLifecycle] small camera motion reset whole history");
        Require(Renderer.Pick(48,32).has_value(), "[Renderer:TemporalLifecycle] changed ray lost unjittered pick");
        Renderer.Resize(80, 48);
        (void)Renderer.CaptureBgra(Scene(80, 48, 3));
        Require(EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == 1,
            "[Renderer:TemporalLifecycle] resize retained old-size sequence");
        // Same canonical image/revision, different actual native mask sampler view.
        // This exercises the cache-owned representation witness, not a texture-edit
        // revision that the CPU rejection record already knows about.
        auto FilterOff = Quality("TAA"); FilterOff.FoliageFiltering = "Off";
        Renderer.SetGraphicsQuality(FilterOff);
        auto Masked = Scene(80,48,10);
        const RenderTextureIdentity LeafTexture{700,1};
        auto LeafPixels = std::make_shared<std::vector<std::uint8_t>>(16*16*4,255);
        for (std::size_t I=0; I<16*16; ++I) (*LeafPixels)[I*4+3] = ((I%16)/2+(I/16)/2)%2 ? 0 : 255;
        Masked->TextureCreates.push_back({LeafTexture,1,16,16,RenderTextureFormat::Rgba8Unorm,LeafPixels});
        Masked->Creates.front().Material.BaseColorTexture = LeafTexture;
        Masked->Creates.front().Material.OpacityMode = RenderOpacityMode::Masked;
        Masked->Creates.front().Material.AlphaCutoff = .5f;
        for (unsigned I=0; I<3; ++I) (void)Renderer.CaptureBgra(Masked);
        const auto MaskGeneration = EditorViewportRendererTestAccess::MaterialGeneration(Renderer);
        const auto MaskResets = EditorViewportRendererTestAccess::Metrics(Renderer).TemporalResets;
        auto FilterOn = FilterOff; FilterOn.FoliageFiltering = "Authored";
        Renderer.SetGraphicsQuality(FilterOn);
        for (unsigned I=0; I<12 && EditorViewportRendererTestAccess::MaterialGeneration(Renderer)==MaskGeneration; ++I)
            (void)Renderer.CaptureBgra(Masked);
        Require(EditorViewportRendererTestAccess::MaterialGeneration(Renderer)>MaskGeneration &&
            EditorViewportRendererTestAccess::Metrics(Renderer).TemporalResets>MaskResets,
            "[Renderer:TemporalLifecycle] native sampling replacement retained history");
        const auto ExistingViewSequence = EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence;
        EditorViewportRenderer Other(64, 64); Other.SetGraphicsQuality(Quality("TAA"));
        (void)Other.CaptureBgra(Scene(64,64,1));
        Require(EditorViewportRendererTestAccess::Metrics(Other).TemporalSubmittedSequence == 1 &&
            EditorViewportRendererTestAccess::Metrics(Renderer).TemporalSubmittedSequence == ExistingViewSequence,
            "[Renderer:TemporalLifecycle] independent view history crossed owners");
        EditorViewportRenderer Fallback(64,64); Fallback.SetGraphicsQuality(Quality("TAA"));
        EditorViewportRendererTestAccess::FailDepth(Fallback);
        (void)Fallback.CaptureBgra(Scene(64,64,1));
        Require(Fallback.GetEffectiveAntialiasing() == "FXAA" &&
            EditorViewportRendererTestAccess::Metrics(Fallback).TemporalSubmittedSequence == 0 &&
            EditorViewportRendererTestAccess::Jitter(Fallback) == glm::vec2(0),
            "[Renderer:TemporalLifecycle] unsupported depth failed unjittered fallback");
        Fallback.SetGraphicsQuality(Quality("Off")); Fallback.SetGraphicsQuality(Quality("TAA"));
        (void)Fallback.CaptureBgra(Scene(64,64,2));
        Require(Fallback.GetEffectiveAntialiasing() == "TAA" &&
            EditorViewportRendererTestAccess::Metrics(Fallback).TemporalSubmittedSequence == 1,
            "[Renderer:TemporalLifecycle] policy transition did not release failure latch");
        auto RawSource = Scene(64,64,3);
        const auto RawTemporal = Fallback.CaptureRadiance(RawSource);
        EditorViewportRenderer RawReference(64,64);
        const auto RawFine = RawReference.CaptureRadiance(RawSource);
        Require(RawTemporal.RgbaPixels == RawFine.RgbaPixels && RawTemporal.DepthPixels == RawFine.DepthPixels &&
            EditorViewportRendererTestAccess::Metrics(Fallback).TemporalSubmittedSequence == 0,
            "[Renderer:TemporalLifecycle] raw radiance diagnostic retained jitter/history");
        (void)Fallback.CaptureBgra(Scene(64,64,4));
        Require(EditorViewportRendererTestAccess::Metrics(Fallback).TemporalSubmittedSequence == 1,
            "[Renderer:TemporalLifecycle] raw diagnostic did not restart temporal history safely");
        Renderer.SetGraphicsQuality(Quality("Off"));
        const auto BeforeFinalOff = EditorViewportRendererTestAccess::Metrics(Renderer);
        (void)Renderer.CaptureBgra(Scene(80,48,11));
        const auto FinalOff = EditorViewportRendererTestAccess::Metrics(Renderer);
        Require(FinalOff.TemporalPasses == BeforeFinalOff.TemporalPasses && FinalOff.TemporalSubmittedSequence == 0 &&
            FinalOff.TemporalHistoryBytes == 0 && FinalOff.TemporalMaskBytes == 0 && FinalOff.TemporalTransferBytes == 0,
            "[Renderer:TemporalLifecycle] Off retained optional GPU history work");
        Drain(Renderer); Drain(Other); Drain(Fallback);
        std::cout << "[Renderer:TemporalLifecycle] actual submissions, busy/dropped/abort, epochs, camera/pick, resize, multiview and fallback passed\n";
        return 0;
    } catch (const std::exception &Error) {
        std::cerr << "[Renderer:TemporalLifecycle] " << Error.what() << '\n'; return 1;
    }
}
