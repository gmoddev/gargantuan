-- SPDX-License-Identifier: MPL-2.0

-- @341
local G, Cell = Grid(), V(-2,5,3)
G:SetBlock(Cell, "Stone")
local At = G:CellToWorld(Cell)
local Other = Part(At - V(0,3,0))
Eq(workspace:Raycast(At+V(0,5,0), V(0,-10,0)).Instance, Other, "default part")
local Hit = Down(workspace, At)
Eq(Hit.Instance, G, "near grid")
Eq(Hit.GridHit.Cell, Cell, "selected cell")

-- @342
local G = Grid()
G:SetBlock(Z, "Brick")
local At = G:CellToWorld(Z)
G.CanCollide = true
Eq(Down(workspace, At).Instance, G, "before")
G.CanQuery = false
Eq(Down(workspace, At), nil, "query disabled")
Check(G.CanCollide, "collision independent")
G.CanQuery = true
Eq(Down(workspace, At).Instance, G, "restored")

-- @343
local G = Grid()
G:DefineBlock("project:ledge", {Shape="Slab", Collision="None", Queryable=true})
G:SetBlock(Z, "project:ledge")
local At = G:CellToWorld(Z)
local function Cross(Y)
	return workspace:Raycast(At+V(-3,Y,0), Along(6), GridParams())
end
Eq(Cross(0.25), nil, "open half")
local Hit = Cross(-0.25)
Eq(Hit.Instance, G, "visible slab")
Eq(Hit.GridHit.Cell, Z, "slab cell")

-- @344
local G, Cell = Grid(), V(-9,-3,-5)
G.CellSize = 0.5
G:SetBlock(Cell, "Stone")
G.CFrame = CFrame.new(11,2,-4) * CFrame.Angles(0,math.pi/2,0)
local At = G:CellToWorld(Cell)
Near((At - V(8.75,0.75,0.25)).Magnitude, 0, 0.0001, "rotated center")
Eq(G:WorldToCell(At), Cell, "inverse transform")
Eq(Down(workspace, At).GridHit.Cell, Cell, "world ray")

-- @345
local G, Room = Grid(), New("SpatialRegion", workspace)
local Edit = G:BeginEdit()
Edit:SetBlock(Z, "Brick")
workspace.CurrentSpatialRegion = Room
Edit:Commit()
local At = G:CellToWorld(Z)
Eq(Down(Room, At), nil, "selected chart")
Eq(Down(workspace, At).Instance, G, "original domain")
workspace.CurrentSpatialRegion = nil

-- @346
local G, A, B = Grid(), V(-4,2,7), V(-3,2,7)
G.CFrame = CFrame.new(4,-7,15) * CFrame.Angles(0,math.pi/2,0)
G:SetBlock(A, "Brick")
G:SetBlock(B, "Stone")
local P, Q = G:CellToWorld(A), G:CellToWorld(B)
local Piece = G:ExtractRegion(A, B+V(1,1,1), G:GetRevision())
Eq(Piece.Parent, G.Parent, "sibling")
for Id, At in {P, Q} do
	Near((Piece:CellToWorld(Along(Id-1))-At).Magnitude, 0, 0.0001, "preserved center")
	Eq(G:Raycast(At+V(0,2,0), V(0,-4,0)), nil, "removed")
	Eq(Down(workspace, At).Instance, Piece, "extracted")
end

-- @347
local A, B = Grid(), Grid()
A:SetBlock(Z, "Stone")
B:SetBlock(Z, "Brick")
B:SetBlock(Along(1), "Stone")
local RA, RB = A:GetRevision(), B:GetRevision()
Reject(function() A:MergeFrom(B,RA,RB) end)
Eq(A:GetRevision(), RA, "destination revision")
Eq(B:GetRevision(), RB, "source revision")
Check(A.Parent == workspace and B.Parent == workspace and A ~= B, "two siblings")
Eq(A:GetBlock(Z).Definition, "Stone", "destination unchanged")
Eq(A:GetBlock(Along(1)), nil, "no prefix")
Eq(B:GetBlock(Z).Definition, "Brick", "source intact")
Eq(B:GetBlock(Along(1)).Definition, "Stone", "source remainder")

