// Actual saved-project render workload. Optional real-Part execution fixture; no capture-derived FPS.
// Run one fresh process per project/camera/lighting/local-quality arm.
// CLI: ProjectWorkload case.json fresh-output-directory
// Case: {"ProjectRoot":"C:/.../Projects/AlpineValley","Name":"Alpine-AO-On",
//   "Camera":{"Position":[44,30,115],"Target":[-10,44,-150],"FieldOfView":55},
//   "Lighting":{"AmbientOcclusionEnabled":true},"Groups":{"SkyEnabled":false},
//   "LocalQuality":{"RenderQuality":"High","Antialiasing":"FXAA"},
//   "Width":1280,"Height":720,"Frames":120,"Warmup":60,"MaximumWarmup":600,
//   "RequireNativeTerrain":true,"CaptureStill":false}
// Use actual exported camera metadata, not the illustrative coordinates above.
// Optional RequirePasses: Bloom, Exposure, Occlusion, Shadows, FXAA, TerrainBlend.
// Static cached shadows may legitimately have no measured ShadowPasses.
// TerrainPublicationComplete is publication intent only, not raster/collision coverage.
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/SpotLight.hpp"
#include "gargantuan/environment/EnvironmentSemantics.hpp"
#include "gargantuan/classes/DeformableBody.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/PlayerEffectsQuality.hpp"
#include "gargantuan/render/PlayerGraphicsOverlay.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include "gargantuan/terrain/Field.hpp"
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <psapi.h>
#endif

namespace gargantuan {
// Existing test-access fence; read-only private workload diagnostics.
struct EditorViewportRendererTestAccess {
    static SDLRendererMetrics Metrics(const EditorViewportRenderer &Value) { return Value.GetMetricsForTesting(); }
};
}

namespace {
using namespace gargantuan;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

void Require(bool Condition, const std::string &Message) {
    if (!Condition) throw std::runtime_error(Message);
}
double Milliseconds(Clock::duration Duration) {
    return std::chrono::duration<double, std::milli>(Duration).count();
}
std::uint64_t PrivateBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Memory{};
    Memory.cb = sizeof(Memory);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Memory), sizeof(Memory)))
        return Memory.PrivateUsage;
#endif
    return 0;
}
Json Distribution(std::vector<double> Values) {
    Require(!Values.empty(), "Cannot summarize an empty distribution");
    std::sort(Values.begin(), Values.end());
    const auto At = [&](double Fraction) { return Values[static_cast<std::size_t>(Fraction * (Values.size() - 1))]; };
    return {{"Count", Values.size()}, {"MeanMs", std::accumulate(Values.begin(), Values.end(), 0.0) / Values.size()},
            {"MinimumMs", Values.front()}, {"P50Ms", At(.5)}, {"P95Ms", At(.95)}, {"P99Ms", At(.99)}, {"MaximumMs", Values.back()}};
}
glm::vec3 Vector(const Json &Value) {
    Require(Value.is_array() && Value.size() == 3, "Expected three camera components");
    glm::vec3 Result(Value.at(0).get<float>(), Value.at(1).get<float>(), Value.at(2).get<float>());
    Require(std::isfinite(Result.x) && std::isfinite(Result.y) && std::isfinite(Result.z), "Nonfinite camera");
    return Result;
}
void WriteProperty(Instance &Object, const std::string &Name, const WireValue &Value) {
    const auto Result = Object.ApplyPropertyWireMutation(Name, Value, Enums::Permission::LocalUser, ScriptSecurityContext::CoreTrusted());
    Require(Result == MutationStatus::Success, "Property rejected: " + Name + ": " + GetMutationStatusDescription(Result));
}
void LightingOverrides(Lighting &Target, const Json &Values) {
    Require(Values.is_object() && Values.size() <= 96, "Lighting must be a bounded property object");
    for (const auto &[Name, Value] : Values.items()) {
        if (Value.is_boolean()) WriteProperty(Target, Name, Value.get<bool>());
        else if (Name == "ShadowCascadeCount") WriteProperty(Target, Name, Value.get<int>());
        else if (Name == "ToneMapping") WriteProperty(Target, Name, WireEnumItem{"ToneMappingMode", Value.get<std::string>()});
        else if (Value.is_array()) {
            const auto Components = Vector(Value);
            if (Name == "ColorBalance") WriteProperty(Target, Name, WireVector3{Components.x, Components.y, Components.z});
            else WriteProperty(Target, Name, WireColor3{Components.x, Components.y, Components.z});
        } else if (Value.is_number()) WriteProperty(Target, Name, WireFloat{Value.get<float>()});
        else throw std::runtime_error("Unsupported Lighting value: " + Name);
    }
}
PlayerGraphicsSettings QualitySettings(const Json &Values) {
    Require(Values.is_object(), "LocalQuality must be an object");
    PlayerGraphicsSettings Result;
    for (const auto &[Name, Value] : Values.items()) {
        std::string *Destination = nullptr;
        if (Name == "RenderQuality") Destination = &Result.RenderQuality;
        else if (Name == "ShadowQuality") Destination = &Result.ShadowQuality;
        else if (Name == "Antialiasing") Destination = &Result.Antialiasing;
        else if (Name == "Fog") Destination = &Result.Fog;
        else if (Name == "BloomQuality") Destination = &Result.BloomQuality;
        else if (Name == "AmbientOcclusionQuality") Destination = &Result.AmbientOcclusionQuality;
        else if (Name == "ContactShadowQuality") Destination = &Result.ContactShadowQuality;
        else if (Name == "AtmosphereQuality") Destination = &Result.AtmosphereQuality;
        else if (Name == "ReflectionQuality") Destination = &Result.ReflectionQuality;
        else if (Name == "SurfaceVariation") Destination = &Result.SurfaceVariation;
        else if (Name == "FoliageFiltering") Destination = &Result.FoliageFiltering;
        else if (Name == "AutoExposure") Destination = &Result.AutoExposure;
        else if (Name == "RenderDistance") Result.RenderDistance = Value.get<double>();
        else throw std::runtime_error("Unknown local quality key: " + Name);
        if (Destination) *Destination = Value.get<std::string>();
    }
    Require(Result.Fog == "Authored" || Result.Fog == "Light" || Result.Fog == "Off", "Invalid Fog quality");
    return Result; // SDLRenderer validates remaining public quality settings.
}

template<class Options> Json ExperimentOptions(Options &Result, const Json &Values) {
    Require(Values.is_object() && Values.size() <= 7, "RendererExperiments must be a bounded object");
    for (const auto &[Name, Value] : Values.items()) {
        if (Name == "VisibilityMode") {
            if constexpr (requires { Result.VisibilityMode; }) {
                using Mode = std::remove_cvref_t<decltype(Result.VisibilityMode)>;
                const auto Text = Value.get<std::string>();
                if (Text == "Linear") Result.VisibilityMode = Mode::Linear;
                else if (Text == "Automatic") Result.VisibilityMode = Mode::Automatic;
                else if (Text == "Indexed") Result.VisibilityMode = Mode::Indexed;
                else throw std::runtime_error("Unknown VisibilityMode");
            } else throw std::runtime_error("Requested VisibilityMode is unavailable in this source build");
        } else if (Name == "InstancingOrder") {
            const auto Text = Value.get<std::string>();
            Require(Text == "Proof" || Text == "Contiguous", "Unknown InstancingOrder");
            if constexpr (requires { Result.UseContiguousInstancing; }) Result.UseContiguousInstancing = Text == "Contiguous";
            else throw std::runtime_error("Requested instancing order control is unavailable");
        } else {
            Require(Value.is_boolean(), "Renderer experiment must be boolean: " + Name);
            const bool Enabled = Value.get<bool>();
            if (Name == "Instancing") Result.EnableInstancing = Enabled;
            else if (Name == "ProfileDetailed") Result.ProfileDetailed = Enabled;
            else if (Name == "CompactTraversal") Result.UseCompactTraversal = Enabled;
            else if (Name == "ReuseInstancePreparation") {
                if constexpr (requires { Result.ReuseInstancePreparation; }) Result.ReuseInstancePreparation = Enabled;
                else throw std::runtime_error("Requested instance preparation reuse control is unavailable");
            } else if (Name == "ShadowIndex") {
                if constexpr (requires { Result.EnableShadowVisibilityIndex; }) Result.EnableShadowVisibilityIndex = Enabled;
                else throw std::runtime_error("Requested shadow visibility index is unavailable");
            } else throw std::runtime_error("Unknown renderer experiment: " + Name);
        }
    }
    Json Effective{{"Instancing", Result.EnableInstancing}, {"ProfileDetailed", Result.ProfileDetailed},
        {"CompactTraversal", Result.UseCompactTraversal}, {"Available", {
            {"InstancingOrder", requires { Result.UseContiguousInstancing; }},
            {"VisibilityMode", requires { Result.VisibilityMode; }},
            {"ReuseInstancePreparation", requires { Result.ReuseInstancePreparation; }},
            {"ShadowIndex", requires { Result.EnableShadowVisibilityIndex; }}}}};
    if constexpr (requires { Result.VisibilityMode; }) {
        using Mode = std::remove_cvref_t<decltype(Result.VisibilityMode)>;
        Effective["VisibilityMode"] = Result.VisibilityMode == Mode::Linear ? "Linear" :
            Result.VisibilityMode == Mode::Automatic ? "Automatic" : "Indexed";
    }
    if constexpr (requires { Result.ReuseInstancePreparation; }) Effective["ReuseInstancePreparation"] = Result.ReuseInstancePreparation;
    if constexpr (requires { Result.UseContiguousInstancing; }) Effective["InstancingOrder"] = Result.UseContiguousInstancing ? "Contiguous" : "Proof";
    if constexpr (requires { Result.EnableShadowVisibilityIndex; }) Effective["ShadowIndex"] = Result.EnableShadowVisibilityIndex;
    return Effective;
}

