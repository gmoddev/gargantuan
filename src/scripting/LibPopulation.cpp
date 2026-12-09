#include "gargantuan/population/PopulationBindings.hpp"
#include "gargantuan/population/PopulationRuntime.hpp"
#include "gargantuan/population/GameplayZones.hpp"
#include "gargantuan/population/Embodiment.hpp"
#include "gargantuan/population/Navigation.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/Userdata.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace gargantuan::population {
	struct BoundPopulation {
		PopulationRuntime Runtime;
		GameplayZones Zones;
		EmbodimentManager Embodiments;
		std::unique_ptr<NavigationManager> Navigation;
		std::map<std::string, ActivityDelivery> Deliveries;
		ScriptSecurityContext Owner;
		std::uint64_t Scope = 0;
		std::uint64_t DurableWorld = 0;
		bool Processing = false;
		bool ProcessingEmbodiments = false;
		bool EmbodimentsComplete = false;
		std::uint64_t EmbodimentCursorGeneration = 0;
		std::uint64_t EmbodimentCursorEpoch = 0;
		std::uint32_t RemainingBodies = 0;
		std::uint64_t RemainingBodyNanoseconds = 0;
		std::uint32_t RemainingEvents = 0;
		std::uint32_t RemainingVisits = 0;
		std::uint64_t RemainingNanoseconds = 0;
		explicit BoundPopulation(Configuration Config, std::uint64_t Scope, ScriptSecurityContext Context,
			std::shared_ptr<DataModel> Model)
			: Runtime(Config, Scope), Embodiments(Runtime, std::move(Model)), Owner(std::move(Context)), Scope(Scope) {}
	};
	struct BindingState {
		std::shared_ptr<NavigationExecutor> NavigationWorkers;
		std::uint32_t NavigationCursor=0;
		std::vector<std::shared_ptr<BoundPopulation>> Populations;
		std::uint32_t ReservedRecords = 0;
		std::uint32_t RemainingEvents = 0;
		std::uint32_t RemainingVisits = 0;
		std::uint64_t RemainingNanoseconds = 0;
		std::uint32_t RemainingBodies = 0;
		std::uint64_t RemainingBodyNanoseconds = 0;
	};
}

namespace gargantuan {
	G_USERDATA_DECL(PopulationUserdata, std::weak_ptr<population::BoundPopulation> Value;);
	namespace {
		using namespace population;
		constexpr std::uint32_t MaximumRuntimeRecords = 100'000;
		constexpr std::size_t MaximumRuntimePopulations = 4;
		std::atomic<std::uint64_t> NextScope{1};
		using PopulationClock = std::chrono::steady_clock;
		void Charge(ScriptEngine &Engine, BoundPopulation &State, PopulationClock::time_point Started) {
			const auto Elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(PopulationClock::now()-Started).count());
			if (Engine.Populations) Engine.Populations->RemainingNanoseconds-=std::min(Elapsed,Engine.Populations->RemainingNanoseconds);
			State.RemainingNanoseconds-=std::min(Elapsed,State.RemainingNanoseconds);
		}

