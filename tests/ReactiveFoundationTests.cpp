// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/Engine.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/editor/PlaySession.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <SDL3/SDL.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifndef GARGANTUAN_REACTIVE_EXAMPLE_ROOT
#define GARGANTUAN_REACTIVE_EXAMPLE_ROOT "docs/examples"
#endif

namespace {
using namespace gargantuan;
void Check(bool Value, const char *Message) {
	if (!Value) throw std::runtime_error(std::string("[Reactive:Test] ") + Message);
}
struct Host {
	std::shared_ptr<DataModel> World = std::make_shared<DataModel>();
	HeadlessRenderer Renderer{Vector2(800, 600)};
	Engine Runtime{World, &Renderer};
	std::vector<std::string> Diagnostics;
	Host() {
		Runtime.Script->RuntimeDiagnostic = [this](std::string Severity, std::string Message) {
			Diagnostics.push_back(Severity + ": " + Message);
		};
	}
	~Host() { Runtime.Script->RuntimeDiagnostic = {}; }
	std::shared_ptr<Script> Run(const std::string &Source, Enums::RunContext Context = Enums::RunContext::Server) {
		auto Value = std::make_shared<Script>();
		Value->SetName("ReactiveExercise");
		Value->SetRunContext(Context);
		Value->SetSource(Source);
		Value->SetParent(World);
		Runtime.Script->RunBootstrapScript(Value);
		if (Value->Status != ScriptStatus::Finished)
			throw std::runtime_error("[Reactive:Authored] " + Value->ErrorMessage);
		return Value;
	}
	bool Flag(const char *Name) const { return World->GetAttributeValue(Name) == WireValue(true); }
	void Flush() { Runtime.Script->Step(); }
	void SharedModule() {
		auto Store = std::make_shared<ModuleScript>();
		Store->SetName("ReactiveShared");
		Store->SetSource("return {}");
		Store->SetParent(World);
	}
};

void UnusedRuntime() {
	Host Test;
	Check(!Test.Runtime.Script->GetExistingReactiveRuntime(), "an ordinary VM has no reactive runtime");
	for (int Step = 0; Step < 3; ++Step) Test.Runtime.Step();
	Check(!Test.Runtime.Script->GetExistingReactiveRuntime(), "ordinary Engine steps allocate no unused reactive graph");
}

void CoreSemantics() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local Number = Scope:Value(4)
local Calls = 0
local Twice = Scope:Computed(function(Use) Calls += 1; return Use(Number) * 2 end)
assert(Calls == 0, "computed construction must be lazy")
assert(Reactive.Peek(Twice) == 8 and Calls == 1)
assert(Reactive.Peek(Twice) == 8 and Calls == 1)
Number:Set(4)
assert(Reactive.Peek(Twice) == 8 and Calls == 1, "equivalent primitive suppresses invalidation")
Number:Set(5)
assert(Reactive.Peek(Twice) == 10 and Calls == 2)
assert(Reactive.Peek(17) == 17)
local Ignored = Scope:Value(2)
local NontrackingCalls = 0
local Nontracking = Scope:Computed(function(Use)
    NontrackingCalls += 1
    return Use(Number) + Reactive.Peek(Ignored)
end)
assert(Reactive.Peek(Nontracking) == 7)
Ignored:Set(10)
assert(Reactive.Peek(Nontracking) == 7 and NontrackingCalls == 1)
Number:Set(6)
assert(Reactive.Peek(Nontracking) == 16 and NontrackingCalls == 2)
local Data = {Count = 1}
local TableValue = Scope:Value(Data)
local Count = Scope:Computed(function(Use) return Use(TableValue).Count end)
assert(Reactive.Peek(Count) == 1)
Data.Count = 2
assert(Reactive.Peek(Count) == 1, "nested table mutation is not automatically observable")
TableValue:Set(Data)
assert(Reactive.Peek(Count) == 2, "plain mutable table reassignment invalidates")
local Nan = Scope:Value(0/0)
local NanCalls = 0
local IsNan = Scope:Computed(function(Use) NanCalls += 1; local X = Use(Nan); return X ~= X end)
assert(Reactive.Peek(IsNan))
Nan:Set(0/0)
assert(Reactive.Peek(IsNan) and NanCalls == 1)
local Frozen = table.freeze({})
local FrozenValue = Scope:Value(Frozen)
local FrozenCalls = 0
local FrozenRead = Scope:Computed(function(Use) FrozenCalls += 1; return Use(FrozenValue) end)
assert(Reactive.Peek(FrozenRead) == Frozen)
FrozenValue:Set(Frozen)
assert(Reactive.Peek(FrozenRead) == Frozen and FrozenCalls == 1)
Scope:Destroy()
assert(not pcall(Reactive.Peek, Number))
assert(not pcall(function() Number:Set(1) end))
Scope:Destroy()
game:SetAttribute("CorePassed", true)
)");
	Check(Test.Flag("CorePassed"), "core authored semantics complete");
}

