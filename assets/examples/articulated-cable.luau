-- Segmented cable/chain approximation: 12 native rigid links and ball sockets.
-- This is not a one-dimensional rope solver. Each link costs one rigid body
-- and each connection costs one native joint; self contact is intentionally off.
local World = game:GetService("Workspace")
World.Gravity = 30

local Cable = Instance.new("Folder")
Cable.Name = "ArticulatedCable"
Cable.Parent = World
local Origin = Vector3.new(-30, 12, 4)
local Length = 0.7
local Count = 12

local function Part(Name, Position, Size, Anchored)
	local Body = Instance.new("Part")
	Body.Name = Name
	Body.Position = Position
	Body.Size = Size
	Body.Anchored = Anchored
	Body.CanTouch = false
	Body.CollisionGroup = 2
	Body.CollisionMask = 65531 -- exclude group 2, retain ordinary scenery contacts
	Body.Color = if Anchored then Color3.new(0.22, 0.25, 0.3) else Color3.new(0.7, 0.55, 0.25)
	Body.Parent = Cable
	return Body
end

local function Connect(Name, A, B, OffsetA, OffsetB)
	local FrameA = Instance.new("Attachment")
	FrameA.CFrame = CFrame.new(OffsetA)
	FrameA.Parent = A
	local FrameB = Instance.new("Attachment")
	FrameB.CFrame = CFrame.new(OffsetB)
	FrameB.Parent = B
	local Joint = Instance.new("JointConstraint")
	Joint.Name = Name
	Joint.JointType = "BallSocket"
	Joint.Parent = Cable
	Joint.Attachment0 = FrameA
	Joint.Attachment1 = FrameB
	Joint.CollideConnected = false
end

local Previous = Part("CableAnchor", Origin + Vector3.new(0, 0.4, 0), Vector3.new(0.8, 0.8, 0.8), true)
local PreviousOffset = Vector3.new(0, -0.4, 0)
for Index = 1, Count do
	local Link = Part("CableLink" .. Index, Origin - Vector3.new(0, (Index - 0.5) * Length, 0),
		Vector3.new(0.2, Length, 0.2), false)
	Connect("CableJoint" .. Index, Previous, Link, PreviousOffset, Vector3.new(0, Length / 2, 0))
	Previous = Link
	PreviousOffset = Vector3.new(0, -Length / 2, 0)
end
local Load = Part("CableLoad", Origin - Vector3.new(0, Count * Length + 0.35, 0),
	Vector3.new(0.7, 0.7, 0.7), false)
Connect("CableLoadJoint", Previous, Load, PreviousOffset, Vector3.new(0, 0.35, 0))

-- Creator control can call Load:ApplyImpulse(...) or attach the anchor through
-- another native mechanism. No per-frame callback or transform animation is used.
-- Group-2 self filtering permits links to pass through each other: this does not
-- establish self tangling, stretch/bend material response, or continuous rope contact.
