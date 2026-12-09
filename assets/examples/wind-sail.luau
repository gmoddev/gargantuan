-- Native XPBD flag: two rigid attachment targets, one global wind policy.
-- Run in an authoritative gameplay Script. No vertex animation is used.
local Workspace = game:GetService("Workspace")
local RunService = game:GetService("RunService")

local Mast = Instance.new("Part")
Mast.Name = "FlagMast"
Mast.Anchored = true
Mast.Size = Vector3.new(0.2, 14, 0.2)
Mast.Position = Vector3.new(0, 7, 0)
Mast.Parent = Workspace

local Fabric = Instance.new("SoftBodyMaterial")
Fabric.Name = "FlagFabric"
Fabric.ParticleMass = 0.04
Fabric.StretchCompliance = 0.000001
Fabric.BendCompliance = 0.0002
Fabric.Damping = 0.02
Fabric.AirDrag = 0.01

local Flag = Instance.new("Cloth")
Flag.Name = "WindFlag"
Flag.Position = Vector3.new(4, 10, 0)
Flag.Size = Vector3.new(8, 5, 0.1)
Flag.ResolutionX = 16
Flag.ResolutionY = 12
Flag.Color = Color3.new(0.15, 0.4, 0.9)
Flag.Parent = Workspace
Fabric.Parent = Flag
Flag.Material = Fabric

local function PinToMast(Name, VertexIndex, LocalPosition)
	local Target = Instance.new("Attachment")
	Target.Name = Name .. "Target"
	Target.CFrame = CFrame.new(LocalPosition)
	Target.Parent = Mast
	local Pin = Instance.new("SoftBodyAttachment")
	Pin.Name = Name
	Pin.VertexIndex = VertexIndex
	Pin.Parent = Flag
	Pin.Target = Target
end

PinToMast("UpperPin", 0, Vector3.new(0, 5.5, 0))
PinToMast("LowerPin", 16 * 11, Vector3.new(0, 0.5, 0))

local Time = 0
Workspace.WindVelocity = Vector3.new(0, 0, 12)
RunService.PreSimulation:Connect(function(DeltaTime)
	Time += DeltaTime
	Workspace.WindVelocity = Vector3.new(0, 0, 12 + 3 * math.sin(Time * 0.8))
end)

-- Moving Mast through a native motor, velocity or kinematic policy moves both
-- pins after each rigid step. Destroying a Target releases its pin. Cloth does
-- not feed reaction forces back to Mast; this is not boat propulsion.
