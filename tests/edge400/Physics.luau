-- SPDX-License-Identifier: MPL-2.0

-- @121
local Body = Part(V(100,0,0))
Eq(workspace:Raycast(Z, V(98.98,0,0)), nil)
local Hit = workspace:Raycast(Z, V(99.1,0,0))
Eq(Hit.Instance, Body)
Near(Hit.Distance, 99, 0.002)
Near(workspace:Raycast(Z, V(200,0,0)).Distance, Hit.Distance)

-- @122
local Body = Part(V(-12,5,3))
local Origin, Direction = V(-20,1,3), V(16,8,0)
local Hit = workspace:Raycast(Origin, Direction)
Eq(Hit.Instance, Body)
Near((Hit.Position - (Origin + Direction.Unit * Hit.Distance)).Magnitude, 0, 0.002)
Near(Hit.Position.X, -13, 0.002)
Check(Hit.Normal:Dot(Direction) < 0)
Near(Hit.Normal.Magnitude, 1)

-- @123
local Body = Part(V(6,0,0))
Body.Shape = Enum.PartType.Ball
local function Shoot() return workspace:Raycast(V(0,0.86,0.86), V(12,0,0)) end
Eq(Shoot(), nil)
Body.Shape = Enum.PartType.Block
Eq(Shoot().Instance, Body)

-- @124
local Body = Part(Z, V(10,1,1))
local function Down(X, Y) return workspace:Raycast(V(X,4,Y), V(0,-8,0)) end
Eq(Down(4,0).Instance, Body)
Eq(Down(0,4), nil)
Body.CFrame = CFrame.Angles(0, math.pi/2, 0)
Eq(Down(4,0), nil)
Eq(Down(0,4).Instance, Body)

-- @125
local Body = Part(Z)
local function Shoot(X) return workspace:Raycast(V(X,10,0), V(0,-20,0)) end
Eq(Shoot(0).Instance, Body)
Body.Position = V(9,0,0)
Body.Position = V(-7,0,0)
Eq(Shoot(9), nil)
Eq(Shoot(0), nil)
Eq(Shoot(-7).Instance, Body)

-- @126
local Body = Part(V(5,3,0))
local function Shoot() return workspace:Raycast(Z, V(10,0,0)) end
Eq(Shoot(), nil)
Body.Size = V(2,8,1)
Eq(Shoot().Instance, Body)
Body.Size = V(2,1,8)
Eq(Shoot(), nil)

-- @127
local Initial, Later = Part(Z), Part(V(8,0,0))
SameList(workspace:GetPartsInSphere(Z, 0.5).Parts, {Initial}, "initial")
local Hit = workspace:SphereCast(Z, 0.5, V(14,0,0))
Eq(Hit.Instance, Later)
Near(Hit.Distance, 6.5, 0.05)

-- @128
local Obstacle = Part(V(6,1.4,0))
Eq(workspace:Raycast(Z,V(12,0,0)), nil)
Eq(workspace:SphereCast(Z,0.8,V(12,0,0)).Instance, Obstacle)

-- @129
local Obstacle = Part(V(6,0,2.5), V(1,1,1))
local function Cast(FrameValue) return workspace:CapsuleCast(FrameValue,0.5,6,V(10,0,0)) end
Eq(Cast(CFrame.new()), nil)
Eq(Cast(CFrame.Angles(math.pi/2,0,0)).Instance, Obstacle)

-- @130
local Obstacle = Part(V(5,0,0))
local Direction = V(8,0,0)
local A = workspace:SphereCast(Z,0.75,Direction)
local B = workspace:CapsuleCast(CFrame.new(),0.75,1.5,Direction)
Eq(A.Instance, Obstacle)
Eq(B.Instance, Obstacle)
Near(A.Distance, B.Distance, 0.01)

-- @131
local Obstacle = Part(V(6,0,2.5), V(1,1,1))
local function Cast(Rotation) return workspace:BoxCast(Rotation,V(1,6,0.25),V(10,0,0)) end
Eq(Cast(CFrame.new()), nil)
Eq(Cast(CFrame.Angles(math.pi/2,0,0)).Instance, Obstacle)

-- @132
local Body = Part(V(5,0,0))
Reject(function() workspace:SphereCast(Z,-0.001,V(9,0,0)) end)
Eq(workspace:Raycast(Z,V(9,0,0)).Instance, Body)

-- @133
Part(V(5,0,0))
Reject(function() workspace:Raycast(Z,V(8,0,0/0)) end, "nonfinite direction")
Eq(workspace:Raycast(V(0,9,0),V(8,0,0)), nil)

