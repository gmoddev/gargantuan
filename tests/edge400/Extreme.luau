-- SPDX-License-Identifier: MPL-2.0

-- @381
local Target, Observers, Values = Folder(game), {}, {}
for I = 1, 64 do
	local Key = "Channel_" .. I
	Observers[I] = Observe(Target:GetAttributeChangedSignal(Key), function()
		Eq(Target:GetAttribute(Key), Values[I], "isolated watcher " .. I)
	end)
end
for Round = 1, 4 do
	for Step = 0, 63 do
		local I = (Step*29+Round) % 64 + 1
		Values[I] = I * 10 + Round
		Target:SetAttribute("Channel_" .. I, Values[I])
	end
	for _, Count in Observers do Eq(Count(), Round, "one transition per round") end
end
Note("watchers", #Observers)

-- @382
local Tags, Objects = game:GetService("Tags"), {}
for I = 1, 1024 do
	Objects[I] = Folder(game)
	Tags:Add(Objects[I], "slot" .. I)
end
for I, Object in Objects do
	SameList(Tags:GetTagged("slot" .. I), {Object}, "full index")
	if I % 2 == 0 then Tags:Remove(Object, "slot" .. I) end
end
for I = 2, 1024, 2 do Tags:Add(Objects[I-1], "reused" .. I) end
for I = 2, 1024, 2 do
	Eq(#Tags:GetTagged("slot" .. I), 0, "retired generation")
	SameList(Tags:GetTagged("slot" .. (I-1)), {Objects[I-1]}, "old index")
	SameList(Tags:GetTagged("reused" .. I), {Objects[I-1]}, "new index")
end

-- @383
local Tags, Full, Forward, Reverse = game:GetService("Tags"), Folder(game), {}, {}
local Left, Right = Folder(game), Folder(game)
for I = 1, 64 do
	local Name = "all_" .. I
	Forward[I], Reverse[65-I] = Name, Name
	Tags:Add(Full, Name)
	if I ~= 1 then Tags:Add(Left, Name) end
	if I ~= 64 then Tags:Add(Right, Name) end
end
SameList(Tags:GetTaggedAll(Forward), {Full}, "missing either end")
SameList(Tags:GetTaggedAll(Reverse), {Full}, "reverse query")

-- @384
local G = Grid()
local Before = G:GetRevision()
local Edit = G:BeginEdit(Before)
for I = 0, 1023 do
	local Cell = V(I%32-16, math.floor(I/32)-16, -1)
	Edit:SetBlock(Cell, if I%3 == 0 then "Stone" else "Brick")
end
Eq(G:GetRevision(), Before, "pending")
Check(Edit:Commit() ~= Before, "published")
local Read = G:ReadRegion(V(-16,-16,-1), V(16,16,0))
Eq(#Read.Cells, 1024, "whole batch")
for I = 0, 1023 do
	local Cell = V(I%32-16, math.floor(I/32)-16, -1)
	Eq(G:GetBlock(Cell).Definition, if I%3 == 0 then "Stone" else "Brick", "command " .. I)
end

-- @385
local G = Grid()
G:Fill(V(-16,-16,-16), V(16,16,16), "Brick")
local Total = 0
for X = -16, 15, 4 do
	local Count = #G:ReadRegion(V(X,-16,-16),V(X+4,16,16)).Cells
	Eq(Count, 4096, "slab")
	Total += Count
end
Eq(Total, 32768, "volume")
for _, Edge in {-17,16} do
	for Axis = 1, 3 do
		local A, B = {-16,-16,-16}, {16,16,16}
		A[Axis], B[Axis] = Edge, Edge+1
		Eq(#G:ReadRegion(V(table.unpack(A)),V(table.unpack(B))).Cells, 0, "outside face")
	end
end

-- @386
local A, B, Bound = Grid(), Grid(), V(16,16,16)
A:Fill(Z, Bound, "Brick")
local Pattern = A:BeginEdit()
for X = 0, 15 do
	for Y = 0, 15 do
		local P = V(X,Y,(X*7+Y*3)%16)
		if (X+Y)%2 == 0 then Pattern:RemoveBlock(P)
		else Pattern:SetBlock(P, "Stone", {Up="+Z",Front="+X"}) end
	end
end
Pattern:Commit()
local Image = A:ReadPacked(Z, Bound)
Eq(buffer.len(Image.Cells), 8192, "packed bytes")
B:Fill(-Bound, Z, "Stone")
local Paste = B:BeginEdit()
Paste:WritePacked(-Bound, Z, Image)
Paste:Commit()
local Second = B:ReadPacked(-Bound, Z)
Eq(buffer.tostring(Second.Cells), buffer.tostring(Image.Cells), "packed image")
for I = 0, 4095 do
	local P = V(I%16, math.floor(I/16)%16, math.floor(I/256))
	local Source, Destination = A:GetBlock(P), B:GetBlock(P-Bound)
	Eq(Destination and Destination.Definition, Source and Source.Definition, "cell " .. I)
	if Source then
		Eq(Destination.Orientation.Front, Source.Orientation.Front, "front")
		Eq(Destination.Orientation.Up, Source.Orientation.Up, "up")
	end
end

-- @387
local G = Grid()
for I = 1, 16 do G:DefineChannel("channel" .. I, {Kind="UInt8",Default=I}) end
local Edit = G:BeginEdit()
Edit:Fill(Z, V(12,1,1), "Stone")
for I = 1, 16 do
	for X = 0, 11 do
		Edit:SetValue(V(X,0,0), "channel" .. I, if (X+I)%2 == 0 then I else 255-I)
	end
end
Edit:Commit()
for I = 1, 16 do
	for X = 0, 11 do
		Eq(G:GetValue(V(X,0,0),"channel" .. I), if (X+I)%2 == 0 then I else 255-I, "channel " .. I)
	end
end

-- @388
local All = {}
for I = 0, 255 do
	All[I+1] = Part(V(3*(I%16)-22,0,3*math.floor(I/16)-22))
end
local function Query()
	local Result = workspace:GetPartsInBox(CFrame.new(), V(55,4,55), nil, 256)
	Eq(Result.Truncated, false, "exact capacity")
	return Result.Parts
end
local First = Query()
SameSet(First, All, "membership")
SameList(Query(), First, "stable full result")

-- @389
local Count, Tail, OutOfOrder = 0, nil, false
for I = 1, 4097 do
	Tail = task.defer(function()
		Count += 1
		if Count ~= I then OutOfOrder = true end
	end)
end
Frame(2)
Eq(Count, 4096, "one turn")
Check(task.cancel(Tail), "tail remains cancelable")
Frame(2)
Eq(Count, 4096, "no late delivery")
Eq(OutOfOrder, false, "FIFO")

-- @390
local Count, TimerAt = 0, nil
local function Next()
	Count += 1
	if Count == 1 then task.delay(0, function() TimerAt = Count end) end
	if Count < 8192 then task.defer(Next) end
end
task.defer(Next)
Frame(2)
Check(Count > 0 and Count <= 4096, "bounded first turn")
WaitFor(function() return Count == 8192 and TimerAt ~= nil end, "timer and chain", 10)
Frame(2)
Eq(Count, 8192, "chain length")
Check(TimerAt < Count, "timer starvation")
Note("timerAt", TimerAt)

-- @391
local Engine, Size = Pool(), 1024*1024
local Data = buffer.create(Size)
for Page = 0, 255 do
	buffer.writeu32(Data, Page*4096, 100000+Page)
	buffer.writeu32(Data, Page*4096+4092, 900000-Page)
end
local Output = Complete(assert(Engine:Submit(Data)))
Eq(buffer.len(Output), Size, "full length")
for Page = 0, 255 do
	Eq(buffer.readu32(Output, Page*4096), 100000+Page, "page start")
	Eq(buffer.readu32(Output, Page*4096+4092), 900000-Page, "page end")
end
Engine:Close()

-- @392
local Value = buffer.create(65536)
for I = 0, 65535 do buffer.writeu8(Value, I, (I*17 + math.floor(I/256))%256) end
local Revision = Put(Bytes, "limit", Value, "0")
local Record = Read(Bytes, "limit")
Eq(Record.Revision, Revision, "read revision")
Eq(buffer.len(Record.Value), 65536, "maximum record")
Eq(buffer.tostring(Record.Value), buffer.tostring(Value), "all bytes")

-- @393
-- :Server
local Text = FromClient()
Eq(#Text, 16384, "encoded bytes")
Eq(utf8.len(Text), 4096, "scalars")
Eq(Text, string.rep(utf8.char(0x1f309),4096), "full payload")
-- :First
Accepted(Pipe:TryFireServer(string.rep(utf8.char(0x1f309),4096)))

-- @394
-- :Server
local List = FromClient()
Eq(#List, 128, "references")
for I, Reference in List do Eq(Reference, Rpc, "identity " .. I) end
-- :First
Accepted(Pipe:TryFireServer(table.create(128,Rpc)))

-- @395
-- :Server
local Count = 0
Rpc:SetServerHandler(function(_, Data)
	Count += 1
	Eq(buffer.len(Data), 65536, "server length")
	Eq(buffer.readu8(Data,65535), 71, "server tail")
	return Data
end)
WaitFor(function() return Count > 0 end, "large request")
Frame(6)
Eq(Count, 1, "server calls")
-- :First
local Data = buffer.create(65536)
buffer.fill(Data,0,193)
buffer.writeu8(Data,65535,71)
local Output = Rpc:InvokeServer(Data)
Check(Output ~= Data, "distinct result")
Eq(buffer.tostring(Output), buffer.tostring(Data), "all reply bytes")
buffer.writeu8(Output,0,0)
Eq(buffer.readu8(Data,0), 193, "independent ownership")

-- @396
local Items, Counts = {}, {}
local Root = New("ScreenGui", game)
for I = 1, 1024 do
	local Target = New("Frame", Root)
	local Fade = Tween(Target, {BackgroundTransparency=1}, 0.04)
	Fade.Completed:Connect(Watch(function(State)
		Eq(State, Enum.PlaybackState.Completed, "terminal " .. I)
		Counts[I] = (Counts[I] or 0) + 1
	end))
	Items[I] = {Fade, Target}
end
for _, Pair in Items do Pair[1]:Play() end
Frame(10)
for I, Pair in Items do
	Eq(Pair[2].BackgroundTransparency, 1, "terminal value")
	Eq(Counts[I], 1, "terminal count " .. I)
end

-- @397
local Map, Ids, Unique = game:GetService("ActionMap"), {}, {}
Map:UnbindAction("Interact") -- The shipped interaction policy binds E and ButtonA.
local Initial = Map:GetBindingCount()
Eq(Initial, 0, "isolated empty facade")
for I = 1, 128 do
	for _, Code in {Enum.KeyCode.A,Enum.KeyCode.B,Enum.KeyCode.C,Enum.KeyCode.D} do
		local Id = Map:BindKey("Control" .. I, Code, 1, 0, false)
		Check(Id > 0 and not Unique[Id], "unique positive id")
		Unique[Id] = true
		table.insert(Ids, Id)
	end
end
Eq(Map:GetBindingCount(), 512, "saturated")
for I = 0, 511 do
	local Id = Ids[1+(I*47)%512]
	Check(Map:Unbind(Id), "remove")
	Eq(Map:GetBindingCount(), 511-I, "remaining")
end

-- @398
local Scope, Forward, Backward = Reactive.Scope(), {}, {}
for I = 1, 4096 do Forward[I], Backward[I] = I, 4097-I end
local Data, Made, Indexes = Scope:Value(Forward), 0, {}
local Rows = Scope:Keyed(Data, function(Id) return Id end, function(Item, Id, Value, Index)
	Made += 1
	Indexes[Id] = Index
	return Item:New("Folder", {Name="row" .. Id})
end)
local Initial = table.clone(Reactive.Peek(Rows))
Eq(#Initial, 4096, "original collection")
Data:Set(Backward)
Frame(3)
local Result = Reactive.Peek(Rows)
Eq(Made, 4096, "factory calls")
Eq(#Result, 4096, "mapped collection")
for I = 1, 4096 do
	Eq(Result[I], Initial[4097-I], "retained " .. I)
	Eq(Reactive.Peek(Indexes[4097-I]), I, "updated index")
end
Scope:Destroy()

-- @399
local A = Part()
A.Transparency = 0.125
local Motion = game:GetService("TweenService"):Create(A,
	TweenInfo.new(0.001, Enum.EasingStyle.Linear, Enum.EasingDirection.In, 1000, true, 0),
	{Transparency=1})
local Count = Observe(Motion.Completed, function(State) Eq(State, Enum.PlaybackState.Completed) end)
Motion:Play()
Frame(80)
Eq(Count(), 0, "still repeating")
Check(A.Transparency > 0.125 and A.Transparency <= 1, "oscillating")
Frame(60)
Eq(Count(), 1, "single terminal")
Eq(A.Transparency, 0.125, "exact return")

-- @400
local G, Digests = Grid(), {}
for I = 1, 1024 do
	local Key = "project:part_" .. I
	G:DefineBlock(Key, {Shape=if I%2 == 0 then "Cube" else "Wedge",
		Color=Color3.fromRGB(I%256, math.floor(I/256), 55)})
	Digests[I] = G:GetDefinitionDigest(Key)
	Check(type(Digests[I]) == "string" and #Digests[I] > 0, "definition present " .. I)
end
for I = 1, 1024 do
	local Key = "project:part_" .. I
	Eq(G:GetDefinitionDigest(Key), Digests[I], "definition " .. I)
end
local Sampled = {}
for _, I in {1,128,257,513,1024} do
	local Key = "project:part_" .. I
	local At = V(I%7,I%11,I%13)
	G:SetBlock(At,Key)
	Sampled[At] = Key
end
Eq(#G:ReadRegion(Z, V(7,11,13)).Cells, 5, "five placements")
for At, Key in Sampled do
	Eq(G:GetBlock(At).Definition, Key, "far key " .. Key)
end