-- @348
local G = ChannelGrid()
PutRow(G, {4})
local Older = G:BeginEdit(G:GetRevision())
Older:SetBlock(Along(1), "Brick")
Older:RemoveBlock(Z)
local Newer = G:BeginEdit(G:GetRevision())
Newer:SetValue(Z, "mark", 71)
local Revision = Newer:Commit()
Reject(function() Older:Commit() end)
Eq(G:GetRevision(), Revision, "newest state")
Row(G, {71,0})

-- @349
local G = ChannelGrid()
PutRow(G, {7,0,9,11,13,15})
local Edit = G:BeginEdit()
Edit:CopyRegion(Z, V(4,1,1), Along(2))
Edit:Commit()
Row(G, {7,0,7,0,9,11})

-- @350
local G = ChannelGrid()
PutRow(G, {1,3,9,27,81})
local Edit = G:BeginEdit()
Edit:MoveRegion(Along(1), V(5,1,1), Z)
Edit:Commit()
Row(G, {3,9,27,81,0})

-- @351
local A, B = Grid(), Grid()
local Name = "project:tile"
A:DefineBlock(Name, {Shape="Slab"})
B:DefineBlock(Name, {Shape="Cube"})
A:SetBlock(Z, "Stone")
A:SetBlock(Along(1), Name)
B:SetBlock(Z, "Brick")
local Image = A:ReadPacked(Z, V(2,1,1))
local Before = B:GetRevision()
local Edit = B:BeginEdit()
Reject(function()
	Edit:WritePacked(Z, V(2,1,1), Image)
	Edit:Commit()
end, "digest disagreement")
Eq(B:GetRevision(), Before, "unchanged")
Eq(B:GetBlock(Z).Definition, "Brick", "no valid prefix")
Eq(B:GetBlock(Along(1)), nil, "no bad suffix")

-- @352
local G = ChannelGrid()
PutRow(G, {47})
G:SetBlock(Z, "Stone", {Up="+X", Front="+Z"})
Eq(G:GetBlock(Z).Orientation.Up, "+X", "orientation")
Eq(G:GetValue(Z, "mark"), 47, "preserved override")
G:SetBlock(Z, "Brick", {Up="+X", Front="+Z"})
Eq(G:GetValue(Z, "mark"), 0, "new definition")

-- @353
local G = ChannelGrid()
PutRow(G, {1,2,3,4})
local Bounds = {Min=Z, MaxExclusive=V(4,1,1)}
local Before, Old = G:GetRevision(), G:FindActive("mark", Bounds)
local Edit = G:BeginEdit()
Edit:SetValue(Z, "mark", 0)
Edit:SetValue(Along(2), "mark", 0)
local After = Edit:Commit()
Check(Before ~= After, "advanced")
SameSet(Scan(G:FindActive("mark", Bounds), After), {Along(1),Along(3)}, "new scan")
SameSet(Scan(Old, Before), {Z,Along(1),Along(2),Along(3)}, "old scan")

-- @354
local G = Grid()
local A, B, C = Along(1), V(2,1,0), V(3,2,1)
for _, Cell in {Z,A,B,C} do G:SetBlock(Cell, "Stone") end
for Kind, Expected in {Face={Z,A}, Edge={Z,A,B}, Corner={Z,A,B,C}} do
	local Cursor = G:FindConnected({Z}, {Bounds={Min=Z,MaxExclusive=V(4,3,2)}, Adjacency=Kind})
	SameSet(Scan(Cursor, G:GetRevision()), Expected, Kind)
end

