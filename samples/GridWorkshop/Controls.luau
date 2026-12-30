-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
local Actions = game:GetService("ActionMap")
local Request = game:GetService("ReplicatedStorage").WorkshopAction
local Bindings = {
	Actions:BindKey("WorkshopMine", Enum.KeyCode.E, 1, 101, true),
	Actions:BindKey("WorkshopPlace", Enum.KeyCode.B, 1, 101, true),
	Actions:BindKey("WorkshopReplace", Enum.KeyCode.R, 1, 101, true),
}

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
	for _, Id in Bindings do Actions:Unbind(Id) end
end)
