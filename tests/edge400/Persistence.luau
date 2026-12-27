-- SPDX-License-Identifier: MPL-2.0

-- @166
local Revision = Put(Bytes, "zero", buffer.create(0), "0")
Poll(Bytes:PutAsync("zero", Buf("next"), "0"), "Conflict")
local Stored = Read(Bytes, "zero")
Eq(buffer.len(Stored.Value),0)
Eq(Stored.Revision,Revision)

-- @167
local Data = Buf("\0A\255B\0")
local Pending = Bytes:PutAsync("snap",Data)
buffer.fill(Data,0,42)
Poll(Pending,"Ok")
Eq(buffer.tostring(Read(Bytes,"snap").Value),"\0A\255B\0")

-- @168
Put(Bytes,"fresh",Buf("123"))
local Op = Bytes:GetAsync("fresh")
local Data = Poll(Op,"Ok").Record.Value
buffer.writeu8(Data,0,32)
Eq(buffer.tostring(Read(Bytes,"fresh").Value),"123")
Eq(Op:Poll().Status,"Consumed")

-- @169
local R1 = Put(Bytes,"a",Buf("start"))
local R2 = Put(Bytes,"a",Buf("now"),R1)
Poll(Bytes:PutAsync("a",Buf("late"),R1),"Conflict")
local Current = Read(Bytes,"a")
Eq(Current.Revision,R2)
Eq(buffer.tostring(Current.Value),"now")

-- @170
local First = Put(Bytes,"a",Buf("one"))
local Next = Put(Bytes,"a",Buf("two"),First)
Poll(Bytes:DeleteAsync("a",First),"Conflict")
Eq(Read(Bytes,"a").Revision,Next)
Poll(Bytes:DeleteAsync("a",Next),"Ok")
Missing(Bytes,"a")

-- @171
local Old = Put(Bytes,"same",Buf("old"))
Poll(Bytes:DeleteAsync("same",Old),"Ok")
local Current = Put(Bytes,"same",Buf("new"),"0")
Check(Current ~= Old, "revision reused")
Poll(Bytes:PutAsync("same",Buf("stale"),Old),"Conflict")
Eq(buffer.tostring(Read(Bytes,"same").Value),"new")

-- @172
local Token = Put(Bytes,"race",Buf("old"))
local Left = Bytes:PutAsync("race",Buf("L"),Token)
local Right = Bytes:PutAsync("race",Buf("R"),Token)
local A, B = Poll(Left), Poll(Right)
Check(A.Status == "Ok" and B.Status == "Conflict" or B.Status == "Ok" and A.Status == "Conflict")
local Result = Read(Bytes,"race")
Eq(Result.Revision, if A.Status == "Ok" then A.Revision else B.Revision)
Eq(buffer.tostring(Result.Value), if A.Status == "Ok" then "L" else "R", "winning payload")

-- @173
local Old = Put(Bytes,"canonical",Buf("first"))
Reject(function() Bytes:PutAsync("canonical",Buf("second"),"0"..Old) end)
Eq(Read(Bytes,"canonical").Revision,Old)

-- @174
local Op = Bytes:GetAsync("later")
Poll(Op,"Missing")
Eq(Op:Poll().Status,"Missing")
Put(Bytes,"later",Buf("yes"))
Eq(Op:Poll().Status,"Missing")
Eq(buffer.tostring(Read(Bytes,"later").Value),"yes")

-- @175
local Op = Bytes:PutAsync("constant",Buf("a"))
local Result = Poll(Op,"Ok")
local Updated = Put(Bytes,"constant",Buf("b"))
Check(Updated ~= Result.Revision)
for _ = 1, 3 do
	local Again = Op:Poll()
	Eq(Again.Status,"Ok")
	Eq(Again.Revision,Result.Revision)
end

-- @176
local Other = Stores:GetKeyValueStore("Fixture2")
local One = Put(Bytes,"item",Buf("one"))
Missing(Other,"item")
local Two = Put(Other,"item",Buf("two"))
Put(Bytes,"item",Buf("three"),One)
Eq(Read(Other,"item").Revision,Two)
Eq(buffer.tostring(Read(Other,"item").Value),"two")