void DynamicAndDiamond() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local Choice, Left, Right = Scope:Value(true), Scope:Value(2), Scope:Value(20)
local SelectedCalls = 0
local Selected = Scope:Computed(function(Use)
    SelectedCalls += 1
    return if Use(Choice) then Use(Left) else Use(Right)
end)
assert(Reactive.Peek(Selected) == 2 and SelectedCalls == 1)
Right:Set(30)
assert(Reactive.Peek(Selected) == 2 and SelectedCalls == 1)
Choice:Set(false)
assert(Reactive.Peek(Selected) == 30 and SelectedCalls == 2)
Left:Set(7)
assert(Reactive.Peek(Selected) == 30 and SelectedCalls == 2, "old dependency must unlink")
local Source = Scope:Value(1)
local SharedCalls = 0
local Shared = Scope:Computed(function(Use) SharedCalls += 1; return Use(Source) * 2 end)
local A = Scope:Computed(function(Use) return Use(Shared) + 1 end)
local B = Scope:Computed(function(Use) return Use(Shared) + 2 end)
local Diamond = Scope:Computed(function(Use) return Use(A) + Use(B) end)
assert(Reactive.Peek(Diamond) == 7 and SharedCalls == 1)
Source:Set(2); Source:Set(3)
assert(SharedCalls == 1, "unobserved invalidation must not execute callbacks")
assert(Reactive.Peek(Diamond) == 15 and SharedCalls == 2)
local Chain = Source
for Index = 1, 48 do
    local Previous = Chain
    Chain = Scope:Computed(function(Use) return Use(Previous) + 1 end)
end
assert(Reactive.Peek(Chain) == 51)
Source:Set(4)
assert(Reactive.Peek(Chain) == 52 and Reactive.Peek(Diamond) == 19)
Scope:Destroy()
game:SetAttribute("DynamicPassed", true)
)");
	Check(Test.Flag("DynamicPassed"), "dynamic dependencies and diamond sharing complete");
}

void ObserversAndBatch() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local A, B = Scope:Value(1), Scope:Value(2)
local Sum = Scope:Computed(function(Use) return Use(A) + Use(B) end)
local Calls = 0
local Disconnect
Disconnect = Scope:Observer(Sum):OnBind(function()
    Calls += 1
    if Calls == 1 then assert(Reactive.Peek(Sum) == 3)
    else
        assert(Calls == 2 and Reactive.Peek(Sum) == 30)
        Disconnect()
        A:Set(99)
        game:SetAttribute("ObserverPassed", true)
    end
end)
assert(Calls == 1, "OnBind initial callback is immediate")
Reactive.Batch(function()
    A:Set(10)
    Reactive.Batch(function() B:Set(20) end)
    assert(Reactive.Peek(Sum) == 30 and Calls == 1)
end)
assert(Calls == 1, "sink delivery waits for an eligible step")
Scope:OnCleanup(function() game:SetAttribute("ObserverCleaned", true) end)
game:GetAttributeChangedSignal("FinishObserver"):Once(function() Scope:Destroy() end)
)");
	Check(!Test.Flag("ObserverPassed"), "observers are deferred before the runtime safe point");
	Test.Flush();
	Check(Test.Flag("ObserverPassed"), "batch coalesces related source writes into one completed derived view");
	Test.Flush();
	(void)Test.World->ApplyAttributeMutation("FinishObserver", WireValue(true));
	Check(Test.Flag("ObserverCleaned"), "observer scope cleanup is deterministic");
}

