-- SPDX-License-Identifier: MPL-2.0

-- @001
local Hub = Folder(game)
local A, B = Folder(Folder(Hub)), Folder(Folder(Hub))
local Root = Folder()
local Leaf = Folder(Root)
local Arrived = Observe(B.ChildAdded)
local Enter = Observe(A.ChildAdded, function(Node)
	Eq(Node.Parent, A)
	Node.Parent = B
end)
Root.Parent = A
Eq(Enter(), 1)
Eq(Arrived(), 1)
Eq(#A:GetChildren(), 0)
SameList(B:GetChildren(), {Root}, "new branch")
Eq(Leaf.Parent, Root)

-- @002
local Parent = Folder(game)
local Child = Folder(Parent)
local Removed = Observe(Parent.ChildRemoved, function(Node)
	Eq(Node.Parent, nil)
	Node.Parent = Parent
end)
Child.Parent = nil
Eq(Removed(), 1)
SameList(Parent:GetChildren(), {Child}, "restored")

-- @003
local A, B = Folder(game), Folder(game)
local Child = Folder(A)
local Leaf = Folder(Folder(Child))
local Changes = Observe(Child.AncestryChanged, function()
	Reject(function() Child.Parent = Leaf end)
end)
Child.Parent = B
Eq(Changes(), 1)
Eq(Child.Parent, B)
Check(Leaf:IsDescendantOf(B))

-- @004
local Target, Root = Folder(game), Folder()
local Child = Folder(Folder(Root))
local Count = Observe(Target.ChildAdded, function(Value) Value:Destroy() end)
Root.Parent = Target
Eq(Count(), 1)
Eq(#Target:GetChildren(), 0)
Check(Root.Destroyed and Child.Destroyed, "grandchild retired")

-- @005
local Node = Folder(game)
local Calls = Observe(Node.Destroying, function()
	Eq(Node.Destroyed, true, "flag during Destroying")
	Node:Destroy()
end)
Node:Destroy()
Eq(Calls(), 1, "recursive Destroying")

-- @006
local Parent = Folder(game)
local First, Second = Folder(Parent), Folder(Parent)
local A = Observe(First.Destroying, function() Second:Destroy() end)
local B = Observe(Second.Destroying, function() First:Destroy() end)
Parent:ClearAllChildren()
Eq(A(), 1)
Eq(B(), 1)
Eq(#Parent:GetChildren(), 0)
Eq(Folder(Parent).Parent, Parent)

-- @007
local Parent = Folder(game)
local Original, Fresh = Folder(Parent, "Same"), nil
Original.Destroying:Connect(Watch(function() Fresh = Folder(Parent, "Same") end))
Original:Destroy()
Check(Fresh and Fresh ~= Original and not Fresh.Destroyed)
Eq(Parent:FindFirstChild("Same"), Fresh)
Eq(#Parent:GetChildren(), 1)

-- @008
local Root = Folder(game)
local A, B, C = Folder(Root), Folder(Root), Folder(Root)
Root.ChildRemoved:Once(Watch(function() Root:ClearAllChildren() end))
A.Parent = nil
Check(not A.Destroyed and B.Destroyed and C.Destroyed)
Eq(#Root:GetChildren(), 0)

-- @009
local Receiver, Tree = Folder(game), Folder()
local Branch = Folder(Tree)
local Leaf = Folder(Branch, "Tip")
local Seen = {}
Receiver.DescendantAdded:Connect(Watch(function(Node)
	Eq(Receiver:FindFirstChild("Tip", true), Leaf)
	Eq(Leaf.Parent, Branch)
	Eq(Branch.Parent, Tree)
	table.insert(Seen, Node)
end))
Tree.Parent = Receiver
SameSet(Seen, {Tree, Branch, Leaf}, "adoption")

-- @010
local Hub = Folder(game)
local A, B = Folder(Folder(Hub)), Folder(Folder(Hub))
local Branch = Folder(A)
local Leaf = Folder(Branch)
local Seen = false
A.DescendantRemoved:Connect(Watch(function(Node)
	if Node == Leaf then
		Seen = true
		Check(B:IsAncestorOf(Leaf) and not A:IsAncestorOf(Leaf), "committed ancestry")
	end
end))
Branch.Parent = B
Check(Seen, "leaf removal")

-- @011
local A = Folder(game)
local B = Folder(A)
local Add, Remove, Change = Observe(A.ChildAdded), Observe(A.ChildRemoved), Observe(B.AncestryChanged)
B.Parent = A
Eq(Add() + Remove() + Change(), 0)
SameList(A:GetChildren(), {B}, "unchanged")

-- @012
local Node = Folder(game)
local Leaf = Folder(Node)
Node.Parent = nil
Reject(function() Node.Parent = Node end)
Eq(Node.Parent, nil)
Eq(Leaf.Parent, Node)
Node.Parent = workspace
Check(workspace:IsAncestorOf(Leaf))

-- @013
local A = Folder()
local B = Folder(A)
local C = Folder(B)
Reject(function() A.Parent = C end)
Eq(A.Parent, nil)
A.Parent = game
SameList(C:GetAncestors(), {B,A,game}, "post-cycle")

-- @014
local Root = Folder(game)
local All, Keep, Visits = {}, {}, {}
for Index = 1, 9 do All[Index] = Folder(Root, "Twin") end
for Index, Value in Root:GetChildren() do
	table.insert(Visits, Value)
	if Index % 2 == 1 then Value.Parent = nil else table.insert(Keep, Value) end
end
SameSet(Visits, All, "visits")
SameSet(Root:GetChildren(), Keep, "retained")

-- @015
local Root = Folder(game)
local A = Folder(Root)
local B = Folder(A)
A.Archivable, B.Archivable = true, true
local Snapshot = Root:GetDescendants()
local Copy = A:Clone()
A:Destroy()
Copy.Parent = Root
SameSet(Snapshot, {A,B}, "old tree")
Eq(#Copy:GetChildren(), 1, "copied child")
SameSet(Root:GetDescendants(), {Copy, Copy:GetChildren()[1]}, "new tree")
Check(Copy ~= A and Copy:GetChildren()[1] ~= B)

-- @016
local A = Folder(game)
local B = Folder(A)
local C = Folder(B)
local Old = C:GetAncestors()
C.Parent = game
B.Parent = C
A.Parent = B
SameList(Old, {B,A,game}, "before")
SameList(A:GetAncestors(), {B,C,game}, "after")

-- @017
local A = Folder(game, "Echo")
local B = Folder(A, "Echo")
Check(not B:IsAncestorOf(B) and not B:IsDescendantOf(B))
Check(A:IsAncestorOf(B) and B:IsDescendantOf(A))
Check(not A:IsDescendantOf(B) and not B:IsAncestorOf(A))

-- @018
local Root = Folder(game)
local Mask = Folder(Root, "Coin")
local Body = New("Part", Mask, "Coin")
Eq(Root:FindFirstChild("Coin"), Mask)
Eq(Root:FindFirstChildOfClass("BasePart", true), nil)
Eq(Root:FindFirstChildWhichIsA("BasePart", true), Body)

-- @019
local Root = Folder(game, "Echo")
local Left, Right = Folder(Root, "Echo"), Folder(Root, "Echo")
local Leaf = Folder(Left, "Echo")
Eq(Leaf:FindFirstAncestor("Echo"), Left)
Leaf.Parent = Right
Eq(Leaf:FindFirstAncestor("Echo"), Right)
Eq(Leaf:FindFirstAncestorOfClass("Folder"), Right)

-- @020
local Root = Folder(game)
local A, B = Folder(Root, "A.B"), Folder(Root, "A.B")
local Entries = {[A] = 5, [B] = 9}
Eq(A:GetFullName(), B:GetFullName())
local Sum = 0
for _, Node in Root:GetChildren() do Sum += Entries[Node] end
Eq(Sum, 14)

-- @021
local Original = game:GetService("Lighting")
Original.Name = "Renamed"
local Decoy = Folder(game, "Lighting")
Eq(game:GetService("Lighting"), Original)
Eq(game:FindService("Lighting"), Original)
Eq(game.Lighting, Original)
Check(Original ~= Decoy)

-- @022
local User = Folder(game, "NonexistentService")
local Before = #game:GetChildren()
Eq(game:FindService(User.Name), nil)
local Ok, Value = pcall(function() return game:GetService(User.Name) end)
Check(not Ok or Value == nil)
Eq(#game:GetChildren(), Before)
Eq(game:FindFirstChild(User.Name), User)

-- @023
local Service = game:GetService("Workspace")
local Decoy = Folder(game, "Workspace")
Reject(function() Instance.new("Workspace") end)
Eq(game.Workspace, Service)
Check(not Decoy.Destroyed)

-- @024
local Target = Folder(game)
local Changed = Observe(Target:GetPropertyChangedSignal("ClassName"))
Reject(function() Target.ClassName = "Part" end)
Check(Target:IsA("Folder") and not Target:IsA("Part"))
Eq(Changed(), 0)

-- @025
local Target = Folder(game)
local Child = Folder(Target)
Reject(function() Target.Destroyed = true end)
Check(not Target.Destroyed and not Child.Destroyed)
Eq(Child.Parent, Target)

-- @026
local Target, Names = Folder(game), {}
Target:GetPropertyChangedSignal("Name"):Connect(Watch(function()
	table.insert(Names, Target.Name)
	if Target.Name == "Outer" then Target.Name = "Inner" end
end))
Target.Name = "Outer"
SameList(Names, {"Outer", "Inner"}, "commits")
Eq(Target.Name, "Inner")

-- @027
local Target = New("Part", game)
local Default = Target.Name
local Calls = Observe(Target:GetPropertyChangedSignal("Name"), function()
	if Target.Name == "Edit" then Target:ResetPropertyToDefault("Name") end
end)
Target.Name = "Edit"
Eq(Target.Name, Default)
Eq(Calls(), 2)

-- @028
local Target = Folder(game)
local Child = Folder(Target)
local Calls = Observe(Target.AncestryChanged)
Reject(function() Target:ResetPropertyToDefault("Parent") end)
Eq(Target.Parent, game)
Eq(Child.Parent, Target)
Eq(Calls(), 0)

-- @029
local Button = New("TextButton", game)
local Default = Button.Interactable
Button.Interactable = not Default
local Calls = Observe(Button:GetPropertyChangedSignal("Interactable"))
Button:ResetPropertyToDefault("Interactable")
Eq(Button.Interactable, Default)
Eq(Calls(), 1)

-- @030
local A = New("Part", workspace)
local B = Folder(A, "Transparncy")
A.Transparency = 0.25
Reject(function() A:ResetPropertyToDefault(B.Name) end)
Eq(A.Transparency, 0.25)
Eq(A:FindFirstChild("Transparncy"), B)

-- @031
local A = Folder(game)
local Count = Observe(A:GetAttributeChangedSignal("Repeat"), function()
	A:SetAttribute("Repeat", A:GetAttribute("Repeat"))
end)
A:SetAttribute("Repeat", 11)
Eq(Count(), 1)

-- @032
local A, Values = Folder(game), {}
A:GetAttributeChangedSignal("Key"):Connect(Watch(function()
	local Value = A:GetAttribute("Key")
	table.insert(Values, tostring(Value))
	if Value then A:SetAttribute("Key", nil) end
end))
A:SetAttribute("Key", 15)
SameList(Values, {"15", "nil"}, "nested deletion")
Eq(A:GetAttribute("Key"), nil)

-- @033
local A = Folder(game)
local Upper = Observe(A:GetAttributeChangedSignal("Key"), function() A:SetAttribute("key", true) end)
local Lower = Observe(A:GetAttributeChangedSignal("key"), function() A:SetAttribute("Key", 7) end)
A:SetAttribute("Key", 7)
Eq(Upper(), 1)
Eq(Lower(), 1)
Eq(A:GetAttribute("Key"), 7)
Eq(A:GetAttribute("key"), true)

-- @034
local A, Seen = Folder(game), {}
A:GetAttributeChangedSignal("Switch"):Connect(Watch(function()
	table.insert(Seen, A:GetAttribute("Switch"))
end))
for _, Value in {false, 0, "0"} do A:SetAttribute("Switch", Value) end
SameList(Seen, {false, 0, "0"}, "typed")

-- @035
local A = Folder(game)
A:SetAttribute("Count", 1)
local Snapshot = A:GetAttributes()
Snapshot.Count, Snapshot.Extra = 2, true
Eq(A:GetAttribute("Count"), 1)
Eq(A:GetAttribute("Extra"), nil)
A:SetAttribute("Count", 3)
Eq(Snapshot.Count, 2)

-- @036
local A = Folder(game)
A:SetAttribute("Pose", CFrame.new(1,2,3))
local Count = Observe(A:GetAttributeChangedSignal("Pose"))
local Invalid = CFrame.new(0, math.huge, 0)
Reject(function() A:SetAttribute("Pose", Invalid) end)
Eq(A:GetAttribute("Pose").Position, V(1,2,3))
Eq(Count(), 0)

-- @037
local A = Folder(game)
A:SetAttribute("Left", "old")
A:SetAttribute("Right", 5)
Reject(function() A:SetAttribute("Left", string.rep("森", 1400)) end)
Eq(A:GetAttribute("Left"), "old")
Eq(A:GetAttribute("Right"), 5)

-- @038
local A, Short = Folder(game), string.rep("a", 97) .. "森"
Eq(#Short, 100)
A:SetAttribute(Short, 14)
Reject(function() A:SetAttribute(Short .. "森", 2) end)
Eq(A:GetAttribute(Short), 14)

-- @039
local A = Folder(game)
for I = 1, 64 do A:SetAttribute("Item" .. I, I) end
Reject(function() A:SetAttribute("More", 65) end)
for I = 1, 64 do Eq(A:GetAttribute("Item" .. I), I) end
A:SetAttribute("Item44", nil)
A:SetAttribute("More", 65)
Eq(A:GetAttribute("More"), 65)

-- @040
local A = Folder(game)
local Chunk = string.rep("b", 3500)
for I = 1, 4 do A:SetAttribute("Chunk" .. I, Chunk) end
Reject(function() A:SetAttribute("Extra", Chunk) end)
Eq(A:GetAttribute("Extra"), nil)
Eq(A:GetAttribute("Chunk4"), Chunk)
A:SetAttribute("Chunk2", "x")
A:SetAttribute("Extra", Chunk)
Eq(#A:GetAttribute("Extra"), #Chunk)

-- @041
local A = Folder(game)
local Count = Observe(A:GetAttributeChangedSignal("Absent"))
A:SetAttribute("Absent", true)
A:SetAttribute("Absent", nil)
A:SetAttribute("Absent", nil)
Eq(Count(), 2)
A:SetAttribute("Absent", false)
Eq(Count(), 3)

-- @042
local A = Folder(game)
local Child = Folder(A)
local Count = Observe(Child.AncestryChanged, function() Reject(function() A:SetAttribute("Object", Child) end) end)
Child.Parent = Folder(A)
Eq(Count(), 1)
Eq(A:GetAttribute("Object"), nil)
Check(Child:IsDescendantOf(A))

-- @043
local Tags = game:GetService("Tags")
local A, B, C = Folder(game), Folder(game), Folder(game)
for _, Node in {C, B, A} do Tags:Add(Node, "All") end
local Old = Tags:GetTagged("All")
Tags:Remove(B, "All")
Tags:Remove(C, "All")
Tags:Add(C, "All")
Tags:Add(B, "All")
SameList(Tags:GetTagged("All"), Old, "stable order")
SameList(Old, {A,B,C}, "identity order")

-- @044
local Tags = game:GetService("Tags")
local A, B, C = Folder(game), Folder(game), Folder(game)
Tags:Add(A, "Red")
Tags:Add(B, "Red")
Tags:Add(B, "Red")
Tags:Add(B, "Blue")
Tags:Add(C, "Blue")
Tags:Remove(A, "Blue")
SameList(Tags:GetTaggedAll({"Blue","Red"}), {B}, "intersection")
SameSet(Tags:GetTags(B), {"Blue","Red"}, "forward")
Check(Tags:Has(B, "Red"))

-- @045
local Tags = game:GetService("Tags")
local Parent = Folder(game)
local Leaf = Folder(Parent)
Tags:Add(Parent, "Parent")
Tags:Add(Leaf, "Leaf")
Parent:Destroy()
local Replacement = Folder(game)
local NewLeaf = Folder(Replacement)
Eq(#Tags:GetTagged("Leaf"), 0)
Eq(#Tags:GetTagged("Parent"), 0)
Check(not Tags:Has(Replacement, "Parent") and not Tags:Has(NewLeaf, "Leaf"))

-- @046
local Tags = game:GetService("Tags")
local A = Folder(game)
Tags:Add(A, "Keep")
Reject(function() Tags:Add(A, "Front\0Tail") end)
Check(not Tags:Has(A, "Front"))
SameList(Tags:GetTags(A), {"Keep"}, "unchanged")

-- @047
local Tags = game:GetService("Tags")
local A, B = Folder(game), Folder(game)
local Composed, Decomposed = "é", "e" .. utf8.char(769)
Tags:Add(A, Composed)
Tags:Add(B, Decomposed)
SameList(Tags:GetTagged(Composed), {A}, "NFC")
SameList(Tags:GetTagged(Decomposed), {B}, "NFD")

-- @048
local Tags = game:GetService("Tags")
local Old, NewOwner = Folder(game), Folder(game)
Tags:Add(Old, "Live")
Tags:Add(Old, "Other")
Tags:Remove(Old, "Live")
Tags:Add(NewOwner, "Live")
SameList(Tags:GetTagged("Live"), {NewOwner}, "reused")
SameList(Tags:GetTags(Old), {"Other"}, "unrelated")

-- @049
local Root = Folder(game)
local Skip, Keep = Folder(Root, "Skip"), Folder(Root, "Keep")
local Leaf = Folder(Skip, "Leaf")
Root.Archivable, Keep.Archivable, Skip.Archivable, Leaf.Archivable = true, true, false, true
Reject(function() Root:Clone() end, "nonarchivable descendant refuses clone")
Eq(Skip.Parent, Root, "rejected clone leaves source")
Eq(Leaf.Parent, Skip, "rejected clone leaves descendant")
Skip.Archivable = true
local Copy = Root:Clone()
Check(Copy:FindFirstChild("Skip") and Copy:FindFirstChild("Skip") ~= Skip, "eligible branch cloned with new identity")
Check(Copy:FindFirstChild("Leaf", true) and Copy:FindFirstChild("Leaf", true) ~= Leaf,
	"eligible descendant cloned with new identity")
Check(Copy.Keep and Copy.Keep ~= Keep, "independent sibling")
Copy.Keep.Name = "Renamed"
Eq(Keep.Name, "Keep", "source unchanged")

-- @050
local Root = Folder(game)
local A, B = Folder(Root, "A"), Folder(Root, "B")
Root.Archivable, A.Archivable, B.Archivable = true, true, true
local Count = Observe(A:GetPropertyChangedSignal("Name"), function() B.Name = "Changed" end)
local Copy = Root:Clone()
Copy.A.Name = "Updated"
Eq(Count(), 0)
A.Name = "Original"
Eq(Count(), 1)
Eq(Copy.B.Name, "B")
Eq(B.Name, "Changed")

-- @051
local Root = Folder(game)
Root.Archivable = true
Root:SetAttribute("K", false)
local Copy = Root:Clone()
Eq(Copy:GetAttribute("K"), false)
Root:SetAttribute("K", nil)
Copy:SetAttribute("K", 21)
Eq(Root:GetAttribute("K"), nil)
Eq(Copy:GetAttribute("K"), 21)

-- @052
local Root, Child, Copy = Folder(game), Folder(), nil
Root.Archivable, Child.Archivable = true, true
Root.ChildAdded:Once(Watch(function() Copy = Root:Clone() end))
Child.Parent = Root
Eq(Copy.Parent, nil)
Eq(#Copy:GetChildren(), 1)
Check(Copy:GetChildren()[1] ~= Child)

-- @053
local Root = Folder(game)
local A, B = Folder(Root), Folder(Root)
local Middle = Folder(A)
local Leaf = Folder(Middle)
A.Parent = nil
Root:Destroy()
Check(Root.Destroyed and B.Destroyed)
Check(not A.Destroyed and not Leaf.Destroyed)
Eq(Leaf.Parent, Middle)
Eq(Middle.Parent, A)

-- @054
local Root = Folder(game)
local Child = Folder(Root)
Root.Parent = nil
Root:Destroy()
Check(Child.Destroyed and Root.Destroyed)
Reject(function() Root.Parent = game end)
Check(not table.find(game:GetChildren(), Root))

-- @055
local Dead, Live = Folder(game), Folder(game)
local Child = Folder(Live)
Dead:Destroy()
Reject(function() Child.Parent = Dead end)
Eq(Child.Parent, Live)
SameList(Live:GetChildren(), {Child}, "prior parent")

-- @056
local Parent = Folder(game)
local Child = Folder(Parent, "Name")
Parent.Name = "Outer"
Eq(Parent.Name, "Outer")
Eq(Parent:FindFirstChild("Name"), Child)

-- @057
local Pick, Root = Sequence(51601), Folder(game)
local Nodes, Parents = {[0] = Root}, {}
for I = 1, 9 do Nodes[I] = Folder(Root) Parents[I] = 0 end
local function Above(A, B)
	while B ~= 0 do
		B = Parents[B]
		if B == A then return true end
	end
	return false
end
local Denials = 0
for Turn = 1, 80 do
	Progress(Turn)
	local A, B = Pick(9), Pick(10) - 1
	if A == B or Above(A, B) then
		Reject(function() Nodes[A].Parent = Nodes[B] end)
		Denials += 1
	else
		Nodes[A].Parent = Nodes[B]
		Parents[A] = B
	end
	for I = 1, 9 do
		Eq(Nodes[I].Parent, Nodes[Parents[I]], "parent " .. I)
		for J = 1, 9 do Eq(Nodes[I]:IsAncestorOf(Nodes[J]), Above(I,J), "forest") end
	end
end
Check(Denials > 0)
Note("cycles", Denials)

-- @058
local Pick, Node, Model, Counts = Sequence(51602), Folder(game), {}, {}
for I = 1, 6 do
	local Name = "K" .. I
	Counts[Name] = Observe(Node:GetAttributeChangedSignal(Name))
end
local Expected = {}
for Turn = 1, 120 do
	Progress(Turn)
	local Key = "K" .. Pick(6)
	local Value = ({false, 0, true, "x"})[Pick(5)]
	if Model[Key] ~= Value then Expected[Key] = (Expected[Key] or 0) + 1 end
	Model[Key] = Value
	Node:SetAttribute(Key, Value)
	local All = Node:GetAttributes()
	for Name, Count in Counts do
		Eq(All[Name], Model[Name], Name)
		Eq(Count(), Expected[Name] or 0, "transitions")
	end
end

-- @059
local Pick, Tags = Sequence(51603), game:GetService("Tags")
local Nodes, Sets = {}, {}
for I = 1, 10 do Nodes[I], Sets[I] = Folder(game), {} end
for Turn = 1, 90 do
	Progress(Turn)
	local I, Name, Op = Pick(10), "T" .. Pick(3), Pick(5)
	if Op == 5 then
		Nodes[I]:Destroy()
		Nodes[I], Sets[I] = Folder(game), {}
	elseif Op <= 2 then
		Tags:Add(Nodes[I], Name)
		Sets[I][Name] = true
	else
		Tags:Remove(Nodes[I], Name)
		Sets[I][Name] = nil
	end
	local Other = "T" .. (Turn % 3 + 1)
	local Expected = {}
	for Index, Members in Sets do
		if Members[Name] and Members[Other] then table.insert(Expected, Nodes[Index]) end
	end
	SameSet(Tags:GetTaggedAll(if Name == Other then {Name} else {Name, Other}), Expected, "churn")
end

-- @060
local Pick, Root = Sequence(51604), Folder(game)
local Live, Detached, Sizes = {}, {}, {}
local function Make()
	local Branch = Folder(Root)
	Branch.Archivable = true
	Sizes[Branch] = Pick(4)
	for _ = 1, Sizes[Branch] do Folder(Branch).Archivable = true end
	table.insert(Live, Branch)
end
Make()
for Turn = 1, 55 do
	Progress(Turn)
	local Op = Pick(4)
	if #Live == 0 then Make() end
	local I = Pick(#Live)
	if Op == 1 and #Live < 16 then
		local Copy = Live[I]:Clone()
		Sizes[Copy] = Sizes[Live[I]]
		Eq(#Copy:GetChildren(), Sizes[Copy], "clone size")
		Copy.Parent = Root
		table.insert(Live, Copy)
	elseif Op == 2 then
		local Old = table.remove(Live, I)
		Old.Parent = nil
		table.insert(Detached, Old)
	elseif Op == 3 then
		Root:ClearAllChildren()
		for _, Node in Live do Check(Node.Destroyed) end
		table.clear(Live)
	elseif #Detached > 0 then
		local Old = table.remove(Detached)
		Old.Parent = Root
		table.insert(Live, Old)
	end
	SameSet(Root:GetChildren(), Live, "forest roots")
	for _, Node in Live do Eq(#Node:GetChildren(), Sizes[Node], "branch size") end
	for _, Node in Detached do Check(not Node.Destroyed and Node.Parent == nil) end
end
