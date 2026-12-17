-- SPDX-License-Identifier: MPL-2.0
-- RX1 benchmark harness only. The referenced modules retain LICENSE.txt.
local Value = require("@game/FusionReference/State/Value")
local Computed = require("@game/FusionReference/State/Computed")
local Observer = require("@game/FusionReference/Graph/Observer")
local Peek = require("@game/FusionReference/State/peek")
local Scoped = require("@game/FusionReference/Memory/scoped")
local Cleanup = require("@game/FusionReference/Memory/doCleanup")
local External = require("@game/FusionReference/External")
local Deferred = {}
External.setExternalProvider({
    policies = {allowWebLinks = false},
    startScheduler = function() end,
    stopScheduler = function() end,
    doTaskImmediate = function(Callback) Callback() end,
    doTaskDeferred = function(Callback) table.insert(Deferred, Callback) end,
    logErrorNonFatal = function(Message) error("[Reactive:FusionReference] " .. Message) end,
    logWarn = function(Message) error("[Reactive:FusionReference] " .. Message) end,
})
return {
    Scope = function() return Scoped({Value = Value, Computed = Computed, Observer = Observer}) end,
    Peek = Peek,
    Set = function(State, NewValue) State:set(NewValue) end,
    Observe = function(Scope, State, Callback) return Scope:Observer(State):onChange(Callback) end,
    Destroy = Cleanup,
    Flush = function()
        local Pending = Deferred
        Deferred = {}
        for _, Callback in Pending do Callback() end
    end,
}