void ErrorsCyclesAndPurity() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local Gate = Scope:Value(false)
local Value = Scope:Value(4)
local Derived = Scope:Computed(function(Use)
    if Use(Gate) then error("expected computed failure") end
    return Use(Value) * 2
end)
assert(Reactive.Peek(Derived) == 8)
Gate:Set(true)
assert(not pcall(Reactive.Peek, Derived), "failed computation cannot expose its prior result as fresh")
Gate:Set(false); Value:Set(6)
assert(Reactive.Peek(Derived) == 12, "failure must not leave evaluating state or stale dependency bookkeeping")
local Failed = Scope:Computed(function() error("expected initial failure") end)
assert(not pcall(Reactive.Peek, Failed))
local Cycle
Cycle = Scope:Computed(function(Use) return Use(Cycle) end)
assert(not pcall(Reactive.Peek, Cycle))
local Choice = Scope:Value(false)
local First, Second
First = Scope:Computed(function(Use) return if Use(Choice) then Use(Second) else 3 end)
Second = Scope:Computed(function(Use) return Use(First) + 1 end)
assert(Reactive.Peek(Second) == 4)
Choice:Set(true)
assert(not pcall(Reactive.Peek, Second))
Choice:Set(false)
assert(Reactive.Peek(Second) == 4, "dynamic cycle recovery must leave a reusable graph")
local Mutation = Scope:Computed(function() Value:Set(99); return 0 end)
assert(not pcall(Reactive.Peek, Mutation) and Reactive.Peek(Value) == 6)
local Target = Instance.new("Folder")
Target.Parent = game
local Write = Scope:Computed(function() Target.Name = "Forbidden"; return 0 end)
assert(not pcall(Reactive.Peek, Write) and Target.Name ~= "Forbidden")
local Yielding = Scope:Computed(function() task.wait(); return 0 end)
assert(not pcall(Reactive.Peek, Yielding))
local Effect = Scope:Computed(function() Scope:Observer(Value); return 0 end)
assert(not pcall(Reactive.Peek, Effect))
Scope:Destroy()
Target:Destroy()
game:SetAttribute("ErrorsPassed", true)
)");
	Check(Test.Flag("ErrorsPassed"), "error/cycle/purity controls recover without authoritative effects");
	Test.Run(R"(
local Scope = Reactive.Scope()
local State = Scope:Value(1)
Scope:Observer(State):OnChange(function() error("expected deferred observer failure") end)
Scope:OnCleanup(function() game:SetAttribute("ErrorObserverCleaned", true) end)
game:GetAttributeChangedSignal("CleanupErrorObserver"):Once(function() Scope:Destroy() end)
State:Set(2)
)");
	Test.Flush();
	Check(!Test.Diagnostics.empty(), "deferred observer failures use the runtime diagnostic route");
	(void)Test.World->ApplyAttributeMutation("CleanupErrorObserver", WireValue(true));
	Check(Test.Flag("ErrorObserverCleaned"), "a failing observer leaves its owner scope explicitly disposable");
}

