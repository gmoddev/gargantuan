-- SPDX-License-Identifier: MPL-2.0
-- One creating Script, equally chunked for both implementations. This fixture
-- does not alter the production execution budget or introduce property bindings.
local Store = require("@game/ReactiveBenchmarkStore")
local Api = if Store.Lane == "Native" then {
    Scope = Reactive.Scope,
    Peek = Reactive.Peek,
    Set = function(State, NewValue) State:Set(NewValue) end,
    Observe = function(Scope, State, Callback) return Scope:Observer(State):OnChange(Callback) end,
    Destroy = function(Scope) Scope:Destroy() end,
} else require("@game/FusionReference/Adapter")
local Scope = Api.Scope()
local Values = table.create(Store.Population)
Store.Values, Store.Scope = Values, Scope
local Creation = 0
for First = 1, Store.Population, 500 do
    local Start = os.clock()
    for Index = First, math.min(First + 499, Store.Population) do Values[Index] = Scope:Value(Index) end
    Creation += os.clock() - Start
    task.wait(0)
end
local Active = {}
for Index = 1, 16 do
    local State = Values[Index]
    Active[Index] = Scope:Computed(function(Use) return Use(State) * 2 end)
end
local Deep = Values[1]
for _ = 1, 32 do
    local Prior = Deep
    Deep = Scope:Computed(function(Use) return Use(Prior) + 1 end)
end
local Wide = {}
for Index = 1, 32 do
    local Offset = Index
    Wide[Index] = Scope:Computed(function(Use) return Use(Values[1]) + Offset end)
end
local Sink = Scope:Computed(function(Use)
    local Total = Use(Deep)
    for _, State in Active do Total += Use(State) end
    for _, State in Wide do Total += Use(State) end
    return Total
end)
Api.Peek(Sink)
local ObserverValue = Scope:Value(0)
Store.ObserverCalls, Store.ObserverChecksum = 0, 0
Api.Observe(Scope, ObserverValue, function()
    Store.ObserverCalls += 1
    Store.ObserverChecksum += Api.Peek(ObserverValue)
end)
Store.SetObserver = function(Value) Api.Set(ObserverValue, Value) end
Store.CreationSeconds = Creation
Store.ActiveSeconds, Store.Checksum = {}, 0
Store.Ready = true
game:SetAttribute("ReactiveCreationSeconds", Creation)
game:SetAttribute("ReactiveReady", true)
while game:GetAttribute("ReactiveAction") ~= "Measure" do
    game:GetAttributeChangedSignal("ReactiveAction"):Wait()
end
for Trial = 1, 7 do
    local Start = os.clock()
    for Round = 1, 500 do
        Api.Set(Values[(Round - 1) % 16 + 1], Round + Trial * 1000)
        Store.Checksum += Api.Peek(Sink)
    end
    local Seconds = os.clock() - Start
    table.insert(Store.ActiveSeconds, Seconds)
    game:SetAttribute("ReactiveSample" .. Trial, Seconds)
    task.wait(0)
end
local Small = Api.Scope()
local A, B, Gate = Small:Value(1), Small:Value(2), Small:Value(false)
local Computations = {}
local Start = os.clock()
for Index = 1, 256 do
    Computations[Index] = Small:Computed(function(Use) return Use(A) + Use(B) end)
end
Store.ComputedCreationSeconds = os.clock() - Start
Start = os.clock()
for _, State in Computations do assert(Api.Peek(State) == 3) end
Store.DependencyRegistrationSeconds = os.clock() - Start
local Dynamic = Small:Computed(function(Use) return if Use(Gate) then Use(A) else Use(B) end)
Api.Peek(Dynamic)
Start = os.clock()
for Round = 1, 500 do
    local Choice = Round % 2 == 0
    Api.Set(Gate, Choice)
    assert(Api.Peek(Dynamic) == (if Choice then 1 else 2))
end
Store.DynamicReplacementSeconds = os.clock() - Start
Api.Destroy(Small)
game:SetAttribute("ReactiveComputedCreationSeconds", Store.ComputedCreationSeconds)
game:SetAttribute("ReactiveDependencyRegistrationSeconds", Store.DependencyRegistrationSeconds)
game:SetAttribute("ReactiveDynamicReplacementSeconds", Store.DynamicReplacementSeconds)
local Churn = 0
for _ = 1, 10 do
    local Start = os.clock()
    for _ = 1, 10 do
        local Short = Api.Scope()
        local A = Short:Value(1)
        local B = Short:Computed(function(Use) return Use(A) + 1 end)
        assert(Api.Peek(B) == 2)
        Api.Destroy(Short)
    end
    Churn += os.clock() - Start
    task.wait(0)
end
Store.ChurnSeconds = Churn
Store.Measured = true
game:SetAttribute("ReactiveChurnSeconds", Churn)
game:SetAttribute("ReactiveChecksum", Store.Checksum)
game:SetAttribute("ReactiveMeasured", true)
while game:GetAttribute("ReactiveAction") ~= "Destroy" do
    game:GetAttributeChangedSignal("ReactiveAction"):Wait()
end
local Start = os.clock()
Api.Destroy(Scope)
Store.DestroySeconds = os.clock() - Start
Store.Values, Store.Scope = nil, nil
Store.Destroyed = true
game:SetAttribute("ReactiveDestroySeconds", Store.DestroySeconds)
game:SetAttribute("ReactiveDestroyed", true)
