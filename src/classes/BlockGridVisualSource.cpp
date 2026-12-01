#include "gargantuan/classes/BlockGrid.hpp"
#include "BlockGridBinding.hpp"
#include "gargantuan/blockgrid/VisualSource.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/datatypes/Vector3.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/render/RenderSnapshot.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace gargantuan {
    namespace {
        using namespace blockgrid::binding;
        BlockGrid &Access(lua_State *L,Instance *Object,bool Mutate) {
            auto &Grid=ReadTarget(L,Object,Mutate);
            if(Mutate){
                const auto *Engine=ScriptEngine::Get(L);const auto &Security=GetCurrentScriptSecurityContext();
                const auto Issuer=std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Security.IssuingScript));
                if(!Engine||Engine->Mode!=RuntimeMode::Offline||!Issuer||!Issuer->IsCurrentExecution(Security.ExecutionGeneration)||
                    SpatialRegion::FindAttachedWorld(*Issuer)!=Engine->DataModel)
                    throw std::runtime_error("[BlockGrid:VisualSource] Current offline authoritative Script required");
            }
            return Grid;
        }
        std::string Text(lua_State *L,int Index,std::size_t Maximum){
            const auto Value=StringAt(L,Index);
            if(Value.size()>Maximum)throw std::length_error("[BlockGrid:VisualSource] Text exceeds bound");
            return std::string(Value);
        }
        std::string FieldText(lua_State *L,int Table,const char *Name,std::size_t Maximum,bool Optional=false){
            lua_rawgetfield(L,Table,Name);auto Value=Optional&&lua_isnil(L,-1)?std::string{}:Text(L,-1,Maximum);lua_pop(L,1);return Value;
        }
        void Fields(lua_State *L,int Table,std::initializer_list<std::string_view> Allowed){
            if(!lua_istable(L,Table))throw std::invalid_argument("[BlockGrid:VisualSource] Table required");
            lua_pushnil(L);std::size_t Count{};
            while(lua_next(L,Table)){
                if(++Count>Allowed.size()||lua_type(L,-2)!=LUA_TSTRING||std::ranges::find(Allowed,StringAt(L,-2))==Allowed.end())
                    throw std::invalid_argument("[BlockGrid:VisualSource] Unknown field");
                lua_pop(L,1);
            }
        }
        SpatialResidencyAudience Issuer(){const auto &S=GetCurrentScriptSecurityContext();return {S.IssuingScript,S.ExecutionGeneration};}
        BlockGridVisualSourceCommand Command(BlockGrid &Grid,BlockGridVisualSourceCommand::Operation Action){
            BlockGridVisualSourceCommand Out;Out.Object=Grid.GetObjectId();Out.ExpectedScope=Grid.GetReplicationScopeId();Out.Action=Action;return Out;
        }
        MutationResult Apply(BlockGridVisualSourceCommand Value){return MutationGateway{}.Apply(std::move(Value));}
        void Require(MutationResult Result){if(!Result.Succeeded())throw std::runtime_error(Result.Message);}
        glm::vec3 Vector(lua_State *L,int Table,const char *Name){lua_rawgetfield(L,Table,Name);const auto V=CheckStackValue<glm::vec3>(L,-1);lua_pop(L,1);return V;}
    }
    int BlockGrid::ConfigureVisualSource(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);Fields(L,2,{"Kind","Version","Seed","Configuration","SourceGrid","MinY","MaxExclusiveY"});
        auto Configuration=std::make_shared<blockgrid::VisualSourceConfiguration>();
        Configuration->Kind=FieldText(L,2,"Kind",16);Configuration->Version=FieldText(L,2,"Version",64);
        Configuration->Seed=FieldText(L,2,"Seed",128,true);Configuration->Configuration=FieldText(L,2,"Configuration",4096,true);
        lua_rawgetfield(L,2,"MinY");lua_rawgetfield(L,2,"MaxExclusiveY");
        if(!lua_isnil(L,-1)||!lua_isnil(L,-2)){
            if(lua_type(L,-1)!=LUA_TNUMBER||lua_type(L,-2)!=LUA_TNUMBER)throw std::invalid_argument("[BlockGrid:VisualSource] Both vertical bounds are required");
            const auto Min=lua_tonumber(L,-2),Max=lua_tonumber(L,-1);
            if(!std::isfinite(Min)||!std::isfinite(Max)||std::trunc(Min)!=Min||std::trunc(Max)!=Max||Min<-blockgrid::CoordinateLimit||Max>blockgrid::CoordinateLimit||Min>=Max)throw std::invalid_argument("[BlockGrid:VisualSource] Invalid vertical bounds");
            Configuration->VerticalBounds=std::array<std::int32_t,2>{std::int32_t(Min),std::int32_t(Max)};
        }lua_pop(L,2);
        auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::Configure);
        lua_rawgetfield(L,2,"SourceGrid");if(!lua_isnil(L,-1)){const auto Source=std::dynamic_pointer_cast<BlockGrid>(CheckStackValue<std::shared_ptr<Instance>>(L,-1));if(!Source)throw std::invalid_argument("[BlockGrid:VisualSource] SourceGrid must be a BlockGrid");Value.SourceGrid=Source->GetObjectId();}lua_pop(L,1);
        Value.Configuration=std::move(Configuration);Require(Apply(std::move(Value)));return 0;
    }
    int BlockGrid::TakeVisualRequest(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);
        if(!Grid.LogicalVisualSource){lua_pushnil(L);return 1;}
        const auto Request=Grid.LogicalVisualSource->Take(Issuer(),blockgrid::VisualSource::Clock::now());
        if(!Request){lua_pushnil(L);return 1;}
        lua_createtable(L,0,10);
        const auto SetText=[&](const char *Name,std::string_view V){PushText(L,V);lua_setfield(L,-2,Name);};
        const auto SetNumber=[&](const char *Name,double V){lua_pushnumber(L,V);lua_setfield(L,-2,Name);};
        SetText("Token",Request->Token);SetText("Version",Request->Configuration.Version);SetText("Seed",Request->Configuration.Seed);SetText("Configuration",Request->Configuration.Configuration);
        const auto Min=glm::vec3(Request->Key.Minimum(1));
        StackValue<glm::vec3>::Push(L,Min);lua_setfield(L,-2,"Min");
        StackValue<glm::vec3>::Push(L,Min+glm::vec3(Request->Key.Span()));lua_setfield(L,-2,"MaxExclusive");
        SetNumber("Level",Request->Key.Level);SetNumber("Stride",Request->Key.Stride());SetNumber("Batch",Request->Batch);
        lua_setreadonly(L,-1,true);return 1;
    }
    int BlockGrid::CompleteVisualRequest(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);Fields(L,3,{"Features","Bindings","More"});
        auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Text(L,2,80);
        lua_rawgetfield(L,3,"More");
        if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))throw std::invalid_argument("[BlockGrid:VisualSource] More must be boolean");
        Result->More=lua_toboolean(L,-1);lua_pop(L,1);
        lua_rawgetfield(L,3,"Features");const auto Table=lua_gettop(L);
        if(!lua_istable(L,Table))throw std::invalid_argument("[BlockGrid:VisualSource] Features array required");
        const auto Count=lua_objlen(L,Table);if(Count>blockgrid::VisualSource::MaximumFeatures)throw std::length_error("[BlockGrid:VisualSource] Too many features");
        Result->Features.reserve(Count);std::set<std::uint16_t> Definitions;
        for(unsigned I=1;I<=Count;++I){
            lua_rawgeti(L,Table,I);const auto F=lua_gettop(L);Fields(L,F,{"Min","MaxExclusive","Definition","Orientation","Clear"});
            blockgrid::VisualFeature Feature;Feature.Minimum=Vector(L,F,"Min");Feature.Maximum=Vector(L,F,"MaxExclusive");
            lua_rawgetfield(L,F,"Clear");const bool Clear=lua_toboolean(L,-1);if(!lua_isnil(L,-1)&&!lua_isboolean(L,-1))throw std::invalid_argument("[BlockGrid:VisualSource] Clear must be boolean");lua_pop(L,1);
            lua_rawgetfield(L,F,"Definition");lua_rawgetfield(L,F,"Orientation");
            if(Clear){if(!lua_isnil(L,-1)||!lua_isnil(L,-2))throw std::invalid_argument("[BlockGrid:VisualSource] Clear cannot bind a block");}
            else{Feature.Value=ReadBlock(L,Grid.GetField(),lua_gettop(L)-1,lua_gettop(L));Definitions.insert(Feature.Value.Definition);}
            lua_pop(L,2);Result->Features.push_back(Feature);lua_pop(L,1);
        }
        // Dense arrays only; holes/extraneous keys cannot be silently omitted.
        lua_pushnil(L);std::size_t Actual{};while(lua_next(L,Table)){if(lua_type(L,-2)!=LUA_TNUMBER||lua_tonumber(L,-2)<1||lua_tonumber(L,-2)>Count||std::trunc(lua_tonumber(L,-2))!=lua_tonumber(L,-2))throw std::invalid_argument("[BlockGrid:VisualSource] Invalid feature array");++Actual;lua_pop(L,1);}if(Actual!=Count)throw std::invalid_argument("[BlockGrid:VisualSource] Sparse feature array");
        lua_pop(L,1);lua_rawgetfield(L,3,"Bindings");const auto Bindings=lua_gettop(L);
        if(!lua_istable(L,Bindings))throw std::invalid_argument("[BlockGrid:VisualSource] Definition digest bindings required");
        lua_pushnil(L);while(lua_next(L,Bindings)){
            const auto Id=Grid.GetField().GetDefinitionId(Text(L,-2,64));
            if(!Definitions.erase(Id)||Text(L,-1,64)!=blockgrid::DefinitionDigest(Grid.GetField().GetDefinition(Id)))throw std::invalid_argument("[BlockGrid:VisualSource] Definition pin mismatch");lua_pop(L,1);
        }
        if(!Definitions.empty())throw std::invalid_argument("[BlockGrid:VisualSource] Missing definition pins");lua_pop(L,1);
        auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::Complete);Value.Result=std::move(Result);const auto Applied=Apply(std::move(Value));
        lua_pushboolean(L,Applied.Succeeded());if(Applied.Succeeded())lua_pushnil(L);else PushText(L,Applied.Message);return 2;
    }
    int BlockGrid::FailVisualRequest(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=Text(L,2,80);Result->Failed=true;
        auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::Complete);Value.Result=std::move(Result);lua_pushboolean(L,Apply(std::move(Value)).Succeeded());return 1;
    }
    int BlockGrid::InvalidateVisualSource(lua_State *L,Instance *Object){auto &Grid=Access(L,Object,true);Require(Apply(Command(Grid,BlockGridVisualSourceCommand::Operation::Invalidate)));return 0;}
    int BlockGrid::InvalidateVisualRegion(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::InvalidateRegion);
        const auto Min=ReadCell(L,2),Max=ReadCell(L,3,true);Value.Minimum={Min.X,Min.Y,Min.Z};Value.Maximum={Max.X,Max.Y,Max.Z};Require(Apply(std::move(Value)));return 0;
    }
    int BlockGrid::RegisterVisualResident(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);const auto Resident=std::dynamic_pointer_cast<BlockGrid>(CheckStackValue<std::shared_ptr<Instance>>(L,2));
        if(!Resident)throw std::invalid_argument("[BlockGrid:VisualSource] A BlockGrid resident is required");
        const auto Min=ReadCell(L,3),Max=ReadCell(L,4,true);auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::RegisterResident);
        Value.Resident=Resident->GetObjectId();Value.Minimum={Min.X,Min.Y,Min.Z};Value.Maximum={Max.X,Max.Y,Max.Z};Require(Apply(std::move(Value)));return 0;
    }
    int BlockGrid::UnregisterVisualResident(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,true);const auto Resident=std::dynamic_pointer_cast<BlockGrid>(CheckStackValue<std::shared_ptr<Instance>>(L,2));if(!Resident)throw std::invalid_argument("[BlockGrid:VisualSource] A BlockGrid resident is required");auto Value=Command(Grid,BlockGridVisualSourceCommand::Operation::UnregisterResident);Value.Resident=Resident->GetObjectId();const auto Min=ReadCell(L,3),Max=ReadCell(L,4,true);Value.Minimum={Min.X,Min.Y,Min.Z};Value.Maximum={Max.X,Max.Y,Max.Z};Require(Apply(std::move(Value)));return 0;
    }
    int BlockGrid::GetVisualSourceInfo(lua_State *L,Instance *Object){
        auto &Grid=Access(L,Object,false);const auto I=Grid.InspectVisualSource();lua_createtable(L,0,10);
        lua_pushboolean(L,Grid.LogicalVisualSource!=nullptr);lua_setfield(L,-2,"Configured");
        const auto Number=[&](const char *N,double V){lua_pushnumber(L,V);lua_setfield(L,-2,N);};
        Number("Requested",I.Requested);Number("Generating",I.Generating);Number("Preparing",I.Preparing);Number("PreparationBytes",I.PreparationBytes);Number("GlobalPreparationJobs",I.GlobalPreparationJobs);Number("Ready",I.Ready);Number("Failed",I.Failed);Number("Bytes",I.Bytes);Number("Visible",I.Visible);Number("Revision",I.Revision);
        Number("GlobalPreparationBytes",I.GlobalPreparationBytes);
        Number("VariantPending",I.VariantPending);Number("VariantPreparing",I.VariantPreparing);Number("VariantReady",I.VariantReady);Number("VariantBytes",I.VariantBytes);Number("ExactFeatures",I.ExactFeatures);Number("DisplayFeatures",I.DisplayFeatures);
        Number("RequiredTiles",I.RequiredTiles);Number("RequiredReady",I.RequiredReady);Number("RequiredPending",I.RequiredPending);Number("OptionalTiles",I.OptionalTiles);
        Number("AuthoredRawFeatures",I.AuthoredRawFeatures);Number("AuthoredExactFeatures",I.AuthoredExactFeatures);
        PushText(L,I.LastFailure);lua_setfield(L,-2,"LastFailure");
        lua_pushboolean(L,I.CapacityLimited);lua_setfield(L,-2,"CapacityLimited");lua_setreadonly(L,-1,true);return 1;
    }
    std::string BlockGrid::ApplyVisualSourceCommand(const BlockGridVisualSourceCommand &Value){
        AssertAuthoritativeMutation("[BlockGrid:VisualSource]");
        using Operation=BlockGridVisualSourceCommand::Operation;
        if(Value.Action==Operation::Configure){
            if(!Value.Configuration||Cells.GetOccupiedCount()||Collides||Queryable||DynamicAssembly)return "An empty nonphysical static template is required";
            if(!EnsureAssetBindings())return "Pinned assets are unavailable";
            std::size_t Sources{};const auto World=WorldRoot::GetEffectiveWorld(*this);if(!World)return "World unavailable";
            World->ForEachBlockGrid([&](const BlockGrid &G){if(&G!=this&&G.LogicalVisualSource)++Sources;});
            if(Sources>=4)return "World logical source limit";
            auto Source=std::make_shared<blockgrid::VisualSource>(*Value.Configuration);
            std::shared_ptr<BlockGrid> Authored;
            if(Value.Configuration->Kind=="Authored"){
                Authored=std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(Value.SourceGrid));
                if(!Authored||Authored.get()==this||Authored->GetDestroyed()||Authored->GetDataModel()!=GetDataModel()||Authored->IsDynamicAssembly()||Authored->HasVisualSource())return "Authored SourceGrid is unavailable";
                if(Authored->Size!=Size||Authored->Transform.Position!=Transform.Position||Authored->Transform.Rotation!=Transform.Rotation)return "Authored SourceGrid chart must match the template";
                if(!Authored->EnsureAssetBindings())return "Authored source assets are unavailable";
                Source->SetAuthored(std::make_shared<const blockgrid::Field>(Authored->Cells));
            }else if(Value.SourceGrid.IsValid())return "Procedural sources cannot bind SourceGrid";
            const auto Weak=std::weak_ptr<WorldRoot>(World);
            Source->SetQueue([Weak](std::function<void()> Work){const auto Owner=Weak.lock();return Owner&&Owner->QueueSourceVisualWork(std::move(Work));});
            const auto Realm=std::weak_ptr<DataModel>(GetDataModel());
            Source->SetIssuerCheck([Realm](SpatialResidencyAudience Audience){
                const auto Owner=Realm.lock();const auto Script=std::dynamic_pointer_cast<gargantuan::Script>(ObjectRegistry::Get().Lookup(Audience.Owner));
                return Owner&&Script&&Script->IsCurrentExecution(Audience.Epoch)&&SpatialRegion::FindAttachedWorld(*Script)==Owner;
            });
            LogicalVisualSource=std::move(Source);AuthoredVisualGrid=Authored;
            AuthoredVisualStamp=Authored?std::array<std::uint64_t,3>{Authored->Cells.GetRevision(),Authored->GetAssetPublicationRevision(),Authored->GetConfigurationRevision()}:std::array<std::uint64_t,3>{};
            VisualResidents.clear();VisualSourceContext={};World->NoteLogicalVisualSource();return {};
        }
        if(!LogicalVisualSource)return "Visual source is unavailable";
        if(Value.Action==Operation::Complete){
            if(!EnsureAssetBindings())return "Pinned assets are unavailable";
            const auto World=WorldRoot::GetEffectiveWorld(*this);
            if(!World)return "World unavailable";
            const std::array<std::uint64_t,5> Current{World->GetSpatialActivation(),GetDomainMembershipRevision(),GetConfigurationRevision(),GetAssetPublicationRevision(),Cells.GetPublicRevision()};
            if(Current!=VisualSourceContext){LogicalVisualSource->Invalidate();VisualSourceContext={};return "Stale";}
            return LogicalVisualSource->Complete(Value.Result,Issuer(),Cells,blockgrid::VisualSource::Clock::now());
        }
        if(Value.Action==Operation::Invalidate){LogicalVisualSource->Invalidate();return {};}
        if(Value.Action==Operation::InvalidateRegion){
            for(unsigned Axis=0;Axis<3;++Axis)if(Value.Minimum[Axis]>=Value.Maximum[Axis]||Value.Minimum[Axis]<-blockgrid::CoordinateLimit||Value.Maximum[Axis]>blockgrid::CoordinateLimit)return "Invalid regional invalidation bounds";
            LogicalVisualSource->InvalidateRegion({{Value.Minimum.x,Value.Minimum.y,Value.Minimum.z},{Value.Maximum.x,Value.Maximum.y,Value.Maximum.z}});return {};
        }
        const VisualResidentKey RegionKey{Value.Resident,{Value.Minimum.x,Value.Minimum.y,Value.Minimum.z,Value.Maximum.x,Value.Maximum.y,Value.Maximum.z}};
        if(Value.Action==Operation::UnregisterResident){VisualResidents.erase(RegionKey);return {};}
        const auto Resident=std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(Value.Resident));
        const auto World=WorldRoot::GetEffectiveWorld(*this);
        if(!World||!Resident||Resident.get()==this||Resident->GetDestroyed()||!Resident->GetVisible()||
            Resident->GetDataModel()!=GetDataModel()||WorldRoot::GetEffectiveWorld(*Resident)!=World||Resident->IsDynamicAssembly())return "Resident owner is unavailable";
        if(Resident->Size!=Size||Resident->Transform.Position!=Transform.Position||Resident->Transform.Rotation!=Transform.Rotation)return "Resident cell chart must match the logical source";
        std::erase_if(VisualResidents,[](const auto &P){const auto Grid=P.second.Grid.lock();return !Grid||Grid->GetDestroyed()||Grid->GetDomainMembershipRevision()!=P.second.Membership||Grid->GetConfigurationRevision()!=P.second.Configuration;});
        if(VisualResidents.size()>=128&&!VisualResidents.contains(RegionKey))return "Resident association limit";
        const blockgrid::Region Bounds{{Value.Minimum.x,Value.Minimum.y,Value.Minimum.z},{Value.Maximum.x,Value.Maximum.y,Value.Maximum.z}};
        for(unsigned Axis=0;Axis<3;++Axis)if(Value.Minimum[Axis]>=Value.Maximum[Axis]||
            Value.Minimum[Axis]<-blockgrid::CoordinateLimit||Value.Maximum[Axis]>blockgrid::CoordinateLimit)return "Invalid resident bounds";
        // The authoritative creator registers an exact region only after its
        // existing readiness guard succeeds. A shared grid's global Ready flag
        // cannot certify or deny one region while unrelated pages are cooking.
        // This association suppresses visuals only; it grants no readiness.
        VisualResidents.insert_or_assign(RegionKey,VisualResident{Resident,Bounds,Resident->GetDomainMembershipRevision(),Resident->GetConfigurationRevision()});return {};
    }
    void BlockGrid::UpdateVisualSourceDemand(const RenderCameraInput &Camera,std::uint32_t Width,std::uint32_t Height)const {
        if(!LogicalVisualSource)return;
        if(const auto Authored=AuthoredVisualGrid.lock();Authored&&!Authored->GetDestroyed()){
            if(!Authored->EnsureAssetBindings()||Authored->Cells.GetSnapshotBytes()>blockgrid::VisualSource::MaximumBytes/2||Authored->Size!=Size||Authored->Transform.Position!=Transform.Position||Authored->Transform.Rotation!=Transform.Rotation){LogicalVisualSource->SetDemand(nullptr,VisualContextSequence,blockgrid::VisualSource::Clock::now());return;}
            const std::array<std::uint64_t,3> Stamp{Authored->Cells.GetRevision(),Authored->GetAssetPublicationRevision(),Authored->GetConfigurationRevision()};
            if(Stamp!=AuthoredVisualStamp){LogicalVisualSource->SetAuthored(std::make_shared<const blockgrid::Field>(Authored->Cells));AuthoredVisualStamp=Stamp;}
        }
        const auto World=WorldRoot::GetEffectiveWorld(*this);
        const auto Policy=World?World->GetVisualPolicy():nullptr;
        const auto Now=blockgrid::VisualSource::Clock::now();
        LogicalVisualSource->SetPaused(World&&World->HasPendingPhysicalSourceWork());
        if(!World||!Policy||!Policy->Enabled||!Policy->BlockGridLod||!GetVisible()||!EnsureAssetBindings()){
            LogicalVisualSource->SetDemand(nullptr,VisualContextSequence,Now);return;
        }
        const std::array<std::uint64_t,5> Context{World->GetSpatialActivation(),GetDomainMembershipRevision(),GetConfigurationRevision(),GetAssetPublicationRevision(),Cells.GetPublicRevision()};
        if(Context!=VisualSourceContext){
            // A template can move between native WorldRoots without being
            // reconfigured. Its new context must use that owner's existing
            // queue, not a closure into an unrelated retired world runtime.
            const auto Weak=std::weak_ptr<WorldRoot>(World);
            LogicalVisualSource->SetQueue([Weak](std::function<void()> Work){const auto Owner=Weak.lock();return Owner&&Owner->QueueSourceVisualWork(std::move(Work));});
            const auto Realm=std::weak_ptr<DataModel>(GetDataModel());
            LogicalVisualSource->SetIssuerCheck([Realm](SpatialResidencyAudience Audience){
                const auto Owner=Realm.lock();const auto Script=std::dynamic_pointer_cast<gargantuan::Script>(ObjectRegistry::Get().Lookup(Audience.Owner));
                return Owner&&Script&&Script->IsCurrentExecution(Audience.Epoch)&&SpatialRegion::FindAttachedWorld(*Script)==Owner;
            });
            VisualSourceContext=Context;if(++VisualContextSequence==0)throw std::overflow_error("[BlockGrid:VisualSource] Context exhausted");
        }
        const auto Local=glm::transpose(Transform.Rotation)*(Camera.Position-Transform.Position)/Size;
        const auto Distance=std::min(Policy->MaximumDistance,double(Camera.FarPlane))/Size;
        const auto Plan=blockgrid::BuildVisualSourcePlan(glm::dvec3(Local),std::clamp(Distance,32.0,4096.0),LogicalVisualSource->GetConfiguration().VerticalBounds);
        LogicalVisualSource->SetDemand(Plan?&*Plan:nullptr,VisualContextSequence,Now,
            Plan?std::optional<std::span<const VisualTileKey>>(Plan->RequiredLeaves):std::nullopt);
        if(Plan){
            const auto Residents=CaptureVisualResidents();
            LogicalVisualSource->UpdateVariants(GetVisualDefinitions(),blockgrid::VisualVariantView{glm::dvec3(Local),
                glm::dvec3(glm::transpose(Transform.Rotation)*Camera.LookDirection),glm::dvec3(glm::transpose(Transform.Rotation)*Camera.UpDirection),Camera.VerticalFieldOfView,Width,Height},Policy->BlockGridLodErrorPixels,Residents);
        }
    }
    std::vector<std::shared_ptr<const blockgrid::VisualSourceTile>> BlockGrid::CaptureVisualSource()const {
        if(const auto Authored=AuthoredVisualGrid.lock();Authored&&!Authored->GetDestroyed())if(std::array<std::uint64_t,3>{Authored->Cells.GetRevision(),Authored->GetAssetPublicationRevision(),Authored->GetConfigurationRevision()}!=AuthoredVisualStamp||Authored->Size!=Size||Authored->Transform.Position!=Transform.Position||Authored->Transform.Rotation!=Transform.Rotation)return {};
        const auto World=WorldRoot::GetEffectiveWorld(*this);
        if(!World||std::array<std::uint64_t,5>{World->GetSpatialActivation(),GetDomainMembershipRevision(),GetConfigurationRevision(),GetAssetPublicationRevision(),Cells.GetPublicRevision()}!=VisualSourceContext)return {};
        return LogicalVisualSource?LogicalVisualSource->Capture():std::vector<std::shared_ptr<const blockgrid::VisualSourceTile>>{};
    }
    std::vector<blockgrid::Region> BlockGrid::CaptureVisualResidents()const {
        std::vector<blockgrid::Region> Out;const auto World=WorldRoot::GetEffectiveWorld(*this);
        for(const auto &[Id,R]:VisualResidents)if(const auto Grid=R.Grid.lock();Grid&&!Grid->GetDestroyed()&&Grid->GetVisible()&&!Grid->IsDynamicAssembly()&&
            Grid->GetDomainMembershipRevision()==R.Membership&&Grid->GetConfigurationRevision()==R.Configuration&&
            Grid->GetDataModel()==GetDataModel()&&WorldRoot::GetEffectiveWorld(*Grid)==World)Out.push_back(R.Bounds);
        return Out;
    }
    blockgrid::VisualSourceInfo BlockGrid::InspectVisualSource()const{return LogicalVisualSource?LogicalVisualSource->GetInfo():blockgrid::VisualSourceInfo{};}
    const blockgrid::Field &BlockGrid::GetVisualDefinitions()const{
        if(LogicalVisualSource)if(const auto Authored=LogicalVisualSource->GetAuthored())return *Authored;
        return Cells;
    }
    bool BlockGrid::OwnsVisualSourceTile(VisualTileKey Key,std::uint64_t Identity)const{return LogicalVisualSource&&LogicalVisualSource->Owns(Key,Identity);}
    std::vector<VisualTileKey> BlockGrid::CaptureVisualSourceDemand()const{return LogicalVisualSource?LogicalVisualSource->CaptureDemand():std::vector<VisualTileKey>{};}
}