		[[noreturn]] void Invalid(const char *Message) { throw std::invalid_argument(Message); }
		std::string Hex(std::uint64_t Value, std::size_t Width = 16) {
			char Buffer[16];
			const auto Result = std::to_chars(Buffer, Buffer + 16, Value, 16);
			std::string Text(Buffer, Result.ptr);
			return std::string(Width - Text.size(), '0') + Text;
		}
		std::string_view String(lua_State *L, int Index, std::size_t Maximum = 128) {
			if (lua_type(L, Index) != LUA_TSTRING) Invalid("[AI:Value] Expected string");
			std::size_t Size = 0;
			const auto *Data = lua_tolstring(L, Index, &Size);
			if (Size > Maximum) Invalid("[AI:Value] String limit exceeded");
			return {Data, Size};
		}
		std::uint64_t ParseHex(std::string_view Text, std::size_t Width = 16) {
			if (!std::all_of(Text.begin(),Text.end(),[](char Value) { return (Value>='0' && Value<='9') || (Value>='a' && Value<='f'); }))
				Invalid("[AI:Identity] Canonical lowercase hexadecimal required");
			std::uint64_t Value = 0;
			const auto Parsed = std::from_chars(Text.data(), Text.data() + Text.size(), Value, 16);
			if (Text.size() != Width || Parsed.ec != std::errc{} || Parsed.ptr != Text.data() + Text.size())
				Invalid("[AI:Identity] Expected exact-width hexadecimal identity");
			return Value;
		}
		std::uint64_t Id(lua_State *L, int Index) { return ParseHex(String(L, Index, 16)); }
		std::uint32_t Count(lua_State *L, int Index, std::uint32_t Maximum) {
			const auto Value = luaL_checknumber(L, Index);
			if (!std::isfinite(Value) || Value < 0 || Value > Maximum || std::trunc(Value) != Value)
				Invalid("[AI:Value] Integer outside admitted range");
			return static_cast<std::uint32_t>(Value);
		}
		void PushString(lua_State *L, std::string_view Text) { lua_pushlstring(L, Text.data(), Text.size()); }
		void Field(lua_State *L, const char *Key, std::string_view Value) { PushString(L, Value); lua_setfield(L, -2, Key); }
		void Number(lua_State *L, const char *Key, double Value) { lua_pushnumber(L, Value); lua_setfield(L, -2, Key); }
		void Boolean(lua_State *L, const char *Key, bool Value) { lua_pushboolean(L, Value); lua_setfield(L, -2, Key); }
		void PushStatus(lua_State *L, Status Code) { PushString(L, StatusName(Code)); }
		std::string HandleText(PopulationHandle Value) { return Hex(Value.Scope) + ":" + Hex(Value.Slot, 8) + ":" + Hex(Value.Generation, 8); }
		PopulationHandle Handle(lua_State *L, int Index) {
			const auto Text = String(L, Index, 34);
			if (Text.size() != 34 || Text[16] != ':' || Text[25] != ':') Invalid("[AI:Identity] Invalid population handle");
			return {ParseHex(Text.substr(0,16)), static_cast<std::uint32_t>(ParseHex(Text.substr(17,8),8)),
				static_cast<std::uint32_t>(ParseHex(Text.substr(26,8),8))};
		}
		ScriptEngine &Access(lua_State *L) {
			const auto &Context = GetCurrentScriptSecurityContext();
			auto *Engine = ScriptEngine::Get(L);
			if (!Engine || Engine->IsStopping() || Engine->Mode == RuntimeMode::NetworkClient ||
				GetCurrentExecutionDomain() != ExecutionDomain::Main || Context.Domain != ScriptExecutionDomain::Server ||
				!Context.HasCapability(ScriptCapability::MutateDataModel) || !Context.HasCapability(ScriptCapability::ReadDataModel))
				throw std::runtime_error("[AI:Authority] Live Main server gameplay context required");
			return *Engine;
		}
		std::shared_ptr<BoundPopulation> Bound(lua_State *L, PopulationUserdata *Value, bool AllowStopped=false) {
			auto &Engine = Access(L);
			auto Result = Value->Value.lock();
			if (!Result || !Engine.Populations || std::find(Engine.Populations->Populations.begin(),
				Engine.Populations->Populations.end(), Result) == Engine.Populations->Populations.end())
				throw std::runtime_error("[AI:Lifecycle] Population belongs to a retired runtime");
			if (Result->Owner.IssuingScript.Slot) {
				const auto Script=std::dynamic_pointer_cast<gargantuan::Script>(ObjectRegistry::Get().Lookup(Result->Owner.IssuingScript));
				if (!Script || !Script->IsCurrentExecution(Result->Owner.ExecutionGeneration)) {
					if(Result->Navigation) Result->Navigation->Shutdown();
					Result->Embodiments.Shutdown(); Result->Runtime.Shutdown(); Result->Deliveries.clear();
					throw std::runtime_error("[AI:Lifecycle] Owning Script execution retired");
				}
			}
			if (!AllowStopped && Result->Runtime.GetDiagnostics().Stopped)
				throw std::runtime_error("[AI:Lifecycle] Population is closed");
			return Result;
		}
		const char *FidelityName(Fidelity Value) {
			switch (Value) { case Fidelity::Full: return "Full"; case Fidelity::Reduced: return "Reduced";
			case Fidelity::Abstract: return "Abstract"; default: return "Dormant"; }
		}
		Fidelity ReadFidelity(lua_State *L, int Index) {
			const auto Text = String(L, Index, 16);
			for (const auto Value : {Fidelity::Full,Fidelity::Reduced,Fidelity::Abstract,Fidelity::Dormant})
				if (Text == FidelityName(Value)) return Value;
			Invalid("[AI:Value] Unknown fidelity");
		}
		LogicalPosition Position(lua_State *L, int Index) {
			luaL_checktype(L, Index, LUA_TTABLE);
			LogicalPosition Result;
			for (auto [Key, Destination] : {std::pair{"X", &Result.X}, {"Y", &Result.Y}, {"Z", &Result.Z}}) {
				lua_rawgetfield(L, Index, Key); *Destination = luaL_checknumber(L, -1); lua_pop(L,1);
			}
			if (!GameplayZones::IsValid(Result)) Invalid("[AI:Location] Finite logical coordinates required");
			return Result;
		}
		RecordValue ReadRecord(lua_State *L, int Index, RecordValue Value = {}) {
			luaL_checktype(L, Index, LUA_TTABLE);
			Index = lua_absindex(L, Index);
			for (auto [Key, Destination] : {std::pair{"Template", &Value.Template}, {"Group", &Value.Group}}) {
				lua_rawgetfield(L, Index, Key); if (!lua_isnil(L,-1)) *Destination = Id(L,-1); lua_pop(L,1);
			}
			lua_rawgetfield(L,Index,"Partition"); if (!lua_isnil(L,-1)) Value.Partition=Count(L,-1,63); lua_pop(L,1);
			lua_rawgetfield(L,Index,"SchemaVersion"); if (!lua_isnil(L,-1)) Value.SchemaVersion=Count(L,-1,65535); lua_pop(L,1);
			lua_rawgetfield(L,Index,"Fidelity"); if (!lua_isnil(L,-1)) Value.SimulationFidelity=ReadFidelity(L,-1); lua_pop(L,1);
			lua_rawgetfield(L,Index,"Position"); if (!lua_isnil(L,-1)) Value.Position=Position(L,lua_gettop(L)); lua_pop(L,1);
			return Value;
		}
		void PushPosition(lua_State *L, LogicalPosition Value) {
			lua_createtable(L,0,3); Number(L,"X",Value.X); Number(L,"Y",Value.Y); Number(L,"Z",Value.Z);
		}
		void PushIds(lua_State *L, const std::vector<std::uint64_t> &Ids) {
			lua_createtable(L,static_cast<int>(Ids.size()),0); int Index=0;
			for (auto Value : Ids) { PushString(L,Hex(Value)); lua_rawseti(L,-2,++Index); }
		}
		void PushRecord(lua_State *L, const IndividualRecord &Record, const GameplayZones &Zones) {
			lua_createtable(L,0,14);
			Field(L,"Handle",HandleText(Record.Handle)); Field(L,"World",Hex(Record.Individual.World));
			Field(L,"Individual",Hex(Record.Individual.Value)); Field(L,"Revision",Hex(Record.Revision));
			Field(L,"OwnershipEpoch",Hex(Record.OwnershipEpoch)); Field(L,"Template",Hex(Record.Value.Template));
			Field(L,"Group",Hex(Record.Value.Group)); Number(L,"Partition",Record.Value.Partition);
			Number(L,"SchemaVersion",Record.Value.SchemaVersion); Field(L,"Fidelity",FidelityName(Record.Value.SimulationFidelity));
			PushPosition(L,Record.Value.Position); lua_setfield(L,-2,"Position");
			Field(L,"ZoneRevision",Hex(Zones.GetRevision()));
			PushIds(L,Zones.GetIds(Zones.GetMembership(Record.Value.Position))); lua_setfield(L,-2,"Zones");
			if (Record.Value.Character.Slot) Field(L,"Character",Hex(Record.Value.Character.Slot,8)+":"+Hex(Record.Value.Character.Generation,8));
		}
		int Mutation(lua_State *L, const population::MutationResult &Result) {
			PushStatus(L,Result.Code);
			if (Result.Code != Status::Ok) return 1;
			PushString(L,HandleText(Result.Handle)); PushString(L,Hex(Result.Revision)); return 3;
		}
		void Forget(BoundPopulation &State, PopulationHandle Target, std::optional<std::uint8_t> Kind={}) {
			for (auto Iterator=State.Deliveries.begin(); Iterator!=State.Deliveries.end();)
				if (Iterator->second.Handle==Target && (!Kind || Iterator->second.Activity.Kind==*Kind)) Iterator=State.Deliveries.erase(Iterator);
				else ++Iterator;
		}
		int Create(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); const IndividualId Individual{Id(L,2),Id(L,3)};
			if (State->DurableWorld && State->DurableWorld!=Individual.World) {
				PushStatus(L,Status::InvalidArgument); return 1;
			}
			for (const auto &Other:Access(L).Populations->Populations)
				if (Other!=State && Other->DurableWorld==Individual.World && !Other->Runtime.GetDiagnostics().Stopped) {
					PushStatus(L,Status::DuplicateIdentity); return 1;
				}
			const auto Result=State->Runtime.Create(Individual,ReadRecord(L,4));
			if (Result.Code==Status::Ok) State->DurableWorld=Individual.World;
			return Mutation(L,Result);
		}
		int Get(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Record=State->Runtime.Get(Handle(L,2));
			if (!Record) { lua_pushnil(L); return 1; } PushRecord(L,*Record,State->Zones); return 1;
		}
		int UpdateRecord(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Target=Handle(L,2); const auto Revision=Id(L,3);
			auto Previous=State->Runtime.Get(Target); if (!Previous) { PushStatus(L,Status::StaleHandle); return 1; }
			const auto Value=ReadRecord(L,4,Previous->Value);
			if (Value.Position!=Previous->Value.Position && State->Embodiments.IsPhysicalAuthority(Target)) {
				PushString(L,"PhysicalAuthority"); return 1;
			}
			if (Value.Partition != Previous->Value.Partition) Invalid("[AI:Ownership] Use Transfer for partition changes");
			const auto Membership=State->Zones.GetMembership(Previous->Value.Position);
			const auto Result=State->Runtime.Update(Target,Revision,Value); const auto Returns=Mutation(L,Result);
			if (Result.Code!=Status::Ok) return Returns;
			auto Changes=State->Zones.Compare(Membership,Value.Position);
			PushIds(L,Changes.Entered); PushIds(L,Changes.Left); return Returns+2;
		}
		int Remove(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Target=Handle(L,2);
			const auto Result=State->Runtime.Remove(Target,Id(L,3));
			if (Result.Code==Status::Ok) { if(State->Navigation) State->Navigation->ForgetRemoved(Target); State->Embodiments.ForgetRemoved(Target); Forget(*State,Target); }
			return Mutation(L,Result);
		}
		int Transfer(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Target=Handle(L,2);
			const auto Previous=State->Runtime.Get(Target); const auto Revision=Id(L,3); const auto Destination=Count(L,4,63);
			const auto Result=State->Runtime.Transfer(Target,Revision,Destination);
			if (Result.Code==Status::Ok && Previous && Previous->Value.Partition!=Destination) Forget(*State,Target);
			return Mutation(L,Result);
		}
		int SetData(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); return Mutation(L,State->Runtime.SetGameData(Handle(L,2),Id(L,3),String(L,4,4096)));
		}
		int GetData(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); const auto Data=State->Runtime.GetGameData(Handle(L,2));
			if (Data) PushString(L,*Data); else lua_pushnil(L); return 1;
		}
		int Schedule(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Target=Handle(L,2); const auto Revision=Id(L,3);
			ActivitySpec Activity; Activity.Kind=static_cast<std::uint8_t>(Count(L,4,7));
			Activity.DueTime=luaL_checknumber(L,5); Activity.Payload=Id(L,6);
			Activity.Replaceable=lua_toboolean(L,7)!=0; Activity.Urgent=lua_toboolean(L,8)!=0;
			const auto Result=State->Runtime.Schedule(Target,Revision,Activity);
			if (Result.Code==Status::Ok && Activity.Replaceable) Forget(*State,Target,Activity.Kind);
			PushStatus(L,Result.Code); PushString(L,Hex(Result.ActivityId)); return 2;
		}
		int Cancel(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto Target=Handle(L,2); auto Kind=static_cast<std::uint8_t>(Count(L,3,7));
			const auto ExpectedId=Id(L,4); if (!ExpectedId) Invalid("[AI:Activity] Expected activity identity is required");
			const auto Result=State->Runtime.Cancel(Target,Kind,ExpectedId); if (Result==Status::Ok) Forget(*State,Target,Kind);
			PushStatus(L,Result); return 1;
		}
		int Complete(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); const auto Token=std::string(String(L,2)); const auto Outcome=String(L,3,16);
			Disposition Choice;
			if (Outcome=="Complete") Choice=Disposition::Complete; else if (Outcome=="Retry") Choice=Disposition::Retry;
			else if (Outcome=="Cancel") Choice=Disposition::Cancel; else Invalid("[AI:Activity] Unknown disposition");
			auto Found=State->Deliveries.find(Token); if (Found==State->Deliveries.end()) { PushStatus(L,Status::StaleDelivery); return 1; }
			const auto Result=State->Runtime.Complete(Found->second,Choice,luaL_optnumber(L,4,0));
			if (Result==Status::Ok || Result==Status::StaleDelivery) State->Deliveries.erase(Found);
			PushStatus(L,Result); return 1;
		}
		ServiceResult AcquireEvents(lua_State *L, BoundPopulation &State, int CountIndex, int TimeIndex) {
			if (State.Processing) Invalid("[AI:Policy] Nested acquisition during policy processing is forbidden");
			auto &Binding=*Access(L).Populations;
			ServiceBudget Budget;
			const auto ClaimCapacity=State.Runtime.GetConfiguration().MaximumDeliveries;
			Budget.MaximumEvents=std::min({Count(L,CountIndex,256),ClaimCapacity-static_cast<std::uint32_t>(State.Deliveries.size()),Binding.RemainingEvents,State.RemainingEvents});
			Budget.MaximumNanoseconds=std::min({static_cast<std::uint64_t>(Count(L,TimeIndex,2'000'000)),Binding.RemainingNanoseconds,State.RemainingNanoseconds});
			Budget.MaximumSelectionVisits=std::min(Binding.RemainingVisits,State.RemainingVisits);
			if (!Budget.MaximumEvents || !Budget.MaximumNanoseconds || !Budget.MaximumSelectionVisits)
				return {Status::Ok,{},0,true};
			auto Result=State.Runtime.Acquire(Budget);
			Binding.RemainingEvents-=static_cast<std::uint32_t>(Result.Events.size());
			State.RemainingEvents-=static_cast<std::uint32_t>(Result.Events.size());
			Binding.RemainingVisits-=std::min(Binding.RemainingVisits,Result.SelectionVisits);
			State.RemainingVisits-=std::min(State.RemainingVisits,Result.SelectionVisits);
			return Result;
		}
		void PushEvents(lua_State *L, BoundPopulation &State, const ServiceResult &Result) {
			// Retain the complete native batch before any Lua allocations. A failed Lua
			// projection remains discoverable through GetOutstanding for explicit disposition.
			try {
				for (const auto &Delivery:Result.Events) {
					const auto Token=HandleText(Delivery.Handle)+":"+Hex(Delivery.ActivityId)+":"+Hex(Delivery.Attempt);
					State.Deliveries.emplace(Token,Delivery);
				}
			} catch (...) {
				// Retry retains ActivityId. It does not replay any game policy side effects.
				for (const auto &Delivery:Result.Events) {
					(void)State.Runtime.Complete(Delivery,Disposition::Retry,Delivery.Activity.DueTime);
					Forget(State,Delivery.Handle,Delivery.Activity.Kind);
				}
				throw;
			}
			lua_createtable(L,static_cast<int>(Result.Events.size()),0); int Index=0;
			for (const auto &Delivery:Result.Events) {
				const auto Token=HandleText(Delivery.Handle)+":"+Hex(Delivery.ActivityId)+":"+Hex(Delivery.Attempt);
				lua_createtable(L,0,9); Field(L,"Token",Token); Field(L,"Handle",HandleText(Delivery.Handle));
				Field(L,"Revision",Hex(Delivery.RecordRevision)); Field(L,"ActivityId",Hex(Delivery.ActivityId));
				Field(L,"Payload",Hex(Delivery.Activity.Payload)); Number(L,"Kind",Delivery.Activity.Kind);
				Number(L,"DueTime",Delivery.Activity.DueTime); Number(L,"ServiceTime",Delivery.ServiceTime);
				Number(L,"Partition",Delivery.Partition); lua_rawseti(L,-2,++Index);
			}
		}
		int Acquire(lua_State *L, PopulationUserdata *Self) {
			const auto Started=PopulationClock::now();
			auto State=Bound(L,Self); auto Result=AcquireEvents(L,*State,2,3);
			PushStatus(L,Result.Code); PushEvents(L,*State,Result); Charge(Access(L),*State,Started); return 2;
		}
		int Process(lua_State *L, PopulationUserdata *Self) {
			const auto Started=PopulationClock::now();
			auto State=Bound(L,Self); luaL_checktype(L,2,LUA_TFUNCTION);
			if (State->Processing) Invalid("[AI:Policy] Reentrant policy processing is forbidden");
			auto Result=AcquireEvents(L,*State,3,4);
			if (Result.Code!=Status::Ok || Result.Events.empty()) { PushStatus(L,Result.Code); Charge(Access(L),*State,Started); return 1; }
			State->Processing=true;
			int Code;
			try {
				lua_pushvalue(L,2); PushEvents(L,*State,Result);
				auto Context=GetCurrentScriptSecurityContext(); Context.AllowsTaskSchedulerYield=false;
				ScriptSecurityScope Scope(Context); Code=CallGameplay(L,1,0);
			} catch (...) { State->Processing=false; throw; }
			State->Processing=false;
			Charge(Access(L),*State,Started);
			if (Code!=LUA_OK) {
				std::size_t Length=0; const auto *Message=lua_tolstring(L,-1,&Length);
				const std::string Detail=Message?std::string(Message,std::min<std::size_t>(Length,1024)):"Policy failed";
				lua_pop(L,1); Access(L).EmitRuntimeDiagnostic("Error","[AI:Policy] "+Detail);
				PushString(L,"PolicyError"); PushString(L,Detail); return 2;
			}
			PushStatus(L,Status::Ok); return 1;
		}
		int Query(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); luaL_checktype(L,2,LUA_TTABLE); QueryFilter Filter; QueryCursor Cursor;
			std::optional<std::uint64_t> Zone;
			lua_rawgetfield(L,2,"Partition"); if (!lua_isnil(L,-1)) Filter.Partition=Count(L,-1,63); lua_pop(L,1);
			lua_rawgetfield(L,2,"Group"); if (!lua_isnil(L,-1)) Filter.Group=Id(L,-1); lua_pop(L,1);
			lua_rawgetfield(L,2,"Fidelity"); if (!lua_isnil(L,-1)) Filter.SimulationFidelity=ReadFidelity(L,-1); lua_pop(L,1);
			lua_rawgetfield(L,2,"HasCharacter"); if (!lua_isnil(L,-1)) Filter.HasCharacter=lua_toboolean(L,-1)!=0; lua_pop(L,1);
			lua_rawgetfield(L,2,"Zone"); if (!lua_isnil(L,-1)) Zone=Id(L,-1); lua_pop(L,1);
			// Exact filter identity, not a collision-prone hash. '-' encodes absent.
			const auto FilterStamp=(Filter.Partition?Hex(*Filter.Partition,8):"-")+":"+
				(Filter.Group?Hex(*Filter.Group):"-")+":"+
				(Filter.SimulationFidelity?std::to_string(static_cast<unsigned>(*Filter.SimulationFidelity)):"-")+":"+
				(Filter.HasCharacter?(*Filter.HasCharacter?"1":"0"):"-")+":"+(Zone?Hex(*Zone):"-");
			if (!lua_isnoneornil(L,3)) {
				const auto Text=String(L,3,128);
				if (Text.size()<61 || Text[16]!=':' || Text[33]!=':' || Text[42]!=':' || Text[59]!=':') Invalid("[AI:Query] Invalid query cursor");
				if (Text.substr(60)!=FilterStamp) { PushStatus(L,Status::CursorStale); return 1; }
				Cursor={ParseHex(Text.substr(0,16)),ParseHex(Text.substr(17,16)),static_cast<std::uint32_t>(ParseHex(Text.substr(34,8),8))};
				Cursor.CapturedFilter=Filter;
				if (ParseHex(Text.substr(43,16))!=State->Zones.GetRevision()) { PushStatus(L,Status::CursorStale); return 1; }
			}
			const auto Limit=Count(L,4,256); const auto Scans=Count(L,5,4096);
			auto Page=State->Runtime.Query(Filter,Cursor,Limit,Scans);
			PushStatus(L,Page.Code); lua_createtable(L,0,4); lua_createtable(L,static_cast<int>(Page.Records.size()),0); int Index=0;
			for (const auto &Record:Page.Records) if (!Zone || State->Zones.Contains(*Zone,Record.Value.Position)) {
				PushRecord(L,Record,State->Zones); lua_rawseti(L,-2,++Index);
			}
			lua_setfield(L,-2,"Records"); Boolean(L,"Complete",Page.Complete); Number(L,"Scanned",Page.Scanned);
			if (!Page.Complete && Page.Code==Status::Ok) Field(L,"Cursor",Hex(Page.Next.Scope)+":"+Hex(Page.Next.CatalogRevision)+":"+
				Hex(Page.Next.NextSlot,8)+":"+Hex(State->Zones.GetRevision())+":"+FilterStamp);
			return 2;
		}
		void PushIntent(lua_State *L, const MovementIntent &Intent) {
			lua_createtable(L,0,4);
			Field(L,"Kind",Intent.Kind==MovementIntentKind::Direction?"Direction":
				Intent.Kind==MovementIntentKind::Destination?"Destination":"Stop");
			PushPosition(L,{Intent.Vector.x,Intent.Vector.y,Intent.Vector.z}); lua_setfield(L,-2,"Vector");
			Number(L,"Speed",Intent.Speed); Number(L,"ArrivalRadius",Intent.ArrivalRadius);
		}
		void PushEmbodiment(lua_State *L, const BoundPopulation &State, const EmbodimentView &View) {
			lua_createtable(L,0,13);
			Field(L,"Handle",HandleText(View.Handle)); Field(L,"Revision",Hex(View.RecordRevision));
			Field(L,"Epoch",Hex(View.Epoch)); Field(L,"State",EmbodimentStateName(View.State));
			Field(L,"IntentRevision",Hex(View.IntentRevision));
			Field(L,"Status",EmbodimentStatusName(View.Code)); Boolean(L,"Pinned",View.Pinned);
			Number(L,"RequestedAt",View.RequestedAt); Number(L,"CompletedAt",View.CompletedAt);
			Number(L,"LastTransitionSeconds",View.LastTransitionSeconds);
			PushIntent(L,View.Intent); lua_setfield(L,-2,"Intent");
			if (const auto Record=State.Runtime.Get(View.Handle)) {
				Field(L,"Revision",Hex(Record->Revision));
				PushPosition(L,Record->Value.Position); lua_setfield(L,-2,"Position");
				Field(L,"Fidelity",FidelityName(Record->Value.SimulationFidelity));
				Field(L,"Individual",Hex(Record->Individual.Value)); Field(L,"World",Hex(Record->Individual.World));
			}
			if (View.Character && !View.Character->GetDestroyed() && !View.Character->IsDestroying()) {
				Field(L,"CharacterId",Hex(View.CharacterId.Slot,8)+":"+Hex(View.CharacterId.Generation,8));
				StackValue<std::shared_ptr<Instance>>::Push(L,View.Character); lua_setfield(L,-2,"Character");
				const auto Position=View.Character->GetCFrame().Position;
				PushPosition(L,{Position.x,Position.y,Position.z}); lua_setfield(L,-2,"PhysicalPosition");
			}
		}
		int RequestEmbodiment(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self);
			auto Template=std::dynamic_pointer_cast<KinematicCharacter>(CheckStackValue<std::shared_ptr<Instance>>(L,4));
			auto World=std::dynamic_pointer_cast<WorldRoot>(CheckStackValue<std::shared_ptr<Instance>>(L,5));
			PushEmbodiment(L,*State,State->Embodiments.RequestPromotion(Handle(L,2),Id(L,3),std::move(Template),std::move(World)));
			return 1;
		}
		int RequestAbstraction(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); PushEmbodiment(L,*State,State->Embodiments.RequestDemotion(Handle(L,2),Id(L,3))); return 1;
		}
		int CancelEmbodiment(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); PushEmbodiment(L,*State,State->Embodiments.Cancel(Handle(L,2),Id(L,3))); return 1;
		}
		int InspectEmbodiment(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); PushEmbodiment(L,*State,State->Embodiments.Inspect(Handle(L,2))); return 1;
		}
		int SetMovementIntent(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); const auto Target=Handle(L,2); const auto Epoch=Id(L,3);
			luaL_checktype(L,4,LUA_TTABLE); MovementIntent Intent;
			lua_rawgetfield(L,4,"Kind"); const auto Kind=String(L,-1,16);
			if (Kind=="Direction") Intent.Kind=MovementIntentKind::Direction;
			else if (Kind=="Destination") Intent.Kind=MovementIntentKind::Destination;
			else if (Kind!="Stop") Invalid("[AI:Movement] Unknown intent kind");
			lua_pop(L,1);
			lua_rawgetfield(L,4,"Vector");
			if (!lua_isnil(L,-1)) { const auto Value=Position(L,lua_gettop(L)); Intent.Vector={Value.X,Value.Y,Value.Z}; }
			lua_pop(L,1);
			lua_rawgetfield(L,4,"Speed"); if (!lua_isnil(L,-1)) Intent.Speed=static_cast<float>(luaL_checknumber(L,-1)); lua_pop(L,1);
			lua_rawgetfield(L,4,"ArrivalRadius"); if (!lua_isnil(L,-1)) Intent.ArrivalRadius=static_cast<float>(luaL_checknumber(L,-1)); lua_pop(L,1);
			PushString(L,EmbodimentStatusName(State->Embodiments.SetIntent(Target,Epoch,Intent))); return 1;
		}
		int SetEmbodimentPinned(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); luaL_checktype(L,4,LUA_TBOOLEAN);
			PushString(L,EmbodimentStatusName(State->Embodiments.SetPinned(Handle(L,2),Id(L,3),lua_toboolean(L,4)!=0))); return 1;
		}
		void PushEmbodimentEntries(lua_State *L, const BoundPopulation &State, const EmbodimentBatch &Batch) {
			lua_createtable(L,static_cast<int>(Batch.Entries.size()),0); int Index=0;
			for (const auto &View:Batch.Entries) { PushEmbodiment(L,State,View); lua_rawseti(L,-2,++Index); }
		}
		int ReadEmbodiments(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); std::uint64_t Generation=0,AfterEpoch=0;
			if (!lua_isnoneornil(L,2)) {
				const auto Cursor=String(L,2,50);
				if (Cursor.size()!=50 || Cursor[16]!=':' || Cursor[33]!=':') Invalid("[AI:Embodiment] Invalid active cursor");
				if (ParseHex(Cursor.substr(0,16))!=State->Scope) { PushString(L,"StaleEpoch"); return 1; }
				Generation=ParseHex(Cursor.substr(17,16)); AfterEpoch=ParseHex(Cursor.substr(34,16));
			}
			const auto Batch=State->Embodiments.ReadActive(Generation,AfterEpoch,Count(L,3,256));
			PushString(L,EmbodimentStatusName(Batch.Code)); lua_createtable(L,0,3);
			PushEmbodimentEntries(L,*State,Batch); lua_setfield(L,-2,"Entries"); Boolean(L,"Complete",Batch.Complete);
			Number(L,"Scanned",Batch.Scanned);
			if (!Batch.Complete && Batch.Code==EmbodimentStatus::Ok)
				Field(L,"Cursor",Hex(State->Scope)+":"+Hex(Batch.Generation)+":"+Hex(Batch.NextEpoch));
			return 2;
		}
		int ProcessEmbodiments(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); auto &Engine=Access(L);
			const auto BindingOwner=Engine.Populations;
			auto &Binding=*BindingOwner;
			luaL_checktype(L,2,LUA_TFUNCTION);
			if (State->ProcessingEmbodiments) Invalid("[AI:Movement] Reentrant embodiment processing is forbidden");
			const auto Limit=lua_isnoneornil(L,3)?256:Count(L,3,256);
			if (State->Runtime.GetDiagnostics().Paused) { PushString(L,"Paused"); return 1; }
			if (State->EmbodimentsComplete || !State->RemainingBodies || !Binding.RemainingBodies ||
				!State->RemainingBodyNanoseconds || !Binding.RemainingBodyNanoseconds) { PushString(L,"Ok"); return 1; }
			const auto Started=PopulationClock::now();
			const auto AdmittedLimit=std::min({Limit,State->RemainingBodies,Binding.RemainingBodies});
			auto Batch=State->Embodiments.ReadActive(State->EmbodimentCursorGeneration,State->EmbodimentCursorEpoch,AdmittedLimit);
			// Internal service resumes by monotonic epoch under the new generation,
			// preserving rotation during churn. Public inspection still rejects stale cursors.
			if (Batch.Code==EmbodimentStatus::StaleEpoch) {
				State->EmbodimentCursorGeneration=Batch.Generation;
				Batch=State->Embodiments.ReadActive(Batch.Generation,State->EmbodimentCursorEpoch,AdmittedLimit);
			}
			if (Batch.Code!=EmbodimentStatus::Ok) {
				State->EmbodimentCursorGeneration=State->EmbodimentCursorEpoch=0;
				PushString(L,EmbodimentStatusName(Batch.Code)); return 1;
			}
			State->EmbodimentCursorGeneration=Batch.Generation; State->EmbodimentCursorEpoch=Batch.NextEpoch;
			State->EmbodimentsComplete=Batch.Complete;
			if (Batch.Complete) State->EmbodimentCursorGeneration=State->EmbodimentCursorEpoch=0;
			const auto Size=static_cast<std::uint32_t>(Batch.Entries.size());
			State->RemainingBodies-=Batch.Scanned; Binding.RemainingBodies-=Batch.Scanned;
			int Code=LUA_OK;
			if (Size) {
				State->ProcessingEmbodiments=true;
				try {
					lua_pushvalue(L,2); PushEmbodimentEntries(L,*State,Batch);
					auto Context=GetCurrentScriptSecurityContext(); Context.AllowsTaskSchedulerYield=false;
					ScriptSecurityScope Scope(Context); Code=CallGameplay(L,1,0);
				} catch (...) { State->ProcessingEmbodiments=false; throw; }
				State->ProcessingEmbodiments=false;
			}
			// Gameplay may destroy the DataModel and retire this binding. Keep its
			// storage alive through unwinding, but never charge a replacement owner.
			if (Engine.IsStopping() || Engine.Populations!=BindingOwner || State->Runtime.GetDiagnostics().Stopped) {
				if (Code!=LUA_OK) lua_pop(L,1);
				PushString(L,"Stopped"); return 1;
			}
			const auto Elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(PopulationClock::now()-Started).count());
			State->RemainingBodyNanoseconds-=std::min(Elapsed,State->RemainingBodyNanoseconds);
			Binding.RemainingBodyNanoseconds-=std::min(Elapsed,Binding.RemainingBodyNanoseconds);
			if (Code!=LUA_OK) {
				std::size_t Length=0; const auto *Message=lua_tolstring(L,-1,&Length);
				const std::string Detail=Message?std::string(Message,std::min<std::size_t>(Length,1024)):"Movement policy failed";
				lua_pop(L,1); Engine.EmitRuntimeDiagnostic("Error","[AI:Movement] "+Detail);
				PushString(L,"PolicyError"); PushString(L,Detail); return 2;
			}
			PushString(L,"Ok"); return 1;
		}
		int InspectEmbodimentDiagnostics(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self,true); const auto Data=State->Embodiments.GetDiagnostics(); lua_createtable(L,0,12);
			Number(L,"Entries",static_cast<double>(Data.Entries)); Number(L,"Physical",static_cast<double>(Data.Physical));
			Number(L,"Preparing",static_cast<double>(Data.Preparing)); Number(L,"Retiring",static_cast<double>(Data.Retiring));
			Number(L,"Promotions",static_cast<double>(Data.Promotions)); Number(L,"Demotions",static_cast<double>(Data.Demotions));
			Number(L,"Denials",static_cast<double>(Data.Denials)); Number(L,"StaleOperations",static_cast<double>(Data.StaleOperations));
			Number(L,"ServiceVisits",static_cast<double>(Data.ServiceVisits)); Number(L,"ServiceNanoseconds",static_cast<double>(Data.ServiceNanoseconds));
			Number(L,"OwnedCapacityBytes",static_cast<double>(Data.OwnedCapacityBytes));
			Number(L,"MetadataBytes",static_cast<double>(Data.MetadataBytes));
			Number(L,"AssemblyNanoseconds",static_cast<double>(Data.AssemblyNanoseconds));
			Number(L,"PlacementNanoseconds",static_cast<double>(Data.PlacementNanoseconds));
			Number(L,"DestructionNanoseconds",static_cast<double>(Data.DestructionNanoseconds));
			Number(L,"SynchronizationNanoseconds",static_cast<double>(Data.SynchronizationNanoseconds));
			Number(L,"MaximumServiceNanoseconds",static_cast<double>(Data.MaximumServiceNanoseconds));
			Number(L,"PendingOldestSeconds",Data.PendingOldestSeconds);
			Number(L,"MaximumTransitionLatencySeconds",Data.MaximumTransitionLatencySeconds); return 1;
		}
		int PutZone(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); ZoneDefinition Definition; Definition.Id=Id(L,2); const auto Shape=String(L,3,16);
			if (Shape=="Box") Definition.Shape=ZoneShape::Box; else if (Shape=="Sphere") Definition.Shape=ZoneShape::Sphere;
			else Invalid("[AI:Zone] Unknown zone shape");
			Definition.Center=Position(L,4); Definition.Extents=Position(L,5);
			PushStatus(L,State->Zones.Put(Definition,Id(L,6))); PushString(L,Hex(State->Zones.GetRevision())); return 2;
		}
		int RemoveZone(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); PushStatus(L,State->Zones.Remove(Id(L,2),Id(L,3)));
			PushString(L,Hex(State->Zones.GetRevision())); return 2;
		}
		int InspectDiagnostics(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self,true); const auto Data=State->Runtime.GetDiagnostics(); lua_createtable(L,0,14);
			Number(L,"LiveRecords",static_cast<double>(Data.LiveRecords)); Number(L,"PendingActivities",static_cast<double>(Data.PendingActivities));
			Number(L,"ClaimedActivities",static_cast<double>(Data.ClaimedActivities)); Number(L,"CompletedActivities",static_cast<double>(Data.CompletedActivities));
			Number(L,"OwnedCapacityBytes",static_cast<double>(Data.OwnedCapacityBytes)); Number(L,"GameDataBytes",static_cast<double>(Data.GameDataBytes));
			Number(L,"SimulationTime",Data.SimulationTime); Number(L,"MaximumLateness",Data.MaximumLateness);
			Field(L,"ZoneRevision",Hex(State->Zones.GetRevision())); Boolean(L,"Paused",Data.Paused); Boolean(L,"Stopped",Data.Stopped);
			Number(L,"OutstandingDeliveries",static_cast<double>(State->Deliveries.size())); return 1;
		}
		int Outstanding(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self); lua_createtable(L,static_cast<int>(State->Deliveries.size()),0); int Index=0;
			for (const auto &[Token,Value]:State->Deliveries) { PushString(L,Token); lua_rawseti(L,-2,++Index); } return 1;
		}
		int Close(lua_State *L, PopulationUserdata *Self) {
			auto State=Bound(L,Self,true); if(State->Navigation) State->Navigation->Shutdown();
			State->Embodiments.Shutdown(); State->Runtime.Shutdown(); State->Deliveries.clear(); return 0;
		}
		void PushNavigationFields(lua_State *L,const NavigationSummary &V) {
			lua_createtable(L,0,14);Field(L,"Handle",HandleText(V.Handle));Field(L,"Ticket",Hex(V.Ticket));
			Field(L,"Generation",Hex(V.Generation));Field(L,"Epoch",Hex(V.Epoch));Field(L,"IntentRevision",Hex(V.IntentRevision));
			if(V.CharacterId.Slot) Field(L,"CharacterId",Hex(V.CharacterId.Slot,8)+":"+Hex(V.CharacterId.Generation,8));
			Field(L,"Status",NavigationStatusName(V.Status));Field(L,"RouteStatus",NavigationStatusName(V.RouteStatus));
			Field(L,"WaitReason",V.WaitReason);
			Number(L,"Waypoint",V.Waypoint);Number(L,"Expanded",V.Expanded);Boolean(L,"WorkerComplete",V.WorkerComplete);
			Number(L,"QueueSeconds",V.QueueSeconds);Number(L,"WorkerSeconds",V.WorkerSeconds);Number(L,"CompletionSeconds",V.CompletionSeconds);
			PushPosition(L,{V.Goal.x,V.Goal.y,V.Goal.z});lua_setfield(L,-2,"Goal");
		}
		void PushNavigation(lua_State *L,const NavigationView &V) {
			PushNavigationFields(L,V);
			lua_createtable(L,static_cast<int>(V.Points.size()),0);int Index=0;
			for(const auto P:V.Points) {PushPosition(L,{P.x,P.y,P.z});lua_rawseti(L,-2,++Index);}lua_setfield(L,-2,"Points");
		}
		NavigationManager &Navigation(lua_State *L,const std::shared_ptr<BoundPopulation> &State) {
			if(!State->Navigation) Invalid("[AI:Navigation] Configure navigation before use");
			return *State->Navigation;
		}
		int ConfigureNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self);auto &Engine=Access(L);
			auto World=std::dynamic_pointer_cast<WorldRoot>(CheckStackValue<std::shared_ptr<Instance>>(L,2));
			luaL_checktype(L,3,LUA_TTABLE);NavigationConfiguration C;
			lua_rawgetfield(L,3,"Origin");if(!lua_isnil(L,-1)) {const auto P=Position(L,lua_gettop(L));C.Origin={P.X,P.Y,P.Z};}lua_pop(L,1);
			for(auto [Key,Value]:{std::pair{"CellSize",&C.CellSize},{"Radius",&C.Radius},{"Height",&C.Height},{"Margin",&C.Margin}}) {
				lua_rawgetfield(L,3,Key);if(!lua_isnil(L,-1)) *Value=static_cast<float>(luaL_checknumber(L,-1));lua_pop(L,1);
			}
			for(auto [Key,Value]:{std::pair{"Width",&C.Width},{"Depth",&C.Depth}}) {
				lua_rawgetfield(L,3,Key);if(!lua_isnil(L,-1)) *Value=Count(L,-1,128);lua_pop(L,1);
			}
			if(!ValidNavigationConfiguration(C)||!World) {PushString(L,"InvalidArgument");return 1;}
			if(!Engine.Populations->NavigationWorkers) Engine.Populations->NavigationWorkers=std::make_shared<NavigationExecutor>();
			if(!State->Navigation) State->Navigation=std::make_unique<NavigationManager>(State->Runtime,State->Embodiments,Engine.DataModel,Engine.Populations->NavigationWorkers);
			PushString(L,NavigationStatusName(State->Navigation->Configure(std::move(World),C)));return 1;
		}
		int RequestNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self);const auto P=Position(L,3);const auto Limit=lua_isnoneornil(L,4)?4096:Count(L,4,16384);
			PushNavigation(L,Navigation(L,State).Request(Handle(L,2),{P.X,P.Y,P.Z},Limit));return 1;
		}
		int InspectNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self,true);PushNavigation(L,Navigation(L,State).Inspect(Handle(L,2),Id(L,3)));return 1;
		}
		int InspectNavigationState(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self,true);const auto H=Handle(L,2);
			const bool HasTicket=!lua_isnoneornil(L,3);const auto Ticket=HasTicket?Id(L,3):0;
			const auto Record=State->Runtime.Get(H);
			lua_createtable(L,0,16);Field(L,"Handle",HandleText(H));
			if(!Record) {Field(L,"Status",State->Runtime.GetDiagnostics().Stopped?"Stopped":"StaleHandle");return 1;}
			Field(L,"Status","Ok");Field(L,"World",Hex(Record->Individual.World));Field(L,"Individual",Hex(Record->Individual.Value));
			Field(L,"OwnershipEpoch",Hex(Record->OwnershipEpoch));
			PushPosition(L,Record->Value.Position);lua_setfield(L,-2,"Position");
			const auto Body=State->Embodiments.Inspect(H);
			Field(L,"Epoch",Hex(Body.Epoch));Field(L,"IntentRevision",Hex(Body.IntentRevision));
			Field(L,"State",EmbodimentStateName(Body.State));
			Field(L,"IntentKind",Body.Intent.Kind==MovementIntentKind::Direction?"Direction":Body.Intent.Kind==MovementIntentKind::Destination?"Destination":"Stop");
			Number(L,"Radius",0);Number(L,"Height",0);
			if(Body.Character&&!Body.Character->GetDestroyed()&&!Body.Character->IsDestroying()) {
				Field(L,"CharacterId",Hex(Body.CharacterId.Slot,8)+":"+Hex(Body.CharacterId.Generation,8));
				Number(L,"Radius",Body.Character->GetCapsuleRadius());Number(L,"Height",Body.Character->GetCapsuleHeight());
				const auto P=Body.Character->GetCFrame().Position;PushPosition(L,{P.x,P.y,P.z});lua_setfield(L,-2,"PhysicalPosition");
			}
			if(HasTicket) {
				NavigationSummary V;
				if(State->Navigation) V=State->Navigation->InspectSummary(H,Ticket);
				else {V.Handle=H;V.Status=NavigationStatus::StaleTicket;}
				PushNavigationFields(L,V);Number(L,"PointCount",V.PointCount);
				if(V.HasWaypointPoint) {PushPosition(L,{V.WaypointPoint.x,V.WaypointPoint.y,V.WaypointPoint.z});lua_setfield(L,-2,"WaypointPoint");}
				lua_setfield(L,-2,"Route");
			}
			return 1;
		}
		int ApplyNavigationWaypoint(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self);PushString(L,NavigationStatusName(Navigation(L,State).ApplyWaypoint(Handle(L,2),Id(L,3),Count(L,4,256),
				static_cast<float>(luaL_checknumber(L,5)),static_cast<float>(luaL_checknumber(L,6)))));return 1;
		}
		int FinishNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self);const auto Text=String(L,4,24);NavigationStatus Outcome=NavigationStatus::InvalidArgument;
			if(Text=="Arrived") Outcome=NavigationStatus::Arrived;else if(Text=="PartialEnd") Outcome=NavigationStatus::PartialEnd;
			else if(Text=="Obstructed") Outcome=NavigationStatus::Obstructed;
			PushString(L,NavigationStatusName(Navigation(L,State).Finish(Handle(L,2),Id(L,3),Outcome)));return 1;
		}
		int CancelNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self,true);PushString(L,NavigationStatusName(Navigation(L,State).Cancel(Handle(L,2),Id(L,3))));return 1;
		}
		int ReleaseNavigation(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self,true);PushString(L,NavigationStatusName(Navigation(L,State).Release(Handle(L,2),Id(L,3))));return 1;
		}
		int InspectNavigationDiagnostics(lua_State *L,PopulationUserdata *Self) {
			auto State=Bound(L,Self,true);const auto D=State->Navigation?State->Navigation->GetDiagnostics():NavigationDiagnostics{};
			lua_createtable(L,0,24);Field(L,"GeometryStatus",NavigationStatusName(D.GeometryStatus));Field(L,"Generation",Hex(D.Generation));
#define AI_NAV_DIAGNOSTIC(Name) Number(L,#Name,static_cast<double>(D.Name))
			AI_NAV_DIAGNOSTIC(Requests);AI_NAV_DIAGNOSTIC(Pending);AI_NAV_DIAGNOSTIC(Running);AI_NAV_DIAGNOSTIC(Draining);AI_NAV_DIAGNOSTIC(Ready);
			AI_NAV_DIAGNOSTIC(Submitted);AI_NAV_DIAGNOSTIC(Dispatched);AI_NAV_DIAGNOSTIC(Completed);AI_NAV_DIAGNOSTIC(WorkerCompletions);AI_NAV_DIAGNOSTIC(Cancelled);AI_NAV_DIAGNOSTIC(Stale);
			AI_NAV_DIAGNOSTIC(Expanded);AI_NAV_DIAGNOSTIC(CaptureNodes);AI_NAV_DIAGNOSTIC(GridBytes);AI_NAV_DIAGNOSTIC(PathBytes);AI_NAV_DIAGNOSTIC(ScratchBytes);
			AI_NAV_DIAGNOSTIC(WorkerJobs);AI_NAV_DIAGNOSTIC(MainNanoseconds);AI_NAV_DIAGNOSTIC(WorkerNanoseconds);AI_NAV_DIAGNOSTIC(PreparationNanoseconds);
			AI_NAV_DIAGNOSTIC(MetadataBytes);AI_NAV_DIAGNOSTIC(Invalidations);AI_NAV_DIAGNOSTIC(InvalidationNanoseconds);AI_NAV_DIAGNOSTIC(MaximumInvalidationNanoseconds);
			AI_NAV_DIAGNOSTIC(ActorDependencies);
			AI_NAV_DIAGNOSTIC(MaximumMainNanoseconds);AI_NAV_DIAGNOSTIC(OldestQueueSeconds);AI_NAV_DIAGNOSTIC(MaximumQueueSeconds);AI_NAV_DIAGNOSTIC(MaximumCompletionSeconds);
#undef AI_NAV_DIAGNOSTIC
			return 1;
		}
		int New(lua_State *L) {
			return InvokeNativeCallback(L,[&] {
				auto &Engine=Access(L); Configuration Config; Config.MaximumRecords=Count(L,1,MaximumRuntimeRecords);
				Config.MaximumActivities=Count(L,2,MaximumRuntimeRecords); Config.MaximumPartitions=Count(L,3,64);
				Config.MaximumDeliveries=std::min<std::uint32_t>(256,Config.MaximumActivities);
				if (!Engine.Populations) Engine.Populations=std::make_shared<BindingState>();
				auto &Binding=*Engine.Populations;
				if (Binding.Populations.size()>=MaximumRuntimePopulations || Config.MaximumRecords>MaximumRuntimeRecords-Binding.ReservedRecords)
					Invalid("[AI:Admission] Runtime population reservation exhausted");
				auto Scope=NextScope.load();
				while (true) {
					if (!Scope || Scope==std::numeric_limits<std::uint64_t>::max()) Invalid("[AI:Identity] Runtime population scope exhausted");
					if (NextScope.compare_exchange_weak(Scope,Scope+1)) break;
				}
				auto Value=std::make_shared<BoundPopulation>(Config,Scope,GetCurrentScriptSecurityContext(),Engine.DataModel);
				// Root the userdata before publishing the native reservation.
				StackValue<PopulationUserdata>::Push(L,{{},Value});
				Binding.Populations.push_back(Value); Binding.ReservedRecords+=Config.MaximumRecords; return 1;
			});
		}
	}
	G_USERDATA_IMPL(PopulationUserdata,
			.Tag=UserdataTag::Population,.Type="Population",
			.Methods={
				{"Create",{.Call=&Create}},{"Get",{.Call=&Get}},{"Update",{.Call=&UpdateRecord}},{"Remove",{.Call=&Remove}},
				{"Transfer",{.Call=&Transfer}},{"SetData",{.Call=&SetData}},{"GetData",{.Call=&GetData}},
				{"Schedule",{.Call=&Schedule}},{"Cancel",{.Call=&Cancel}},{"Acquire",{.Call=&Acquire}},
				{"Complete",{.Call=&Complete}},{"Process",{.Call=&Process}},{"Query",{.Call=&Query}},
				{"PutZone",{.Call=&PutZone}},{"RemoveZone",{.Call=&RemoveZone}},{"GetDiagnostics",{.Call=&InspectDiagnostics}},
				{"GetOutstanding",{.Call=&Outstanding}},{"Close",{.Call=&Close}},
				{"RequestEmbodiment",{.Call=&RequestEmbodiment}},{"RequestAbstraction",{.Call=&RequestAbstraction}},
				{"CancelEmbodiment",{.Call=&CancelEmbodiment}},{"InspectEmbodiment",{.Call=&InspectEmbodiment}},
				{"SetMovementIntent",{.Call=&SetMovementIntent}},{"SetEmbodimentPinned",{.Call=&SetEmbodimentPinned}},
				{"ReadEmbodiments",{.Call=&ReadEmbodiments}},{"ProcessEmbodiments",{.Call=&ProcessEmbodiments}},
				{"GetEmbodimentDiagnostics",{.Call=&InspectEmbodimentDiagnostics}},
				{"ConfigureNavigation",{.Call=&ConfigureNavigation}},{"RequestNavigation",{.Call=&RequestNavigation}},
				{"InspectNavigation",{.Call=&InspectNavigation}},{"InspectNavigationState",{.Call=&InspectNavigationState}},
				{"ApplyNavigationWaypoint",{.Call=&ApplyNavigationWaypoint}},
				{"FinishNavigation",{.Call=&FinishNavigation}},{"CancelNavigation",{.Call=&CancelNavigation}},
				{"ReleaseNavigation",{.Call=&ReleaseNavigation}},{"GetNavigationDiagnostics",{.Call=&InspectNavigationDiagnostics}},
			});

	int OpenLibPopulation(lua_State *L) {
		PopulationUserdata::CreateUserdataMetatable(L);
		const luaL_Reg Library[]={{"new",New},{nullptr,nullptr}};
		luaL_register(L,"Population",Library); lua_setreadonly(L,-1,true); lua_pop(L,1); return 0;
	}

	void StepPopulationBindings(ScriptEngine &Engine, double DeltaSeconds) {
		if (!Engine.Populations) return;
		const auto BindingOwner=Engine.Populations;
		auto &Binding=*BindingOwner;
		Binding.RemainingEvents=256;
		Binding.RemainingVisits=4096;
		Binding.RemainingNanoseconds=2'000'000;
		Binding.RemainingBodies=1024;
		Binding.RemainingBodyNanoseconds=2'000'000;
		// Body hierarchy callbacks may create owners or stop the runtime. Pin the
		// state and owners; new owners begin service on the next Engine turn.
		const auto Owners=Binding.Populations;
		const auto Count=static_cast<std::uint32_t>(Owners.size());
		for (const auto &Value:Owners) {
			if (Engine.Populations!=BindingOwner || Engine.IsStopping()) return;
			Value->RemainingEvents=Count?256/Count:0;
			Value->RemainingVisits=Count?4096/Count:0;
			Value->RemainingNanoseconds=Count?2'000'000/Count:0;
			Value->RemainingBodies=Count?1024/Count:0;
			Value->RemainingBodyNanoseconds=Count?2'000'000/Count:0;
			Value->EmbodimentsComplete=false;
			if (Value->Owner.IssuingScript.Slot) {
				const auto Script=std::dynamic_pointer_cast<gargantuan::Script>(ObjectRegistry::Get().Lookup(Value->Owner.IssuingScript));
				if (!Script || !Script->IsCurrentExecution(Value->Owner.ExecutionGeneration)) {
					if(Value->Navigation) Value->Navigation->Shutdown();
					Value->Embodiments.Shutdown(); Value->Runtime.Shutdown(); Value->Deliveries.clear();
				}
			}
			const auto ClockStatus=Value->Runtime.Advance(DeltaSeconds,DeltaSeconds<=0);
			if (ClockStatus!=Status::Ok && ClockStatus!=Status::Stopped) {
				if(Value->Navigation) Value->Navigation->Shutdown();
				Value->Embodiments.Shutdown(); Value->Runtime.Shutdown(); Value->Deliveries.clear();
				Engine.EmitRuntimeDiagnostic("Error","[AI:Clock] Population stopped after inadmissible simulation delta");
			}
			EmbodimentBudget BodyBudget;
			BodyBudget.MaximumVisits=Count?1024/Count:0;
			BodyBudget.MaximumTransitions=Count?8/Count:0;
			BodyBudget.MaximumNanoseconds=Count?2'000'000/Count:0;
			if (Value->Runtime.GetDiagnostics().Stopped) {
				(void)Value->Embodiments.Retire(BodyBudget);
				(void)Value->Runtime.Retire(256);
			} else (void)Value->Embodiments.Service(BodyBudget,DeltaSeconds,DeltaSeconds<=0);
			if (Engine.Populations!=BindingOwner || Engine.IsStopping()) return;
			if (Value->Runtime.GetDiagnostics().Stopped && Value->Runtime.GetDiagnostics().LiveRecords==0 &&
				Value->Embodiments.GetDiagnostics().Entries==0) {
				const auto Found=std::find(Binding.Populations.begin(),Binding.Populations.end(),Value);
				if (Found!=Binding.Populations.end()) {
					Binding.ReservedRecords-=Value->Runtime.GetConfiguration().MaximumRecords;
					Binding.Populations.erase(Found);
				}
			}
		}
		if(Count) {
			std::uint32_t Dispatches=2;
			const auto NavigationOwners=std::count_if(Owners.begin(),Owners.end(),[](const auto &Value){return Value->Navigation&&!Value->Runtime.GetDiagnostics().Stopped;});
			const auto Start=Binding.NavigationCursor++%Count;
			for(std::uint32_t Offset=0;Offset<Count;++Offset) {
				const auto &Value=Owners[(Start+Offset)%Count];
				if(Engine.Populations!=BindingOwner||Engine.IsStopping()) return;
				if(!Value->Navigation) continue;
				if(Value->Runtime.GetDiagnostics().Stopped) {Value->Navigation->Shutdown();continue;}
				NavigationBudget Budget;Budget.Visits=64/Count;Budget.CaptureNodes=128/Count;Budget.Dispatches=std::min(NavigationOwners==1?2u:1u,Dispatches);Budget.Nanoseconds=1'000'000/Count;
				Dispatches-=std::min(Dispatches,Value->Navigation->Service(Budget,DeltaSeconds<=0));
			}
		}
	}

	void StopPopulationBindings(ScriptEngine &Engine) {
		if (!Engine.Populations) return;
		for (const auto &Value:Engine.Populations->Populations) {
			if(Value->Navigation) Value->Navigation->Shutdown();
			Value->Embodiments.Shutdown(); Value->Runtime.Shutdown(); Value->Deliveries.clear();
		}
		// Closed userdata may pin the VM and manager after the binding retires.
		if(Engine.Populations->NavigationWorkers) Engine.Populations->NavigationWorkers->Shutdown();
		Engine.Populations.reset();
	}

	std::vector<population::Diagnostics> InspectPopulationBindings(const ScriptEngine &Engine) {
		std::vector<population::Diagnostics> Result;
		if (Engine.Populations)
			for (const auto &Value:Engine.Populations->Populations) Result.push_back(Value->Runtime.GetDiagnostics());
		return Result;
	}

	population::QueryResult InspectPopulationRecords(const ScriptEngine &Engine, std::size_t PopulationIndex,
		population::QueryCursor Cursor) {
		if (GetCurrentExecutionDomain()!=ExecutionDomain::Main) return {population::Status::InvalidArgument};
		if (!Engine.Populations || PopulationIndex>=Engine.Populations->Populations.size()) return {population::Status::NotFound};
		return Engine.Populations->Populations[PopulationIndex]->Runtime.Query({},Cursor,256,4096);
	}
	std::vector<population::EmbodimentDiagnostics> InspectPopulationEmbodiments(const ScriptEngine &Engine) {
		std::vector<population::EmbodimentDiagnostics> Result;
		if (GetCurrentExecutionDomain()!=ExecutionDomain::Main) return Result;
		if (Engine.Populations)
			for (const auto &Value:Engine.Populations->Populations) Result.push_back(Value->Embodiments.GetDiagnostics());
		return Result;
	}
	population::EmbodimentView InspectPopulationEmbodiment(const ScriptEngine &Engine, std::size_t PopulationIndex,
		population::PopulationHandle Handle) {
		if (GetCurrentExecutionDomain()!=ExecutionDomain::Main || !Engine.Populations ||
			PopulationIndex>=Engine.Populations->Populations.size()) {
			population::EmbodimentView Result; Result.Handle=Handle; Result.Code=population::EmbodimentStatus::StaleHandle; return Result;
		}
		return Engine.Populations->Populations[PopulationIndex]->Embodiments.Inspect(Handle);
	}
	std::vector<population::NavigationDiagnostics> InspectPopulationNavigation(const ScriptEngine &Engine) {
		std::vector<population::NavigationDiagnostics> Result;
		if(GetCurrentExecutionDomain()!=ExecutionDomain::Main) return Result;
		if(Engine.Populations) for(const auto &P:Engine.Populations->Populations) if(P->Navigation) Result.push_back(P->Navigation->GetDiagnostics());
		return Result;
	}
	std::weak_ptr<population::NavigationExecutor> InspectPopulationNavigationExecutor(const ScriptEngine &Engine) {
		if(GetCurrentExecutionDomain()!=ExecutionDomain::Main||!Engine.Populations) return {};
		return Engine.Populations->NavigationWorkers;
	}
}
