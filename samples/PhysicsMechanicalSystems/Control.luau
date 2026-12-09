-- Replaceable gameplay policy. The native engine owns all mechanism solving.
local World = game:GetService("Workspace")
local Players = game:GetService("Players")
local Run = game:GetService("RunService")
local Actions = game:GetService("ActionMap")
local Remote = game:GetService("ReplicatedStorage").PhysicsDrive
local Owner = nil
local Time = 0
local LastInput = -1
local Throttle = 0
local Steering = 0
local Bindings = {
	Actions:BindKey("PhysicsForward", Enum.KeyCode.Up, 1, 220, true),
	Actions:BindKey("PhysicsReverse", Enum.KeyCode.Down, 1, 220, true),
	Actions:BindKey("PhysicsLeft", Enum.KeyCode.Left, 1, 220, true),
	Actions:BindKey("PhysicsRight", Enum.KeyCode.Right, 1, 220, true),
}
local Input = Remote.OnPlayerEvent:Connect(function(Player, Forward, Turn)
	if typeof(Forward) ~= "number" or typeof(Turn) ~= "number" or
		Forward ~= Forward or Turn ~= Turn or math.abs(Forward) > 1 or math.abs(Turn) > 1 then return end
	local Vehicle = World:FindFirstChild("PhysicsVehicle")
	local Avatar = Player and Player.Character
	if not Vehicle or not Avatar or not Avatar.RootPart then return end
	if Owner ~= Player then
		if Owner and Time - LastInput < 0.4 then return end
		if (Avatar.RootPart.Position - Vehicle.Chassis.Position).Magnitude > 40 then return end
	end
	Owner, LastInput, Throttle, Steering = Player, Time, Forward, Turn
end)
local Removing = Players.PlayerRemoving:Connect(function(Player)
	if Player == Owner then
		Owner, Throttle, Steering = nil, 0, 0
		LastInput = -1
	end
end)
local Step = Run.PreSimulation:Connect(function(DeltaTime)
	Time += DeltaTime
	local Vehicle = World:FindFirstChild("PhysicsVehicle")
	if not Vehicle then return end
	if Players.LocalPlayer then
		Throttle = Actions:GetValue("PhysicsForward") - Actions:GetValue("PhysicsReverse")
		Steering = Actions:GetValue("PhysicsLeft") - Actions:GetValue("PhysicsRight")
	elseif not Owner or Owner.Destroyed or Time - LastInput > 0.4 then
		Owner, Throttle, Steering = nil, 0, 0
	end
	Vehicle:SetAttribute("Throttle", Throttle)
	Vehicle:SetAttribute("Steering", Steering)
end)
script.Destroying:Connect(function()
	Input:Disconnect()
	Removing:Disconnect()
	Step:Disconnect()
	for _, Binding in Bindings do Actions:Unbind(Binding) end
end)