-- @177
local Limit = string.rep("s",93) .. "森"
Eq(#Limit,96)
local Store = Stores:GetKeyValueStore(Limit)
Put(Store,"entry",Buf("first"))
Reject(function() Stores:GetKeyValueStore(Limit .. "x") end)
Eq(buffer.tostring(Read(Store,"entry").Value),"first")

-- @178
local At = string.rep("k",253) .. "猫"
Eq(#At,256)
local Revision = Put(Bytes,At,Buf("at"))
Reject(function() Bytes:PutAsync(At .. "z",Buf("over")) end)
Eq(Read(Bytes,At).Revision,Revision)

-- @179
for _, Timeout in {0,1.5,2001} do
	Reject(function() Bytes:PutAsync("late",Buf("bad"),nil,Timeout) end)
end
Missing(Bytes,"late")

-- @180
local Null = Stores:GetNull()
Put(Docs,"n",{Null=Null, Flag=false, Text="", Value=0})
local Value = Read(Docs,"n").Value
Eq(Value.Null,Null)
Check(Value.Null ~= Value.Missing)
Eq(Value.Flag,false)
Eq(Value.Text,"")
Eq(Value.Value,0)

-- @181
Put(Docs,"kinds",{Sequence=Stores:CreateArray(), Object={}})
local Copy = Read(Docs,"kinds").Value
Eq(getmetatable(Copy.Sequence),"DataStoreArray")
Eq(getmetatable(Copy.Object),nil)
Copy.Sequence[1] = "entry"
Copy.Object["1"] = 42
Put(Docs,"kinds",Copy)
local Next = Read(Docs,"kinds").Value
Eq(Next.Sequence[1],"entry")
Eq(Next.Object["1"],42)

-- @182
local Shared = {Left=7}
Put(Docs,"paths",{Rows={{Shared},{Shared}}})
Shared.Left = 42
local Rows = Read(Docs,"paths").Value.Rows
Eq(Rows[1][1].Left,7)
Rows[1][1].Left = 91
Eq(Rows[2][1].Left,7)
Eq(Shared.Left,42)

-- @183
local Nested = {Child={List={1,2,3},Saved="present"}}
local Operation = Docs:PutAsync("snap",Nested)
Nested.Child.List[2] = 33
Nested.Child.Saved = nil
Poll(Operation,"Ok")
local Stored = Read(Docs,"snap").Value
Eq(Stored.Child.Saved,"present")
Eq(Stored.Child.List[2],2)

-- @184
local Token = Put(Docs,"d",{Valid=true})
local Root = {Child={}}
Root.Child.Edge = Root
Reject(function() Docs:PutAsync("d",Root,Token) end)
local Kept = Read(Docs,"d")
Eq(Kept.Revision,Token)
Eq(Kept.Value.Valid,true)

-- @185
BadDocument({Text="otherwise valid", Child={1, StringKey=2}})

-- @186
BadDocument({Items={[1]=true,[3]=false}})

-- @187
local Raw = Buf("payload")
BadDocument({Nested={{Raw}}})
Put(Bytes,"bad",Raw)
Eq(buffer.tostring(Read(Bytes,"bad").Value),"payload")

-- @188
local Hooks = 0
local function Hook() Hooks += 1 end
BadDocument({Settings=setmetatable({Mode="on"},{__index=Hook,__iter=Hook,__len=Hook})})
Eq(Hooks,0)

-- @189
local Live = Folder(game)
BadDocument({Objects={Live}})
Eq(Live.Parent,game)

-- @190
local Token = Put(Docs,"before",{Number=-8})
local Value = {Outer={Inner={1,2,-math.huge}}}
Reject(function() Docs:PutAsync("before",Value) end)
local Original = Read(Docs,"before")
Eq(Original.Revision,Token)
Eq(Original.Value.Number,-8)

-- @191
local Name = string.rep("s",125) .. "猫"
Eq(#Name,128)
Put(Docs,"field",{[Name]=1})
Reject(function() Docs:PutAsync("field",{[Name .. "猫"]=2}) end)
Eq(Read(Docs,"field").Value[Name],1)

-- @192
local Value = {End=true}
for _ = 1, 12 do Value = {Child=Value} end
BadDocument(Value)

-- @193
local Rows = {}
for I = 1, 32 do Rows[I] = table.create(64,true) end
BadDocument({Rows=Rows})

-- @194
local Text = string.rep("x",16384)
BadDocument({Lines={Text,Text,Text,Text,"extra"}})

-- @195
local Token = Put(Docs,"item",{Alive=true})
Poll(Docs:DeleteAsync("item",Token),"Ok")
local Reopen = Stores:GetDocumentStore("Fixture")
Missing(Reopen,"item")
Poll(Reopen:PutAsync("item",{Alive=false},Token),"Conflict")
Missing(Docs,"item")

-- @196
Put(Docs,"read",{Nested={{K="retained"}}})
local Op = Docs:GetAsync("read")
local First = Poll(Op,"Ok")
for _ = 1, 4 do Eq(Op:Poll().Status,"Consumed") end
Eq(First.Record.Value.Nested[1].K,"retained")

-- @197
local Pick, Model = Sequence(51609), {}
local Conflicts, Deletes = 0, 0
for Turn = 1, 56 do
	Progress(Turn)
	local Key, Choice = "K"..Pick(5), Pick(5)
	local Current = Model[Key]
	if Current and Choice == 1 then
		Poll(Docs:DeleteAsync(Key,Current.Token),"Ok")
		Model[Key] = nil
		Deletes += 1
	elseif Current and Choice == 2 then
		Poll(Docs:PutAsync(Key,{Turn=Turn},"0"),"Conflict")
		Conflicts += 1
	else
		local Token = Put(Docs,Key,{Turn=Turn},if Current then Current.Token else "0")
		Model[Key] = {Token=Token, Turn=Turn}
	end
	if Model[Key] then
		local Record = Read(Docs,Key)
		Eq(Record.Value.Turn,Model[Key].Turn)
		Eq(Record.Revision,Model[Key].Token)
	else
		Missing(Docs,Key)
	end
end
Check(Deletes > 0 and Conflicts > 0)
Note("conflicts",Conflicts)
Note("deletions",Deletes)

-- @198
-- :Author
local Tags = game:GetService("Tags")
local Root = Folder(workspace,"Twins")
Root.Archivable = true
for I, Value in {V(2,-1,3), false} do
	local Child = Folder(Root,"Twin")
	Child.Archivable = true
	Child:SetAttribute("Payload",Value)
	Tags:Add(Child,"Tag"..I)
end
Eq(#Root:GetChildren(),2)
-- :Reopen
local Tags = game:GetService("Tags")
local A,B = Tags:GetTagged("Tag1"), Tags:GetTagged("Tag2")
Eq(#A,1)
Eq(#B,1)
Check(A[1] ~= B[1])
Eq(A[1]:GetAttribute("Payload"),V(2,-1,3))
Eq(B[1]:GetAttribute("Payload"),false)
Eq(A[1].Parent,workspace.Twins)
Eq(B[1].Parent,workspace.Twins)

-- @199
-- :Author
local Root = Folder(workspace,"Archive")
local Hidden = Folder(Root,"Hidden")
local Leaf = Folder(Hidden,"HiddenLeaf")
Root.Archivable, Hidden.Archivable, Leaf.Archivable = true,false,true
Eq(Leaf.Parent,Hidden)
-- :Reopen
Eq(workspace.Archive:FindFirstChild("HiddenLeaf",true),nil)
local Restored = workspace.Archive:FindFirstChild("Hidden")
Check(Restored ~= nil, "nonarchivable parent emitted")
Eq(#Restored:GetChildren(), 0, "nonarchivable descendants omitted")

-- @200
-- :Author
local Actor = New("Character",workspace,"SavedActor")
Actor.Archivable = true
local Pivot = Folder(Actor,"Inside")
Pivot.Archivable = true
local Root = Part(V(2,5,7),nil,Pivot)
local Decoy = Part(V(20,5,7),nil,Actor)
Root.Name, Decoy.Name = "Root","Root"
Root.Archivable, Decoy.Archivable = true,true
Actor.RootPart = Root
Actor.CFrame = CFrame.new(2,5,7)
Eq(Actor.RootPart,Root)
-- :Reopen
local Actor = workspace.SavedActor
Eq(Actor.RootPart, Actor.Inside.Root)
Check(Actor.RootPart ~= Actor.Root)
Eq(Actor.CFrame.Position,V(2,5,7))
Eq(Actor.RootPart.Position, Actor.CFrame.Position)

-- @201
-- :Author
local G = Grid()
G.Name, G.Archivable = "Stamp",true
G:DefineBlock("project:step",{Shape="Stairs"})
G:DefineChannel("save",{Kind="UInt8", Default=2, Persistent=true})
G:DefineChannel("session",{Kind="UInt8", Default=3, Persistent=false})
G:SetBlock(Z,"project:step",{Up="+Y",Front="+X"})
local Edit = G:BeginEdit()
Edit:SetValue(Z,"save",98)
Edit:SetValue(Z,"session",71)
Edit:Commit()
Eq(G:GetValue(Z,"session"),71)
-- :Reopen
local G = workspace.Stamp
Eq(G:GetBlock(Z).Definition,"project:step")
Eq(G:GetBlock(Z).Orientation.Front,"+X")
Eq(G:GetValue(Z,"save"),98)
-- The whole nonpersistent declaration can be omitted. Re-declare it
-- before checking that the previous override did not survive the save.
local Absent = Reject(function() G:GetValue(Z,"session") end, "transient declaration omitted")
Check(string.find(Absent, "Unknown channel", 1, true), "missing channel diagnostic")
G:DefineChannel("session",{Kind="UInt8", Default=3, Persistent=false})
Eq(G:GetValue(Z,"session"),3,"transient default")

-- @202
-- :Author
local G = Grid()
G.Name, G.Archivable = "Mover",true
G.CFrame = CFrame.new(5,8,-4)
G:SetBlock(Z,"Stone")
G:SetMotionMode("Dynamic",G:GetRevision())
G:SetAssemblyVelocity(V(3,0,0),Z,G:GetRevision())
Eq(G.MotionMode,"Dynamic")
Eq(G.CFrame.Position,V(5,8,-4))
-- :Reopen
local G = workspace.Mover
Eq(G.MotionMode,"Static")
Eq(G.CFrame.Position,V(5,8,-4))
Eq(G:GetBlock(Z).Definition,"Stone")

-- @203
-- :Author
local Root = New("ScreenGui",game,"Canvas")
local Panel = New("Frame",Root,"Panel")
Root.Archivable, Panel.Archivable = true,true
Panel.Size = UDim2.fromOffset(117,41)
Panel.Position = UDim2.fromOffset(21,22)
Panel:GetPropertyChangedSignal("Name"):Connect(function() Panel:SetAttribute("OldSignal",true) end)
Panel.Name = "ListenerCheck"
Eq(Panel:GetAttribute("OldSignal"),true,"original listener")
Panel.Name = "Panel"
Panel:SetAttribute("OldSignal",nil)
Frame(2)
Eq(Panel.AbsoluteSize.X,117)
-- :Reopen
local Panel = game.Canvas.Panel
Eq(Panel.Size.X.Offset,117)
Eq(Panel.Position.Y.Offset,22)
Eq(Panel.AbsoluteSize.X,0,"before layout")
Panel.Name = "NewName"
Eq(Panel:GetAttribute("OldSignal"),nil)

-- @204
-- :Author
local Body = Part(V(4,10,2),nil,nil,true)
Body.Name, Body.Archivable = "Moving",true
Body.Friction, Body.Restitution, Body.GravityScale = 3.25,0.75,0
Frame(2)
Body:SetLinearVelocity(V(6,0,0))
Frame()
Check(Body:GetLinearVelocity().X > 0)
-- :Reopen
local Body = workspace.Moving
Eq(Body.Friction,3.25)
Eq(Body.Restitution,0.75)
Frame(2)
Near(Body:GetLinearVelocity().Magnitude,0)

-- @205
-- :Author
local Sound = New("Sound",workspace,"Music")
Sound.Archivable = true
Sound.MixCategory = Enum.SoundMixCategory.Music
Sound.Volume = 0.375
Sound:Play()
Sound.TimePosition = 1.25
Sound:Pause()
Eq(Sound.PlaybackState,Enum.SoundPlaybackState.Paused,"transient playback")
Eq(Sound.TimePosition,1.25,"seek")
Eq(Sound.MixCategory,Enum.SoundMixCategory.Music)
-- :Reopen
local Sound = workspace.Music
Eq(Sound.MixCategory,Enum.SoundMixCategory.Music)
Eq(Sound.Volume,0.375)
Eq(Sound.PlaybackState,Enum.SoundPlaybackState.Stopped,"fresh playback")
Eq(Sound.TimePosition,0,"transient seek cleared")