void ScopeAndCreatorRetirement() {
	Host Test;
	Test.SharedModule();
	auto Owner = Test.Run(R"(
local Store = require("@game/ReactiveShared")
local Scope = Reactive.Scope()
local Order = {}
Scope:OnCleanup(function() table.insert(Order, "outer-first") end)
local Inner = Scope:Scope()
Inner:OnCleanup(function() table.insert(Order, "inner-first") end)
Inner:OnCleanup(function() table.insert(Order, "inner-last") end)
Scope:OnCleanup(function() table.insert(Order, "outer-last") end)
Scope:Destroy()
assert(table.concat(Order, ",") == "outer-last,inner-last,inner-first,outer-first")
local Lifetime = Reactive.Scope()
Store.Scope = Lifetime
Store.State = Lifetime:Value(4)
Lifetime:Observer(Store.State):OnChange(function() game:SetAttribute("RetiredObserverFired", true) end)
Lifetime:OnCleanup(function() game:SetAttribute("CreatorCleaned", true) end)
Store.State:Set(5)
)");
	Check(Owner->GetOwnedReactiveScopeCount() == 1, "live creating execution owns its root scope");
	Owner->SetEnabled(false);
	Check(!Test.Flag("CreatorCleaned"), "implicit creator retirement suppresses arbitrary user cleanup");
	const auto Graph = Test.Runtime.Script->GetExistingReactiveRuntime();
	Check(Graph && Graph->GetStatistics().LiveNodes == 0 && Graph->GetStatistics().LiveScopes == 0 &&
		Graph->GetLuaReferenceCount() == 0 && Owner->GetOwnedReactiveScopeCount() == 0,
		"creator retirement deterministically releases native graph ownership and Lua roots");
	Test.Flush();
	Check(!Test.Flag("RetiredObserverFired"), "creator retirement suppresses already queued callbacks");
	Test.Run(R"(
local Store = require("@game/ReactiveShared")
assert(not pcall(Reactive.Peek, Store.State))
assert(not pcall(function() Store.State:Set(6) end))
Store.Scope:Destroy()
Store.State, Store.Scope = nil, nil
game:SetAttribute("RetirementPassed", true)
)");
	Check(Test.Flag("RetirementPassed"), "retained userdata does not resurrect retired state");
}

void CallbackAuthorityAndReentry() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local A = Scope:Value(1)
local Calls = 0
Scope:Observer(A):OnChange(function()
    Calls += 1
    if Calls == 1 then A:Set(3) end
    if Reactive.Peek(A) == 3 then game:SetAttribute("ReentryPassed", true) end
end)
local Link = game:GetAttributeChangedSignal("EngineChange"):Connect(function() A:Set(2) end)
Scope:OnCleanup(function() Link:Disconnect() end)
Scope:OnCleanup(function() game:SetAttribute("ShutdownCleaned", true) end)
)");
	(void)Test.World->ApplyAttributeMutation("EngineChange", WireValue(true));
	Check(!Test.Flag("ReentryPassed"), "Engine-originated changes invalidate before observer delivery");
	for (int Wave = 0; Wave < 3; ++Wave) Test.Flush();
	Check(Test.Flag("ReentryPassed"), "observer writes form a later bounded propagation wave");
	const auto Graph = Test.Runtime.Script->GetExistingReactiveRuntime();
	Test.Runtime.Script->ShutdownRuntime();
	Check(!Test.Flag("ShutdownCleaned"), "VM retirement suppresses arbitrary user cleanup callbacks");
	Check(Graph && Graph->GetStatistics().LiveNodes == 0 && Graph->GetStatistics().LiveScopes == 0 &&
		Graph->GetLuaReferenceCount() == 0, "VM retirement releases graph nodes and registry roots");
}

int WithReadOnlyAuthority(lua_State *L) {
	return InvokeNativeCallback(L, [&] {
		luaL_checktype(L, 1, LUA_TFUNCTION);
		auto Context = GetCurrentScriptSecurityContext();
		Context.Capabilities = {ScriptCapability::ReadDataModel};
		ScriptSecurityScope Authority(Context);
		lua_pushvalue(L, 1);
		if (CallGameplay(L, 0, 0) != LUA_OK)
			throw std::runtime_error(lua_tostring(L, -1) ? lua_tostring(L, -1) : "read-only registration failed");
		return 0;
	});
}