// Private workload control. No production scheduler, renderer API or saved-world mutation.
class LightMotionControl final {
public:
    explicit LightMotionControl(const Json &Value) : Requested(!Value.is_null()) {
        if (!Requested) return;
        Require(Value.is_string(), "LightMotion must be the string Sun or Spot");
        Kind = Value.get<std::string>();
        Require(Kind == "Sun" || Kind == "Spot", "LightMotion must be Sun or Spot");
    }
    void Bind(const std::shared_ptr<Lighting> &Light, const WorldRoot &World,
        const RenderPublication &Publication, const SDLRendererMetrics &Metrics, bool Indexed) {
        LightingValue = Light; Prior = Metrics; RequireQueries = Indexed;
        const auto &Environment = Publication.Frame.Environment;
        Require(Environment.DirectionalShadows.CascadeCount > 0, "LightMotion requires authored cascades, not legacy shadow fallback");
        if (Kind == "Sun") {
            BaseClock = LightingValue->GetClockTime();
            Require(BaseClock + SunAmplitude < 24.f, "LightMotion Sun would cross the clock boundary");
            Require(!Environment.LocalLights || std::ranges::none_of(*Environment.LocalLights, [](const auto &Value) {
                return Value.Kind == RenderLocalLightKind::Spot && Value.ShadowEnabled && Value.Intensity > 0;
            }), "Sun trial requires a saved scene without active shadowed spots for unambiguous pass attribution");
        } else {
            Require(Environment.SunIntensity == 0.f, "Spot trial requires the authored sun to be unlit for unambiguous caster attribution");
            std::size_t Eligible = 0;
            if (Environment.LocalLights) for (const auto &State : *Environment.LocalLights) {
                if (State.Kind != RenderLocalLightKind::Spot || !State.ShadowEnabled || State.Intensity <= 0 || State.Range <= .1f) continue;
                ++Eligible;
                const auto At = World.GetLocalLights().find(State.Object);
                const auto Value = At == World.GetLocalLights().end() ? nullptr : std::dynamic_pointer_cast<SpotLight>(At->second.lock());
                if (!Value || !Value->GetLightEnabled() || !Value->GetLightShadows()) continue;
                bool HasPartOwner = false;
                auto Parent = Value->GetParent();
                while (Parent && Parent->get() != &World) {
                    HasPartOwner |= dynamic_cast<BasePart *>(Parent->get()) != nullptr;
                    Parent = (*Parent)->GetParent();
                }
                if (!Parent || HasPartOwner) continue;
                Spots.push_back({Value, Value->GetLightCFrame()});
            }
            Require(!Spots.empty() && Spots.size() == Eligible && Spots.size() <= 8,
                "Spot trial requires 1..8 published eligible direct-frame spots and no unsupported BasePart owner");
            std::ranges::sort(Spots, [](const auto &A, const auto &B) { return A.Value->GetObjectId() < B.Value->GetObjectId(); });
        }
        Initial = Witness(Publication);
    }
    void Mutate(std::size_t Frame) {
        const float Fraction = float(Frame % 120 + 1) / 120.f;
        if (Kind == "Sun") {
            const auto Value = BaseClock + SunAmplitude * Fraction;
            Require(Value != LightingValue->GetClockTime(), "LightMotion Sun became a precision-rounded no-op");
            LightingValue->SetClockTime(Value);
        } else for (const auto &Spot : Spots) {
            auto Value = Spot.Base; Value.Position.x += SpotAmplitude * Fraction;
            Require(Value.Position != Spot.Value->GetLightCFrame().Position, "LightMotion Spot became a precision-rounded no-op");
            Spot.Value->SetLightCFrame(Value);
        }
    }
    Json Observe(std::size_t Frame, const RenderPublication &Publication, const SDLRendererMetrics &Metrics) {
        Require(Publication.EnvironmentChanged, "LightMotion was not published as changed environment state");
        Require(Publication.Creates.empty() && Publication.Updates.empty() && Publication.Removes.empty() &&
            Publication.MeshCreates.empty() && Publication.MeshVertexUpdates.empty() && Publication.MeshRemoves.empty() &&
            Publication.AnimationPoseUpdates.empty() && Publication.AnimationPoseRemoves.empty() &&
            Publication.TextureCreates.empty() && Publication.TextureUpdates.empty() && Publication.TextureRemoves.empty() &&
            !Publication.TerrainDraws && !Publication.BlockGridDraws && (!Publication.Viewports || Publication.Viewports->empty()),
            "LightMotion requires static caster/alpha/geometry state and no secondary views; unrelated shadow invalidation would confound the trial");
        const auto Current = Witness(Publication);
        Require(Current.at("InputFingerprint") != (Observed ? Final : Initial).at("InputFingerprint"), "LightMotion input did not change");
        Require(Current.at("PublishedFingerprint") != (Observed ? Final : Initial).at("PublishedFingerprint"), "Published light did not move");
        const auto Passes = Metrics.ShadowMapPasses - Prior.ShadowMapPasses;
        const auto Casters = Metrics.ShadowCasterDraws - Prior.ShadowCasterDraws;
        const auto Queries = Metrics.ShadowIndexQueries - Prior.ShadowIndexQueries;
        Require(Passes > 0 && Casters > 0, "LightMotion did not execute a dirty shadow pass with actual caster draws");
        if (Kind == "Sun") Require(Passes >= Publication.Frame.Environment.DirectionalShadows.CascadeCount,
            "Moving sun did not execute the authored cascade count");
        if (RequireQueries) Require(Queries > 0, "Indexed moving-light arm did not execute independent light queries");
        if (!Observed) First = Current;
        Final = Current; ++Observed; Prior = Metrics;
        return {{"MeasuredFrame", Frame}, {"Witness", Current}, {"SetterCalls", SetterCalls()},
            {"ShadowPasses", Passes}, {"ShadowCasterDraws", Casters}, {"ShadowIndexQueries", Queries},
            {"EnvironmentChanged", Publication.EnvironmentChanged}, {"MeshVertexUpdates", Publication.MeshVertexUpdates.size()},
            {"AdmissionScope", Kind == "Spot" ? "Published selected set; actual spot caster work confirms at least one selected spot is admitted; per-light GPU assignment is not exposed" : "Authored positive sun and cascade-count dirty pass/caster work"}};
    }
    Json Summary() const {
        Json Selected = Json::array();
        if (Kind == "Sun") {
            const auto Id = LightingValue->GetObjectId();
            Selected.push_back({{"Slot", Id.Slot}, {"Generation", Id.Generation}, {"Name", LightingValue->GetName()}});
        } else for (const auto &Spot : Spots) {
            const auto Id = Spot.Value->GetObjectId();
            Selected.push_back({{"Slot", Id.Slot}, {"Generation", Id.Generation}, {"Name", Spot.Value->GetName()}});
        }
        return {{"ControlVersion", 1}, {"Kind", Kind}, {"MutationTarget", Kind == "Sun" ? "Lighting.SetClockTime" : "Authored SpotLight.SetLightCFrame; no BasePart owner/reparenting"},
            {"SelectedIDs", Selected},
            {"Amplitude", Kind == "Sun" ? SunAmplitude : SpotAmplitude}, {"Units", Kind == "Sun" ? "ClockHours" : "WorldXTranslationUnits"},
            {"PeriodMeasuredFrames", 120}, {"MutatedWarmupFrames", 0}, {"ObservedMeasuredFrames", Observed},
            {"SetterCallsPerMeasuredFrame", SetterCalls()}, {"Initial", Initial}, {"First", First}, {"Final", Final},
            {"Accounting", "LightMotionSetterWallMs is inside SetterWallMs; witness/hash/reporting is outside EngineStep and setter clocks; no GPU pass timestamps"}};
    }
    std::size_t SetterCalls() const { return Kind == "Sun" ? 1 : Spots.size(); }
    bool Requested{};
private:
    struct Spot { std::shared_ptr<SpotLight> Value; CFrame Base; };
    static constexpr float SunAmplitude = .01f, SpotAmplitude = .02f;
    std::string Kind;
    std::shared_ptr<Lighting> LightingValue;
    std::vector<Spot> Spots;
    float BaseClock{};
    bool RequireQueries{};
    std::size_t Observed{};
    SDLRendererMetrics Prior;
    Json Initial, First, Final;
    static Json Vec(const glm::vec3 &Value) { return Json::array({Value.x, Value.y, Value.z}); }
    static std::string Fingerprint(const Json &Value) {
        std::uint64_t Hash = 14695981039346656037ull;
        for (const unsigned char Byte : Value.dump()) { Hash ^= Byte; Hash *= 1099511628211ull; }
        return std::to_string(Hash);
    }
    Json Witness(const RenderPublication &Publication) const {
        const auto &Environment = Publication.Frame.Environment;
        Json Input{{"Kind", Kind}}, Published{{"Kind", Kind}};
        if (Kind == "Sun") {
            const auto Clock = LightingValue->GetClockTime();
            const auto Expected = ComputeEnvironmentSunState(Clock, LightingValue->GetBrightness(), LightingValue->GetSunColor());
            Require(Environment.SunIntensity > 0 && Environment.SunDirection == Expected.Direction && Environment.SunIntensity == Expected.Intensity && Environment.SunColor == Expected.Color,
                "Published sun differs from the normal authored setter-derived state");
            const auto Id = LightingValue->GetObjectId();
            Input["Lighting"] = {{"Slot", Id.Slot}, {"Generation", Id.Generation}, {"Name", LightingValue->GetName()}};
            Input["ClockTime"] = Clock; Input["Brightness"] = LightingValue->GetBrightness(); Input["SunColor"] = Vec(Expected.Color);
            Published["Direction"] = Vec(Environment.SunDirection); Published["Intensity"] = Environment.SunIntensity;
            Published["Color"] = Vec(Environment.SunColor);
            Published["CascadeCount"] = Environment.DirectionalShadows.CascadeCount;
        } else {
            Require(Environment.SunIntensity == 0 && Environment.LocalLights, "Spot-only attribution lost the authored unlit sun/local lights");
            Input["Spots"] = Json::array(); Published["Spots"] = Json::array();
            for (const auto &Spot : Spots) {
                const auto Id = Spot.Value->GetObjectId(); const auto Frame = Spot.Value->GetLightCFrame();
                const auto At = std::ranges::find_if(*Environment.LocalLights, [&](const auto &State) { return State.Object == Id; });
                Require(At != Environment.LocalLights->end() && At->Kind == RenderLocalLightKind::Spot && At->ShadowEnabled && At->Intensity > 0,
                    "Selected authored spot is absent or ineligible in the actual publication");
                const auto Forward = Frame.GetLookVector();
                const auto ForwardLength = glm::length(Forward);
                const auto Direction = Forward / ForwardLength; // exact RenderPublisher expression/order; no normalization tolerance
                Require(At->Position == Frame.Position && At->Direction == Direction,
                    "Actual published spot frame differs from direct LightCFrame setter state");
                Input["Spots"].push_back({{"Slot", Id.Slot}, {"Generation", Id.Generation}, {"Name", Spot.Value->GetName()},
                    {"Position", Vec(Frame.Position)}, {"RotationColumns", {Vec(Frame.Rotation[0]), Vec(Frame.Rotation[1]), Vec(Frame.Rotation[2])}},
                    {"Range", Spot.Value->GetLightRange()}, {"Intensity", Spot.Value->GetLightIntensity()},
                    {"Color", Vec(static_cast<glm::vec3>(Spot.Value->GetLightColor()))},
                    {"Enabled", Spot.Value->GetLightEnabled()}, {"ShadowEnabled", Spot.Value->GetLightShadows()}, {"ShadowPriority", Spot.Value->GetLightShadowPriority()}});
                Published["Spots"].push_back({{"Slot", Id.Slot}, {"Generation", Id.Generation}, {"Position", Vec(At->Position)},
                    {"Direction", Vec(At->Direction)}, {"Intensity", At->Intensity}, {"Range", At->Range},
                    {"Color", Vec(At->Color)}, {"InnerConeCosine", At->InnerConeCosine},
                    {"OuterConeCosine", At->OuterConeCosine}, {"ShadowEnabled", At->ShadowEnabled}, {"ShadowPriority", At->ShadowPriority}});
            }
        }
        return {{"Input", Input}, {"Published", Published}, {"InputFingerprint", Fingerprint(Input)}, {"PublishedFingerprint", Fingerprint(Published)}};
    }
};

