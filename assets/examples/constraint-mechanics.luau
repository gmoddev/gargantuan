-- Authored mechanisms using the same WorldRoot constraint path as gameplay scripts.
local Workspace = game:GetService("Workspace")
Workspace.Gravity = 18

local function MakePart(Name, Position, Size, Anchored)
	local Part = Instance.new("Part")
	Part.Name = Name
	Part.Position = Position
	Part.Size = Size
	Part.Anchored = Anchored
	Part.Color = if Anchored then Color3.new(0.3, 0.34, 0.38) else Color3.new(0.95, 0.58, 0.16)
	Part.Parent = Workspace
	return Part
end

local function MakeJoint(Name, Kind, PartA, PartB, FrameA, FrameB)
	local AttachmentA = Instance.new("Attachment")
	AttachmentA.CFrame = FrameA
	AttachmentA.Parent = PartA
	local AttachmentB = Instance.new("Attachment")
	AttachmentB.CFrame = FrameB
	AttachmentB.Parent = PartB
	local Joint = Instance.new("JointConstraint")
	Joint.Name = Name
	Joint.JointType = Kind
	Joint.Parent = Workspace
	Joint.Attachment0 = AttachmentA
	Joint.Attachment1 = AttachmentB
	Joint.CollideConnected = false
	return Joint
end

local DoorFrame = MakePart("DoorFrame", Vector3.new(-8, 8, 0), Vector3.new(1, 8, 1), true)
local Door = MakePart("Door", Vector3.new(-6, 8, 0), Vector3.new(3, 7, 0.4), false)
local Hinge = MakeJoint("DoorHinge", "Hinge", DoorFrame, Door,
	CFrame.new(0.5, 0, 0), CFrame.new(-1.5, 0, 0))
Hinge.EnableLimit = true
Hinge.LowerLimit = -1.2
Hinge.UpperLimit = 1.2
Hinge.EnableMotor = true
Hinge.MotorSpeed = 1
Hinge.MaximumMotorForce = 1000

local Rail = MakePart("Rail", Vector3.new(4, 8, 0), Vector3.new(5, 0.5, 1), true)
local SliderBody = MakePart("SliderBody", Vector3.new(4, 8, 0), Vector3.new(1, 1, 1), false)
local Slider = MakeJoint("DrivenSlider", "Slider", Rail, SliderBody, CFrame.new(), CFrame.new())
Slider.EnableLimit = true
Slider.LowerLimit = -2
Slider.UpperLimit = 2
Slider.EnableMotor = true
Slider.MotorSpeed = 1
Slider.MaximumMotorForce = 1000

local SpringMount = MakePart("SpringMount", Vector3.new(14, 12, 0), Vector3.new(1, 1, 1), true)
local SpringWeight = MakePart("SpringWeight", Vector3.new(14, 8, 0), Vector3.new(1, 1, 1), false)
local Spring = MakeJoint("SuspendedWeight", "Distance", SpringMount, SpringWeight,
	CFrame.new(), CFrame.new())
Spring.RestLength = 2
Spring.SpringFrequency = 8
Spring.SpringDamping = 0.8

local ServoRail = MakePart("ServoRail", Vector3.new(24, 8, 0), Vector3.new(6, 0.5, 1), true)
local Carriage = MakePart("ServoCarriage", Vector3.new(24, 8, 0), Vector3.new(1, 1, 1), false)
local Servo = MakeJoint("PositionCarriage", "Slider", ServoRail, Carriage, CFrame.new(), CFrame.new())
Servo.EnableLimit = true
Servo.LowerLimit = -2
Servo.UpperLimit = 2
Servo.SpringFrequency = 4
Servo.SpringDamping = 1
Servo.TargetPosition = 1.5
Servo.EnableServo = true
-- Change Servo.TargetPosition to retarget native position control at runtime.
-- MaximumMotorForce caps velocity motors; it does not cap the position spring.

local BreakMount = MakePart("BreakMount", Vector3.new(34, 12, 0), Vector3.new(1, 1, 1), true)
local BreakWeight = MakePart("BreakWeight", Vector3.new(34, 9, 0), Vector3.new(1, 1, 1), false)
local Breakable = MakeJoint("BreakableTether", "Distance", BreakMount, BreakWeight, CFrame.new(), CFrame.new())
Breakable.RestLength = 3
Breakable.BreakForce = 9 -- The loaded native joint breaks and its Enabled becomes false.

local WeldMount = MakePart("WeldMount", Vector3.new(42, 8, 0), Vector3.new(1, 1, 1), true)
local WeldBody = MakePart("OffsetWeldBody", Vector3.new(45, 8, 0), Vector3.new(1, 1, 1), false)
MakeJoint("ExplicitOffsetWeld", "Weld", WeldMount, WeldBody,
	CFrame.new(1.5, 0, 0), CFrame.new(-1.5, 0, 0))