void RegistrationAuthority() {
	Host Test;
	lua_pushcfunction(Test.Runtime.Script->L, WithReadOnlyAuthority, "ReactiveTest.WithReadOnlyAuthority");
	lua_setglobal(Test.Runtime.Script->L, "WithReadOnlyAuthority");
	Test.SharedModule();
	auto Owner = Test.Run(R"(
local Store = require("@game/ReactiveShared")
local Scope = Reactive.Scope()
local State = Scope:Value(1)
Store.Scope, Store.State = Scope, State
local RestrictedResult = false
WithReadOnlyAuthority(function()
    Scope:Observer(State):OnChange(function()
        local Wrote = pcall(function() game:SetAttribute("UnexpectedNarrowWrite", true) end)
        RestrictedResult = not Wrote and Reactive.Peek(State) == 2
    end)
end)
game:GetAttributeChangedSignal("CheckNarrowAuthority"):Once(function()
    assert(RestrictedResult, "native flush must preserve registration authority, not scope or frame rights")
    assert(game:GetAttribute("UnexpectedNarrowWrite") == nil)
    game:SetAttribute("NarrowAuthorityPassed", true)
end)
)");
	Test.Run(R"(
local Store = require("@game/ReactiveShared")
assert(Reactive.Peek(Store.State) == 1)
assert(not pcall(function() Store.Scope:Computed(function() return 1 end) end))
assert(not pcall(function() Store.Scope:Observer(Store.State) end))
assert(not pcall(function() Store.Scope:OnCleanup(function() end) end))
assert(not pcall(function() Store.Scope:Scope() end))
Store.State:Set(2)
game:SetAttribute("CrossScriptReadWritePassed", Reactive.Peek(Store.State) == 2)
)");
	Test.Flush();
	(void)Test.World->ApplyAttributeMutation("CheckNarrowAuthority", WireValue(true));
	Check(Test.Flag("NarrowAuthorityPassed") && Test.Flag("CrossScriptReadWritePassed") &&
		!Test.Flag("UnexpectedNarrowWrite"), "registration ownership and captured narrower rights survive native delivery");
	Owner->SetEnabled(false);
}

void TrackingEscapeAndEqualityPurity() {
	Host Test;
	Test.Run(R"(
local Scope = Reactive.Scope()
local State = Scope:Value(1)
local SavedUse
local Escaped = Scope:Computed(function(Use) SavedUse = Use; return Use(State) end)
assert(Reactive.Peek(Escaped) == 1)
assert(not pcall(SavedUse, State) and not pcall(Reactive.Use, State))
local OuterUse
local Inner = Scope:Computed(function(Use)
    assert(not pcall(OuterUse, State), "an outer evaluation's Use cannot act inside the nested evaluation")
    assert(not pcall(SavedUse, State), "a completed evaluation's Use cannot acquire new dependencies")
    return Use(State) + 1
end)
local Outer = Scope:Computed(function(Use) OuterUse = Use; return Use(Inner) + 1 end)
assert(Reactive.Peek(Outer) == 3)
local Yielding = Scope:Computed(function() coroutine.yield("blocked"); return 7 end)
assert(not pcall(Reactive.Peek, Yielding), "raw coroutine yielding cannot suspend a native computation")

local Signal = game:GetAttributeChangedSignal("EqualityUnexpectedSignal")
local function RejectEqualityEffect(Action)
    local Attempts = 0
    local Meta = {__eq = function() Attempts += 1; Action(); return true end}
    local Original = setmetatable({}, Meta)
    local Value = Scope:Value(Original)
    assert(not pcall(function() Value:Set(setmetatable({}, Meta)) end))
    assert(Attempts == 1 and rawequal(Reactive.Peek(Value), Original), "failed equality leaves the prior value committed")
end
RejectEqualityEffect(function() State:Set(99) end)
RejectEqualityEffect(function() game:SetAttribute("UnexpectedEqualityMutation", true) end)
RejectEqualityEffect(function() task.defer(function() game:SetAttribute("UnexpectedEqualityTask", true) end) end)
RejectEqualityEffect(function() Signal:Connect(function() game:SetAttribute("UnexpectedEqualityConnection", true) end) end)
RejectEqualityEffect(function() coroutine.yield("blocked equality") end)
RejectEqualityEffect(function() Reactive.Use(State) end)
assert(Reactive.Peek(State) == 1)

local Hidden = Scope:Value(5)
local Nested = Scope:Computed(function(Use) return Use(Hidden) * 2 end)
local Gate = Scope:Value(0)
local Evaluations, Equalities = 0, 0
local Meta = {__eq = function(A, B)
    Equalities += 1
    assert(not pcall(Reactive.Use, Hidden), "equality has no implicit tracking context")
    assert(Reactive.Peek(Nested) == Reactive.Peek(Hidden) * 2, "nested computed tracking remains valid")
    return A.Key == B.Key
end}
local Compared = Scope:Computed(function(Use)
    Evaluations += 1
    return setmetatable({Key = Use(Gate) % 2}, Meta)
end)
local Original = Reactive.Peek(Compared)
Gate:Set(2)
assert(rawequal(Reactive.Peek(Compared), Original) and Equalities == 1 and Evaluations == 2)
Hidden:Set(6)
assert(rawequal(Reactive.Peek(Compared), Original) and Evaluations == 2,
    "equality Peek must not attach its reads to the enclosing computed")
Scope:Destroy()
game:SetAttribute("TrackingAndEqualityPassed", true)
)");
	Test.Flush();
	(void)Test.World->ApplyAttributeMutation("EqualityUnexpectedSignal", WireValue(true));
	Check(Test.Flag("TrackingAndEqualityPassed") && !Test.Flag("UnexpectedEqualityMutation") &&
		!Test.Flag("UnexpectedEqualityTask") && !Test.Flag("UnexpectedEqualityConnection"),
		"tracking closures and equality cannot escape into effects or hidden dependencies");
}

