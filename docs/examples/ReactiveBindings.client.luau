-- SPDX-License-Identifier: MPL-2.0
local Scope = Reactive.Scope()
local Count = Scope:Value(0)
local PlayerGui = game:GetService("Players").LocalPlayer.PlayerGui
local Gui = Scope:New("ScreenGui", {Name = "ReactiveCounter", Parent = PlayerGui})
Scope:New("TextButton", {
    Name = "Counter",
    Parent = Gui,
    Size = UDim2.fromOffset(200, 50),
    Text = Scope:Computed(function(Use)
        return "Count: " .. tostring(Use(Count))
    end),
    [Reactive.OnEvent("Activated")] = function()
        Count:Set(Reactive.Peek(Count) + 1)
    end,
})
-- The creating Script owns the scope. Disabling/restarting it destroys this UI.