-- @355
local G = ChannelGrid()
G.Archivable = true
G:DefineBlock("project:corner", {Shape="Stairs"})
G:SetBlock(Z, "project:corner", {Up="+Z", Front="+Y"})
local Edit = G:BeginEdit()
Edit:SetValue(Z, "mark", 14)
Edit:Commit()
local Digest = G:GetDefinitionDigest("project:corner")
local Copy = G:Clone()
Copy.Parent = workspace
G:ReplaceDefinition("project:corner", {Shape="Slab"}, G:GetRevision())
G:RemoveBlock(Z)
Eq(Copy:GetDefinitionDigest("project:corner"), Digest, "copied definition")
Eq(Copy:GetBlock(Z).Orientation.Up, "+Z", "copied rotation")
Eq(Copy:GetValue(Z, "mark"), 14, "copied channel")

-- @356
local At = Center*Spacing
Commit(Terrain:FillBall(At, 3.25*Spacing, 2))
local Start, Delta = At+V(0,7,0)*Spacing, V(0,-14,0)*Spacing
Eq(workspace:Raycast(Start,Delta), nil, "default exclusion")
local Params = RaycastParams.new()
Params.IncludeTerrain = true
Eq(workspace:Raycast(Start,Delta,Params).Instance, Terrain, "installed surface")

-- @357
local At = Center*Spacing
Commit(Terrain:FillBall(At, 3.25*Spacing, 2))
local Body = Part(At)
local Params = RaycastParams.new()
Params.IncludeTerrain = true
local Result = workspace:GetPartsInSphere(At, 6*Spacing, Params, 1)
Eq(Result.Terrain, Terrain, "separate terrain")
Eq(Result.Truncated, false, "not truncated")
SameList(Result.Parts, {Body}, "one part")

-- @358
local At = Center*Spacing
Commit(Terrain:FillBall(At, 2.8*Spacing, 3))
local Body = Part(At - V(0,7,0)*Spacing, Unit*Spacing)
local Params = RaycastParams.new()
Params.IncludeTerrain = true
local function Shoot()
	return workspace:Raycast(At+V(0,5,0)*Spacing, V(0,-15,0)*Spacing, Params)
end
Eq(Shoot().Instance, Terrain, "near surface")
Commit(Terrain:ClearRegion(Center-Unit*5,Center+Unit*6))
Eq(Shoot().Instance, Body, "clear reached collision")

-- @359
local Room = New("SpatialRegion", workspace)
local Other = Room.Terrain
Check(Other ~= Terrain, "per-domain terrain")
local Before = Other:GetGridInfo().Revision
local First = Commit(Terrain:WriteRegion(Center,Center+Unit,Packet(1)))
Eq(Other:GetGridInfo().Revision, Before, "independent revision")
Eq(Sample(Center,Other), 32767, "other air")
Commit(Other:WriteRegion(Center,Center+Unit,Packet(1,110)), Other)
Eq(Terrain:GetGridInfo().Revision, First, "first stable")
Eq(Sample(Center), -250, "first sample")
Eq(Sample(Center,Other), -360, "second sample")

-- @360
local A = Part(V(-8,0,0))
local function Cast() return workspace:Raycast(Z, V(12,0,0)) end
Eq(Cast(), nil, "initial miss")
Tween(A, {CFrame=CFrame.new(7,0,0)}, 0.04):Play()
Frame(6)
local Hit = Cast()
Eq(Hit.Instance, A, "moved blocker")
Near(Hit.Distance, 6, 0.001, "new face")

-- @361
local A = Part()
Reject(function() Tween(A, {Position=Along(2), CFrame=CFrame.new(0,3,0)}, 0.1) end, "aliases")
Frame(3)
Eq(A.Position, Z, "untouched")
local Move = Tween(A, {Position=Along(8)}, 0)
Move:Play()
Frame(2)
Eq(A.Position, Along(8), "subsequent claim")

