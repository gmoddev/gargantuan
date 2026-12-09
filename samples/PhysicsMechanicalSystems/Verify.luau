-- Optional authored acceptance workload. A host stops Play after the terminal marker.
task.wait(0.3)
local World = game:GetService("Workspace")
local Vehicle = assert(World:FindFirstChild("PhysicsVehicle"))
local Flag = assert(World:FindFirstChild("WindFlag"))
local Platform = assert(World:FindFirstChild("NativeFluidLaboratory").FloatingPlatform)
local CableLoad = assert(World:FindFirstChild("ArticulatedCable").CableLoad)
local Start = Vehicle.Chassis.Position
local StartFlag = assert(World:GetDeformableVertex(Flag, 100))
Vehicle:SetAttribute("AutoDemo", true)
task.wait(7)
assert((Vehicle.Chassis.Position - Start).Magnitude > 2, "native complete vehicle did not travel")
local FlagInfo = assert(World:GetDeformableInfo(Flag))
assert(FlagInfo.AttachmentCount == 2 and FlagInfo.Simulated, "native cloth lost rigid pins or simulation")
assert((assert(World:GetDeformableVertex(Flag, 100)) - StartFlag).Magnitude > 0.01,
	"native cloth did not deform in mixed workload")
assert(Platform.Position.Y > -2 and Platform.Position.Y < 2, "native buoyancy did not retain the floating platform")
assert(CableLoad.Position.Y > 2.8 and CableLoad.Position.Y < 3.4, "native articulated cable did not retain its hanging load")
local Fluid = World:GetFluidStepInfo()
assert(not Fluid.ProviderFailed and Fluid.SampleCount == 40 and Fluid.DeferredBodies == 0,
	"native bounded fluid workload did not complete")
for Cycle = 1, 20 do
	local Part = Instance.new("Part")
	Part.Position = Vector3.new(60, 5, -24)
	Part.Parent = World
	local Pin = Instance.new("Attachment")
	Pin.Parent = Part
	local Constraint = Instance.new("JointConstraint")
	Constraint.JointType = "Distance"
	Constraint.Enabled = false
	Constraint.Parent = World
	Constraint.Attachment0 = Pin
	Constraint.Attachment1 = Vehicle.Chassis:FindFirstChildOfClass("Attachment")
	Constraint.RestLength = 60
	Constraint:Destroy()
	Part:Destroy()
end
print("[Physics:Showcase] PASS native vehicle, cloth pins/deformation, articulated cable, buoyancy and runtime lifecycle")
