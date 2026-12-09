// Offline scene-radiance producer for the existing six-face ReflectionProbe input.
// Reads an ordinary project; never saves it. Output is imported through ImportAsset.
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/DeformableBody.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/Renderer.hpp"
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace {
static_assert(std::endian::native == std::endian::little, "Probe depth diagnostic encoding requires little-endian float32");
using namespace gargantuan;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
void Require(bool Value, const std::string &Message) { if (!Value) throw std::runtime_error(Message); }
void Set(Instance &Object, const std::string &Name, const WireValue &Value) {
    Require(Object.ApplyPropertyWireMutation(Name, Value, Enums::Permission::LocalUser,
        ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success, "Rejected property: " + Name);
}

class ProbeRenderer final : public BaseRenderer {
public:
    explicit ProbeRenderer(unsigned Size) : View(Size, Size), Dimension(Size) {
        PlayerGraphicsSettings Quality;
        Quality.RenderQuality = "Custom"; Quality.ShadowQuality = "High";
        Quality.Antialiasing = "Off"; Quality.BloomQuality = "Off";
        Quality.AmbientOcclusionQuality = "Off"; Quality.ContactShadowQuality = "Off";
        Quality.AtmosphereQuality = "Off"; Quality.AutoExposure = "Off";
        View.SetGraphicsQuality(Quality);
    }
    void Draw(RenderPublicationPtr Publication) override {
        auto Frame = std::make_shared<RenderPublication>(*Publication);
        auto &Camera = Frame->Frame.Camera;
        Camera.Position = Position; Camera.LookDirection = Directions[Face];
        Camera.UpDirection = Face == 2 ? glm::vec3(0, 0, -1) : Face == 3 ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
        Camera.RightDirection = glm::cross(Camera.LookDirection, Camera.UpDirection);
        Camera.VerticalFieldOfView = 90.0f; Camera.NearPlane = .1f; Camera.FarPlane = 100000.0f;
        Camera.ViewMatrix = glm::lookAtRH(Position, Position + Camera.LookDirection, Camera.UpDirection);
        Camera.ProjectionMatrix = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, Camera.NearPlane, Camera.FarPlane);
        Camera.ViewProjectionMatrix = Camera.ProjectionMatrix * Camera.ViewMatrix;
        auto &Environment = Frame->Frame.Environment;
        // A single generation seeded by the external environment/direct lights.
        // Existing local scene bakes are excluded, preventing recursive feedback.
        Environment.ReflectionProbes.reset(); Environment.AmbientColor = glm::vec3(0);
        Environment.IblIntensity = EnvironmentIntensity;
        Environment.Fog.Enabled = false; Environment.Fog.SkyEnabled = false;
        Environment.Atmosphere.Enabled = false; Environment.Atmosphere.HeightFogDensity = 0;
        Environment.Occlusion.Enabled = false; Environment.Occlusion.ContactShadowsEnabled = false;
        Environment.PostProcessing.BloomEnabled = false; Environment.PostProcessing.AutoExposureEnabled = false;
        Frame->EnvironmentChanged = true; Frame->SharedUi.reset(); Frame->Ui.Batches.clear(); Frame->UiChanged = true;
        if (ReadRadiance) Result = View.CaptureRadiance(Frame);
        else (void)View.CaptureBgra(Frame);
    }
    void Resize(int, int) override { throw std::logic_error("Probe capture dimensions are fixed"); }
    void Destroy() override {}
    RendererCapabilities GetCapabilities() const override { return {.Graphical = true, .GpuSkinning = true}; }
    std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override { return {Dimension, Dimension}; }
    EditorViewportRenderer View;
    unsigned Dimension, Face = 0;
    glm::vec3 Position{};
    float EnvironmentIntensity = 1.0f;
    bool ReadRadiance = false;
    EditorViewportRadianceFrame Result;
    static constexpr std::array<glm::vec3, 6> Directions{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
};

Json WriteFace(const std::filesystem::path &Path, const EditorViewportRadianceFrame &Frame, float SkyScale) {
    std::ofstream File(Path, std::ios::binary);
    File << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << Frame.Height << " +X " << Frame.Width << '\n';
    std::vector<std::array<std::uint8_t, 4>> Row(Frame.Width);
    float Maximum = 0; std::uint64_t SkyPixels = 0;
    for (unsigned Y = 0; Y < Frame.Height; ++Y) {
        for (unsigned X = 0; X < Frame.Width; ++X) {
            // Native RH camera right is opposite the six-face importer convention.
            // Preserve up and mirror horizontal so face directions match exactly.
            const auto Pixel = Y * Frame.Width + (Frame.Width - 1 - X);
            Require(std::isfinite(Frame.DepthPixels[Pixel]) && Frame.DepthPixels[Pixel] >= 0 && Frame.DepthPixels[Pixel] <= 1,
                "Invalid captured depth");
            const bool Sky = Frame.DepthPixels[Pixel] == 1.0f;
            SkyPixels += Sky;
            std::array<float, 3> Rgb{};
            for (unsigned C = 0; C < 3; ++C) {
                Rgb[C] = Frame.RgbaPixels[Pixel * 4 + C] * (Sky ? SkyScale : 1.0f);
                Require(std::isfinite(Rgb[C]) && Rgb[C] >= 0, "Invalid captured radiance");
                Maximum = std::max(Maximum, Rgb[C]);
            }
            const float Peak = std::max({Rgb[0], Rgb[1], Rgb[2]});
            if (Peak < 1e-32f) Row[X] = {};
            else {
                int Exponent; const float Factor = std::frexp(Peak, &Exponent) * 256.0f / Peak;
                Row[X] = {static_cast<std::uint8_t>(std::clamp(Rgb[0] * Factor, 0.f, 255.f)),
                    static_cast<std::uint8_t>(std::clamp(Rgb[1] * Factor, 0.f, 255.f)),
                    static_cast<std::uint8_t>(std::clamp(Rgb[2] * Factor, 0.f, 255.f)), static_cast<std::uint8_t>(Exponent + 128)};
            }
        }
        const std::array<std::uint8_t, 4> Header{2, 2, static_cast<std::uint8_t>(Frame.Width >> 8), static_cast<std::uint8_t>(Frame.Width & 255)};
        File.write(reinterpret_cast<const char *>(Header.data()), Header.size());
        for (unsigned C = 0; C < 4; ++C) for (unsigned X = 0; X < Frame.Width;) {
            const auto Count = std::min(127u, Frame.Width - X); File.put(static_cast<char>(Count));
            for (unsigned I = 0; I < Count; ++I) File.put(static_cast<char>(Row[X++][C]));
        }
    }
    Require(bool(File), "Cannot retain HDR face");
    auto DepthPath = Path; DepthPath.replace_extension(".d32");
    std::ofstream DepthFile(DepthPath, std::ios::binary);
    for (unsigned Y = 0; Y < Frame.Height; ++Y) for (unsigned X = 0; X < Frame.Width; ++X) {
        const auto Value = Frame.DepthPixels[Y * Frame.Width + (Frame.Width - 1 - X)];
        DepthFile.write(reinterpret_cast<const char *>(&Value), sizeof(Value));
    }
    Require(bool(DepthFile), "Cannot retain face depth for surface-validation diagnostics");
    return {{"File", Path.filename().string()}, {"DepthFile", DepthPath.filename().string()},
        {"MaximumLinearRadiance", Maximum}, {"BackgroundPixels", SkyPixels}};
}
}

int main(int Count, char **Arguments) {
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    try {
        Require(Count == 4, "Usage: gargantuan-probe-baker project-root capture.json fresh-output-directory");
        const auto Root = std::filesystem::weakly_canonical(Arguments[1]);
        const auto Output = std::filesystem::weakly_canonical(Arguments[3]);
        const auto Relative = Output.lexically_relative(Root);
        Require(!Relative.empty() && *Relative.begin() == "..", "Output must be outside the input project");
        std::ifstream Input(Arguments[2]); Require(bool(Input), "Cannot read capture configuration");
        const Json Config = Json::parse(Input);
        const unsigned Size = Config.value("FaceSize", 32u), MaximumWarmup = Config.value("MaximumWarmup", 600u);
        Require(Size >= 32 && Size <= 256 && (Size & (Size - 1)) == 0 && MaximumWarmup >= 60 && MaximumWarmup <= 1800,
            "Capture bounds exceeded");
        const float Intensity = Config.at("EnvironmentIntensity").get<float>();
        Require(std::isfinite(Intensity) && Intensity >= 0 && Intensity <= 16, "Invalid environment radiance scale");
        const auto &Position = Config.at("Position"); Require(Position.is_array() && Position.size() == 3, "Position needs three components");
        glm::vec3 Point;
        for (unsigned Axis = 0; Axis < 3; ++Axis) {
            Point[Axis] = Position[Axis].get<float>();
            Require(std::isfinite(Point[Axis]) && std::abs(Point[Axis]) <= 1e6f, "Invalid probe position");
        }
        Require(std::filesystem::is_regular_file(Root / ".gargantuan/project.json"), "Expected an ordinary saved project");
        Require(!std::filesystem::exists(Output) && std::filesystem::create_directories(Output), "Use a fresh output directory");
        Require(SDL_Init(SDL_INIT_VIDEO), SDL_GetError());
        struct SdlGuard { ~SdlGuard() { SDL_Quit(); } } Sdl;
        BootstrapProjectRuntimeSchema(Root); DiskFilesystem Filesystem(Root);
        auto ProjectValue = Project::fromExisting(&Filesystem); auto World = ProjectValue.DeserializeGame();
        World->InitializeLoadedProjectRevision();
        for (const auto &Object : World->GetDescendants()) {
            if (const auto ScriptValue = std::dynamic_pointer_cast<Script>(Object)) ScriptValue->SetEnabled(false);
            if (const auto Body = std::dynamic_pointer_cast<DeformableBody>(Object))
                Require(!Body->GetEnabled(), "Static probe baking requires deformable simulation disabled in the source project");
            if (Object->IsA("Sky") && Config.value("EnableAuthoredSky", false)) Set(*Object, "Enabled", true);
        }
        auto PlayersValue = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
        PlayersValue->SetDefaultControllerEnabled(false); PlayersValue->SetDefaultCameraEnabled(false); PlayersValue->SetCharacterAutoLoads(false);
        Require(PlayersValue->ApplyAttributeMutation("DefaultCharacterAnimations", WireValue(false)) == MutationStatus::Success, "Cannot disable avatar animation");
        ProbeRenderer Renderer(Size); Renderer.Position = Point; Renderer.EnvironmentIntensity = Intensity;
        auto Timeline = Clock::now(); Engine Runtime(World, &Renderer); Runtime.ProcessService->Alive = true;
        Runtime.SetDevelopmentClock([&] { return Timeline; });
        const auto Step = [&] { Timeline += std::chrono::microseconds(16667); Runtime.Step(); };
        const auto Started = Clock::now(); unsigned TotalWarmFrames = 0;
        Json Faces = Json::array();
        const std::array Names{"PositiveX", "NegativeX", "PositiveY", "NegativeY", "PositiveZ", "NegativeZ"};
        Renderer.ReadRadiance = true;
        for (unsigned Face = 0; Face < 6; ++Face) {
            Renderer.Face = Face;
            unsigned Stable = 0, WarmFrames = 0;
            std::vector<float> Previous;
            for (; WarmFrames < MaximumWarmup && (WarmFrames < 60 || Stable < 16); ++WarmFrames) {
                Step();
                const auto Visual = Renderer.View.GetVisualDiagnostics();
                const bool TerrainReady = !Visual.TerrainPublicationAvailable ||
                    (Visual.TerrainPublicationComplete && Visual.TerrainRequestedDraws == Visual.TerrainChosenDraws &&
                        (Visual.TerrainRequestedDraws == 0 || Visual.TerrainDraws > 0));
                Stable = TerrainReady && Visual.MaterialPreparationBytes == 0 &&
                    Renderer.Result.RgbaPixels == Previous ? Stable + 1 : 0;
                Previous = Renderer.Result.RgbaPixels;
            }
            Require(Stable >= 16 && WarmFrames >= 60, "Radiance/material preparation did not settle before capture");
            TotalWarmFrames += WarmFrames;
            auto Record = WriteFace(Output / (std::string(Names[Face]) + ".hdr"), Renderer.Result, Intensity);
            Record["WarmupFrames"] = WarmFrames; Record["StableRadianceFrames"] = Stable;
            Faces.push_back(std::move(Record));
        }
        Json Receipt{{"ProjectIdentity", ProjectValue.Identity.ToString()}, {"Configuration", Config}, {"Faces", Faces},
            {"DepthEncoding", "Little-endian IEEE float32, row-major face orientation matching HDR; conventional device Z"},
            {"NearPlane", .1f}, {"FarPlane", 100000.0f},
            {"TotalWarmupFrames", TotalWarmFrames}, {"NoProjectSave", true},
            {"Seconds", std::chrono::duration<double>(Clock::now() - Started).count()},
            {"Method", "One scene-radiance generation: direct lights and external IBL; local probes/ambient/SSAO/contacts/fog/atmosphere/post effects excluded; native scene-linear half-float readback; depth-clear sky radiance calibrated to EnvironmentIntensity"},
            {"Limitations", "Static single capture point; no dynamic GI, visibility moments or iterative bounce; authored bounded influence volumes required; rebake when geometry or lighting changes"}};
        std::ofstream Manifest(Output / "Bake.json"); Manifest << Receipt.dump(2) << '\n'; Require(bool(Manifest), "Cannot retain bake receipt");
        std::cout << "[Renderer:ProbeBake] Retained " << Output.string() << '\n'; return 0;
    } catch (const std::exception &Error) {
        std::cerr << "[Renderer:ProbeBake] " << Error.what() << '\n'; return 1;
    }
}