class ExecutionFixture final {
public:
    explicit ExecutionFixture(const Json &Values) : Requested(!Values.is_null()) {
        if (!Requested) return;
        Require(Values.is_object() && Values.size() <= 7, "ExecutionFixture must be a bounded object");
        for (const auto &[Name, Value] : Values.items()) {
            (void)Value;
            Require(Name == "Count" || Name == "VisibleCount" || Name == "Layout" || Name == "DynamicPercent" || Name == "CastShadow" ||
                Name == "MotionMode" || Name == "DynamicPopulation",
                "Unknown ExecutionFixture field: " + Name);
        }
        const auto Integer = [&](const char *Name, unsigned Default) {
            if (!Values.contains(Name)) return Default;
            Require(Values.at(Name).is_number_integer(), std::string(Name) + " must be an integer");
            const auto Value = Values.at(Name).get<std::int64_t>();
            Require(Value >= 0 && Value <= 100000, std::string(Name) + " exceeds fixture bounds");
            return static_cast<unsigned>(Value);
        };
        Count = Integer("Count", 0); VisibleCount = Integer("VisibleCount", 0); DynamicPercent = Integer("DynamicPercent", 0);
        Require(VisibleCount <= Count && DynamicPercent <= 100, "Invalid fixture visible/dynamic count");
        Layout = Values.value("Layout", std::string("Sparse"));
        Require(Layout == "Sparse" || Layout == "Clustered" || Layout == "Overlap", "Unknown fixture Layout");
        Require(!Values.contains("CastShadow") || Values.at("CastShadow").is_boolean(), "CastShadow must be boolean");
        CastShadow = Values.value("CastShadow", false);
        MotionMode = Values.value("MotionMode", std::string("Retained"));
        DynamicPopulation = Values.value("DynamicPopulation", std::string("Rotating"));
        Require(MotionMode == "Retained" || MotionMode == "Reinsert", "Unknown fixture MotionMode");
        Require(DynamicPopulation == "Rotating" || DynamicPopulation == "Fixed", "Unknown fixture DynamicPopulation");
        Changed = DynamicPercent ? (std::size_t(Count) * DynamicPercent + 99) / 100 : 0;
    }
    void Build(const std::shared_ptr<WorldRoot> &World, glm::vec3 Position, glm::vec3 Target,
        float FieldOfView, unsigned Width, unsigned Height) {
        if (!Requested) return;
        const auto Started = Clock::now();
        const auto Forward = glm::normalize(Target - Position);
        Right = glm::normalize(glm::cross(Forward, glm::vec3(0, 1, 0)));
        const auto Up = glm::cross(Right, Forward);
        Rotation = glm::mat3(Right, Up, -Forward);
        constexpr float Depth = 80.f;
        const float HalfHeight = Depth * std::tan(glm::radians(FieldOfView) * .5f);
        const float HalfWidth = HalfHeight * Width / Height;
        const auto Columns = std::max(1u, static_cast<unsigned>(std::ceil(std::sqrt(std::max(1u, VisibleCount) * double(Width) / Height))));
        const auto Rows = std::max(1u, (VisibleCount + Columns - 1) / Columns);
        Size = std::clamp(std::min(HalfWidth / Columns, HalfHeight / Rows) * .6f, .02f, 1.25f);
        Motion = std::min(.05f, Size * .1f);
        if (MotionMode == "Reinsert") Motion = std::min(1.f, HalfWidth * .05f);
        Parts.reserve(Count); Base.reserve(Count);
        Group = std::make_shared<Folder>();
        Group->SetName("Rendering7ExecutionFixture"); Group->SetParent(World);
        for (unsigned Index = 0; Index < Count; ++Index) {
            float X{}, Y{}, Z{};
            if (Index < VisibleCount) {
                X = (2.f * ((Index % Columns) + .5f) / Columns - 1.f) * HalfWidth * .7f;
                Y = (2.f * ((Index / Columns) + .5f) / Rows - 1.f) * HalfHeight * .7f;
                Z = Depth;
                if (Layout == "Clustered") {
                    X = X * .15f + (Index & 1 ? .35f : -.35f) * HalfWidth;
                    Y = Y * .15f + (Index & 2 ? .35f : -.35f) * HalfHeight;
                } else if (Layout == "Overlap") { X *= .001f; Y *= .001f; }
            } else {
                const auto Hidden = Index - VisibleCount;
                X = (static_cast<int>(Hidden % 317) - 158) * 3.f;
                Y = (static_cast<int>(Hidden / 317) - 158) * 3.f;
                Z = -Depth - float(Hidden % 17) * 3.f;
                if (Layout == "Clustered") { X = (Hidden & 1 ? 200.f : -200.f) + X * .02f; Y *= .02f; }
                else if (Layout == "Overlap") { X = 0; Y = 0; Z = -Depth; }
            }
            const auto Location = Position + Right * X + Up * Y + Forward * Z;
            auto PartValue = std::make_shared<Part>();
            PartValue->SetAnchored(true); PartValue->SetCanCollide(false); PartValue->SetCanTouch(false);
            PartValue->SetCastShadow(CastShadow); PartValue->SetSize(glm::vec3(Size));
            PartValue->SetCFrame(CFrame(Location, Rotation)); PartValue->SetParent(Group);
            Base.push_back(Location); Parts.push_back(std::move(PartValue));
        }
        ConstructionMs = Milliseconds(Clock::now() - Started);
    }
    void Mutate(std::size_t Frame) {
        for (std::size_t Index = 0; Index < Changed; ++Index) {
            const auto Object = DynamicPopulation == "Fixed" ? Index : (Frame * Changed + Index) % Parts.size();
            const float Offset = (1.f + float(Frame % 120)) / 120.f * Motion * (Object & 1 ? -1.f : 1.f);
            const auto Location = Base[Object] + Right * Offset;
            Require(Location != Parts[Object]->GetCFrame().Position,
                "Fixture motion is below world float precision; requested dynamic updates would become no-ops");
            Parts[Object]->SetCFrame(CFrame(Location, Rotation));
        }
    }
    std::string InputPoseHash() const {
        std::uint64_t Hash = 14695981039346656037ull;
        const auto Add = [&]<class Value>(const Value &Data) {
            const auto *Bytes = reinterpret_cast<const std::uint8_t *>(&Data);
            for (std::size_t Byte = 0; Byte < sizeof(Data); ++Byte) { Hash ^= Bytes[Byte]; Hash *= 1099511628211ull; }
        };
        for (const auto &PartValue : Parts) {
            const auto Pose = PartValue->GetCFrame();
            Add(Pose.Position); Add(Pose.Rotation); Add(PartValue->GetSize()); Add(PartValue->GetCastShadow());
        }
        return std::to_string(Hash);
    }
    Json Verify(const RenderProjection &Projection) const {
        std::uint64_t PoseHash = 14695981039346656037ull;
        unsigned InFrustum = 0;
        const auto Rows = glm::transpose(Projection.GetFrame().Camera.ProjectionMatrix * Projection.GetFrame().Camera.ViewMatrix);
        const std::array Planes{Rows[3] + Rows[0], Rows[3] - Rows[0], Rows[3] + Rows[1], Rows[3] - Rows[1], Rows[2], Rows[3] - Rows[2]};
        for (std::size_t Index = 0; Index < Parts.size(); ++Index) {
            const auto Found = Projection.GetObjects().find(Parts[Index]->GetObjectId());
            Require(Found != Projection.GetObjects().end(), "Native publication omitted a fixture Part");
            const auto &Object = Found->second;
            Require(Object.Visible && Object.Item.Color.a == 1.f, "Fixture Part is not camera-active");
            bool Outside = false;
            for (const auto &Plane : Planes) {
                const auto Local = glm::transpose(Object.Item.ModelMatrix) * Plane;
                const auto Radius = glm::dot(glm::abs(glm::vec3(Local)), glm::vec3(.5f));
                const auto Margin = 1e-5f * (1.f + std::abs(Local.w) + Radius);
                if (std::isfinite(Local.w) && std::isfinite(Radius) && Local.w + Radius < -Margin) Outside = true;
            }
            Require((!Outside) == (Index < VisibleCount), "Fixture actual frustum count differs from requested working set");
            InFrustum += !Outside;
            const auto &Matrix = Object.Item.ModelMatrix;
            const auto *Bytes = reinterpret_cast<const std::uint8_t *>(&Matrix);
            for (std::size_t Byte = 0; Byte < sizeof(Matrix); ++Byte) { PoseHash ^= Bytes[Byte]; PoseHash *= 1099511628211ull; }
        }
        Require(Parts.size() == Count && InFrustum == VisibleCount, "Fixture exact-count gate failed");
        return {{"Count", Count}, {"RequestedVisibleCount", VisibleCount}, {"VerifiedFrustumCount", InFrustum},
            {"PoseFnv1a64", std::to_string(PoseHash)}, {"Layout", Layout}, {"DynamicPercent", DynamicPercent}, {"SettersPerMeasuredFrame", Changed},
            {"MotionMode", MotionMode}, {"DynamicPopulation", DynamicPopulation},
            {"Anchored", true}, {"CanCollide", false}, {"CanTouch", false}, {"CastShadow", CastShadow},
            {"ConstructionMs", ConstructionMs}, {"PartSize", Size}, {"MotionBound", Motion},
            {"PartPointerCapacityBytes", Parts.capacity() * sizeof(Parts.front())}, {"BasePositionCapacityBytes", Base.capacity() * sizeof(Base.front())},
            {"InlinePartObjectBytes", Parts.size() * sizeof(Part)},
            {"Scope", "Real authoritative Parts through setters, parenting, Engine, publisher and renderer; frustum membership is not unoccluded pixel visibility or physics throughput"}};
    }
    bool Requested{};
    unsigned Count{}, VisibleCount{}, DynamicPercent{};
    std::size_t Changed{};
    double ConstructionMs{};
private:
    std::string Layout, MotionMode, DynamicPopulation;
    bool CastShadow{};
    float Size{}, Motion{};
    glm::vec3 Right{};
    glm::mat3 Rotation{1.f};
    std::shared_ptr<Folder> Group;
    std::vector<std::shared_ptr<Part>> Parts;
    std::vector<glm::vec3> Base;
};

template<class Metrics> Json ExtendedMetrics(const Metrics &M) {
    Json Result{{"ProjectionNs", M.LastProjectionNanoseconds}, {"ProjectionValidationNs", M.LastProjectionValidationNanoseconds},
        {"ProjectionMutationNs", M.LastProjectionMutationNanoseconds}, {"ShadowClassificationNs", M.LastShadowClassificationNanoseconds},
        {"MeshApplicationNs", M.LastMeshApplicationNanoseconds}, {"PaletteApplicationNs", M.LastPaletteApplicationNanoseconds},
        {"InstanceApplicationNs", M.LastInstanceApplicationNanoseconds}, {"InstanceUploadNs", M.LastInstanceUploadNanoseconds},
        {"InstancePreparationNs", M.LastInstancePreparationNanoseconds}, {"InstanceCandidateNs", M.LastInstanceCandidateNanoseconds},
        {"InstanceTraversalNs", M.LastInstanceTraversalNanoseconds}, {"VisibleIndexUploadNs", M.LastInstanceVisibleUploadNanoseconds},
        {"OpaqueRecordingNs", M.LastOpaqueRecordingNanoseconds}, {"ShadowRecordingNs", M.LastShadowRecordingNanoseconds},
        {"RecordSubmitNs", M.LastSubmissionNanoseconds}, {"GpuCompletionFenceNs", M.LastGpuCompletionWaitNanoseconds},
        {"CameraVisitedObjects", M.CameraVisitedObjects}, {"CameraFrustumTests", M.CameraFrustumTests},
		{"CameraIndexedTriangles",M.CameraIndexedTriangles},{"DepthIndexedTriangles",M.DepthIndexedTriangles},{"GeometryVariantIndexedTriangles",M.GeometryVariantIndexedTriangles},
        {"WorldPrimitiveDraws", M.WorldPrimitiveDraws}, {"DrawCalls", M.DrawCalls}, {"InstancedDrawCalls", M.InstancedDrawCalls},
        {"InstancedObjects", M.InstancedObjects}, {"InstanceUploadBytes", M.InstanceUploadBytes}, {"VisibleIndexUploadBytes", M.VisibleIndexUploadBytes}};
    if constexpr (requires { M.TemporalPasses; }) {
        Result["Temporal"]={{"Passes",M.TemporalPasses},{"Resets",M.TemporalResets},{"HistoryBytes",M.TemporalHistoryBytes},
            {"CpuCapacityBytes",M.TemporalCpuCapacityBytes},{"MaskUploadBytes",M.TemporalMaskUploadBytes},
            {"PrepareNanoseconds",M.TemporalPrepareNanoseconds},{"Allocations",M.TemporalAllocations},
            {"RejectFrames",M.TemporalHistoryRejectFrames},{"ValidFrames",M.TemporalValidHistoryFrames},
            {"SubmittedSequence",M.TemporalSubmittedSequence}};
    }
    if constexpr (requires { M.InstancePreparationBuilds; }) {
        Result["InstancePreparationBuilds"] = M.InstancePreparationBuilds; Result["InstancePreparationReuses"] = M.InstancePreparationReuses;
        Result["InstancePreparationCapacityBytes"] = M.InstancePreparationCapacityBytes;
    }
    Result["InstancePreparationRevalidations"] = nullptr;
    Result["InstancePreparationRevalidationMisses"] = nullptr;
    if constexpr (requires { M.InstancePreparationRevalidations; M.InstancePreparationRevalidationMisses; }) {
        Result["InstancePreparationRevalidations"] = M.InstancePreparationRevalidations;
        Result["InstancePreparationRevalidationMisses"] = M.InstancePreparationRevalidationMisses;
    }
    if constexpr (requires { M.Visibility; }) {
        const auto &V = M.Visibility;
        Result["Visibility"] = {{"IndexedObjects", V.IndexedObjects}, {"KnownBounds", V.KnownBounds}, {"UnknownBounds", V.UnknownBounds},
            {"Nodes", V.Nodes}, {"CapacityBytes", V.CapacityBytes}, {"Insertions", V.Insertions}, {"Removals", V.Removals},
            {"Updates", V.Updates}, {"Reinsertions", V.Reinsertions}, {"BoundsRetained", V.BoundsRetained}, {"MaintenanceFailures", V.MaintenanceFailures},
            {"NodesVisited", V.NodesVisited}, {"Candidates", V.Candidates}, {"RejectedObjects", V.RejectedObjects},
            {"SelectedObjects", V.SelectedObjects}, {"LocalFrustumTests", V.LocalFrustumTests}, {"UsedIndex", V.UsedIndex},
            {"QueryNs", V.QueryNanoseconds}, {"BuildNs", V.BuildNanoseconds}, {"LastMaintenanceNs", V.LastMaintenanceNanoseconds}};
        Result["Visibility"]["FullBoundsCalculations"] = nullptr;
        Result["Visibility"]["TranslationAttempts"] = nullptr;
        Result["Visibility"]["TranslationRetained"] = nullptr;
        if constexpr (requires { V.FullBoundsCalculations; V.TranslationAttempts; V.TranslationRetained; }) {
            Result["Visibility"]["FullBoundsCalculations"] = V.FullBoundsCalculations;
            Result["Visibility"]["TranslationAttempts"] = V.TranslationAttempts;
            Result["Visibility"]["TranslationRetained"] = V.TranslationRetained;
        }
    }
    if constexpr (requires { M.ShadowIndexQueries; }) Result["ShadowIndex"] = {
        {"VisitedObjects", M.ShadowVisitedObjects}, {"Queries", M.ShadowIndexQueries}, {"NodesVisited", M.ShadowIndexNodesVisited},
        {"Candidates", M.ShadowIndexCandidates}, {"QueryNs", M.ShadowIndexQueryNanoseconds}, {"CandidateCapacityBytes", M.ShadowCandidateCapacityBytes}};
    return Result;
}