void DetachedCallbackOwnership() {
	Host Test;
	// Authoring setters publish identity. Existing native Clone hydrates a fresh
	// exact Script allocation under journal suppression, without a new identity.
	auto Prototype = std::make_shared<Script>();
	Prototype->SetArchivable(true);
	Prototype->SetRunContext(Enums::RunContext::Server);
	Prototype->SetSource(R"(
local Scope = Reactive.Scope()
local State = Scope:Value(1)
local Results = {}
task.defer(function()
    Results.Ran = true
    Results.Created, Results.CreateError = pcall(Reactive.Scope)
    Results.Registered, Results.RegisterError = pcall(function() Scope:Value(3) end)
    Results.Wrote, Results.WriteError = pcall(function() State:Set(2) end)
end)
game:GetAttributeChangedSignal("CheckDetachedCallback"):Once(function()
    assert(Results.Ran, "detached deferred callback did not execute")
    assert(not Results.Created, "unresolved deferred callback unexpectedly created a root scope")
    assert(not Results.Registered, "unresolved deferred callback unexpectedly registered through an owned scope")
    assert(Results.Wrote, "ordinary state write failed: " .. tostring(Results.WriteError))
    assert(Reactive.Peek(State) == 2, "detached callback write did not reach the existing state")
    assert(not pcall(Reactive.Scope), "detached signal callbacks also lack recoverable creating identity")
    game:SetAttribute("DetachedCallbackPassed", true)
end)
game:SetAttribute("DetachedRootPassed", true)
)");
	auto Owner = std::dynamic_pointer_cast<Script>(Prototype->Clone());
	Check(static_cast<bool>(Owner), "bootstrap fixture clone preserves exact Script class");
	{
		std::scoped_lock Identity(Owner->IdentityMutex);
		Check(!Owner->Id.IsValid(), "detached bootstrap fixture must begin without published Script identity");
	}
	Test.Runtime.Script->RunBootstrapScript(Owner);
	Check(Owner->Status == ScriptStatus::Finished && Test.Flag("DetachedRootPassed"),
		"direct detached bootstrap root retains its managed Script owner");
	Test.Flush();
	(void)Test.World->ApplyAttributeMutation("CheckDetachedCallback", WireValue(true));
	Check(Test.Flag("DetachedCallbackPassed"), "unresolved detached callbacks fail closed but retain ordinary state access");
	Owner->SetEnabled(false);
	const auto Graph = Test.Runtime.Script->GetExistingReactiveRuntime();
	Check(Graph && Graph->GetStatistics().LiveScopes == 0 && Graph->GetLuaReferenceCount() == 0,
		"detached owner retirement releases the scope despite rejected callback registrations");
}

