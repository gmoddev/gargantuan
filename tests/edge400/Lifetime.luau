-- SPDX-License-Identifier: MPL-2.0

-- @311
-- :Owner
local Pulse = Folder(game, "Pulse")
Pulse.ChildAdded:Connect(function(Child)
	game:SetAttribute("Context", script.Destroyed and Child.Name or "live")
end)
-- :Test
game.Owner:Destroy()
Folder(game.Pulse, "after")
Eq(game:GetAttribute("Context"), "after", "retired script context")

-- @312
-- :Owner
local Scope, Pulse = Reactive.Scope(), Folder(game, "Pulse")
local function Increment(Key)
	game:SetAttribute(Key, (game:GetAttribute(Key) or 0) + 1)
end
Pulse.ChildAdded:Connect(function() Increment("Plain") end)
Scope:Apply(Pulse, {[Reactive.OnEvent("ChildAdded")]=function() Increment("Scoped") end})
-- :Test
Folder(game.Pulse)
Eq(game:GetAttribute("Plain"), 1, "ordinary before")
Eq(game:GetAttribute("Scoped"), 1, "scoped before")
game.Owner.Enabled = false
Folder(game.Pulse)
Eq(game:GetAttribute("Plain"), 2, "ordinary after")
Eq(game:GetAttribute("Scoped"), 1, "scoped after")

-- @313
-- :Owner
Folder(game, "Pulse").ChildAdded:Once(function(Child)
	game:SetAttribute("Only", Child.Name)
end)
-- :Test
game.Owner:Destroy()
Folder(game.Pulse, "first")
Folder(game.Pulse, "second")
Eq(game:GetAttribute("Only"), "first", "one-shot after retirement")

-- @314
-- :Owner
local Pulse = Folder(game, "Pulse")
game:SetAttribute("Waiting", true)
local Child = Pulse.ChildAdded:Wait()
game:SetAttribute("Resumed", Child.Name)
-- :Test
Check(game:GetAttribute("Waiting"), "wait entered")
game.Owner:Destroy()
Folder(game.Pulse, "one")
Folder(game.Pulse, "two")
Frame(2)
Eq(game:GetAttribute("Resumed"), "one", "surviving waiter")

-- @315
local Publisher = Folder(game, "Source")
local Count, Link = Observe(Publisher.ChildAdded)
Folder(Publisher)
Check(Link.Connected, "active")
Publisher:Destroy()
local Other = Folder(game, "Source")
Folder(Other)
Eq(Link.Connected, false, "dead publisher")
Eq(Count(), 1, "no rebinding")

-- @316
local SignalA = Signal.new()
local A, Link = Observe(SignalA)
local B, Other = Observe(SignalA)
SignalA:Fire(1)
Link:Disconnect()
Link:Disconnect()
SignalA:Fire(2)
Check(not Link.Connected and Other.Connected, "independent handles")
Eq(A(), 1, "retired")
Eq(B(), 2, "other")

-- @317
local Scope, Total = Reactive.Scope(), 0
Scope:OnCleanup(function() Total += 1 end)
Scope:Destroy()
Scope:Destroy()
Eq(Total, 1, "cleanup count")

-- @318
local Scope = Reactive.Scope()
local Handle = Scope:Value(4)
Eq(Reactive.Peek(Handle), 4, "before retirement")
Scope:Destroy()
Reject(function() return Reactive.Peek(Handle) end, "retired read")
Reject(function() Handle:Set(9) end, "retired write")
Reject(function() return Reactive.Peek(Handle) end, "still retired")

-- @319
local Parent, Borrowed = Folder(game), Folder(game)
local Scope = Reactive.Scope()
local Name = Scope:Value("start")
local Owned = Scope:New("Folder", {Parent=Parent, Name=Name})
Scope:Apply(Borrowed, {Name=Name})
Name:Set("updated")
Frame(2)
Eq(Owned.Name, "updated", "owned live")
Eq(Borrowed.Name, "updated", "borrowed live")
Name:Set("queued")
Scope:Destroy()
Frame(2)
Check(Owned.Destroyed and not Borrowed.Destroyed, "distinct ownership")
Eq(Borrowed.Name, "updated", "retired queue")