class MeasuringRenderer final : public BaseRenderer {
public:
    MeasuringRenderer(unsigned Width, unsigned Height, PlayerGraphicsSettings Settings, SDLRendererOptions Options)
        : Backend({float(Width), float(Height)}, Options), Quality(std::move(Settings)) {
        Backend.SetPlayerGraphicsSettings(Quality);
    }
    void Draw(RenderPublicationPtr Publication) override {
        auto Effective = std::make_shared<RenderPublication>(*Publication);
        Effective->EnvironmentChanged |= Overlay.Apply(Effective->Frame, Quality);
        Last = std::move(Effective);
        const auto Started = Clock::now();
        Backend.Draw(Last);
        DrawMilliseconds = Milliseconds(Clock::now() - Started);
    }
    void Resize(int Width, int Height) override { Backend.Resize(Width, Height); }
    void Destroy() override {} // Backend is retained until the outer RAII scope ends.
    RendererCapabilities GetCapabilities() const override { return Backend.GetCapabilities(); }
    RenderAnimationVisibilityFeedback GetAnimationVisibilityFeedback() const override { return Backend.GetAnimationVisibilityFeedback(); }
    std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override { return Backend.GetViewportSize(); }
    SDLRenderer Backend;
    PlayerGraphicsSettings Quality;
    PlayerGraphicsOverlay Overlay;
    RenderPublicationPtr Last;
    double DrawMilliseconds{};
};

