-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
local Mining = require("./Mining")
local Save = require("./WorkshopSave")
local Players = game:GetService("Players")
local ActionMap = game:GetService("ActionMap")
local Request = game:GetService("ReplicatedStorage").WorkshopAction
local World = game.Workspace
local Quarry = World.Quarry
local V, P = Vector3.new, Vector2.new

-- The server owns transform, tool, construction limits and permissions.
local Rules = {
	Power = 1, Hardness = {Stone = 2, Brick = 1}, Material = "Brick", Reach = 9, Interval = .12,
	Min = V(-5, 0, -7), MaxExclusive = V(6, 8, -2),
	Allowed = function(Player)
		return Player.Parent == Players and Player:GetAttribute("CanUsePickaxe") ~= false
	end,
	View = function(Player)
		local Avatar = Player.Character
		if not Avatar or not Avatar.RootPart or Avatar.RootPart.SpatialRegion then return nil end
		return Avatar.Position + V(0, .4, 0), Avatar.CFrame.LookVector, Avatar
	end,
}

local Pick = Mining.new(Quarry, Rules)
local Persist = Save.Open(Quarry, Rules)
local Board = Instance.new("BlockGrid")
Board.Name = "WorkMeter"
Board.CanQuery = false
Board.CanCollide = false
Board.CellSize = .5
Board.CFrame = CFrame.new(3, 2, -3)
Board.Parent = World
Board:DefineBlock("project:slate", {Color = Color3.fromRGB(31, 51, 78)})
Board:DefineBlock("project:brass", {Color = Color3.fromRGB(248, 184, 62)})
Board:DefineBlock("project:jade", {Color = Color3.fromRGB(47, 217, 168)})
local Meter = PixelGrid.new(Board, V(0, 0, 0), P(10, 4))
local function Draw(Fraction)
	local Paint = Meter:BeginEdit()
	Paint:Fill(P(0,0), P(10,4), "project:slate")
	Paint:DrawRect(P(0,0), P(10,4), "project:brass")
	local Width = math.round(8 * Fraction)
	if Width > 0 then Paint:Fill(P(1,1), P(1 + Width,3), "project:jade") end
	Paint:Commit()
end
Draw(0)

local Saving, Faulted = false, false
local function Apply(Player, Ticket)
	if Saving or Faulted then return "Paused" end
	local Code, Cell, Progress = Pick:Confirm(Player, Ticket)
	if Cell then
		Draw(Progress or (if Code == "Broken" then 1 else 0))
		if Persist then
			Saving = true
			local Ok, Problem = pcall(Persist)
			Saving = false
			if not Ok then
				Faulted = true
				warn("[GridWorkshop:Save] Paused after an unconfirmed save. Reopen before editing. " .. tostring(Problem))
				return "SaveUnconfirmed"
			end
		end
	end
	print("[GridWorkshop:Tool] " .. Code)
	return Code
end

local function Use(Player, Command, Number, Action)
	if Saving or Faulted or Player.Parent ~= Players then return end
	if Command == "Confirm" then
		Request:TryFireClient(Player, "Result", Apply(Player, Number))
	elseif Command == "Aim" then
		local Ticket, Reason = Pick:Prepare(Player, Number, Action)
		if Ticket then Request:TryFireClient(Player, "Target", Ticket)
		else Request:TryFireClient(Player, "Result", Reason) end
	end
end

local Remote = Request.OnPlayerEvent:Connect(Use)
local Sequence = 0
local Local = ActionMap.ActionBegan:Connect(function(Name)
	local Player = Players.LocalPlayer
	if not Player or Saving or Faulted or not string.match(Name, "^Workshop") then return end
	Sequence += 1
	local Ticket, Reason = Pick:Prepare(Player, Sequence, string.sub(Name, 9))
	if Ticket then Apply(Player, Ticket) else print("[GridWorkshop:Tool] " .. Reason) end
end)
local Leaving = Players.PlayerRemoving:Connect(function(Player) Pick:Forget(Player) end)
script.Destroying:Connect(function()
	Remote:Disconnect()
	Local:Disconnect()
	Leaving:Disconnect()
end)
print("[GridWorkshop:Tool] Ready. Face the rock. E mines, B builds, R replaces.")