void PlayAndStop() {
	auto Authoring = std::make_shared<DataModel>();
	auto Source = std::make_shared<Script>();
	Source->SetRunContext(Enums::RunContext::Server);
	Source->SetSource(R"(
local Scope = Reactive.Scope()
local State = Scope:Value(1)
local Doubled = Scope:Computed(function(Use) return Use(State) * 2 end)
Scope:Observer(Doubled):OnChange(function()
    assert(Reactive.Peek(Doubled) == 4)
    game:SetAttribute("ReactivePlayPassed", true)
end)
State:Set(2)
)");
	Source->SetParent(Authoring);
	Authoring->MarkPersistenceSubtreeArchivable();
	std::shared_ptr<Instance> Root = Authoring;
	const auto Serialized = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
	for (int Cycle = 0; Cycle < 3; ++Cycle) {
		PlaySession Session({static_cast<std::uint64_t>(9100 + Cycle)}, Serialized,
			InstanceSerialization::InstanceFormat::Json, {}, 800, 600, 1);
		for (int Step = 0; Step < 3; ++Step) Session.Step();
		for (const auto &Diagnostic : Session.DrainDiagnostics())
			if (Diagnostic.Severity == "Error") std::cerr << "[Reactive:Play] " << Diagnostic.Message << '\n';
		Check(Session.GetWorld()->GetAttributeValue("ReactivePlayPassed") == WireValue(true),
			"actual Studio Play runtime executes the reactive graph");
		Check(!Authoring->GetAttributeValue("ReactivePlayPassed"), "authoring graph remains isolated");
		Session.Stop();
		Check(Session.GetState() == PlaySessionState::Stopped, "Stop retires the VM before next Play");
	}
}

void CreatorExamples() {
	Host Test;
	for (const auto &[Name, Context] : std::vector<std::pair<const char *, Enums::RunContext>>{
		{"ReactiveState.server.luau", Enums::RunContext::Server},
		{"ReactivePresentation.client.luau", Enums::RunContext::Client}}) {
		std::ifstream Input(std::filesystem::path(GARGANTUAN_REACTIVE_EXAMPLE_ROOT) / Name);
		Check(static_cast<bool>(Input), "actual authored example file exists");
		const std::string Source((std::istreambuf_iterator<char>(Input)), std::istreambuf_iterator<char>());
		Test.Run(Source, Context);
	}
	for (int Step = 0; Step < 3; ++Step) Test.Flush();
	Check(Test.Flag("ReactiveStateExamplePassed"), "server example completed its batched state decisions");
	const auto Player = Test.Runtime.Players->GetLocalPlayer().value();
	const auto Gui = Player->GetPlayerGui().value()->FindFirstChild("ReactivePresentation", false);
	Check(Gui && Gui->GetAttributeValue("ReactivePresentationPassed") == WireValue(true),
		"client example observes local presentation without a property-binding abstraction");
}
} // namespace

int main() {
	struct SdlCleanup { ~SdlCleanup() { SDL_Quit(); } } Cleanup;
	try {
		BootstrapNativeRuntimeSchema();
		const auto Run = [](const char *Name, void (*Test)()) {
			if (const char *Only = std::getenv("GARGANTUAN_REACTIVE_TEST_PREFIX");
				Only && !std::string_view(Name).starts_with(Only)) return;
			std::cout << "[Reactive:Test] BEGIN " << Name << std::endl;
			Test();
			std::cout << "[Reactive:Test] PASS " << Name << std::endl;
		};
		Run("UnusedRuntime", UnusedRuntime);
		Run("CoreSemantics", CoreSemantics);
		Run("DynamicAndDiamond", DynamicAndDiamond);
		Run("ObserversAndBatch", ObserversAndBatch);
		Run("ErrorsCyclesAndPurity", ErrorsCyclesAndPurity);
		Run("ScopeAndCreatorRetirement", ScopeAndCreatorRetirement);
		Run("CallbackAuthorityAndReentry", CallbackAuthorityAndReentry);
		Run("RegistrationAuthority", RegistrationAuthority);
		Run("TrackingEscapeAndEqualityPurity", TrackingEscapeAndEqualityPurity);
		Run("DetachedCallbackOwnership", DetachedCallbackOwnership);
		Run("PlayAndStop", PlayAndStop);
		Run("CreatorExamples", CreatorExamples);
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << Error.what() << '\n';
		return 1;
	}
}