// Live native deformables may update an existing vertex buffer every frame.
// That expected stream must not hide continuing material, mip or target preparation.
bool SamePreparation(const SDLRendererMetrics &A, const SDLRendererMetrics &B, bool AllowGeometryUploads) {
    // The intentional per-submission temporal rejection-mask stream is not
    // unfinished source/mip preparation. Retain every existing source-ready gate.
    return A.TemporalMaskUploadBytes <= A.UploadedBytes && B.TemporalMaskUploadBytes <= B.UploadedBytes &&
        (AllowGeometryUploads || A.UploadedBytes-A.TemporalMaskUploadBytes == B.UploadedBytes-B.TemporalMaskUploadBytes) &&
        A.TemporalAllocations == B.TemporalAllocations && A.TemporalHistoryBytes == B.TemporalHistoryBytes &&
        A.ShadowTargetAllocations == B.ShadowTargetAllocations && A.ShadowTargetReleases == B.ShadowTargetReleases &&
        A.ShadowTargetDenials == B.ShadowTargetDenials && A.ShadowTargetBytes == B.ShadowTargetBytes &&
        A.TextureCreations == B.TextureCreations && A.TextureUpdates == B.TextureUpdates &&
        A.VertexBufferCreations == B.VertexBufferCreations && A.IndexBufferCreations == B.IndexBufferCreations &&
        A.PipelineCreations == B.PipelineCreations && A.ShaderCreations == B.ShaderCreations &&
        A.PostProcessAllocations == B.PostProcessAllocations && A.OcclusionTargetAllocations == B.OcclusionTargetAllocations &&
        A.HdrSceneBytes == B.HdrSceneBytes && A.PostProcessBytes == B.PostProcessBytes &&
        A.OcclusionTargetBytes == B.OcclusionTargetBytes && A.AtmosphereLutBytes == B.AtmosphereLutBytes &&
        A.ProbeArrayBytes == B.ProbeArrayBytes && A.TerrainBlendPaletteBytes == B.TerrainBlendPaletteBytes &&
        A.AtmosphereLutBuilds == B.AtmosphereLutBuilds && A.IblBuilds == B.IblBuilds &&
        A.ProbePreprocessBuilds == B.ProbePreprocessBuilds && A.ProbeUpdates == B.ProbeUpdates &&
        A.MaterialSourceRehydrates == B.MaterialSourceRehydrates && A.MaterialSourceEvictions == B.MaterialSourceEvictions &&
        A.MaterialViewEvictions == B.MaterialViewEvictions && A.DeferredMaterialViewUploads == B.DeferredMaterialViewUploads &&
        A.MaterialViewBytes == B.MaterialViewBytes && A.MaterialSourceBytes == B.MaterialSourceBytes &&
        B.MaterialPreparationBytes == 0 && B.LastOptionalVisualMipPixels == 0 &&
        B.LastOptionalVisualResources == 0 && B.LastOptionalVisualUploadBytes == 0;
}
Json Resources(const SDLRendererMetrics &M) {
    return {{"HdrSceneBytes", M.HdrSceneBytes}, {"PostProcessBytes", M.PostProcessBytes},
        {"Shadows",{{"LegacyBytes",M.LegacyShadowBytes},{"CascadeBytes",M.CascadeShadowBytes},
            {"LocalBytes",M.LocalShadowBytes},{"FallbackBytes",M.ShadowFallbackBytes},{"TargetBytes",M.ShadowTargetBytes},
            {"Allocations",M.ShadowTargetAllocations},{"Releases",M.ShadowTargetReleases},{"Denials",M.ShadowTargetDenials},
            {"Scope","Current local logical image owners; initialized shared fallback counted once. Not driver allocation, physical VRAM or pending retirement."}}},
        {"Temporal",{{"Passes",M.TemporalPasses},{"Resets",M.TemporalResets},{"ValidFrames",M.TemporalValidHistoryFrames},
            {"HistoryBytes",M.TemporalHistoryBytes},{"MaskBytes",M.TemporalMaskBytes},{"TransferBytes",M.TemporalTransferBytes},
            {"SampledDepthReplacementBytes",M.TemporalDepthBytes},{"CpuCapacityBytes",M.TemporalCpuCapacityBytes},
            {"MaskUploadBytes",M.TemporalMaskUploadBytes},{"PrepareNanoseconds",M.TemporalPrepareNanoseconds},
            {"SubmittedSequence",M.TemporalSubmittedSequence},{"Allocations",M.TemporalAllocations}}},
        {"OcclusionTargetBytes", M.OcclusionTargetBytes}, {"AtmosphereLutBytes", M.AtmosphereLutBytes},
        {"MaterialSourceBytes", M.MaterialSourceBytes}, {"MaterialViewBytes", M.MaterialViewBytes},
        {"MaterialPreparationBytes", M.MaterialPreparationBytes}, {"MaterialUploadStagingBytes", M.MaterialUploadStagingBytes},
        {"TerrainBlendPaletteBytes", M.TerrainBlendPaletteBytes}, {"ProbeArrayBytes", M.ProbeArrayBytes},
        {"ResidentReflectionProbes", M.ResidentReflectionProbes}, {"TextureCreations", M.TextureCreations},
        {"VertexBufferCreations", M.VertexBufferCreations}, {"IndexBufferCreations", M.IndexBufferCreations},
        {"ShaderCreations", M.ShaderCreations}, {"PipelineCreations", M.PipelineCreations},
        {"TerrainBlendPalettesReady", M.TerrainBlendPalettesReady}, {"TerrainBlendUnsupportedPalettes", M.TerrainBlendUnsupportedPalettes},
        {"MaterialViewFallbacks", M.MaterialViewFallbacks}, {"UploadedBytes", M.UploadedBytes}};
}
Json WorkDelta(const SDLRendererMetrics &A, const SDLRendererMetrics &B) {
    return {{"FramesSubmitted", B.FramesSubmitted - A.FramesSubmitted}, {"DrawCalls", B.DrawCalls - A.DrawCalls},
        {"ShadowPasses", B.ShadowMapPasses - A.ShadowMapPasses}, {"ShadowCasterDraws", B.ShadowCasterDraws - A.ShadowCasterDraws},
        {"BloomPasses", B.BloomPasses - A.BloomPasses}, {"ExposurePasses", B.ExposurePasses - A.ExposurePasses},
        {"OcclusionPasses", B.OcclusionPasses - A.OcclusionPasses}, {"OcclusionDepthDraws", B.OcclusionDepthDraws - A.OcclusionDepthDraws},
        {"AtmosphereLutBuilds", B.AtmosphereLutBuilds - A.AtmosphereLutBuilds},
        {"IblBuilds", B.IblBuilds - A.IblBuilds}, {"ProbePreprocessBuilds", B.ProbePreprocessBuilds - A.ProbePreprocessBuilds},
        {"WorldAntialiasingDraws", B.WorldAntialiasingDraws - A.WorldAntialiasingDraws},
        {"TerrainBlendDrawCalls", B.TerrainBlendDrawCalls - A.TerrainBlendDrawCalls},
        {"PostProcessAllocations", B.PostProcessAllocations - A.PostProcessAllocations},
        {"OcclusionTargetAllocations", B.OcclusionTargetAllocations - A.OcclusionTargetAllocations},
        {"TextureCreations", B.TextureCreations - A.TextureCreations}, {"UploadedBytes", B.UploadedBytes - A.UploadedBytes},
        {"DeferredMaterialViewUploads", B.DeferredMaterialViewUploads - A.DeferredMaterialViewUploads},
        {"MaterialViewFallbacks", B.MaterialViewFallbacks - A.MaterialViewFallbacks},
        {"AtmosphereFailures", B.AtmosphereFailures - A.AtmosphereFailures}};
}
Json PublisherProfile(const RenderPublisherProfile &P) {
    return {{"DirtyCaptureNs", P.DirtyCaptureNanoseconds}, {"DirtyExpansionNs", P.DirtyExpansionNanoseconds},
        {"FinalStateExtractionNs", P.FinalStateExtractionNanoseconds}, {"PublicationConstructionNs", P.PublicationConstructionNanoseconds},
        {"StateCacheReconciliationNs", P.StateCacheReconciliationNanoseconds},
        {"VisualTraversalObjects", P.VisualTraversalObjects}, {"VisualDependencyExpansions", P.VisualDependencyExpansions}};
}
Json TextureInventory(const RenderPreparedTextureInventory &Value) {
    static constexpr std::array Names{"Rgba8Unorm","Rgba8Srgb","Bc1RgbaUnorm","Bc1RgbaSrgb",
        "Bc3RgbaUnorm","Bc3RgbaSrgb","Bc7RgbaUnorm","Bc7RgbaSrgb"};
    Json Storage=Json::object();
    for(std::size_t I=0;I<Names.size();++I) Storage[Names[I]]={
        {"ReadyViews",Value.ReadyCounts[I]},{"ReadyLogicalBytes",Value.ReadyBytes[I]},
        {"CurrentReadyViews",Value.CurrentReadyCounts[I]},{"CurrentReadyLogicalBytes",Value.CurrentReadyBytes[I]}};
    return {{"Storage",std::move(Storage)},{"BaseTextureCount",Value.BaseTextureCount},
        {"BaseTextureLogicalBytes",Value.BaseTextureLogicalBytes},{"PreparingTextureCount",Value.PreparingTextureCount},
        {"PreparingTextureLogicalBytes",Value.PreparingTextureLogicalBytes},
        {"PreparedSourceHoldLogicalBytes",Value.PreparedSourceHoldLogicalBytes},
        {"MaterialViewLedgerLogicalBytes",Value.MaterialViewLedgerLogicalBytes},
        {"BaseUploadStagingCapacityBytes",Value.BaseUploadStagingCapacityBytes},
        {"MaterialUploadRetainedCapacityBytes",Value.MaterialUploadRetainedCapacityBytes},
        {"Scope","Primary local cache. Ready is complete submitted storage; current also matches source revision. Cache inventory is not a sampled draw count, sparse allocation, physical VRAM or driver retirement."}};
}
Json TexturePreparationStats(const AssetTexturePreparationStats &Value) {
    return {{"CanonicalDecodedBytes",Value.CanonicalDecodedBytes},{"PreparedPayloadBytes",Value.PreparedPayloadBytes},
        {"PreparedArtifactBytes",Value.PreparedArtifactBytes},{"PreparedRecords",Value.PreparedRecords},
        {"PendingPreparedPayloadBytes",Value.PendingPreparedPayloadBytes},
        {"InFlightReservedBytes",Value.InFlightReservedBytes},{"CookedBundles",Value.CookedBundles},
        {"ReusedBundles",Value.ReusedBundles},{"RejectedCompletions",Value.RejectedCompletions}};
}
Json MeasuredMeshInventory(const SDLRendererMeshInventory &Value) {
    return {{"LocalMeshes",Value.LocalMeshes},
        {"OwnedPackedVertexBytes",Value.OwnedVertexBytes},{"OwnedPackedVertexCapacityBytes",Value.OwnedVertexCapacityBytes},
        {"OwnedIndexBytes",Value.OwnedIndexBytes},{"OwnedIndexCapacityBytes",Value.OwnedIndexCapacityBytes},
        {"ReferencedIndexBytes",Value.ReferencedIndexBytes},{"ReferencedIndexCapacityBytes",Value.ReferencedIndexCapacityBytes},
        {"LogicalVertexBufferBytes",Value.LogicalVertexBufferBytes},{"LogicalIndexBufferBytes",Value.LogicalIndexBufferBytes},
        {"LogicalStagingBytes",Value.LogicalStagingBytes},{"MaterialFieldBytes",Value.MaterialFieldBytes},
        {"MaterialFieldStagingBytes",Value.MaterialFieldStagingBytes},
        {"Scope","Primary cache at the measured-frame end, before the diagnostic full resync. Referenced indices overlap immutable CPU backing; logical device/staging payload is not physical VRAM or retirement."}};
}
Json TexturePreparationResult(const AssetTexturePreparationResult &Value) {
    Json Diagnostics=Json::array();
    for(const auto &Diagnostic:Value.Diagnostics) Diagnostics.push_back({{"Code",Diagnostic.Code},{"Message",Diagnostic.Message}});
    return {{"Prepared",Value.Prepared},{"Reused",Value.Reused},{"Deferred",Value.Deferred},{"Stale",Value.Stale},
        {"Eligible",Value.Eligible},{"Attempted",Value.Attempted},{"SkippedUnchanged",Value.SkippedUnchanged},
        {"ReleasedRecords",Value.ReleasedRecords},{"MaximumQueueAgeBatches",Value.MaximumQueueAgeBatches},
        {"SourceBytes",Value.SourceBytes},{"PreparedBytes",Value.PreparedBytes},{"Cancelled",Value.Cancelled},
        {"Diagnostics",std::move(Diagnostics)}};
}
Json ResourceInventory(const RenderPublication &Publication, const SDLRendererMetrics &M, const Json &Fixture,
    std::size_t TerrainFieldBytes, const AssetService &Assets, const SDLRenderer &Backend) {
    std::unordered_map<const void *, std::size_t> Seen;
    Json Backings = Json::array();
    std::size_t Logical = 0, Capacity = 0, References = 0;
    const auto AddBacking = [&](const void *Identity,std::size_t Bytes,std::size_t Reserved,std::string_view Role,long Strong) {
        ++References;
        const auto [Found, Inserted] = Seen.emplace(Identity, Backings.size());
        if (!Inserted) { Backings[Found->second]["Roles"].push_back(Role); return; }
        Logical += Bytes; Capacity += Reserved;
        Backings.push_back({{"Roles", Json::array({Role})}, {"LogicalBytes", Bytes}, {"VectorCapacityBytes", Reserved},
            {"ObservedStrongReferences",Strong<0?Json(nullptr):Json(Strong)}, {"ExclusiveOwnershipClaimed", false}});
    };
    const auto Add = [&]<class Value>(const std::shared_ptr<const std::vector<Value>> &Data, const char *Role) {
        if (Data) AddBacking(Data.get(),Data->size()*sizeof(Value),Data->capacity()*sizeof(Value),Role,Data.use_count());
    };
    const auto AddPrepared = [&](const std::shared_ptr<const RenderPreparedTextureViews> &Views,const char *Role) {
        if(!Views) return;
        Add(Views,"PreparedTextureViewDescriptors");
        for(const auto &View:*Views) {
            Add(View.Bytes,Role);
            AddBacking(&View.Mips,View.Mips.size()*sizeof(RenderPreparedTextureMip),
                View.Mips.capacity()*sizeof(RenderPreparedTextureMip),"PreparedTextureMipDescriptors",-1);
        }
    };
    const auto Catalog = Assets.GetCatalog();
    std::size_t CanonicalReady = 0, OtherPayloads = 0;
    for (const auto &Record : Catalog) if (Record.Asset) {
        ++CanonicalReady;
        AddPrepared(Record.PreparedViews,"AssetPreparedTexturePayload");
        if (Record.PreparedMesh) {
            AddBacking(Record.PreparedMesh.get(),sizeof(AssetPreparedMesh)+Record.PreparedMesh->Levels.size()*sizeof(AssetPreparedMeshLevel),
                sizeof(AssetPreparedMesh)+Record.PreparedMesh->Levels.capacity()*sizeof(AssetPreparedMeshLevel),"AssetPreparedMeshBundle",Record.PreparedMesh.use_count());
            for (const auto &Level:Record.PreparedMesh->Levels) {
                Add(Level.Mesh.Vertices,"AssetPreparedMeshVertices");Add(Level.Mesh.Indices,"AssetPreparedMeshIndices");
                Add(Level.Mesh.Primitives,"AssetPreparedMeshRanges");Add(Level.SourceVertices,"AssetPreparedMeshSourceMapping");
            }
        }
        if (const auto *Image = std::get_if<ImportedImage>(Record.Asset.get())) Add(Image->Pixels, "CanonicalDecodedImage");
        else if (const auto *Value = std::get_if<ImportedMesh>(Record.Asset.get())) {
            Add(Value->Vertices, "CanonicalMeshVertices"); Add(Value->Indices, "CanonicalMeshIndices");
            Add(Value->Primitives, "CanonicalMeshRanges"); Add(Value->SkinInfluences, "CanonicalMeshSkin");
            if (Value->Skeleton) Add(Value->Skeleton->Joints, "CanonicalSkeletonJointStorage");
        } else if (const auto *Value = std::get_if<ImportedCollision>(Record.Asset.get())) {
            Add(Value->Positions, "CanonicalCollisionVertices"); Add(Value->Indices, "CanonicalCollisionIndices");
        } else if (const auto *Value = std::get_if<ImportedAudio>(Record.Asset.get())) Add(Value->Pcm16, "CanonicalAudioPcm");
        else ++OtherPayloads;
    }
    const auto Mesh = [&](const RenderMeshCreate &Value) {
        const char *Role = Value.Mesh.Domain == RenderMeshDomain::Terrain ? "TerrainNeutralMesh" :
            Value.Mesh.Domain == RenderMeshDomain::BlockGrid ? "BlockGridNeutralMesh" : "SceneNeutralMesh";
        Add(Value.Vertices, Role); Add(Value.Indices, Role); Add(Value.Indices16, Role); Add(Value.SkinInfluences, Role);
        if (Value.TerrainBlend) Add(Value.TerrainBlend->MaterialField, "TerrainNeutralMaterialField");
    };
    for (const auto &Value : Publication.MeshCreates) Mesh(Value);
    // A fresh diagnostic snapshot aliases existing immutable artifact backing;
    // no decode/import/cook occurs here. Include every encoded artifact once.
    const auto EncodedAssets=Assets.CaptureProjectAssets();
    for(const auto &Artifact:EncodedAssets.Artifacts) Add(Artifact.Bytes,"AssetEncodedArtifact");
    const auto MeshSnapshot=Assets.CapturePreparedMeshGeometry();
    for(const auto &Source:MeshSnapshot.Meshes) Add(Source.Levels,"AssetPreparedMeshNativeDescriptors");
    for (const auto &Value : Publication.TextureCreates) Add(Value.Pixels, "DecodedSourceTexturePublication");
    for (const auto &Value : Publication.TextureCreates) AddPrepared(Value.PreparedViews,"PreparedTexturePublicationPayload");
    Assets.VisitPreparedTextureBackings([&](const void *Identity,std::size_t Bytes,std::size_t Reserved,std::string_view Role) {
        AddBacking(Identity,Bytes,Reserved,Role,-1);
    });
    Backend.VisitResourceBackings([&](const void *Identity,std::uint64_t Bytes,std::uint64_t Reserved,const char *Role) {
        AddBacking(Identity,static_cast<std::size_t>(Bytes),static_cast<std::size_t>(Reserved),Role,-1);
    });
    const auto BackendMeshes=Backend.GetMeshInventory();
    if (Publication.Viewports) for (const auto &View : *Publication.Viewports) if (View && View->Geometry)
        for (const auto &Value : View->Geometry->Meshes) Mesh(Value);
    const auto *DiagnosticDirectory = SDL_getenv("GARGANTUAN_IBL_DEVICE_CAPTURE_DIR");
    const auto Collision = Assets.ReadCollisionStats();
    return {{"Scope", "Canonical resident catalog plus final full publication; vector backing pointers deduplicated once across canonical/mesh/texture/viewport arrays; not an aggregate world or VRAM total"},
        {"SnapshotBoundary", "Final source publication after timing, renderer gauges at measured end; post-measurement full resync may recreate backend resources"},
        {"BackingReferences", References}, {"UniqueBackings", Backings.size()}, {"UniqueLogicalBytes", Logical},
        {"UniqueVectorCapacityBytes", Capacity}, {"Backings", std::move(Backings)},
        {"Owners", {
            {"TerrainField", {{"AccountedOwnedBytes", TerrainFieldBytes}, {"Owner", "Authoritative native Terrain Field"}, {"GenerationResidencyChangedByHarness", false}}},
            {"Fixture", Fixture}, {"RendererNamedResources", Resources(M)},
            {"PreparedTextures",TextureInventory(Backend.GetTextureInventory())},
            {"AssetTexturePreparation",TexturePreparationStats(Assets.ReadTexturePreparationStats())},
            {"CanonicalAssetStore", {{"CatalogRecords", Catalog.size()}, {"ResidentPayloadRecords", CanonicalReady},
                {"OtherPayloadRecordsNotDeepCounted", OtherPayloads}, {"VectorPayloadsIncludedInDeduplicatedLedger", true},
                {"CollisionCanonicalBytes", Collision.CanonicalBytes}, {"RetainedArtifactBytesAllKinds", Collision.TotalRetainedArtifactBytes},
                {"ArtifactTotalsOverlapLedger", true}, {"Reason", "Catalog snapshot does not resolve/reimport assets; object/string/control storage and nonvector payloads remain uncounted"}}},
            {"BackendCpuMeshes", {{"LocalMeshes",BackendMeshes.LocalMeshes},
                {"OwnedPackedVertexBytes",BackendMeshes.OwnedVertexBytes},{"OwnedPackedVertexCapacityBytes",BackendMeshes.OwnedVertexCapacityBytes},
                {"OwnedIndexBytes",BackendMeshes.OwnedIndexBytes},{"OwnedIndexCapacityBytes",BackendMeshes.OwnedIndexCapacityBytes},
                {"ReferencedIndexBytes",BackendMeshes.ReferencedIndexBytes},{"ReferencedIndexCapacityBytes",BackendMeshes.ReferencedIndexCapacityBytes},
                {"LogicalVertexBufferBytes",BackendMeshes.LogicalVertexBufferBytes},{"LogicalIndexBufferBytes",BackendMeshes.LogicalIndexBufferBytes},
                {"LogicalStagingBytes",BackendMeshes.LogicalStagingBytes},
                {"MaterialFieldTextures",BackendMeshes.MaterialFieldTextures},{"MaterialFieldSamplers",BackendMeshes.MaterialFieldSamplers},
                {"MaterialFieldBytes",BackendMeshes.MaterialFieldBytes},{"MaterialFieldStagingBytes",BackendMeshes.MaterialFieldStagingBytes},
                {"ExactMaterialFieldGroups",BackendMeshes.ExactMaterialFieldGroups},{"ExactMaterialFieldBytes",BackendMeshes.ExactMaterialFieldBytes},
                {"MaterialFieldUploads",BackendMeshes.MaterialFieldUploads},{"MaterialFieldUploadBytes",BackendMeshes.MaterialFieldUploadBytes},
                {"ReferencedIndicesIncludedInUniqueLedger",true},{"NestedViewportOwnersIncluded",false},
                {"Scope","Quiescent primary renderer local mesh cache; logical SDL payload, not device allocation or physical retirement. Shared index references overlap the unique ledger and are not added as owned copies."}}},
            {"InstanceRecords", {{"Bytes", nullptr}, {"Reason", "Upload counters are traffic; retained device/CPU capacity is not exposed by this API"}}},
            {"HistoricalPublications", {{"RetainedByHarness", 1}, {"OtherOwnerBytes", nullptr}, {"Reason", "Last publication retained; no harness history queue; source owners can share backing"}}},
            {"EditorReadbackSlots", {{"PresentInTimedRuntime", false}, {"Reason", "Timed SDLRenderer has no EditorViewport queue; auxiliary still is a separate later renderer"}}},
            {"IblDiagnosticStaging", {{"Enabled", DiagnosticDirectory && *DiagnosticDirectory}, {"LogicalBytes", DiagnosticDirectory && *DiagnosticDirectory ? Json(nullptr) : Json(0)},
                {"KnownProcessLogicalAdmissionLimitBytes", 67108864}, {"Reason", "Opt-in collector bytes are not publicly exposed; SDL physical retirement can lag logical release"}}},
            {"SdlRetirement", {{"RetiredPhysicalBytes", nullptr}, {"PendingPhysicalBytes", nullptr}, {"Reason", "Release counters are logical handles; pinned SDL exposes no physical retirement/driver peak ledger"}}}}},
        {"AdditionalCacheGauges", ExtendedMetrics(M)},
        {"AdditiveTotalClaimed", false}, {"Unknown", {"Allocator/control-block/hash-node overhead", "Canonical and historical sharing outside this publication", "Driver allocations and physical retirement"}}};
}
void Capture(const std::filesystem::path &Output, const EditorViewportFrame &Frame) {
    std::ofstream File(Output, std::ios::binary);
    File << "P6\n" << Frame.Width << ' ' << Frame.Height << "\n255\n";
    File.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()), Frame.RgbPixels.size());
    Require(bool(File), "Cannot retain auxiliary still");
}
}