-- @320
local Scope, Target = Reactive.Scope(), Folder(game)
local Name = Scope:Value("one")
local Link = Scope:Bind(Target, "Name", Name)
Eq(Target.Name, "one", "bound")
Link:Disconnect()
Name:Set("two")
Frame(2)
Eq(Target.Name, "one", "disconnected")
Scope:Bind(Target, "Name", Name)
Eq(Target.Name, "two", "rebound")
Name:Set("three")
Frame(2)
Eq(Target.Name, "three", "live again")
Scope:Destroy()

-- @321
local Scope, Parent = Reactive.Scope(), Folder(game)
local IDs = Scope:Value({7, 11})
local Rows = Scope:Keyed(IDs, function(Id) return Id end, function(Item, Id)
	return Item:New("Folder", {Name="item" .. Id})
end)
Scope:Apply(Parent, {[Reactive.Children]=Rows})
Frame(2)
local Old, Stable = Parent.item7, Parent.item11
IDs:Set({11})
Frame(2)
Check(Old.Destroyed and Parent.item11 == Stable, "item scope retired")
IDs:Set({11, 7})
Frame(2)
Check(Parent.item7 ~= Old and not Parent.item7.Destroyed, "fresh identity")
Eq(Parent.item11, Stable, "retained neighbor")
Scope:Destroy()