-- @134
local Old = workspace:GetPartsInSphere(V(-4,5,1),0.25)
Eq(#Old.Parts, 0)
Eq(Old.Truncated, false)
Reject(function() Old.Truncated = true end)
local NewBody = Part(V(-4,5,1))
SameList(workspace:GetPartsInSphere(V(-4,5,1),0.25).Parts, {NewBody}, "new result")
Eq(#Old.Parts, 0)

-- @135
local A,B,C = Part(V(5,0,0)), Part(V(-4,0,0)), Part(Z)
local Short = workspace:GetPartsInSphere(Z, 8, nil, 1)
local Full = workspace:GetPartsInSphere(Z, 8)
Check(Short.Truncated and not Full.Truncated)
SameList(Short.Parts, {A}, "truncated")
SameList(Full.Parts, {A,B,C}, "identity order")

-- @136
local A,B = Part(V(-2,0,0)), Part(V(2,0,0))
local Result = workspace:GetPartsInBox(CFrame.new(), V(8,4,4), nil, 2)
Check(not Result.Truncated)
SameSet(Result.Parts, {A,B}, "exact fit")

-- @137
local Body = Part(Z)
local function Overlap(Limit) return workspace:GetPartsInSphere(Z, 1, nil, Limit) end
for _, Limit in {0,257} do Reject(function() Overlap(Limit) end) end
Eq(Overlap(1).Parts[1], Body)

-- @138
local A,B = Part(Z), Part(V(3,0,0))
local Old = workspace:GetPartsInSphere(Z, 5)
A:Destroy()
B.Position = V(30,0,0)
SameSet(Old.Parts, {A,B}, "old overlap")
Eq(#workspace:GetPartsInSphere(Z, 5).Parts, 0)

-- @139
local A,B = Part(V(3,3,0)), Part(V(-3,-3,0))
Part(V(-3,3,0))
local Result = workspace:GetPartsInBox(CFrame.Angles(0,0,math.pi/4), V(12,0.6,1))
SameSet(Result.Parts, {A,B}, "rotated")

-- @140
local NearCap = Part(V(0,2.85,0), V(0.5,0.5,0.5))
Part(V(0,3.6,0), V(0.5,0.5,0.5))
SameList(workspace:GetPartsInCapsule(CFrame.new(),1,6).Parts, {NearCap}, "upper cap")

-- @141
local A, B = Folder(workspace), Folder(workspace)
Part(V(3,0,0), nil, A)
local Far = Part(V(7,0,0), nil, B)
local Params, Source = RaycastParams.new(), {A}
Params.FilterDescendantsInstances = Source
Source[1] = B
Eq(workspace:Raycast(Z,V(12,0,0),Params).Instance, Far)
Eq(Params.FilterDescendantsInstances[1], A)

-- @142
local A = Folder(workspace)
local Body = Part(V(3,0,0), nil, Folder(A))
local Params = RaycastParams.new()
Params.FilterDescendantsInstances = {A}
Eq(workspace:Raycast(Z,V(9,0,0),Params), nil)
Body.Parent = workspace
Eq(workspace:Raycast(Z,V(9,0,0),Params).Instance, Body)

-- @143
local Tree = Folder(workspace)
Part(V(3,0,0))
local Far = Part(V(8,0,0), nil, Folder(Tree))
local Params = RaycastParams.new()
Params.FilterType = Enum.RaycastFilterType.Include
Params.FilterDescendantsInstances = {Tree}
Eq(workspace:Raycast(Z,V(12,0,0),Params).Instance, Far)

-- @144
local Body = Part(V(4,0,0))
local Params = RaycastParams.new()
Params.FilterDescendantsInstances = {Body}
Reject(function() Params.FilterDescendantsInstances = {[1]=Folder(workspace),[3]=Body} end)
SameList(Params.FilterDescendantsInstances, {Body}, "preserved")
Eq(workspace:Raycast(Z,V(9,0,0),Params), nil)

-- @145
local Params = RaycastParams.new()
local Body = Part(V(3,0,0))
Reject(function() Params.FilterDescendantsInstances = {Body, Named = Body} end)
Eq(#Params.FilterDescendantsInstances, 0)
Eq(workspace:Raycast(Z,V(9,0,0),Params).Instance, Body)

-- @146
local A, Old = Folder(workspace), Folder(workspace)
local Params = RaycastParams.new()
Params.FilterDescendantsInstances = {A}
Old:Destroy()
Reject(function() Params.FilterDescendantsInstances = {Folder(workspace),Old} end)
SameList(Params.FilterDescendantsInstances, {A}, "post-retirement")

-- @147
local Params, Roots = RaycastParams.new(), {}
for I = 1, 128 do Roots[I] = Folder(workspace) end
Params.FilterDescendantsInstances = Roots
local Extra = table.clone(Roots)
Extra[129] = Folder(workspace)
Reject(function() Params.FilterDescendantsInstances = Extra end)
SameList(Params.FilterDescendantsInstances, Roots, "retained filter")

-- @148
local Body = Part(V(5,0,0))
Body.CollisionGroup, Body.CollisionMask = 15, 32768
local Params = RaycastParams.new()
Params.CollisionGroup, Params.CollisionMask = 15, 32768
Eq(workspace:Raycast(Z,V(10,0,0),Params).Instance, Body)
Params.CollisionMask = 0
Eq(workspace:Raycast(Z,V(10,0,0),Params), nil)

-- @149
local Room = New("SpatialRegion", game)
local Outdoor, Indoor = Part(V(4,0,0)), Part(V(4,0,0), nil, Room)
Eq(workspace:Raycast(Z,V(10,0,0)).Instance, Outdoor)
Eq(Room:Raycast(Z,V(10,0,0)).Instance, Indoor)

-- @150
local Room = New("SpatialRegion", game)
local A, B = Part(V(3,0,0)), Part(V(6,0,0), nil, Room)
for _ = 1, 2 do
	workspace.CurrentSpatialRegion = Room
	Eq(workspace:Raycast(Z,V(10,0,0)).Instance, A)
	workspace.CurrentSpatialRegion = nil
	Eq(Room:Raycast(Z,V(10,0,0)).Instance, B)
end
Eq(A.Parent, workspace)
Eq(B.Parent, Room)

-- @151
local Start, Delta, Velocity = V(-7,-10,-5), V(0.75,0.1,-1.25), V(2,3,-4)
local Move = workspace:MoveKinematicCapsule(Start,0.4,1.6,Delta,Velocity)
Check(not Move.Collided and not Move.PlanesTruncated)
Near((Move.Position - (Start + Delta)).Magnitude,0)
Near((Move.AppliedTranslation - Delta).Magnitude,0)
Eq(Move.Velocity, Velocity)

-- @152
Part(V(0,-1,0), V(20,2,20))
local Move = workspace:MoveKinematicCapsule(V(0,2,0),0.5,2,V(0,-2,0),V(0,-8,0))
Check(Move.Collided and Move.HasFloor)
Check(Move.Position.Y >= 0.99 and Move.Position.Y < 1.1, "floor height " .. Move.Position.Y)
Check(Move.FloorNormal.Y > 0.95, "floor normal " .. Move.FloorNormal.Y)
Check(Move.Velocity.Y >= -0.001, "inward floor velocity " .. Move.Velocity.Y)

-- @153
Part(V(2,0,0), V(1,10,12))
local Move = workspace:MoveKinematicCapsule(Z,0.5,2,V(2,0,1.5),V(3,0,2))
Check(Move.Collided)
Check(Move.Position.X > 0.8 and Move.Position.X <= 1.02)
Check(Move.Position.Z > 1.25, "sliding " .. Move.Position.Z)
Near(Move.Velocity.X,0,0.02)

-- @154
local Body = New("Part")
Body.Size = V(3,3,3)
Body.Anchored = false
Eq(Body:GetMass(), 0, "detached mass")
Body.Parent = workspace
Frame(2)
Check(Body:GetMass() > 0, "admitted")
Note("mass", Body:GetMass())

-- @155
local Body = Part(Z, nil, nil, true)
Body.GravityScale, Body.LinearDamping = 0, 0
Frame(2)
Body:ApplyImpulse(V(3,-6,2))
Body:ApplyImpulse(V(-3,6,-2))
Frame()
Near(Body:GetLinearVelocity().Magnitude,0)

-- @156
local A, B = Part(Z,nil,nil,true), Part(V(12,0,0),V(3,3,3),nil,true)
for _, Body in {A,B} do Body.GravityScale, Body.LinearDamping = 0, 0 end
Frame(2)
A:ApplyImpulse(V(10,0,0))
B:ApplyImpulse(V(10,0,0))
Frame()
local U, W = A:GetLinearVelocity().X, B:GetLinearVelocity().X
Check(U > W and W > 0)
Near(U*A:GetMass(), W*B:GetMass(),0.002)
Near(U*A:GetMass(),10,0.002)

-- @157
local A, B = Part(Z,nil,nil,true), Part(V(9,0,0),nil,nil,true)
A.GravityScale, B.GravityScale = 0, 0
Frame(2)
A:ApplyImpulseAtPosition(V(4,0,0), A.Position + V(0,1,0))
B:ApplyImpulseAtPosition(V(4,0,0), B.Position)
Frame()
Near((A:GetLinearVelocity()-B:GetLinearVelocity()).Magnitude,0)
Near(B:GetAngularVelocity().Magnitude,0)
Check(A:GetAngularVelocity().Z < -0.001)

-- @158
local Body = Part(Z,nil,nil,true)
Body.GravityScale, Body.AngularDamping = 0, 0
Frame(2)
Body:SetAngularVelocity(V(0,2,0))
Body:SetAngularVelocity(V(0,-3,0))
Frame()
Near(Body:GetAngularVelocity().Y,-3,0.01)
Near(Body.CFrame.LookVector.Magnitude,1)

-- @159
local A, B = Part(Z,nil,nil,true), Part(V(8,0,0),nil,nil,true)
for _, Body in {A,B} do Body.GravityScale, Body.LinearDamping = 0, 0 end
Frame(2)
A:ApplyForce(V(60,0,0))
B:ApplyImpulse(V(1,0,0))
Frame()
local Velocity = B:GetLinearVelocity().X
Check(Velocity > 0)
Near(A:GetLinearVelocity().X,Velocity,0.001)
Frame(3)
Near(A:GetLinearVelocity().X,Velocity,0.001)

-- @160
local A, B = Part(Z,nil,nil,true), Part(V(-6,0,0),nil,nil,true)
A.GravityScale, B.GravityScale = 1, 0
Frame(4)
Check(A:GetLinearVelocity().Y < -0.5 and A.Position.Y < 0)
Near(B:GetLinearVelocity().Y,0)
Near(B.Position.Y,0)

-- @161
local Sensor, Body = Part(Z), Part(V(0.25,0,0),nil,nil,true)
Sensor.CanCollide, Sensor.CanTouch, Body.CanTouch = false, true, true
Body.GravityScale = 0
local Begin = Observe(Sensor.Touched, function(Other) Eq(Other, Body) end)
local Ended = Observe(Sensor.TouchEnded, function(Other) Eq(Other, Body) end)
Frame(4)
Eq(Begin(),1)
Body.Position = V(8,0,0)
Frame(3)
Eq(Begin(),1)
Eq(Ended(),1)

-- @162
local Actor = New("Character", workspace)
local Root = Part(Z,nil,Actor)
Actor.RootPart = Root
local Other = Part(V(5,0,0))
Reject(function() Actor.RootPart = Other end)
Eq(Actor.RootPart, Root)
Eq(Actor:GetMotionWorld(), workspace)

-- @163
local Actor, Room = New("Character", workspace), New("SpatialRegion", game)
local Root = Part(Z,nil,Actor)
Actor.RootPart = Root
Eq(Actor:GetMotionWorld(), workspace)
Root.SpatialRegion = Room
Eq(Actor:GetMotionWorld(), Room)
Eq(workspace.CurrentSpatialRegion, nil)

-- @164
local Pick, Bodies, Boxes = Sequence(51607), {}, {}
for I = 1, 10 do
	Bodies[I] = Part(V(I*8,0,0))
	Boxes[I] = {Center=I*8, Half=1, Y=0}
end
for Turn = 1, 72 do
	Progress(Turn)
	local I = Pick(10)
	local Box = Boxes[I]
	if Pick(2) == 1 then
		Box.Half = Pick(5) / 2
		Bodies[I].Size = V(Box.Half*2,2,2)
	else
		Box.Center, Box.Y = I*8 + Pick(3) - 2, Pick(4) * 3
		Bodies[I].Position = V(Box.Center,Box.Y,0)
	end
	local Row = (Pick(5)-1)*3
	local Expected, Distance = nil, 100
	for Index, Candidate in Boxes do
		local Face = Candidate.Center - Candidate.Half
		if Candidate.Y == Row and Face < Distance then Expected, Distance = Bodies[Index], Face end
	end
	local Hit = workspace:Raycast(V(0,Row,0), V(100,0,0))
	Eq(Hit and Hit.Instance, Expected, "first interval")
	if Hit then Near(Hit.Distance, Distance, 0.002) end
end

-- @165
local Pick, A, B = Sequence(51608), Folder(workspace), Folder(workspace)
local Bodies, Selected = {}, {}
local Params = RaycastParams.new()
Params.FilterDescendantsInstances = {B}
for I = 1, 12 do Bodies[I], Selected[I] = Part(V(I*3,0,0),nil,A), true end
for Turn = 1, 55 do
	Progress(Turn)
	local I, Limit = Pick(12), Pick(12)
	Selected[I] = not Selected[I]
	Bodies[I].Parent = if Selected[I] then A else B
	local Expected = {}
	for K, Body in Bodies do if Selected[K] then table.insert(Expected, Body) end end
	local All = workspace:GetPartsInSphere(Z,50,Params)
	local Page = workspace:GetPartsInSphere(Z,50,Params,Limit)
	SameSet(All.Parts,Expected,"selected")
	Eq(Page.Truncated, #Expected > Limit)
	Eq(#Page.Parts, math.min(#Expected,Limit))
	for K, Body in Page.Parts do Eq(Body, All.Parts[K]) end
end