int main(int Count, char **Arguments) {
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    try {
        Require(Count == 3, "Usage: project-workload case.json fresh-output-directory");
        std::ifstream Input(Arguments[1]);
        Require(bool(Input), "Cannot read case JSON");
        const Json Config = Json::parse(Input);
        const auto Output = std::filesystem::absolute(Arguments[2]);
        Require(std::filesystem::create_directories(Output), "Use a fresh output directory");
        const auto Root = std::filesystem::absolute(Config.at("ProjectRoot").get<std::string>());
        Require(std::filesystem::is_directory(Root / ".gargantuan") &&
            std::filesystem::is_regular_file(Root / ".gargantuan" / "project.json"),
            "ProjectRoot must contain the ordinary .gargantuan directory and project.json metadata");
        const unsigned Width = Config.value("Width", 1280u), Height = Config.value("Height", 720u);
        const unsigned Frames = Config.value("Frames", 120u), Warmup = Config.value("Warmup", 60u);
        const unsigned MaximumWarmup = Config.value("MaximumWarmup", 600u);
        Require(Width >= 64 && Width <= 3840 && Height >= 64 && Height <= 2160 && Frames >= 30 && Frames <= 1800 &&
            Warmup >= 30 && MaximumWarmup >= Warmup && MaximumWarmup <= 1800, "Case bounds exceeded");
        const auto Quality = QualitySettings(Config.value("LocalQuality", Json::object()));
        Require(!Config.contains("ExecutionFixture") || Config.at("ExecutionFixture").is_object(), "ExecutionFixture must be an object when present");
        ExecutionFixture Fixture(Config.value("ExecutionFixture", Json(nullptr)));
        Require(!Config.contains("LightMotion") || Config.at("LightMotion").is_string(), "LightMotion must be Sun or Spot when present");
        LightMotionControl LightMotion(Config.value("LightMotion", Json(nullptr)));
        const bool Attribution = Fixture.Requested || Config.contains("RendererExperiments") || LightMotion.Requested ||
            Config.contains("PrepareTextureViews") || Config.value("CapturePreparedStill",false);
        SDLRendererOptions RendererOptions{.Offscreen = true, .WaitForGpuCompletion = true, .DebugDevice = false};
        Json EffectiveExperiments;
        if (Attribution) EffectiveExperiments = ExperimentOptions(RendererOptions, Config.value("RendererExperiments", Json::object()));
        Require(SDL_Init(SDL_INIT_VIDEO), SDL_GetError());
        struct SdlGuard { ~SdlGuard() { SDL_Quit(); } } Sdl;
        const auto LoadStarted = Clock::now();
        BootstrapProjectRuntimeSchema(Root);
        DiskFilesystem Filesystem(Root);
        auto ProjectValue = Project::fromExisting(&Filesystem);
        Require(std::filesystem::is_regular_file(ProjectValue.InstanceFilePath),
            "The native project loader did not resolve a regular project instance file");
        auto World = ProjectValue.DeserializeGame();
        World->InitializeLoadedProjectRevision();
        unsigned DisabledScripts = 0;
        unsigned DeformableBodies = 0, EnabledDeformableBodies = 0;
        for (const auto &Object : World->GetDescendants()) {
            if (const auto ScriptValue = std::dynamic_pointer_cast<Script>(Object)) {
                if (ScriptValue->GetEnabled()) ++DisabledScripts;
                ScriptValue->SetEnabled(false);
            }
            if (const auto Body = std::dynamic_pointer_cast<DeformableBody>(Object)) {
                ++DeformableBodies;
                if (Body->GetEnabled()) ++EnabledDeformableBodies;
            }
        }
        const bool AllowGeometryUploads = EnabledDeformableBodies != 0;
        auto PlayersValue = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
        PlayersValue->SetDefaultControllerEnabled(false);
        PlayersValue->SetDefaultCameraEnabled(false);
        PlayersValue->SetCharacterAutoLoads(false);
        Require(PlayersValue->ApplyAttributeMutation("DefaultCharacterAnimations", WireValue(false)) == MutationStatus::Success,
            "Cannot disable default character animations for fixed-scene workload");
        auto LightingValue = std::dynamic_pointer_cast<Lighting>(World->GetService("Lighting"));
        LightingOverrides(*LightingValue, Config.value("Lighting", Json::object()));
        const auto Groups = Config.value("Groups", Json::object());
        for (const auto &Object : World->GetDescendants()) {
            if (Object->IsA("Sky") && Groups.contains("SkyEnabled")) WriteProperty(*Object, "Enabled", Groups.at("SkyEnabled").get<bool>());
            if (Object->IsA("ReflectionProbe") && Groups.contains("ProbesEnabled")) WriteProperty(*Object, "ProbeEnabled", Groups.at("ProbesEnabled").get<bool>());
            if (Object->IsA("LocalLight") && Groups.contains("LocalLightsEnabled")) WriteProperty(*Object, "LightEnabled", Groups.at("LocalLightsEnabled").get<bool>());
        }
        const auto LoadMilliseconds = Milliseconds(Clock::now() - LoadStarted);
        Json ColdMemory;
        if (Attribution) ColdMemory["AfterProjectLoadPrivateBytes"] = PrivateBytes();
        const auto RendererStarted = Attribution ? Clock::now() : Clock::time_point{};
        MeasuringRenderer Renderer(Width, Height, Quality, RendererOptions);
        const auto RendererStartupMs = Attribution ? Milliseconds(Clock::now() - RendererStarted) : 0.;
        if (Attribution) ColdMemory["AfterRendererConstructionPrivateBytes"] = PrivateBytes();
        auto Timeline = Clock::now(); // Outlives Engine and its stored development-clock callback.
        const auto EngineStarted = Clock::now();
        Engine Runtime(World, &Renderer);
        Runtime.ProcessService->Alive = true;
        Json Preparation={{"Requested",Config.value("PrepareTextureViews",false)},
            {"Before",TexturePreparationStats(Runtime.Assets->ReadTexturePreparationStats())}};
        if(Config.value("PrepareTextureViews",false)) {
            AssetTexturePreparationOptions Options;
            if (Config.value("UsefulTextureDemand",true))
                Options.MaterialRoots=Runtime.Assets->CaptureTexturePreparationMaterials(*World);
            const auto Started=Clock::now();
            const auto Result=Runtime.Assets->PrepareProjectTextures(Options);
            Preparation["ColdBatchWallMs"]=Milliseconds(Clock::now()-Started);
            Preparation["ColdResult"]=TexturePreparationResult(Result);
            Preparation["AfterCold"]=TexturePreparationStats(Runtime.Assets->ReadTexturePreparationStats());
            const auto WarmStarted=Clock::now();
            const auto WarmResult=Runtime.Assets->PrepareProjectTextures(Options);
            Preparation["WarmBatchWallMs"]=Milliseconds(Clock::now()-WarmStarted);
            Preparation["WarmResult"]=TexturePreparationResult(WarmResult);
            Preparation["AfterWarm"]=TexturePreparationStats(Runtime.Assets->ReadTexturePreparationStats());
            Preparation["Options"]={{"MaximumImages",16},{"MaximumSourceBytes",16*1024*1024},
                {"MaximumPreparedBytes",16*1024*1024},{"Quality",1},{"CompressBc7",true},{"IncludeUncompressedFallback",false}};
            Preparation["MaterialRootCount"]=Options.MaterialRoots ? Json(Options.MaterialRoots->size()) : Json(nullptr);
            Preparation["Scope"]="Two bounded offline worker batches before frame warmup. Warm reuse is a separate batch; deferred work may complete there. Costs are not omitted from startup accounting.";
        }
        Json MeshPreparation={{"Requested",Config.value("PrepareMeshLods",false)},{"Enabled",Config.value("MeshLodEnabled",false)}};
        Runtime.RenderPublishing.SetMeshLodEnabled(Config.value("MeshLodEnabled",false));
        const auto MeshStats=[](const AssetMeshPreparationStats &Value){return Json{{"PreparedCapacityBytes",Value.PreparedCapacityBytes},
            {"ArtifactLogicalBytes",Value.PreparedArtifactBytes},{"ArtifactCapacityBytes",Value.PreparedArtifactCapacityBytes},
            {"DescriptorReservedBytes",Value.DescriptorReservedBytes},{"PreparedRecords",Value.PreparedRecords},{"Revision",Value.Revision}};};
        if(Config.value("PrepareMeshLods",false)) {
            AssetMeshPreparationOptions Options;Options.MeshRoots=Runtime.Assets->CaptureMeshPreparationRoots(*World);
            const auto Batch=[&](const char *Name){const auto Started=Clock::now();const auto Value=Runtime.Assets->PrepareProjectMeshes(Options);
                Json Diagnostics=Json::array();for(const auto &Diagnostic:Value.Diagnostics)Diagnostics.push_back({{"Code",Diagnostic.Code},{"Message",Diagnostic.Message}});
                MeshPreparation[Name]={{"WallMs",Milliseconds(Clock::now()-Started)},{"Eligible",Value.Eligible},{"Prepared",Value.Prepared},{"Reused",Value.Reused},
                    {"Deferred",Value.Deferred},{"Stale",Value.Stale},{"SkippedUnchanged",Value.SkippedUnchanged},{"SourceBytes",Value.SourceBytes},{"AddedPreparedBytes",Value.PreparedBytes},
                    {"Cancelled",Value.Cancelled},{"Diagnostics",Diagnostics},{"After",MeshStats(Runtime.Assets->ReadMeshPreparationStats())}};};
            Batch("Cold");Batch("Warm");
            Json Sources=Json::array();for(const auto &Value:Runtime.Assets->CapturePreparedMeshGeometry().Meshes){Json Levels=Json::array();
                for(const auto &Level:*Value.Levels)Levels.push_back({{"Triangles",Level.Value.Mesh.Indices->size()/3},{"Vertices",Level.Value.Mesh.Vertices->size()},{"EstimatedLocalError",Level.Value.EstimatedLocalError}});
                Sources.push_back({{"FineTriangles",Value.FineIndexCount/3},{"Levels",Levels}});}
            MeshPreparation["Sources"]=Sources;
        }
        if(Config.value("ExportPreparedAssets",false)) {
            Require(Config.value("PrepareTextureViews",false) || Config.value("PrepareMeshLods",false),"Prepared asset export requires an explicit preparation batch");
            const auto Snapshot=Runtime.Assets->CaptureProjectAssets();
            const auto ExportRoot=Output/"PreparedAssets";
            const auto Catalog=ExportRoot/".gargantuan/assets/catalog.json";
            std::filesystem::create_directories(Catalog.parent_path());
            std::ofstream CatalogFile(Catalog,std::ios::binary);CatalogFile<<Snapshot.CatalogJson;
            Require(bool(CatalogFile),"Cannot retain prepared asset catalog");
            for(const auto &Artifact:Snapshot.Artifacts) {
                const auto Relative=std::filesystem::path(Artifact.RelativePath).lexically_normal();
                Require(Relative.generic_string().starts_with(".gargantuan/assets/artifacts/") &&
                    Relative.parent_path()==std::filesystem::path(".gargantuan/assets/artifacts") &&
                    Relative.extension()==".gasset" && bool(Artifact.Bytes),"Unexpected captured asset artifact path");
                const auto File=ExportRoot/Relative;std::filesystem::create_directories(File.parent_path());
                std::ofstream Stream(File,std::ios::binary);
                Stream.write(reinterpret_cast<const char*>(Artifact.Bytes->data()),Artifact.Bytes->size());
                Require(bool(Stream),"Cannot retain explicit prepared asset closure");
            }
            Preparation["ExportedAssets"]=ExportRoot.string();
        }
        Require(Runtime.SetPlayerVisualDistance(Quality.RenderDistance), "Invalid player visual distance");
        auto CameraValue = Runtime.Workspace->GetCurrentCamera();
        const auto &View = Config.at("Camera");
        const auto Position = Vector(View.at("Position")), Target = Vector(View.at("Target"));
        Require(glm::length(Target - Position) > .01f && glm::length(glm::cross(Target - Position, glm::vec3(0, 1, 0))) > .01f,
            "Camera needs a nonvertical look direction");
        CameraValue->SetCameraType(Enums::CameraType::Scriptable);
        CameraValue->SetCFrame(CFrame(Position, Target));
        WriteProperty(*CameraValue, "FieldOfView", WireFloat{View.value("FieldOfView", 55.f)});
        CameraValue->SetViewportSize({float(Width), float(Height)});
        const auto EngineStartupMilliseconds = Milliseconds(Clock::now() - EngineStarted);
        if (Attribution) ColdMemory["AfterEngineConstructionPrivateBytes"] = PrivateBytes();
        if (Attribution) Runtime.RenderPublishing.SetProfilingEnabled(RendererOptions.ProfileDetailed);
        auto FixtureWorld = Runtime.WorldRoot;
        if (Attribution) if (const auto Selected = Runtime.Workspace->GetCurrentSpatialRegion()) FixtureWorld = *Selected;
        Fixture.Build(FixtureWorld, Position, Target, View.value("FieldOfView", 55.f), Width, Height);
        if (Attribution) ColdMemory["AfterFixtureConstructionPrivateBytes"] = PrivateBytes();
        Timeline = Clock::now();
        Runtime.SetDevelopmentClock([&] { return Timeline; });
        const auto Step = [&] {
            Timeline += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / 60));
            Renderer.Last.reset();
            Runtime.Step();
            Require(bool(Renderer.Last), "Engine did not publish a frame");
        };
        const auto WarmStarted = Clock::now();
        auto Prior = Renderer.Backend.GetMetrics();
        unsigned Stable = 0, WarmFrames = 0;
        Json Cold;
        for (; WarmFrames < MaximumWarmup;) {
            const auto FirstStarted = Attribution && WarmFrames == 0 ? Clock::now() : Clock::time_point{};
            Step(); ++WarmFrames;
            const auto FirstEngineMs = Attribution && WarmFrames == 1 ? Milliseconds(Clock::now() - FirstStarted) : 0.;
            const auto Current = Renderer.Backend.GetMetrics();
            if (Attribution && WarmFrames == 1) Cold = {{"EngineStepWallMs", FirstEngineMs},
                {"RendererDrawWallMs", Renderer.DrawMilliseconds}, {"Metrics", ExtendedMetrics(Current)},
                {"Publisher", PublisherProfile(Runtime.RenderPublishing.GetLastProfile())}, {"Resources", Resources(Current)}};
            if (Attribution && WarmFrames == 1) ColdMemory["AfterFirstStepPrivateBytes"] = PrivateBytes();
            Stable = SamePreparation(Prior, Current, AllowGeometryUploads) && Renderer.Last->VisualAttachmentsComplete ? Stable + 1 : 0;
            Prior = Current;
            if (WarmFrames >= Warmup && Stable >= 16) break;
            std::this_thread::yield();
        }
        Require(Stable >= 16 && WarmFrames >= Warmup, "Preparation did not stabilize within bounded warmup");
        const auto WarmMilliseconds = Milliseconds(Clock::now() - WarmStarted);
        const auto Before = Renderer.Backend.GetMetrics();
        if (LightMotion.Requested) {
            Require(GetEffectivePlayerShadowQuality(Quality) != "Off", "LightMotion requires the authored client shadow policy enabled");
            LightMotion.Bind(LightingValue, *FixtureWorld, *Renderer.Last, Before, RendererOptions.EnableShadowVisibilityIndex);
        }
        auto PreviousDraws = Before.DrawCalls;
        auto PeakPrivate = PrivateBytes();
        std::vector<double> EngineTimes, DrawTimes, FenceTimes;
        std::vector<double> SetterTimes, EngineOutsideDrawTimes, TotalTimes;
        std::string FirstMeasuredInputPoseHash;
        const auto InitialInputPoseHash = Fixture.Requested ? Fixture.InputPoseHash() : std::string{};
        std::ofstream AttributionFrames;
        if (Attribution) AttributionFrames.open(Output / "attribution-frames.jsonl");
        std::ofstream Csv(Output / "frames.csv");
        Csv << "Frame,EngineStepWallMs,RendererDrawWallMs,CpuProjectionNs,CpuRecordSubmitNs,WholeFrameFenceWaitNs,CpuShadowRecordNs,CpuSkyRecordNs,CpuOpaqueRecordNs,CpuResolveRecordNs,CpuOcclusionRecordNs,CpuAtmospherePrepareNs,CpuIblPrepareNs,CpuProbePrepareNs,DrawCalls,ProcessPrivateBytes\n";
        for (unsigned Index = 0; Index < Frames; ++Index) {
            const auto SettersStarted = Attribution ? Clock::now() : Clock::time_point{};
            if (Fixture.Requested) Fixture.Mutate(Index);
            const auto LightStarted = LightMotion.Requested ? Clock::now() : Clock::time_point{};
            if (LightMotion.Requested) LightMotion.Mutate(Index);
            const auto LightSetterMs = LightMotion.Requested ? Milliseconds(Clock::now() - LightStarted) : 0.;
            const auto SetterMs = Attribution ? Milliseconds(Clock::now() - SettersStarted) : 0.;
            if (Fixture.Requested && Index == 0) FirstMeasuredInputPoseHash = Fixture.InputPoseHash();
            const auto Started = Clock::now(); Step();
            const auto EngineMs = Milliseconds(Clock::now() - Started);
            const auto Metrics = Renderer.Backend.GetMetrics();
            Json LightWitness;
            if (LightMotion.Requested) LightWitness = LightMotion.Observe(Index, *Renderer.Last, Metrics);
            const auto Memory = PrivateBytes(); PeakPrivate = std::max(PeakPrivate, Memory);
            EngineTimes.push_back(EngineMs); DrawTimes.push_back(Renderer.DrawMilliseconds);
            FenceTimes.push_back(Metrics.LastGpuCompletionWaitNanoseconds / 1e6);
            Csv << Index << ',' << EngineMs << ',' << Renderer.DrawMilliseconds << ',' << Metrics.LastProjectionNanoseconds << ','
                << Metrics.LastSubmissionNanoseconds << ',' << Metrics.LastGpuCompletionWaitNanoseconds << ',' << Metrics.LastShadowRecordingNanoseconds << ','
                << Metrics.LastSkyRecordingNanoseconds << ',' << Metrics.LastOpaqueRecordingNanoseconds << ',' << Metrics.LastResolveRecordingNanoseconds << ','
                << Metrics.LastOcclusionRecordingNanoseconds << ',' << Metrics.LastAtmospherePreparationNanoseconds << ',' << Metrics.IblLastPrepareNanoseconds << ','
                << Metrics.LastProbePreparationNanoseconds << ',' << Metrics.DrawCalls - PreviousDraws << ',' << Memory << '\n';
            PreviousDraws = Metrics.DrawCalls;
            if (Attribution) {
                SetterTimes.push_back(SetterMs); EngineOutsideDrawTimes.push_back(std::max(0., EngineMs - Renderer.DrawMilliseconds));
                TotalTimes.push_back(SetterMs + EngineMs);
                Json FrameAttribution{{"Frame", Index}, {"SetterCalls", Fixture.Changed + (LightMotion.Requested ? LightMotion.SetterCalls() : 0)}, {"SetterWallMs", SetterMs},
                    {"EngineStepWallMs", EngineMs}, {"RendererDrawWallMs", Renderer.DrawMilliseconds},
                    {"EngineOutsideDrawWallMs", std::max(0., EngineMs - Renderer.DrawMilliseconds)},
                    {"SetterPlusEngineWallMs", SetterMs + EngineMs}, {"ProcessPrivateBytes", Memory},
                    {"PublicationCreates", Renderer.Last->Creates.size()}, {"PublicationUpdates", Renderer.Last->Updates.size()},
                    {"PublicationRemoves", Renderer.Last->Removes.size()}, {"FullResync", Renderer.Last->FullResync},
                    {"Publisher", PublisherProfile(Runtime.RenderPublishing.GetLastProfile())}, {"Metrics", ExtendedMetrics(Metrics)}};
                if (LightMotion.Requested) {
                    FrameAttribution["FixtureSetterCalls"] = Fixture.Changed;
                    FrameAttribution["LightMotion"] = std::move(LightWitness);
                    FrameAttribution["LightMotionSetterWallMs"] = LightSetterMs;
                }
                AttributionFrames << FrameAttribution.dump() << '\n';
            }
        }
        if (Attribution) { AttributionFrames.flush(); Require(bool(AttributionFrames), "Cannot retain attribution frames"); }
        Csv.flush(); Require(bool(Csv), "Cannot retain raw frames CSV");
        const auto After = Renderer.Backend.GetMetrics();
        const auto MeasuredTextureInventory=Renderer.Backend.GetTextureInventory();
        const auto MeasuredMeshes=Renderer.Backend.GetMeshInventory();
        Require(After.FramesSubmitted - Before.FramesSubmitted == Frames, "Measured frames were not all submitted");
        const auto MeasuredWork = WorkDelta(Before, After);
        const Json PassNames = {{"Bloom", "BloomPasses"}, {"Exposure", "ExposurePasses"},
            {"Occlusion", "OcclusionPasses"}, {"Shadows", "ShadowPasses"}, {"FXAA", "WorldAntialiasingDraws"},
            {"TerrainBlend", "TerrainBlendDrawCalls"}};
        for (const auto &Requested : Config.value("RequirePasses", Json::array())) {
            const auto Name = Requested.get<std::string>();
            Require(PassNames.contains(Name), "Unknown required pass: " + Name);
            Require(MeasuredWork.at(PassNames.at(Name).get<std::string>()).get<std::uint64_t>() > 0,
                "Requested pass did not execute during timed frames: " + Name);
        }
        // One full native publication after timing exposes exact current scene/resource counts.
        Runtime.RenderPublishing.RequestFullResync(); Step();
        Require(Renderer.Last->FullResync && Renderer.Last->VisualAttachmentsComplete, "Final scene publication is incomplete");
        RenderProjection Projection;
        (void)Projection.Apply(*Renderer.Last);
        auto TerrainValue = Runtime.Workspace->GetTerrain();
        if (Attribution) TerrainValue = FixtureWorld->GetOwnedTerrain();
        const auto TerrainStats = TerrainValue ? TerrainValue->GetField().GetStats() : terrain::FieldStats{};
        if (Config.value("RequireNativeTerrain", false)) {
            Require(TerrainStats.MaterializedPages > 0 && !Projection.GetTerrainDraws().empty(), "Expected actual native Terrain is missing");
            Require(!Renderer.Last->Frame.TerrainPublicationAvailable || Renderer.Last->Frame.TerrainPublicationComplete, "Native terrain publication intent is incomplete");
        }
        const auto &Environment = Renderer.Last->Frame.Environment;
        const auto Local = GetPlayerEffectsQuality(Quality);
        const auto Device = Renderer.Backend.GetDeviceInfo();
        Json Summary = {{"Case", Config}, {"ProjectIdentity", ProjectValue.Identity.ToString()},
            {"Backend", Renderer.Backend.GetDriverName()}, {"GpuTimestampsAvailable", false},
            {"Device", {{"AdapterName", Device.AdapterName}, {"DriverName", Device.DriverName},
                {"DriverVersion", Device.DriverVersion}, {"DriverInfo", Device.DriverInfo}}},
            {"Scope", "Actual saved project; fixed camera; authored scripts/default avatar disabled; 60Hz simulation; offscreen SDR output through HDR pipeline"},
            {"Measurement", "CPU Engine step and SDL Draw wall clocks including whole-frame GPU fence; no pixel readback in timed frames; not isolated GPU pass times or game FPS"},
            {"CpuColumnScope", "Nanosecond columns are inclusive host-clock metrics, not additive GPU timings; CpuRecordSubmitNs excludes the explicit whole-frame fence wait"},
            {"ResourceCoverage", "Named renderer counters/target bytes and process private memory; not total GPU VRAM or uninstrumented driver allocations"},
            {"WarmupPolicy", {{"DeformableBodies", DeformableBodies}, {"EnabledDeformableBodies", EnabledDeformableBodies},
                {"NativeDeformablePhysicsDisabled", false}, {"AllowContinuingGeometryUploads", AllowGeometryUploads},
                {"RequireTotalUploadedBytesStable", !AllowGeometryUploads}, {"RequiredConsecutiveReadyFrames", 16},
                {"Readiness", "Texture updates/creation, shader/pipeline/buffer/target allocation, IBL/probe/atmosphere builds must settle; material preparation and optional mip/resource/upload work must be zero"}}},
            {"DisabledAuthoredScripts", DisabledScripts}, {"ProjectLoadMs", LoadMilliseconds}, {"EngineStartupMs", EngineStartupMilliseconds},
            {"WarmupFrames", WarmFrames}, {"StablePreparationFrames", Stable}, {"WarmupMs", WarmMilliseconds},
            {"EngineStep", Distribution(EngineTimes)}, {"RendererDraw", Distribution(DrawTimes)}, {"WholeFrameFenceWait", Distribution(FenceTimes)},
            {"SampledPeakProcessPrivateBytes", PeakPrivate}, {"ProcessMemoryAvailable", PeakPrivate > 0},
            {"ResourcesBeforeMeasurement", Resources(Before)}, {"ResourcesAfterMeasurement", Resources(After)}, {"MeasuredWork", MeasuredWork},
            {"ResolvedLocalPolicy", {{"Bloom", Local.Bloom}, {"BloomLevels", Local.BloomLevels},
                {"AmbientOcclusion", Local.AmbientOcclusion}, {"OcclusionSamples", Local.OcclusionSamples},
                {"OcclusionResolutionDivisor", Local.OcclusionResolutionDivisor}, {"ContactShadows", Local.ContactShadows},
                {"ContactShadowSamples", Local.ContactShadowSamples}, {"ContactShadowResolutionDivisor", Local.ContactShadowResolutionDivisor},
                {"Atmosphere", Local.Atmosphere}, {"AtmosphereSamples", Local.AtmosphereSamples}, {"AutoExposure", Local.AutoExposure},
                {"Reflections", Local.Reflections}, {"HeightFog", Local.HeightFog}, {"EffectiveShadowQuality", GetEffectivePlayerShadowQuality(Quality)}}},
            {"Scene", {{"Objects", Projection.GetSize()}, {"MeshResources", Projection.GetMeshCount()}, {"TextureResources", Projection.GetTextureCount()},
                {"TerrainDraws", Projection.GetTerrainDraws().size()}, {"BlockGridDraws", Projection.GetBlockGridDraws().size()},
                {"TerrainStoredPages", TerrainStats.MaterializedPages}, {"TerrainFieldOwnedBytes", TerrainStats.OwnedBytes},
                {"TerrainCollisionRuntimePresent", Runtime.WorldRoot->IsTerrainCollisionReady()},
                {"TerrainPublicationAvailable", Renderer.Last->Frame.TerrainPublicationAvailable}, {"TerrainPublicationComplete", Renderer.Last->Frame.TerrainPublicationComplete},
                {"TerrainRequestedDraws", Renderer.Last->Frame.TerrainRequestedDraws}, {"TerrainChosenDraws", Renderer.Last->Frame.TerrainChosenDraws}}},
            {"PublishedEnvironment", {{"BloomEnabled", Environment.PostProcessing.BloomEnabled}, {"AutoExposureEnabled", Environment.PostProcessing.AutoExposureEnabled},
                {"AtmosphereEnabled", Environment.Atmosphere.Enabled}, {"HeightFogDensity", Environment.Atmosphere.HeightFogDensity},
                {"AmbientOcclusionEnabled", Environment.Occlusion.Enabled}, {"ContactShadowsEnabled", Environment.Occlusion.ContactShadowsEnabled},
                {"DistanceFogEnabled", Environment.Fog.Enabled}, {"SkyAvailable", Environment.Sky.has_value()}}}};
        Summary["TexturePreparation"]=std::move(Preparation);
        Summary["MeshPreparation"]=std::move(MeshPreparation);
        Summary["EngineStartupScope"]="Inclusive owner initialization, optional cold/warm texture preparation and export, and camera setup. Nested preparation times are not additive with EngineStartupMs.";
        Summary["MeasuredEndTextureInventory"]=TextureInventory(MeasuredTextureInventory);
        Summary["MeasuredEndMeshInventory"]=MeasuredMeshInventory(MeasuredMeshes);
        Summary["PreparedPublicationFallbacks"]=Runtime.RenderPublishing.GetPreparedTextureFallbacks();
        if (Attribution) {
            const auto FixtureEvidence = Fixture.Requested ? Fixture.Verify(Projection) : Json(nullptr);
            Require(Projection.GetSize() >= Fixture.Count, "Final ordinary count is smaller than the fixture");
            Summary["ExecutionAttribution"] = {{"Fixture", FixtureEvidence}, {"AuthoredOrdinaryObjects", Projection.GetSize() - Fixture.Count},
                {"SourceWorldObjectSlot", FixtureWorld->GetObjectId().Slot}, {"SourceWorldObjectGeneration", FixtureWorld->GetObjectId().Generation},
                {"SourceWorldTerrainCollisionRuntimePresent", FixtureWorld->IsTerrainCollisionReady()},
                {"EffectiveRendererExperiments", EffectiveExperiments}, {"PublisherProfilingEnabled", RendererOptions.ProfileDetailed},
                {"InitialFixtureInputPoseFnv1a64", InitialInputPoseHash}, {"FirstMeasuredFixtureInputPoseFnv1a64", FirstMeasuredInputPoseHash},
                {"ContentEquivalenceScope", "Fixture fingerprints exclude the authored background. Existing authored native physics/deformables remain active; match simulation/warmup phase and background output before comparing arms."},
                {"RendererStartupMs", RendererStartupMs}, {"ColdFirstStep", Cold}, {"ColdPrivateMemorySnapshots", ColdMemory},
                {"Setters", Distribution(SetterTimes)}, {"EngineOutsideDraw", Distribution(EngineOutsideDrawTimes)},
                {"SetterPlusEngine", Distribution(TotalTimes)}, {"MetricsBefore", ExtendedMetrics(Before)}, {"MetricsAfter", ExtendedMetrics(After)},
                {"Accounting", "Setter cost is outside EngineStep; Draw is inside EngineStep; nested publisher/projection/record/index clocks are nonadditive host scopes. Whole-frame GPU completion fence is not GPU pass timing."},
                {"FixtureSchedule", "Static throughout readiness warmup; deterministic measured-frame mutation index starts at zero in every arm; only fixture transforms change; bounded motion preserves requested frustum membership"},
                {"ResourceInventory", ResourceInventory(*Renderer.Last, After, FixtureEvidence, TerrainStats.OwnedBytes, *Runtime.Assets, Renderer.Backend)}};
        }
        if (LightMotion.Requested) {
            Summary["LightMotion"] = LightMotion.Summary();
            Summary["ExecutionAttribution"]["FixtureSchedule"] = "Static fixture throughout readiness and measurement; deterministic light-only motion starts at measured frame index zero through normal setters";
        }
        if(Config.value("CapturePreparedStill",false)) {
            Require(!Config.value("CaptureStill",false),"Choose a single explicit still capture mode");
            const auto Started=Clock::now();
            EditorViewportRenderer ViewRenderer(Width,Height);
            auto CaptureQuality=Quality;CaptureQuality.Fog="Authored";CaptureQuality.RenderDistance=0;
            ViewRenderer.SetGraphicsQuality(CaptureQuality);
            auto Next=std::make_shared<RenderPublication>(*Renderer.Last);
            auto PriorMetrics=EditorViewportRendererTestAccess::Metrics(ViewRenderer);
            unsigned ReadyFrames=0,CapturedFrames=0;
            EditorViewportFrame Image;
            while(CapturedFrames<MaximumWarmup && ReadyFrames<16) {
                Image=ViewRenderer.Capture(Next);++CapturedFrames;
                const auto Metrics=EditorViewportRendererTestAccess::Metrics(ViewRenderer);
                ReadyFrames=SamePreparation(PriorMetrics,Metrics,false)?ReadyFrames+1:0;
                PriorMetrics=Metrics;
                auto Delta=std::make_shared<RenderPublication>();
                Delta->Id=Next->Id+1;Delta->BaseId=Next->Id;Delta->Frame=Next->Frame;
                Next=std::move(Delta);
            }
            Require(ReadyFrames>=16,"Prepared still did not reach stable native material/resource readiness");
            const auto Diagnostics=ViewRenderer.GetVisualDiagnostics();
            Capture(Output/"prepared-still.ppm",Image);
            Summary["PreparedCapture"]={{"WallMsIncludingRendererAndReadbacks",Milliseconds(Clock::now()-Started)},
                {"Frames",CapturedFrames},{"ConsecutiveResourceReadyFrames",ReadyFrames},
                {"TextureInventory",TextureInventory(Diagnostics.TextureResources)},
                {"Resources",Resources(PriorMetrics)},{"Backend",ViewRenderer.GetGpuBackend()},{"Adapter",ViewRenderer.GetGpuAdapter()},
                {"CaptureAntialiasing",ViewRenderer.GetEffectiveAntialiasing()},{"CaptureShadowQuality",ViewRenderer.GetEffectiveShadowQuality()},
                {"CaptureFogPolicy",CaptureQuality.Fog},{"CaptureRenderDistance",CaptureQuality.RenderDistance},
                {"SourcePublicationId",Renderer.Last->Id},{"IncludedInTimedFrames",false},
                {"Scope","Separate explicitly warmed capture renderer; exact fixed source frame/camera and complete resources. Cache ready storage is reported; capture wall time includes setup, readback and fences, not FPS or isolated GPU time."}};
            const auto MotionFrames=Config.value("TemporalMotionFrames",0u);
            Require(MotionFrames<=64,"Temporal motion sequence exceeds bounded capture limit");
            if(MotionFrames) {
                const auto Directory=Output/"Motion";std::filesystem::create_directories(Directory);
                const auto OriginalCamera=Next->Frame.Camera;
                const float Distance=Config.value("TemporalMotionWorldDistance",.6f);
                Require(std::isfinite(Distance)&&std::abs(Distance)<=8,"Invalid temporal camera travel");
                Json Motion=Json::array();
                for(unsigned Index=0;Index<MotionFrames;++Index) {
                    const float Progress=Index<8?0.f:float(Index-8)/std::max(1u,MotionFrames-9);
                    auto &Camera=Next->Frame.Camera;Camera=OriginalCamera;
                    Camera.Position+=Camera.RightDirection*(Distance*Progress);
                    Camera.ViewMatrix=glm::lookAtRH(Camera.Position,Camera.Position+Camera.LookDirection,Camera.UpDirection);
                    Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
                    const auto Frame=ViewRenderer.Capture(Next);Capture(Directory/(std::to_string(Index)+".ppm"),Frame);
                    Motion.push_back({{"Index",Index},{"Publication",Next->Id},
                        {"Position",{Camera.Position.x,Camera.Position.y,Camera.Position.z}},
                        {"Metrics",ExtendedMetrics(EditorViewportRendererTestAccess::Metrics(ViewRenderer))}});
                    auto Delta=std::make_shared<RenderPublication>();Delta->Id=Next->Id+1;Delta->BaseId=Next->Id;Delta->Frame=Next->Frame;Next=std::move(Delta);
                }
                std::ofstream(Directory/"Frames.json")<<Motion.dump(2);
                Summary["TemporalMotion"]={{"Frames",MotionFrames},{"WorldDistance",Distance},{"IncludedInTimedFrames",false},
                    {"Scope","Same prepared saved-world publication, native per-view sequence, first8 held then linear lateral camera. Camera transforms are explicit diagnostic render values, not a gameplay or display-latency claim."}};
            }
        }
        if (Config.value("CaptureStill", false)) {
            auto CapturePublication = std::make_shared<RenderPublication>(*Renderer.Last);
            auto CaptureQuality = Quality;
            CaptureQuality.Fog = "Authored";
            CaptureQuality.RenderDistance = 0;
            const auto CaptureStarted = Clock::now();
            EditorViewportRenderer ViewRenderer(Width, Height);
            ViewRenderer.SetGraphicsQuality(CaptureQuality);
            const auto Image = ViewRenderer.Capture(CapturePublication);
            const auto CaptureMs = Milliseconds(Clock::now() - CaptureStarted);
            Capture(Output / "auxiliary-still.ppm", Image);
            Summary["AuxiliaryCapture"] = {{"TotalWithSeparateRendererSetupMs", CaptureMs}, {"RenderSubmissionUs", Image.RenderSubmission.count()},
                {"GpuReadbackWaitUs", Image.GpuReadbackWait.count()}, {"CpuExtractionUs", Image.CpuExtraction.count()},
                {"TimedAntialiasing", Quality.Antialiasing}, {"CaptureAntialiasing", ViewRenderer.GetEffectiveAntialiasing()},
                {"CaptureShadowQuality", ViewRenderer.GetEffectiveShadowQuality()}, {"CaptureFogPolicy", CaptureQuality.Fog},
                {"CaptureRenderDistanceOverride", CaptureQuality.RenderDistance}, {"IncludedInMeasuredFrames", false},
                {"Purpose", "Cold reference using real SDL graphics policy; independent Editor renderer/caches and bounded first-frame uploads; no material readiness, fog/range policy or timing parity claim"}};
        }
        std::ofstream Manifest(Output / "summary.json"); Manifest << Summary.dump(2) << '\n';
        Require(bool(Manifest), "Cannot retain summary");
        std::cout << "[Showcase:ProjectWorkload] Retained " << Output.string() << '\n';
        return 0;
    } catch (const std::exception &Error) {
        std::cerr << "[Showcase:ProjectWorkload] " << Error.what() << '\n';
        return 1;
    }
}


