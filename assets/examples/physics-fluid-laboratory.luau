-- Run as an authorized server/offline Script. Native box buoyancy remains active
-- after this setup finishes; no frame callback writes transforms or applies forces.
local World = game:GetService("Workspace")
World.Gravity = 10
World.FluidSurfaceHeight = 0
World.FluidDensity = 1
World.FluidVelocity = Vector3.new(0.3, 0, 0)
World.FluidEnabled = true

local Lab = Instance.new("Folder")
Lab.Name = "NativeFluidLaboratory"
Lab.Parent = World

local function Box(Name, Size, Position, Color, Anchored)
	local Part = Instance.new("Part")
	Part.Name = Name
	Part.Size = Size
	Part.CFrame = CFrame.new(Position)
	Part.Color = Color
	Part.Anchored = Anchored
	Part.Parent = Lab
	return Part
end

local WaterMarker = Box("FlatFluidSurfaceMarker", Vector3.new(36, 0.02, 20), Vector3.new(0, 0, 0), Color3.new(0.08, 0.38, 0.55), true)
WaterMarker.CanCollide = false
WaterMarker.CanTouch = false
WaterMarker.Transparency = 0.6

Box("PoolFloor", Vector3.new(38, 1, 22), Vector3.new(0, -6, 0), Color3.new(0.2, 0.25, 0.28), true)
for _, Z in {-11, 11} do
	Box("PoolRim", Vector3.new(40, 1, 1), Vector3.new(0, 0.8, Z), Color3.new(0.45, 0.44, 0.4), true)
end
for _, X in {-19, 19} do
	Box("PoolEnd", Vector3.new(1, 1, 22), Vector3.new(X, 0.8, 0), Color3.new(0.45, 0.44, 0.4), true)
end

local Platform = Box("FloatingPlatform", Vector3.new(7, 1, 4), Vector3.new(-7, 1, 0), Color3.new(0.65, 0.4, 0.18), false)
Platform.FluidDrag = 3
Platform.BuoyancyEnabled = true

for Index = 1, 4 do
	local Float = Box("DisplacementBox" .. Index, Vector3.new(2, 2, 2), Vector3.new(Index * 3 - 3, 0.4 + Index * 0.3, 4), Color3.new(0.8, 0.3 + Index * 0.1, 0.15), false)
	Float.FluidDrag = 3
	Float.BuoyancyEnabled = true
end

-- Supported runtime policies include changing World.FluidVelocity or the authored
-- surface height, disabling a body's BuoyancyEnabled, or adding boat control forces.
-- Keep at most 128 opted-in dynamic Box bodies; inspect World:GetFluidStepInfo().