-- @322
local Scope, Parent = Reactive.Scope(), Folder(game)
local Show = Scope:Value(true)
local Output = Scope:When(Show, function(Item) return Item:New("Folder", {Name="Shown"}) end)
Scope:Apply(Parent, {[Reactive.Children]=Output})
Frame(2)
local A = Parent.Shown
Eq(#Parent:GetChildren(), 1, "shown once")
Show:Set(false)
Frame(2)
Check(A.Destroyed and #Parent:GetChildren() == 0, "retired output")
Show:Set(true)
Frame(2)
Eq(#Parent:GetChildren(), 1, "shown again")
Check(A ~= Parent.Shown, "recreated")
Scope:Destroy()

-- @323
local Scope, Parent = Reactive.Scope(), Folder(game)
local Child = Scope:New("Folder", {Name="Loan"})
local Children = Scope:Value({Child})
Scope:Apply(Parent, {[Reactive.Children]=Children})
Eq(Child.Parent, Parent, "composed")
Children:Set({})
Frame(2)
Check(Child.Parent == nil and not Child.Destroyed, "live detached")
Scope:Destroy()
Check(Child.Destroyed, "creating scope retired")

-- @324
-- :Owner
local Scope = Reactive.Scope()
Scope:OnCleanup(function() game:SetAttribute("Called", true) end)
Scope:New("Folder", {Name="Owned", Parent=game})
-- :Test
local Child = game.Owned
Check(not Child.Destroyed, "owned")
game.Owner:Destroy()
Frame(2)
Check(Child.Destroyed, "implicit destruction")
Eq(game:GetAttribute("Called"), nil, "suppressed cleanup")

-- @325
local Scope, Calls = Reactive.Scope(), {}
local State = Scope:Value(13)
local Stop = Scope:Observer(State):OnBind(function() table.insert(Calls, Reactive.Peek(State)) end)
SameList(Calls, {13}, "immediate")
State:Set(29)
Stop()
Frame(2)
State:Set(53)
Frame(2)
SameList(Calls, {13}, "observer retired")
Scope:Destroy()

-- @326
local A = Part()
local Fade = Tween(A, {Transparency=1}, 0.2)
local Count, Link = Observe(Fade.Completed)
Fade:Play()
Frame(3)
local LastValue = A.Transparency
Check(LastValue > 0 and LastValue < 1, "playing")
Fade:Destroy()
Reject(function() Fade:Play() end)
Frame(16)
Eq(A.Transparency, LastValue, "silent stop")
Eq(Link.Connected, false, "completion detached")
Eq(Count(), 0, "no notification")

-- @327
local A = Part()
local Fade = Tween(A, {Transparency=1}, 1)
local Count = Observe(Fade.Completed, function(State) Eq(State, Enum.PlaybackState.Cancelled, "cancelled") end)
Fade:Play()
Frame(2)
Fade:Pause()
Eq(Fade.PlaybackState, Enum.PlaybackState.Paused, "paused")
A:Destroy()
Frame(4)
Eq(Fade.Instance, nil, "weak target")
Eq(Count(), 1, "retirement event")

-- @328
local A = Part()
local Fade = Tween(A, {Transparency=1}, 0.04)
local Count, Link = Observe(Fade.Completed, function(State)
	Eq(State, Enum.PlaybackState.Completed, "terminal")
	Fade:Destroy()
end)
Fade:Play()
Frame(9)
Eq(A.Transparency, 1, "goal")
Eq(Count(), 1, "completion")
Eq(Link.Connected, false, "self-retired")

-- @329
local A = Part()
local Fade = Tween(A, {Transparency=1}, 0.2)
local States = {}
Observe(Fade.Completed, function(State) table.insert(States, State) end)
Fade:Play()
Frame(2)
Check(A.Transparency > 0 and A.Transparency < 0.5, "first sample")
Fade:Cancel()
Frame(2)
A.Transparency = 0.75
Fade:Play()
Frame(2)
Check(A.Transparency > 0.75 and A.Transparency < 0.85, "new basis")
Frame(16)
SameList(States, {Enum.PlaybackState.Cancelled, Enum.PlaybackState.Completed}, "reuse")

-- @330
local A = Part()
local Old = Tween(A, {Transparency=1, Position=V(18,0,0)}, 0.4)
local Count = Observe(Old.Completed, function(State) Eq(State, Enum.PlaybackState.Cancelled, "replacement") end)
Old:Play()
Frame(4)
local At = A.Position
Check(At.X > 0 and At.X < 18, "partial")
Tween(A, {Transparency=0.5}, 0.1):Play()
Frame(30)
Eq(A.Position, At, "unchallenged property released")
Eq(A.Transparency, 0.5, "replacement finished")
Eq(Count(), 1, "whole playback cancelled")

-- @331
-- :Owner
local A = Part()
A.Name = "Borrowed"
local Fade = Tween(A, {Transparency=1}, 0.5)
Fade.Completed:Connect(function() game:SetAttribute("Event", true) end)
Fade:Play()
-- :Test
Frame(3)
local A = workspace.Borrowed
local At = A.Transparency
Check(At > 0 and At < 1, "active")
game.Owner:Destroy()
Frame(40)
Eq(A.Transparency, At, "no further samples")
Eq(game:GetAttribute("Event"), nil, "silent retirement")

-- @332
local G, Edits = Grid(), {}
for Id = 1, 4 do Edits[Id] = G:BeginEdit() end
Reject(function() G:BeginEdit() end, "fifth edit")
Edits[3]:Cancel()
local NewEdit = G:BeginEdit()
NewEdit:SetBlock(Z, "Brick")
NewEdit:Commit()
Eq(G:GetBlock(Z).Definition, "Brick", "reused slot")
for Id, Handle in Edits do if Id ~= 3 then Handle:Cancel() end end

-- @333
local G = Grid()
local Before = G:GetRevision()
local Edit = G:BeginEdit()
Edit:SetBlock(Z, "Stone")
Edit:Fill(V(1,0,0), V(8,1,1), "Brick")
Edit:Cancel()
Reject(function() Edit:Commit() end, "retired edit")
Eq(G:GetRevision(), Before, "no publication")
for X = 0, 7 do Eq(G:GetBlock(V(X,0,0)), nil, "air") end

-- @334
local G, LastPoint = Grid(), V(24,1,1)
G:Fill(Z, LastPoint, "Stone")
local function Search()
	return G:FindConnected({Z}, {Bounds={Min=Z, MaxExclusive=LastPoint}})
end
local A, B, C, D = Search(), Search(), Search(), Search()
Eq(A:Step(1).Status, "More", "partial page")
A:Cancel()
local End = A:Step(4)
Eq(End.Status, "Cancelled", "cancel terminal")
Eq(#End.Cells, 0, "empty after cancel")
local Another = Search()
Eq(Another:Step(1).Status, "More", "slot reused")
for _, Cursor in {B,C,D,Another} do Cursor:Cancel() end

-- @335
local G = Grid()
G.Name = "Bay"
local Edit = G:BeginEdit()
Edit:SetBlock(Z, "Stone")
G:Destroy()
local Replacement = Grid()
Replacement.Name = "Bay"
Replacement:SetBlock(Z, "Brick")
local Before = Replacement:GetRevision()
Reject(function() Edit:Commit() end)
Eq(Replacement:GetRevision(), Before, "unrelated lifetime")
Eq(Replacement:GetBlock(Z).Definition, "Brick", "unchanged")

-- @336
local Holders = {}
local function Request(X)
	return workspace:RequestCollisionArea(V(X,0,0), V(X+1,1,1), 30)
end
for Id = 1, 8 do Holders[Id] = assert(Request(Id)) end
local Ninth, Reason = Request(9)
Eq(Ninth, nil, "consumer limit")
Check(Reason ~= nil, "reason")
Holders[4]:Release()
Eq(Holders[4]:GetStatus().Life, "Released", "released")
Holders[4] = assert(Request(9))
Eq(Request(10), nil, "only one slot")
for _, H in Holders do H:Release() end
Note("limit", Reason)

-- @337
-- :Owner
local Live = {}
for I = 1, 8 do Live[I] = assert(workspace:RequestCollisionArea(Z, V(I,1,1), 60)) end
-- Keep handles reachable after top-level return, independent of garbage collection.
workspace.ChildAdded:Connect(function() return #Live end)
-- :Test
local NewHolders = {}
for I = 1, 8 do NewHolders[I] = assert(workspace:RequestCollisionArea(Z, V(I,1,1), 60)) end
for _, H in NewHolders do
	Eq(H:GetStatus().Life, "Active", "new execution")
	H:Release()
end

-- @338
local First = Pool()
First:Close()
local Job, Status = First:Submit(buffer.create(1))
Eq(Job, nil, "closed admission")
Eq(Status, "Retired", "retired pool")
local Second = Pool()
Eq(buffer.tostring(Complete(assert(Second:Submit(buffer.fromstring("new"))))), "new", "new work")
Second:Close()

-- @339
local Engine, Jobs = Pool(), {}
local Data = buffer.fromstring("job")
for Index = 1, 8 do Jobs[Index] = assert(Engine:Submit(Data)) end
local Ninth, Reason = Engine:Submit(Data)
Eq(Ninth, nil, "blocked admission")
Eq(Reason, "Unavailable", "backpressure")
Eq(buffer.tostring(Complete(Jobs[4])), "job", "consume one")
Jobs[4] = assert(Engine:Submit(Data))
Eq(Engine:Submit(Data), nil, "one slot only")
for _, Job in Jobs do Eq(buffer.tostring(Complete(Job)), "job", "drain") end
Engine:Close()

-- @340
local Pick, Items = Sequence(51613), {}
for Step = 1, 70 do
	Progress(Step)
	local Slot = Pick(9)
	local Item = Items[Slot]
	if not Item or Item.Retired then
		local Scope, Target = Reactive.Scope(), Folder(game)
		local State = Scope:Value("fresh")
		Scope:Bind(Target, "Name", State)
		Items[Slot] = {Scope=Scope, State=State, Target=Target, Expected="fresh",
			Owned=Scope:New("Folder", {Parent=Target})}
	elseif Pick(3) == 1 then
		Item.State:Set("abandoned")
		Item.Scope:Destroy()
		Item.Retired = true
	else
		Item.Expected = "step" .. Step
		Item.State:Set(Item.Expected)
	end
	Frame(2)
	for _, Entry in Items do
		Check(not Entry.Target.Destroyed, "borrowed")
		Eq(Entry.Target.Name, Entry.Expected, "last live update")
		Eq(Entry.Owned.Destroyed, Entry.Retired or false, "ownership")
		Eq(#Entry.Target:GetChildren(), if Entry.Retired then 0 else 1, "retention")
	end
end
for _, Item in Items do Item.Scope:Destroy() end
