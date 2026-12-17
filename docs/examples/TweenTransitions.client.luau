-- Client Script. Run after the local PlayerGui exists.
local Players = game:GetService("Players")
local TweenService = game:GetService("TweenService")
local Player = Players.LocalPlayer
if not Player or not Player.PlayerGui then
	warn("[Tween:Example] Local PlayerGui is not ready")
	return
end

local Root = Instance.new("ScreenGui")
Root.Name = "TweenTransitions"
Root.Parent = Player.PlayerGui
local Panel = Instance.new("Frame")
Panel.Size = UDim2.fromOffset(280, 140)
Panel.Position = UDim2.new(0.5, -140, 0.5, -70)
Panel.Opacity = 0
Panel.Parent = Root
local Button = Instance.new("TextButton")
Button.Text = "Toggle danger"
Button.Size = UDim2.fromOffset(220, 44)
Button.Position = UDim2.fromOffset(30, 48)
Button.Parent = Panel

local function Transition(Target, Goals)
	local Tween = TweenService:Create(Target, TweenInfo.new(0.2), Goals)
	Tween.Completed:Once(function()
		Tween:Destroy()
	end)
	Tween:Play()
end

Transition(Panel, { Opacity = 1, Position = UDim2.new(0.5, -140, 0.5, -90) })
Button.PointerEnter:Connect(function()
	Transition(Button, { BackgroundColor3 = Color3.fromRGB(80, 140, 220), Rotation = 2 })
end)
Button.PointerLeave:Connect(function()
	Transition(Button, { BackgroundColor3 = Color3.new(1, 1, 1), Rotation = 0 })
end)

-- Ordinary state observation drives presentation; no reactive library required.
local function PresentDanger()
	local Danger = script:GetAttribute("Danger") == true
	Transition(Panel, {
		BackgroundColor3 = if Danger then Color3.fromRGB(160, 35, 35) else Color3.fromRGB(35, 55, 85),
		BackgroundTransparency = if Danger then 0 else 0.2,
	})
end
script:GetAttributeChangedSignal("Danger"):Connect(PresentDanger)
Button.Activated:Connect(function()
	script:SetAttribute("Danger", script:GetAttribute("Danger") ~= true)
end)
PresentDanger()

-- An explicitly retained repeating handle can be paused, resumed or cancelled.
local Pulse = TweenService:Create(Button, TweenInfo.new(0.8, Enum.EasingStyle.Sine,
	Enum.EasingDirection.InOut, -1, true), { TextTransparency = 0.4 })
Pulse:Play()
Root.Destroying:Connect(function()
	Pulse:Destroy()
end)
