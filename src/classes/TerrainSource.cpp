// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/datatypes/Vector3.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "terrain/SourceResidency.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "terrain/TerrainMutation.hpp"
#include <array>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <stdexcept>

namespace gargantuan {
    namespace {
        const ScriptEngine &SourceAccess(lua_State *L, const Terrain &Owner, bool Mutating) {
            const auto Engine = ScriptEngine::Get(L);
            const auto &Security = GetCurrentScriptSecurityContext();
            if (GetCurrentExecutionDomain() != ExecutionDomain::Main || !Engine || Engine->IsStopping() ||
                !Engine->DataModel || Owner.GetDataModel() != Engine->DataModel || Owner.GetDestroyed() || Owner.IsDestroying() ||
                !Security.HasCapability(ScriptCapability::ReadDataModel))
                throw std::runtime_error("[Terrain:Source] A live Terrain in the current world is required");
            if (Mutating) {
                const auto Issuer = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Security.IssuingScript));
                if (Engine->Mode != RuntimeMode::Offline || Security.Domain != ScriptExecutionDomain::Server ||
                    !Security.HasCapability(ScriptCapability::MutateDataModel) || !Issuer ||
                    !Issuer->IsCurrentExecution(Security.ExecutionGeneration) ||
                    SpatialRegion::FindAttachedWorld(*Issuer) != Engine->DataModel)
                    throw std::runtime_error("[Terrain:Source] An authoritative offline server Script execution is required");
            }
            return *Engine;
        }
        SpatialResidencyAudience Issuer() {
            const auto &Security = GetCurrentScriptSecurityContext();
            return {Security.IssuingScript, Security.ExecutionGeneration};
        }
        std::string Text(lua_State *L, int Index, std::size_t Limit) {
            std::size_t Size{};
            const auto *Data = lua_type(L, Index) == LUA_TSTRING ? lua_tolstring(L, Index, &Size) : nullptr;
            if (!Data || Size > Limit) throw std::invalid_argument("[Terrain:Source] Expected a bounded string");
            return {Data, Size};
        }
        std::string FieldText(lua_State *L, const char *Name, std::size_t Limit, bool Optional = false) {
            lua_getfield(L, 2, Name);
            auto Value = Optional && lua_isnil(L, -1) ? std::string{} : Text(L, -1, Limit);
            lua_pop(L, 1); return Value;
        }
        void SetText(lua_State *L, const char *Name, std::string_view Value) {
            lua_pushlstring(L, Value.data(), Value.size()); lua_setfield(L, -2, Name);
        }
        int Result(lua_State *L, MutationResult Value, bool Detail) {
            lua_pushboolean(L, Value.Succeeded());
            if (!Detail) return 1;
            if (Value.Succeeded()) lua_pushnil(L);
            else lua_pushlstring(L, Value.Message.data(), Value.Message.size());
            return 2;
        }
    }
    int Terrain::ConfigureSource(lua_State *L, Instance *Object) {
        auto &Owner = *static_cast<Terrain *>(Object);
        SourceAccess(L, Owner, true);
        if (!lua_istable(L, 2)) throw std::invalid_argument("[Terrain:Source] Expected a configuration table");
        constexpr std::array<std::string_view, 6> Names{"Kind", "Slot", "Version", "Seed", "Configuration", "AutomaticDemand"};
        lua_pushnil(L); std::size_t Count{};
        while (lua_next(L, 2)) {
            if (++Count > 6 || lua_type(L, -2) != LUA_TSTRING ||
                std::ranges::find(Names, Text(L, -2, 64)) == Names.end())
                throw std::invalid_argument("[Terrain:Source] Unknown configuration field");
            lua_pop(L, 1);
        }
        auto Configuration = std::make_shared<terrain::SourceConfiguration>();
        const auto Kind = FieldText(L, "Kind", 16);
        if (Kind != "Authored" && Kind != "Procedural") throw std::invalid_argument("[Terrain:Source] Kind must be Authored or Procedural");
        Configuration->Kind = Kind == "Authored" ? terrain::RegionSourceKind::Authored : terrain::RegionSourceKind::Procedural;
        Configuration->Slot = FieldText(L, "Slot", 64);
        Configuration->Version = FieldText(L, "Version", 64);
        Configuration->Seed = FieldText(L, "Seed", 128, true);
        Configuration->Configuration = FieldText(L, "Configuration", 4096, true);
        lua_getfield(L, 2, "AutomaticDemand");
        if (!lua_isnil(L, -1)) {
            if (!lua_isboolean(L, -1)) throw std::invalid_argument("[Terrain:Source] AutomaticDemand must be a boolean");
            Configuration->AutomaticDemand = lua_toboolean(L, -1);
        }
        lua_pop(L, 1);
        MutationGateway Gateway;
        const auto Applied = Gateway.Apply(ConfigureTerrainSourceCommand{Owner.GetObjectId(), Owner.GetReplicationScopeId(), Configuration});
        if (!Applied.Succeeded()) throw std::runtime_error(Applied.Message);
        return 0;
    }
    int Terrain::TakeSourceRequest(lua_State *L, Instance *Object) {
        auto &Owner = *static_cast<Terrain *>(Object); SourceAccess(L, Owner, true);
        if(lua_gettop(L)>2||(!lua_isnoneornil(L,2)&&!lua_isboolean(L,2)))
            throw std::invalid_argument("[Terrain:Source] AllowVisual must be an optional boolean");
        const bool AllowVisual=lua_isnoneornil(L,2)||lua_toboolean(L,2);
        const auto World = std::dynamic_pointer_cast<WorldRoot>(Owner.GetParent().value_or(nullptr));
        const auto Request = World && World->TerrainSourceValue ? World->TerrainSourceValue->TakeRequest(Issuer(),AllowVisual) : std::nullopt;
        if (!Request) { lua_pushnil(L); return 1; }
        lua_createtable(L, 0, Request->Exterior?24:12);
        SetText(L, "Token", Request->Token);
        SetText(L,"Representation",Request->Exterior?"ExteriorHeightfieldV1":"VolumeV1");
        lua_pushnumber(L,Owner.Source->GetDefinition().Grid.GetSpacing());lua_setfield(L,-2,"SampleSpacing");
        lua_pushboolean(L,Request->Visual);lua_setfield(L,-2,"Visual");
        lua_pushinteger(L,Request->Level);lua_setfield(L,-2,"Level");
        lua_pushinteger(L,Request->Stride);lua_setfield(L,-2,"Stride");
        lua_pushinteger(L,Request->SamplesPerAxis);lua_setfield(L,-2,"SamplesPerAxis");
        if(Request->Exterior){const auto&E=*Request->Exterior;
            const auto Number=[&](const char*Name,double Value){lua_pushnumber(L,Value);lua_setfield(L,-2,Name);};
            Number("PatchX",double(E.Key.X));Number("PatchZ",double(E.Key.Z));
            Number("MinX",double((E.Key.X*32-1)*E.Key.Stride()));Number("MinZ",double((E.Key.Z*32-1)*E.Key.Stride()));
            Number("EpochLow",std::uint32_t(E.Epoch));Number("EpochHigh",std::uint32_t(E.Epoch>>32));
            Number("GenerationLow",std::uint32_t(E.Generation));Number("GenerationHigh",std::uint32_t(E.Generation>>32));
            SetText(L,"SourceBinding",E.CanonicalBinding.ToString());SetText(L,"VisualBinding",E.VisualBinding.ToString());SetText(L,"OverrideDigest",E.OverrideDigest.ToString());
            if(Owner.Source->GetExteriorHeight())SetText(L,"VisualVersion",Owner.Source->GetExteriorHeight()->Version);
        }else{
            StackValue<glm::vec3>::Push(L, glm::vec3(Request->Bounds.Min.X, Request->Bounds.Min.Y, Request->Bounds.Min.Z));lua_setfield(L, -2, "Min");
            StackValue<glm::vec3>::Push(L, glm::vec3(Request->Bounds.MaxExclusive.X, Request->Bounds.MaxExclusive.Y, Request->Bounds.MaxExclusive.Z));lua_setfield(L, -2, "MaxExclusive");
        }
        const auto &Definition = Owner.Source->GetDefinition();
        SetText(L, "Version", Definition.Version); SetText(L, "Seed", Definition.Seed);
        SetText(L, "Configuration", Definition.Configuration);
        lua_setreadonly(L, -1, true); return 1;
    }
    int Terrain::ConfigureVisualSource(lua_State*L,Instance*Object){
        auto&Owner=*static_cast<Terrain*>(Object);SourceAccess(L,Owner,true);
        if(!Owner.Source||!lua_istable(L,2))throw std::invalid_argument("[Terrain:VisualSource] Configure the canonical source before its bounded visual descriptor");
        constexpr std::array<std::string_view,13>Names{"Representation","Provider","Version","Domain","MinimumY","MaximumY","MaximumError","ErrorLinear","ErrorQuadratic","ClosedShellDepth","Manifest","MaterialModel","ExteriorContract"};
        lua_pushnil(L);std::size_t Count{};while(lua_next(L,2)){
            if(++Count>Names.size()||lua_type(L,-2)!=LUA_TSTRING||std::ranges::find(Names,Text(L,-2,64))==Names.end())throw std::invalid_argument("[Terrain:VisualSource] Unknown descriptor field");lua_pop(L,1);
        }
        if(FieldText(L,"Representation",32)!="ExteriorHeightfieldV1"||FieldText(L,"MaterialModel",32)!="SurfaceLayersV1"||FieldText(L,"ExteriorContract",32)!="ClosedOuterEnvelopeV1")
            throw std::invalid_argument("[Terrain:VisualSource] Unsupported representation/material/exterior contract");
        auto Configuration=std::make_shared<terrain::ExteriorHeightDefinition>();Configuration->Version=FieldText(L,"Version",64);
        const auto Provider=FieldText(L,"Provider",16);
        if(Provider!="Procedural"&&Provider!="Baked")throw std::invalid_argument("[Terrain:VisualSource] Provider must be Procedural or Baked");
        Configuration->Provider=Provider=="Baked"?terrain::ExteriorHeightProvider::Baked:terrain::ExteriorHeightProvider::Procedural;
        const auto Number=[&](int Index,const char*Name){lua_getfield(L,Index,Name);
            if(lua_type(L,-1)!=LUA_TNUMBER||!std::isfinite(lua_tonumber(L,-1)))throw std::invalid_argument("[Terrain:VisualSource] Expected finite numerical descriptor field");
            const double Value=lua_tonumber(L,-1);lua_pop(L,1);return Value;};
        Configuration->MinimumY=Number(2,"MinimumY");Configuration->MaximumY=Number(2,"MaximumY");Configuration->MaximumError=Number(2,"MaximumError");
        Configuration->ErrorLinear=Number(2,"ErrorLinear");Configuration->ErrorQuadratic=Number(2,"ErrorQuadratic");Configuration->ClosedShellDepth=Number(2,"ClosedShellDepth");
        lua_getfield(L,2,"Domain");if(!lua_istable(L,-1))throw std::invalid_argument("[Terrain:VisualSource] Expected bounded sample domain");const auto Domain=lua_gettop(L);
        constexpr std::array<std::string_view,4>DomainNames{"MinX","MinZ","MaxXExclusive","MaxZExclusive"};
        lua_pushnil(L);Count=0;while(lua_next(L,Domain)){if(++Count>4||lua_type(L,-2)!=LUA_TSTRING||std::ranges::find(DomainNames,Text(L,-2,32))==DomainNames.end())throw std::invalid_argument("[Terrain:VisualSource] Unknown domain field");lua_pop(L,1);}
        const auto Coordinate=[&](const char*Name){const auto Value=Number(Domain,Name);
            if(std::floor(Value)!=Value||std::abs(Value)>terrain::MaximumSampleCoordinate)throw std::invalid_argument("[Terrain:VisualSource] Expected bounded integer sample coordinate");return std::int64_t(Value);};
        Configuration->MinX=Coordinate("MinX");Configuration->MinZ=Coordinate("MinZ");Configuration->MaxXExclusive=Coordinate("MaxXExclusive");Configuration->MaxZExclusive=Coordinate("MaxZExclusive");lua_pop(L,1);
        const auto Manifest=FieldText(L,"Manifest",64,true);if(!Manifest.empty()){
            const auto Id=AssetContentId::Parse(Manifest);if(!Id||!Id->IsValid())throw std::invalid_argument("[Terrain:VisualSource] Expected a typed manifest content digest");Configuration->Manifest=*Id;
        }
        if(!Configuration->IsValid(Owner.Source->GetDefinition().Grid))throw std::invalid_argument("[Terrain:VisualSource] Invalid closed exterior descriptor");
        MutationGateway Gateway;const auto Applied=Gateway.Apply(ConfigureTerrainVisualSourceCommand{Owner.GetObjectId(),Owner.GetReplicationScopeId(),std::move(Configuration)});
        if(!Applied.Succeeded())throw std::runtime_error(Applied.Message);return 0;
    }
    int Terrain::CompleteSourceRequest(lua_State *L, Instance *Object) {
        auto &Owner = *static_cast<Terrain *>(Object); SourceAccess(L, Owner, true);
        auto Payload = std::make_shared<terrain::SourceResult>(); Payload->Token = Text(L, 2, 80);
        std::size_t Size{}; const auto *Data = static_cast<const std::uint8_t *>(lua_tobuffer(L, 3, &Size));
        if (!Data || Size > terrain::SourceResult::MaximumPackedBytes) throw std::invalid_argument("[Terrain:Source] Expected a bounded packed region buffer");
        Payload->Samples.assign(Data, Data + Size);
        MutationGateway Gateway;
        return Result(L, Gateway.Apply(CompleteTerrainSourceCommand{Owner.GetObjectId(), Owner.GetReplicationScopeId(), Payload}), true);
    }
    int Terrain::FailSourceRequest(lua_State *L, Instance *Object) {
        auto &Owner = *static_cast<Terrain *>(Object); SourceAccess(L, Owner, true);
        auto Payload = std::make_shared<terrain::SourceResult>(); Payload->Token = Text(L, 2, 80); Payload->Failed = true;
        MutationGateway Gateway;
        return Result(L, Gateway.Apply(CompleteTerrainSourceCommand{Owner.GetObjectId(), Owner.GetReplicationScopeId(), Payload}), false);
    }
    int Terrain::RetrySourceFailures(lua_State *L, Instance *Object) {
        auto &Owner = *static_cast<Terrain *>(Object); SourceAccess(L, Owner, true);
        const auto World = std::dynamic_pointer_cast<WorldRoot>(Owner.GetParent().value_or(nullptr));
        lua_pushnumber(L, World && World->TerrainSourceValue ? World->TerrainSourceValue->RetryFailures() : 0); return 1;
    }
    int Terrain::IsAreaReady(lua_State *L, Instance *Object) {
        const auto &Owner = *static_cast<Terrain *>(Object); const auto &Engine = SourceAccess(L, Owner, false);
        const auto Min = CheckStackValue<glm::vec3>(L, 2), Max = CheckStackValue<glm::vec3>(L, 3);
        for (unsigned I = 0; I < 3; ++I)
            if (!std::isfinite(Min[I]) || !std::isfinite(Max[I]) || Min[I] > Max[I])
                throw std::invalid_argument("[Terrain:Source] Expected finite ordered world-space bounds");
        const auto World = std::dynamic_pointer_cast<WorldRoot>(Owner.GetParent().value_or(nullptr));
        lua_pushboolean(L, Engine.Mode != RuntimeMode::NetworkClient && World &&
            World->HasTerrainSourceCoverage({Min, Max}));
        return 1;
    }
    int Terrain::GetSourceInfo(lua_State *L, Instance *Object) {
        return EmitSourceInfo(L, Object, true);
    }
    int Terrain::GetSourceStatus(lua_State *L, Instance *Object) {
        terrain::trace::Scope Trace("TerrainSourceStatus");
        return EmitSourceInfo(L, Object, false);
    }
    int Terrain::EmitSourceInfo(lua_State *L, Instance *Object, bool IncludeVisual) {
        const auto &Owner = *static_cast<Terrain *>(Object); const auto &Engine = SourceAccess(L, Owner, false);
        const bool Available = Engine.Mode != RuntimeMode::NetworkClient && bool(Owner.Source);
        lua_createtable(L, 0, 32);
        const auto Boolean = [&](const char *Name, bool Value) { lua_pushboolean(L, Value); lua_setfield(L, -2, Name); };
        const auto Number = [&](const char *Name, std::size_t Value) { lua_pushnumber(L, static_cast<double>(Value)); lua_setfield(L, -2, Name); };
        Boolean("SourceAvailable", Available);
        if (Available) {
            const auto &Source = *Owner.Source;
            if (IncludeVisual) {
                Boolean("ExteriorConfigured",Source.GetExteriorHeight().has_value());
                if(Source.GetExteriorHeight()){SetText(L,"ExteriorBinding",Source.GetExteriorHeightBinding().ToString());SetText(L,"ExteriorVersion",Source.GetExteriorHeight()->Version);}
            }
            SetText(L, "Kind", Source.GetDefinition().Kind == terrain::RegionSourceKind::Authored ? "Authored" : "Procedural");
            SetText(L, "Slot", Source.GetDefinition().Slot); SetText(L, "Version", Source.GetDefinition().Version);
            SetText(L, "Seed", Source.GetDefinition().Seed); SetText(L, "Configuration", Source.GetDefinition().Configuration);
            SetText(L, "Revision", std::to_string(Source.GetRevision())); Boolean("AutomaticDemand", Source.HasAutomaticDemand());
            Number("OverrideRegions", Source.GetOverrides().size()); Number("OverrideBytes", Source.GetOverrideBytes());
            const auto Durable = Owner.SourcePersistence;
            Boolean("DurableReady", Durable && Durable->IsInitialized()); Boolean("Dirty", !Durable || Durable->IsDirty());
            SetText(L, "DurableRevision", std::to_string(Durable ? Durable->GetDurableRevision() : 0));
            SetText(L, "PersistenceStatus", GetPersistenceStatusName(Durable ? Durable->GetFailure() : PersistenceStatus::Unavailable));
            Number("RetainedWriteBytes", Durable ? Durable->GetRetainedWriteBytes() : 0);
            const auto World = std::dynamic_pointer_cast<WorldRoot>(Owner.GetParent().value_or(nullptr));
            const auto Info = World && World->TerrainSourceValue
                ? (IncludeVisual ? World->TerrainSourceValue->GetInfo() : World->TerrainSourceValue->GetPhysicalInfo())
                : terrain::SourceResidencyInfo{};
            Number("Required", Info.Required); Number("Requested", Info.Requested); Number("Generating", Info.Generating);
            Number("Loading", Info.Loading); Number("Admitting", Info.Admitting); Number("Ready", Info.Ready);
            Number("Retiring", Info.Retiring); Number("Failed", Info.Failed); Number("PreparedBytes", Info.PreparedBytes);
            Number("Jobs", Info.Jobs); Number("Admissions", Info.Admissions); Number("Retirements", Info.Retirements);
            Boolean("VisualNumericalIntakeAllowed",Info.VisualNumericalIntakeAllowed);
            Boolean("ProgressiveServiceEnabled",Info.ProgressiveServiceEnabled);
            Number("VisualDispatchWaiting",Info.VisualDispatchWaiting);Number("VisualDispatchSubmitted",Info.VisualDispatchSubmitted);
            Number("VisualDispatchMetadataBytes",Info.VisualDispatchMetadataBytes);
            Number("VerifiedFineChunks",Info.VerifiedFineChunks);Number("SupportFineChunks",Info.SupportFineChunks);
            Number("RetainedFineRenderBytes",Info.RetainedFineRenderBytes);Number("FinePresentationMaskBytes",Info.FinePresentationMaskBytes);
            Number("Canceled", Info.Canceled); Number("StaleResults", Info.StaleResults); Number("Failures", Info.Failures);
            Boolean("DemandBudgetExceeded", Info.DemandBudgetExceeded);
            SetText(L, "LastAdmissionFailure", terrain::GetEditStatusName(Info.LastAdmissionFailure));
            Number("MaximumRegions", Info.MaximumRegions); Number("MaximumJobs", terrain::SourceResidency::MaximumJobs);
            Number("MaximumPreparedBytes", terrain::SourceResidency::MaximumPreparedBytes);
            if (!IncludeVisual) { lua_setreadonly(L, -1, true); return 1; }
            Number("VisualTargets", Info.Visual.Targets); Number("VisualLeaves", Info.Visual.Leaves);
            SetText(L,"VisualCoverageKind",Info.Visual.Exterior?"ExteriorHeightfieldV1":"VolumeV1");
            Boolean("ExteriorAvailable",Info.Visual.ExteriorAvailable);
            Number("ExteriorTargets",Info.Visual.ExteriorTargets);Number("ExteriorReady",Info.Visual.ExteriorReady);Number("ExteriorFallback",Info.Visual.ExteriorFallback);
            Number("ExteriorInterfaces",Info.Visual.ExteriorInterfaces);Number("ExteriorInterfacesReady",Info.Visual.ExteriorInterfacesReady);
            Number("ExteriorFallbackDomains",Info.Visual.ExteriorFallbackDomains);Number("ExteriorFallbackDomainsReady",Info.Visual.ExteriorFallbackDomainsReady);
            Number("VisualReady", Info.Visual.Ready); Number("VisualBytes", Info.Visual.Bytes); Number("VisualJobs", Info.Visual.Jobs);
            Number("VisualEmptyTargets", Info.Visual.EmptyTargets);
            lua_pushnumber(L,Info.Visual.EffectiveDistance);lua_setfield(L,-2,"VisualEffectiveDistance");
            Number("VisualPublications", Info.Visual.Publications); Number("VisualRetirements", Info.Visual.Retirements);
            Number("VisualStaleResults", Info.Visual.Stale); Number("VisualFailures", Info.Visual.Failures);
            Number("AggregateSourcePreparationBytes", Info.PreparedBytes + Info.Visual.Bytes);
            Boolean("VisualCapacityLimited", Info.Visual.CapacityLimited);
            Boolean("VisualPreparationUnsupported", Info.Visual.PreparationUnsupported);
            Boolean("VisualConfigured", Info.Visual.Configured); Boolean("VisualAvailable", Info.Visual.Available);
            Boolean("VisualHierarchical",Info.Visual.Hierarchical);
            Boolean("VisualCollarUnavailable",Info.Visual.CollarUnavailable);
            Number("VisualCollarTargets",Info.Visual.CollarTargets);Number("VisualCollarReady",Info.Visual.CollarReady);
            Number("VisualProofTerminals",Info.Visual.ProofTerminals);Number("VisualProofBytes",Info.Visual.ProofBytes);
            Number("VisualCoveredTiles",Info.Visual.CoveredTiles);Number("VisualCoverageRoots",Info.Visual.CoverageRoots);Number("VisualCoveredRoots",Info.Visual.CoveredRoots);
        }
        lua_setreadonly(L, -1, true); return 1;
    }
}
