-- Client Script: an observer updates an ordinary local GUI explicitly.
local Player = game:GetService("Players").LocalPlayer
assert(Player and Player.PlayerGui, "Run after local PlayerGui is ready")
local Root = Instance.new("ScreenGui")
Root.Name = "ReactivePresentation"
Root.Parent = Player.PlayerGui
local Label = Instance.new("TextLabel")
Label.Size = UDim2.fromOffset(260, 40)
Label.Parent = Root
local Scope = Reactive.Scope()
local Coins, Multiplier = Scope:Value(10), Scope:Value(2)
local Reward = Scope:Computed(function(Use) return Use(Coins) * Use(Multiplier) end)
Scope:Observer(Reward):OnBind(function()
	Label.Text = string.format("Reward: %d", Reactive.Peek(Reward))
	if Reactive.Peek(Reward) == 45 then
		Root:SetAttribute("ReactivePresentationPassed", true)
		Scope:Destroy()
	end
end)
Reactive.Batch(function()
	Coins:Set(15)
	Multiplier:Set(3)
end)
