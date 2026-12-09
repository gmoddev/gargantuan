local Actions = game:GetService("ActionMap")
local Remote = game:GetService("ReplicatedStorage").PhysicsDrive
local Run = game:GetService("RunService")
local Camera = game:GetService("Workspace").CurrentCamera
Camera.CameraType = Enum.CameraType.Freecam
Camera.CFrame = CFrame.new(Vector3.new(24, 36, 72), Vector3.new(-2, 3, -8))
local Bindings = {
	Actions:BindKey("PhysicsForward", Enum.KeyCode.Up, 1, 220, true),
	Actions:BindKey("PhysicsReverse", Enum.KeyCode.Down, 1, 220, true),
	Actions:BindKey("PhysicsLeft", Enum.KeyCode.Left, 1, 220, true),
	Actions:BindKey("PhysicsRight", Enum.KeyCode.Right, 1, 220, true),
}
local Elapsed = 0
local Step = Run.PreSimulation:Connect(function(DeltaTime)
	Elapsed += DeltaTime
	if Elapsed < 0.1 then return end
	Elapsed = 0
	Remote:TryFireServer(Actions:GetValue("PhysicsForward") - Actions:GetValue("PhysicsReverse"),
		Actions:GetValue("PhysicsLeft") - Actions:GetValue("PhysicsRight"))
end)
script.Destroying:Connect(function()
	Step:Disconnect()
	for _, Binding in Bindings do Actions:Unbind(Binding) end
end)
