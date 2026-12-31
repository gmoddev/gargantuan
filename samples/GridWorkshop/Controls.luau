-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
local Actions = game:GetService("ActionMap")
local Request = game:GetService("ReplicatedStorage").WorkshopAction
local World = game:GetService("Workspace")
local Players = game:GetService("Players")
local V, P, Layout = Vector3.new, Vector2.new, UDim2.new
local Bindings = {
	Actions:BindKey("WorkshopMine", Enum.KeyCode.E, 1, 101, true),
	Actions:BindKey("WorkshopPlace", Enum.KeyCode.B, 1, 101, true),
	Actions:BindKey("WorkshopReplace", Enum.KeyCode.R, 1, 101, true),
}

local Gui, Sight, Nameplate
local function Interface(Parent)
	Gui = Instance.new("ScreenGui")
	Gui.Name = "WorkshopTools"
	Gui.Parent = Parent
	local function Caption(Name, Text, X, Y, Width)
		local Item = Instance.new("TextLabel")
		Item.Name, Item.Text = Name, Text
		Item.BackgroundColor3 = Color3.fromRGB(16, 34, 49)
		Item.BackgroundTransparency = .06
		Item.TextColor3 = Color3.fromRGB(249, 243, 222)
		Item.TextSize = 16
		Item.Position = Layout(.5, X, 1, Y)
		Item.Size = UDim2.fromOffset(Width, 36)
		Item.Parent = Gui
		return Item
	end
	Nameplate = Caption("Target", "", -148, -96, 296)
	Nameplate.TextColor3 = Color3.fromRGB(249, 195, 89)
	Caption("Tools", "E   Mine      B   Place      R   Replace", -148, -58, 296)
	Sight = Instance.new("Frame")
	Sight.Name = "Sight"
	Sight.BackgroundTransparency = 1
	Sight.AnchorPoint = P(.5, .5)
	Sight.Parent = Gui
	for X = 0, 1 do
		for Y = 0, 1 do
			for _, Size in {P(9, 2), P(2, 9)} do
				local Line = Instance.new("Frame")
				Line.BackgroundColor3 = Color3.fromRGB(255, 199, 86)
				Line.Position = Layout(X, 0, Y, 0)
				Line.AnchorPoint = P(X, Y)
				Line.Size = UDim2.fromOffset(Size.X, Size.Y)
				Line.Parent = Sight
			end
		end
	end
end

-- Preview the replicated view. No results from this ray are sent to the server.
local Params = RaycastParams.new()
Params.IncludeBlockGrids, Params.IncludeTerrain = true, true
Params.FilterType = Enum.RaycastFilterType.Exclude
local LastAvatar
local function ReadWear(Quarry, Cell)
	return Quarry:GetValue(Cell, "wear")
end
local function Aim(Avatar, Camera)
	local Quarry = World:FindFirstChild("Quarry")
	local Reach = Quarry and Quarry:GetAttribute("ToolReach")
	if not Reach or not Avatar.RootPart or Avatar.RootPart.SpatialRegion then return end
	if LastAvatar ~= Avatar then
		Params.FilterDescendantsInstances = {Avatar}
		LastAvatar = Avatar
	end
	local Ray = World:Raycast(Avatar.Position + V(0, .4, 0), Avatar.CFrame.LookVector * Reach, Params)
	if not Ray or Ray.Instance ~= Quarry or not Ray.GridHit then return end
	local Hit = Ray.GridHit
	local Point = Quarry:CellToWorld(Hit.Cell) + Hit.Normal * (Quarry.CellSize / 2)
	local Local = Camera.CFrame:PointToObjectSpace(Point)
	if Local.Z >= -.1 then return end
	local Span = -2 * Local.Z * math.tan(math.rad(Camera.FieldOfView) / 2)
	-- The GUI has the resolved Play dimensions even before a window resize.
	local View = Gui.AbsoluteSize
	if View.X <= 0 or View.Y <= 0 then return end
	local X, Y = .5 + Local.X * View.Y / (Span * View.X), .5 - Local.Y / Span
	if X < 0 or X > 1 or Y < 0 or Y > 1 then return end
	local Size = math.clamp(View.Y * Quarry.CellSize / Span * .8, 22, 72)
	Sight.Size = UDim2.fromOffset(Size, Size)
	Sight.Position = Layout(X, 0, Y, 0)
	local Name = Hit.Block.Definition
	local Total = Quarry:GetAttribute("Hardness_" .. Name)
	if Total then
		-- Metadata and the public wear channel can arrive in different packets.
		local Ready, Wear = pcall(ReadWear, Quarry, Hit.Cell)
		if Ready then Name = string.format("%s   %d/%d", Name, Wear, Total) end
	end
	return string.format("%s     |     %d, %d, %d", Name, Hit.Cell.X, Hit.Cell.Y, Hit.Cell.Z)
end

local Render = game:GetService("RunService").PreRender:Connect(function()
	local Player = Players.LocalPlayer
	local Actor = Player and Player.Character
	local Camera = World.CurrentCamera
	if not Actor or not Camera then
		if Gui and not Gui.Destroyed then Gui.Enabled = false end
		return
	end
	-- Preserve the runtime's orbit angles. A shoulder offset uncovers the
	-- first few cells of the wall that the centered avatar would hide.
	local Yaw, Pitch = math.rad(Camera.Yaw), math.rad(Camera.Pitch)
	local Behind = V(math.sin(Yaw), 0, math.cos(Yaw))
	local Right = V(math.cos(Yaw), 0, -math.sin(Yaw))
	local Focus = Actor.Position + V(0, 2, 0) + Right * 3 - Behind * 3
	local Boom = Behind * 8.75 + Right * 2.8
	Camera.CFrame = CFrame.new(Focus + Boom * math.cos(Pitch) + V(0, math.sin(Pitch) * Boom.Magnitude, 0), Focus)
	if not Player.PlayerGui then return end
	if not Gui or Gui.Destroyed then Interface(Player.PlayerGui) end
	Gui.Enabled = true
	local Target = Aim(Actor, Camera)
	Sight.Visible = Target ~= nil
	Nameplate.Text = Target or "Face the quarry to aim"
end)

local Sequence = 0
local Input = Actions.ActionBegan:Connect(function(Name)
	if Name ~= "WorkshopMine" and Name ~= "WorkshopPlace" and Name ~= "WorkshopReplace" then return end
	Sequence += 1
	Request:TryFireServer("Aim", Sequence, string.sub(Name, 9))
end)
local Reply = Request.OnClientEvent:Connect(function(Kind, Value)
	if Kind == "Target" then Request:TryFireServer("Confirm", Value)
	elseif Kind == "Result" then print("[GridWorkshop:Result] " .. Value) end
end)
script.Destroying:Connect(function()
	Input:Disconnect()
	Reply:Disconnect()
	Render:Disconnect()
	if Gui and not Gui.Destroyed then Gui:Destroy() end
	for _, Id in Bindings do Actions:Unbind(Id) end
end)