-- @362
local A = Part()
local Move = Tween(A, {Position=Along(5)}, 0.2)
local Count = Observe(Move.Completed, function(State) Eq(State, Enum.PlaybackState.Cancelled) end)
Move:Play()
Frame(2)
Move:Pause()
Eq(Move.PlaybackState, Enum.PlaybackState.Paused, "paused")
Tween(A, {CFrame=CFrame.new(0,8,0)}, 0.05):Play()
Frame(8)
Eq(Count(), 1, "old claim cancelled")
Eq(A.Position, V(0,8,0), "new CFrame")

-- @363
local A, Scope = Part(), Reactive.Scope()
local Alpha = Scope:Value(0.25)
Scope:Bind(A, "Transparency", Alpha)
Reject(function() Tween(A, {Transparency=0}, 0.2):Play() end, "bound property")
Alpha:Set(0.75)
Frame(4)
Eq(A.Transparency, 0.75, "binding active")
Scope:Destroy()

-- @364
local A, Scope = Part(), Reactive.Scope()
local Move = Tween(A, {Position=Along(8)}, 0.4)
Move:Play()
Frame(3)
Move:Pause()
local Pose = Scope:Value(CFrame.new(3,4,5))
Reject(function() Scope:Bind(A, "CFrame", Pose) end, "paused alias")
Move:Cancel()
Frame(2)
Scope:Bind(A, "CFrame", Pose)
Eq(A.Position, V(3,4,5), "released for binding")
Scope:Destroy()

-- @365
local A = Part()
local Motion = Tween(A, {Position=Along(60)}, 1)
Motion:Play()
Frame(4)
local Before = A.Position.X
A.Position = Along(-100)
Eq(A.Position.X, -100, "external write")
Frame()
Near(A.Position.X, Before+1, 0.001, "trajectory")

-- @366
local Button = New("TextButton", New("ScreenGui", game))
Button.Size = UDim2.fromOffset(60,60)
Frame(2)
local Slide = Tween(Button, {Position=UDim2.fromOffset(11,7)}, 0.098)
Slide:Play()
-- Capture the first rounded midpoint and compare after the layout safe point.
Frame(3)
Slide:Pause()
local Sampled = Button.Position
Frame(2)
Eq(Sampled.X.Scale, 0, "sample X scale")
Eq(Sampled.Y.Scale, 0, "sample Y scale")
Eq(Sampled.X.Offset, 6, "nearest X offset")
Eq(Sampled.Y.Offset, 4, "nearest Y offset")
Eq(Button.AbsolutePosition, Vector2.new(6,4), "arranged")

-- @367
local A, B = Part(), Part(Along(10))
local First, Second = Tween(A, {Transparency=1}), Tween(B, {Transparency=1})
local AtCallback
local Total = Observe(First.Completed, function()
	Second:Play()
	AtCallback = B.Transparency
end)
First:Play()
WaitFor(function() return AtCallback ~= nil end, "first completion")
Eq(AtCallback, 0, "no nested sample")
Frame(2)
Eq(Total(), 1, "first terminal")
Eq(B.Transparency, 1, "next sample")

