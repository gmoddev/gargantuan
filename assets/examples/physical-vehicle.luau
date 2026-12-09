-- Physical four-wheel vehicle, using ordinary authoring and replaceable Luau policy.
-- Forward is +X. Tires are spherical native colliders; all wheel motion is solved.
-- Throttle [-1,1] and Steering [-1,1] are authored attributes on PhysicsVehicle.
local Workspace = game:GetService("Workspace")
local RunService = game:GetService("RunService")
Workspace.Gravity = 30
local CourseZ = -24

local Course = Instance.new("Folder")
Course.Name = "PhysicsVehicleCourse"
Course.Parent = Workspace

local function MakePart(Parent, Name, Frame, Size, Anchored, Collide)
	local Part = Instance.new("Part")
	Part.Name = Name
	Part.CFrame = Frame
	Part.Size = Size
	Part.Anchored = Anchored
	Part.CanCollide = Collide
	Part.CanTouch = false
	Part.Friction = 1
	Part.Restitution = 0
	Part.Color = if Anchored then Color3.new(0.22, 0.27, 0.3) else Color3.new(0.92, 0.5, 0.12)
	Part.Parent = Parent
	return Part
end

MakePart(Course, "Ground", CFrame.new(50, -0.5, CourseZ), Vector3.new(180, 1, 80), true, true)
MakePart(Course, "SuspensionCurb", CFrame.new(18, 0.12, CourseZ), Vector3.new(0.6, 0.24, 12), true, true)
MakePart(Course, "Ramp", CFrame.new(34, 0.7, CourseZ) * CFrame.Angles(0, 0, 0.16), Vector3.new(10, 0.4, 12), true, true)
MakePart(Course, "DynamicObstacle", CFrame.new(46, 1, CourseZ), Vector3.new(1.5, 1.5, 1.5), false, true)

local Vehicle = Instance.new("Folder")
Vehicle.Name = "PhysicsVehicle"
Vehicle.Parent = Workspace
Vehicle:SetAttribute("Throttle", 0)
Vehicle:SetAttribute("Steering", 0)
Vehicle:SetAttribute("DriveSpeed", 12)
Vehicle:SetAttribute("DriveTorque", 25)
Vehicle:SetAttribute("AutoDemo", false)
local Origin = CFrame.new(0, 2, CourseZ)

local function VehiclePart(Name, Frame, Size, Collide)
	local Part = MakePart(Vehicle, Name, Frame, Size, false, Collide)
	-- Group 1 excludes itself but still collides with ordinary group-0 scenery.
	Part.CollisionGroup = 1
	Part.CollisionMask = 65533
	return Part
end

local function Joint(Name, Kind, A, B, FrameA, FrameB)
	local AttachmentA = Instance.new("Attachment")
	AttachmentA.CFrame = FrameA
	AttachmentA.Parent = A
	local AttachmentB = Instance.new("Attachment")
	AttachmentB.CFrame = FrameB
	AttachmentB.Parent = B
	local Constraint = Instance.new("JointConstraint")
	Constraint.Name = Name
	Constraint.JointType = Kind
	Constraint.Parent = Vehicle
	Constraint.Attachment0 = AttachmentA
	Constraint.Attachment1 = AttachmentB
	Constraint.CollideConnected = false
	return Constraint
end

local Chassis = VehiclePart("Chassis", Origin, Vector3.new(5, 1, 3), true)
local Axles = {}
local Steering = {}
for Index, Offset in { Vector3.new(1.65, -0.8, -1.8), Vector3.new(1.65, -0.8, 1.8),
	Vector3.new(-1.65, -0.8, -1.8), Vector3.new(-1.65, -0.8, 1.8) } do
	local Carrier = VehiclePart("SuspensionCarrier" .. Index, Origin * CFrame.new(Offset), Vector3.new(0.7, 0.7, 0.7), false)
	local SuspensionFrame = CFrame.Angles(0, 0, math.pi / 2)
	local Suspension = Joint("Suspension" .. Index, "Slider", Chassis, Carrier,
		CFrame.new(Offset) * SuspensionFrame, SuspensionFrame)
	Suspension.EnableLimit = true
	Suspension.LowerLimit = -0.45
	Suspension.UpperLimit = 0.45
	Suspension.SpringFrequency = 4
	Suspension.SpringDamping = 0.8
	Suspension.EnableServo = true
	local Knuckle = Carrier
	if Index <= 2 then
		Knuckle = VehiclePart("SteeringKnuckle" .. Index, Origin * CFrame.new(Offset), Vector3.new(0.6, 0.6, 0.6), false)
		local SteeringFrame = CFrame.Angles(-math.pi / 2, 0, 0)
		local Steer = Joint("Steering" .. Index, "Hinge", Carrier, Knuckle, SteeringFrame, SteeringFrame)
		Steer.EnableLimit = true
		Steer.LowerLimit = -0.5
		Steer.UpperLimit = 0.5
		Steer.SpringFrequency = 4
		Steer.SpringDamping = 1
		Steer.EnableServo = true
		table.insert(Steering, Steer)
	end
	local Tire = VehiclePart("Tire" .. Index, Origin * CFrame.new(Offset), Vector3.new(1.6, 1.6, 1.6), true)
	Tire.Shape = Enum.PartType.Ball
	Tire.Color = Color3.new(0.06, 0.07, 0.08)
	Tire.MovingBodyCCD = true
	local Axle = Joint("Axle" .. Index, "Hinge", Knuckle, Tire, CFrame.new(), CFrame.new())
	Axle.EnableMotor = true
	Axle.MaximumMotorForce = 25
	table.insert(Axles, Axle)
end

-- Replace this policy with game input or server-admitted player control.
-- Zero throttle uses the velocity motor's torque limit as braking.
local ControlConnection
local Alive = true
Vehicle.Destroying:Once(function()
	Alive = false
	if ControlConnection then
		ControlConnection:Disconnect()
	end
end)
local DemoTime = 0
ControlConnection = RunService.PreSimulation:Connect(function(DeltaTime)
	if not Alive then
		return
	end
	if Vehicle.Parent == nil then
		ControlConnection:Disconnect()
		return
	end
	local Throttle = math.clamp(Vehicle:GetAttribute("Throttle") or 0, -1, 1)
	local Turn = math.clamp(Vehicle:GetAttribute("Steering") or 0, -1, 1)
	if Vehicle:GetAttribute("AutoDemo") == true then
		DemoTime += DeltaTime
		Throttle = if DemoTime < 6 then 1 else 0
		Turn = if DemoTime > 4 and DemoTime < 6 then 0.7 else 0
	end
	for _, Axle in Axles do
		Axle.MotorSpeed = -Throttle * math.clamp(Vehicle:GetAttribute("DriveSpeed") or 12, 0, 30)
		Axle.MaximumMotorForce = math.clamp(Vehicle:GetAttribute("DriveTorque") or 25, 0.01, 100)
	end
	for _, Steer in Steering do
		Steer.TargetPosition = Turn * 0.4
	end
end)