-- @368
local Scope, Target = Reactive.Scope(), Folder(game, "first")
local Name = Scope:FromProperty(Target, "Name")
local Values = {}
Scope:Observer(Name):OnChange(function() table.insert(Values, Reactive.Peek(Name)) end)
Target.Name = "second"
Eq(Reactive.Peek(Name), "second", "immediate")
Target.Name = "third"
Eq(Reactive.Peek(Name), "third", "latest")
Eq(#Values, 0, "before flush")
Frame(2)
SameList(Values, {"third"}, "coalesced change")
Scope:Destroy()

-- @369
local Scope, Target = Reactive.Scope(), Folder(game)
local Name = Scope:Value("good")
local Link = Scope:Bind(Target, "Name", Name)
Name:Set(false)
Frame(2)
Eq(Target.Name, "good", "preserved")
Name:Set("next")
Frame(2)
Eq(Target.Name, "good", "suspended")
Link:Disconnect()
Scope:Bind(Target, "Name", Name)
Eq(Target.Name, "next", "explicit replacement")
Scope:Destroy()

-- @370
local Scope, Root, List = Roster({{Id="A", Label="old"}, {Id="B", Label="before"}})
local A, B = Root.A, Root.B
Check(A.AbsolutePosition.Y < B.AbsolutePosition.Y, "initial order")
List:Set({{Id="B",Label="after"}, {Id="A",Label="new"}})
Frame(3)
Check(Root.A == A and Root.B == B, "retained controls")
Eq(A.Text, "new", "new A")
Eq(B.Text, "after", "new B")
Check(B.AbsolutePosition.Y < A.AbsolutePosition.Y, "reordered layout")
Scope:Destroy()

-- @371
local Scope, Root, List = Roster({{Id="A",Label="kept"}, {Id="B",Label="second"}})
local A, B = Root.A, Root.B
List:Set({{Id="B",Label="oops"},{Id="B",Label="also"}})
Frame(3)
Check(Root.A == A and Root.B == B, "previous output")
Eq(B.Text, "second", "no partial record")
List:Set({{Id="A",Label="recovered"}, {Id="C",Label="fresh"}})
Frame(3)
Check(Root.A == A and B.Destroyed, "reconciled")
Eq(A.Text, "recovered", "updated")
Eq(Root.C.Text, "fresh", "created")
Scope:Destroy()

-- @372
local Scope = Reactive.Scope()
local Goal = Scope:Value(0)
local Spring = Scope:Spring(Goal, 1.5, 0.6)
Goal:Set(10)
Frame(6)
local At, Speed = Reactive.Peek(Spring), Spring:GetVelocity()
Check(At > 0 and Speed > 0, "forward motion")
Spring:Pause()
Goal:Set(At)
Frame(8)
Near(Reactive.Peek(Spring), At, 0.0001, "paused")
Near(Spring:GetVelocity(), Speed, 0.0001, "momentum")
Spring:Resume()
Frame(2)
Check(Reactive.Peek(Spring) > At, "retained velocity moves past new goal")
Scope:Destroy()

-- @373
local Scope = Reactive.Scope()
local Goal = Scope:Value(CFrame.new())
local Pose = Scope:Tween(Goal, TweenInfo.new(0.06,Enum.EasingStyle.Linear))
Reject(function() Scope:Spring(Goal, 4, 1) end)
Goal:Set(CFrame.new(5,4,3))
Frame(12)
Eq(Reactive.Peek(Pose).Position, V(5,4,3), "supported motion")
Scope:Destroy()

-- @374
local Source = Starter("Hud", false)
local A, B = Join()
local One, Two = A.PlayerGui.Hud, B.PlayerGui.Hud
Check(One ~= Two and One ~= Source and Two ~= Source, "owner copies")
Check(One.Child ~= Two.Child, "deep copy")
One.Child.Text = "private"
Eq(Two.Child.Text, "template", "other owner")
Eq(Source.Child.Text, "template", "template intact")

-- @375
Starter("Keep", false)
Starter("Reset", true)
local Player = Join()
Player.Character = New("KinematicCharacter", workspace)
local Gui = Player.PlayerGui
local Keep, Old = Gui.Keep, Gui.Reset
Keep.Child.Text, Old.Child.Text = "persistent", "temporary"
Player:RemoveCharacter()
Player.Character = New("KinematicCharacter", workspace)
Frame(2)
Eq(Gui.Keep, Keep, "persistent identity")
Eq(Keep.Child.Text, "persistent", "persistent edit")
Check(Old.Destroyed and Gui.Reset ~= Old, "replacement")
Eq(Gui.Reset.Child.Text, "template", "new template clone")

-- @376
local View = New("ViewportFrame", New("ScreenGui", game))
local Preview = Part(Along(5), nil, View)
local function Cast() return workspace:Raycast(Z, Along(12)) end
Frame(2)
Eq(Cast(), nil, "preview excluded")
Preview.Parent = workspace
Frame(2)
Eq(Cast().Instance, Preview, "world adoption")

-- @377
local Main = Part(Along(6), V(0.5,0.5,0.5))
local Mesh = New("AttachmentMesh", Main)
Mesh.CFrame = CFrame.new(0,4,0)
Frame(2)
Near(Mesh.WorldCFrame.Position.Y, 4, 0.001, "visual offset")
Eq(workspace:Raycast(V(0,4,0),Along(12)), nil, "visual only")
Eq(workspace:Raycast(Z, Along(12)).Instance, Main, "parent collider")

-- @378
local Body = Part(Z, nil, nil, true)
Body.GravityScale, Body.LinearDamping = 0, 0
Frame(3)
local Run = game:GetService("RunService")
local Events, Before, After = {}
Run.PreSimulation:Once(Watch(function()
	table.insert(Events, "pre")
	Before = Body.Position.X
	Body:SetLinearVelocity(Along(6))
	-- Frame() itself resumes in PreSimulation. Register only after the
	-- selected input has been sent, excluding the preceding PostSimulation.
	Run.PostSimulation:Once(Watch(function()
		table.insert(Events, "post")
		After = Body.Position.X
		Near(Body:GetLinearVelocity().X, 6, 0.01, "same step velocity")
	end))
end))
Frame(2)
SameList(Events, {"pre","post"}, "phase order")
Check(After > Before and After-Before < 0.3, "one frame of motion")

-- @379
local Trigger, Target = Signal.new(), Folder(game)
local Changes, Pending = {}
Observe(Target:GetAttributeChangedSignal("Key"), function()
	table.insert(Changes, Target:GetAttribute("Key"))
end)
Observe(Trigger, function(Value)
	Pending = task.defer(function() Target:SetAttribute("Key", Value) end)
end)
Trigger:Fire("abandoned")
Check(task.cancel(Pending), "cancel pending write")
Frame(2)
Eq(#Changes, 0, "suppressed")
Trigger:Fire("survives")
Eq(Target:GetAttribute("Key"), nil, "still deferred")
Frame(2)
SameList(Changes, {"survives"}, "attribute stream")

-- @380
local G, Mirror, Model, Pick = Grid(), Folder(game), {}, Sequence(51614)
Mirror:SetAttribute("Version", G:GetRevision())
local function Publish(Edit, Delta)
	local Ok, Result = pcall(function() return Edit:Commit() end)
	if Ok then
		Mirror:SetAttribute("Version", Result)
		for Index, Name in Delta do Model[Index] = Name end
	end
	return Ok
end
local Stale = 0
for Step = 1, 80 do
	Progress(Step)
	local Main = G:BeginEdit(Mirror:GetAttribute("Version"))
	local Delta = {}
	for _ = 1, Pick(4) do
		local Index, Value = Pick(16), Pick(3)
		if Value == 3 then
			Main:RemoveBlock(Along(Index))
			Delta[Index] = false
		else
			Delta[Index] = if Value == 1 then "Brick" else "Stone"
			Main:SetBlock(Along(Index), Delta[Index])
		end
	end
	local Conflict = Pick(3) == 1
	if Conflict then
		Stale += 1
		local Other = G:BeginEdit()
		local Name = if Model[17] == "Brick" then "Stone" else "Brick"
		Other:SetBlock(Along(17), Name)
		Check(Publish(Other,{[17]=Name}), "intervening commit")
	end
	Eq(Publish(Main, Delta), not Conflict, "admission")
	Eq(Mirror:GetAttribute("Version"), G:GetRevision(), "mirrored token")
	for Index = 1, 17 do
		local Cell = G:GetBlock(Along(Index))
		Eq(Cell and Cell.Definition or false, Model[Index] or false, "cell " .. Index)
	end
end
Note("conflicts", Stale)
