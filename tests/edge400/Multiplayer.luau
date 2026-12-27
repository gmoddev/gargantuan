-- SPDX-License-Identifier: MPL-2.0

-- @061
-- :Server
local Packets = Collect(Pipe.OnPlayerEvent)
Received(Packets,7)
for Index, Token in {"go","go","wait","go","go","wait","stop"} do
	Eq(Packets[Index][1],People[1])
	Eq(Packets[Index][2],Token,"order")
end
-- :First
for _, Token in {"go","go","wait","go","go","wait","stop"} do Accepted(Pipe:TryFireServer(Token)) end

-- @062
-- :Server
local Packets = Collect(Pipe.OnServerEvent)
for I = 1,4 do Pipe:FireClient(People[1],-I) end
Received(Packets,4)
for I, Row in Packets do Eq(Row.n,2) Eq(Row[1].Slot,Slot) Eq(Row[2],I) end
-- :First
local Packets = Collect(Pipe.OnClientEvent)
for I = 1,4 do Pipe:FireServer(I) end
Received(Packets,4)
for I, Row in Packets do Eq(Row.n,1) Eq(Row[1],-I) end

-- @063
-- :Server
local Packet = Received(Collect(Pipe.OnPlayerEvent),1)
Eq(Packet[1].PlayerId,PlayerId)
Eq(Packet[1],People[1])
Eq(Packet[2],People[2])
Check(Packet[1] ~= Packet[2])
-- :First
Check(Players.LocalPlayer ~= People[2])
Accepted(Pipe:TryFireServer(People[2]))
-- :Second
Eq(Players.LocalPlayer,People[2])

-- @064
-- :Server
local Legacy, Current = Collect(Pipe.OnServerEvent), Collect(Pipe.OnPlayerEvent)
local One, Two = Received(Legacy,1), Received(Current,1)
Eq(One[1].Slot, Slot)
Eq(One[1].Generation, Generation)
Eq(One[1].Epoch, Epoch)
Eq(Two[1].PlayerId, PlayerId)
Eq(One[2], Two[2])
Eq(One[2],"actual")
-- :First
Accepted(Pipe:TryFireServer("actual"))

-- @065
-- :Server
local Count = Observe(Pipe.OnServerEvent,function(Peer)
	Eq(Peer.Generation,Generation)
	Reject(function() Peer.Generation = Generation+100 end)
	Eq(Peer.Generation,Generation)
end)
Frame(16)
Eq(Count(),2)
-- :First
Accepted(Pipe:TryFireServer("a"))
Frame(5)
Accepted(Pipe:TryFireServer("b"))

-- @066
-- :Server
local Ok, Why = Pipe:TryFireClient(Slot,OldGeneration,"bad")
Eq(Ok,false)
Eq(Why,"invalid_peer")
Accepted(Pipe:TryFireClient(Slot,Generation,"good"))
-- :First
Eq(FromServer(),"good")

-- @067
-- :Server
local Departed = People[1]
WaitFor(function() return #Players:GetPlayers()==1 end,"departure")
local Ok, Why = Pipe:TryFireClient(Departed,"wrong")
Eq(Ok,false)
Eq(Why,"invalid_peer")
Accepted(Pipe:TryFireClient(People[2],"still here"))
-- :First
Eq(Players.LocalPlayer,People[1])
print("[Edge:Input] Leave")
-- :Second
Eq(FromServer(),"still here")

-- @068
-- :Pending
Eq(#People,1,"associated")
local Ok, Why = Pipe:TryFireClient(People[1],"premature")
Eq(Ok,false)
Eq(Why,"invalid_peer")
-- :Server
Accepted(Pipe:TryFireClient(People[1],"ready"))
-- :First
Eq(FromServer(),"ready")

-- @069
-- :Server
local Sent, Bad, Reasons = Pipe:TryFireAllClients("empty")
Eq(Sent,0)
Eq(Bad,0)
Eq(next(Reasons),nil)
Reject(function() Pipe:FireAllClients("empty") end)

-- @070
-- :Server
local Payload = {Inner={7}}
local Replies = Collect(Pipe.OnPlayerEvent)
local Good, Bad, Codes = Pipe:TryFireAllClients(Payload)
Eq(Good,2)
Eq(Bad,0)
Eq(next(Codes),nil)
Received(Replies,2)
local BySender = {}
for _, Row in Replies do BySender[Row[1]] = Row[2] end
Eq(BySender[People[1]],11)
Eq(BySender[People[2]],7)
Eq(Payload.Inner[1],7)
-- :First
local Value = FromServer()
Eq(Value.Inner[1],7)
Value.Inner[1] = 11
Pipe:FireServer(Value.Inner[1])
-- :Second
local Value = FromServer()
Frame(4)
Eq(Value.Inner[1],7)
Pipe:FireServer(Value.Inner[1])

-- @071
-- :Server
Marker()
-- :First
local Calls = Observe(Pipe.OnClientEvent)
Reject(function() Pipe:TryFireClient(Players.LocalPlayer,"loop") end)
Pipe:FireServer("marker")
Frame(15)
Eq(Calls(),0)

-- @072
-- :Server
local Calls = Observe(Pipe.OnServerEvent)
Reject(function() Pipe:TryFireServer("wrong") end)
Accepted(Pipe:TryFireClient(People[1],"legal"))
Frame(12)
Eq(Calls(),0)
-- :First
Eq(FromServer(),"legal")

-- @073
-- :Server
local Fresh = New("RemoteEvent",Storage,"Fresh")
local Ok, Code = Fresh:TryFireClient(People[1],"early")
Note("initial",Code)
Frame(14)
Accepted(Fresh:TryFireClient(People[1],"published"))
Eq(Ok,false,"before publication " .. Code)
-- :First
WaitFor(function() return Storage:FindFirstChild("Fresh") end,"new route")
local Packet = Received(Collect(Storage.Fresh.OnClientEvent),1)
Eq(Packet[1],"published")

-- @074
-- :Server
local Private = Folder(game, "Private")
Private.Parent = nil
Refused(function() return Pipe:TryFireClient(People[1],{1,Private,3}) end)
Accepted(Pipe:TryFireClient(People[1],"ok"))
-- :First
Eq(FromServer(),"ok")

-- @075
-- :Server
local Value = FromClient()
local Cache = {[Rpc] = "found"}
Eq(Value.A[1],Value.B.Reference)
Eq(Cache[Value.B.Reference],"found")
-- :First
Accepted(Pipe:TryFireServer({A={Rpc},B={Reference=Rpc}}))

-- @076
-- :Server
Frame(2)
Pipe:Destroy()
local Fresh = New("RemoteEvent", Storage, "Pipe")
Frame(10)
Refused(function() return Pipe:TryFireClient(People[1],"old") end)
Accepted(Fresh:TryFireClient(People[1],"new"))
-- :First
local OldCount = Observe(Pipe.OnClientEvent)
WaitFor(function() return Storage:FindFirstChild("Pipe") and Storage.Pipe ~= Pipe end,"replacement")
local Packet = Received(Collect(Storage.Pipe.OnClientEvent),1)
Eq(Packet[1],"new")
Eq(OldCount(),0)

-- @077
-- :Server
local Value = table.pack(FromClient())
Eq(Value.n,5)
Eq(Value[1],nil)
Eq(Value[2],false)
Eq(Value[3],nil)
Eq(Value[4],"x")
Eq(Value[5],nil)
-- :First
Accepted(Pipe:TryFireServer(nil,false,nil,"x",nil))

-- @078
-- :Server
local A,B = FromClient()
Eq(A,7)
Eq(type(A),"number")
Eq(B.Code,"007")
Eq(type(B.Code),"string")
-- :First
Accepted(Pipe:TryFireServer("007",{Code="007"}))

-- @079
-- :Server
local Pair = FromClient()
Check(Pair[1] ~= Pair[2])
Pair[1].Count = 0
Eq(Pair[2].Count,42)
-- :First
local Shared = {Count=42}
Accepted(Pipe:TryFireServer({Shared,Shared}))

-- @080
-- :Server
local Array, Dict, Image = FromClient()
SameList(Array,{4,1,5},"submitted array")
Eq(Dict.Name,"original")
Eq(buffer.tostring(Image),"A\0B")
-- :First
local Array, Dict, Image = {4,1,5}, {Name="original"}, buffer.fromstring("A\0B")
Accepted(Pipe:TryFireServer(Array,Dict,Image))
table.clear(Array)
Dict.Name = "replacement"
buffer.fill(Image,0,0)

-- @081
-- :Server
local A,B = FromClient()
for _, Row in {A,B} do
	Eq(Row["雪"],"á")
	Eq(type(Row.Empty),"table")
	Eq(next(Row.Empty),nil)
	Eq(Row["β"],false)
end
-- :First
local A = {Empty={}, ["雪"]="á", ["β"]=false}
local B = {["β"]=false, ["雪"]="á", Empty={}}
Accepted(Pipe:TryFireServer(A,B))

-- @082
-- :Server
local Row = FromClient()
Eq(Row.Point.X, -1)
Eq(Row.Point.Y, 3)
Eq(Row.Vector, V(2,-3,4))
Near(Row.Color.G,0.25)
Eq(Row.Width.Offset,-4)
Eq(Row.Layout.X.Offset,-12)
Near(Row.Layout.Y.Scale,0.5)
Eq(Row.Layout.Y.Offset,9)
-- :First
Accepted(Pipe:TryFireServer({Point=Vector2.new(-1,3), Vector=V(2,-3,4), Color=Color3.new(1,0.25,0),
	Width=UDim.new(0.5,-4), Layout=UDim2.new(1,-12,0.5,9)}))

-- @083
-- :Server
local Transform, Shape = FromClient()
Eq(Transform.Position, V(-10,8,6))
Near((Transform.LookVector-CFrame.Angles(0,1.25,0).LookVector).Magnitude,0)
Eq(Shape,Enum.PartType.Ball)
-- :First
Accepted(Pipe:TryFireServer(CFrame.new(-10,8,6)*CFrame.Angles(0,1.25,0),Enum.PartType.Ball))

-- @084
-- :Server
Marker()
-- :First
local A = {Next={}}
A.Next.Back = A
Invalid(function() return Pipe:TryFireServer(A) end)

-- @085
-- :Server
Marker()
-- :First
Invalid(function() return Pipe:TryFireServer({[1]=1,[31]=2}) end)

-- @086
-- :Server
Marker()
-- :First
Invalid(function() return Pipe:TryFireServer({{1,Field=2}}) end)

-- @087
-- :Server
Marker()
-- :First
local Object = setmetatable({Flag=true},{})
Invalid(function() return Pipe:TryFireServer({Data=Object}) end)

-- @088
-- :Server
Marker()
-- :First
Invalid(function() return Pipe:TryFireServer("prefix\0suffix") end)

-- @089
-- :Server
Marker()
-- :First
Invalid(function() return Pipe:TryFireServer({x=1,["x\0y"]=2}) end)

-- @090
-- :Server
Marker()
-- :First
Invalid(function() return Pipe:TryFireServer({1,{Score=0/0},2}) end)

-- @091
-- :Server
local Packet = table.pack(FromClient())
Eq(Packet.n,32)
Eq(Packet[31],31)
Eq(Packet[32],nil)
-- :First
local Args = {}
for I = 1,31 do Args[I] = I end
Accepted(Pipe:TryFireServer(table.unpack(Args,1,32)))
Refused(function() return Pipe:TryFireServer(table.unpack(Args,1,33)) end)

-- @092
-- :Server
local Value = FromClient()
for _ = 1,7 do Value = Value[1] end
Eq(type(Value),"table")
Eq(next(Value),nil)
-- :First
local Deep = {}
for _ = 1,7 do Deep = {Deep} end
Accepted(Pipe:TryFireServer(Deep))
Refused(function() return Pipe:TryFireServer({Deep}) end)

-- @093
-- :Server
local Payload = FromClient()
Eq(Payload[string.rep("a",253).."雨"],true)
-- :First
local Key = string.rep("a",253).."雨"
Accepted(Pipe:TryFireServer({[Key]=true}))
Refused(function() return Pipe:TryFireServer({[Key.."雨"]=false}) end)

-- @094
-- :Server
Marker()
-- :First
local Nested = {}
for Index = 1,32 do Nested[Index] = table.create(32,false) end
Invalid(function() return Pipe:TryFireServer(Nested) end)

-- @095
-- :Server
Marker()
-- :First
local Image = buffer.create(65536)
Invalid(function() return Pipe:TryFireServer(Image,Image,Image,Image,Image) end)

-- @096
-- :Server
local Data = Received(Collect(Loose.OnServerEvent),1)
Eq(Data[2],"small")
-- :First
Refused(function() return Loose:TryFireServer(buffer.create(4096)) end)
Accepted(Loose:TryFireServer("small"))

-- @097
-- :Server
local Samples = Collect(Aim.OnPlayerEvent)
WaitFor(function() return #Samples>0 and Samples[#Samples][2]==12 end,"last sample")
Frame(6)
local Last = 0
for _, Row in Samples do Check(Row[2]>Last,"stale sample") Last = Row[2] end
Eq(Last,12)
Note("delivered",#Samples)
-- :First
for Index = 1,12 do Accepted(Aim:TryFireServer(Index)) end

-- @098
-- :Server
local A, B = Collect(Aim.OnServerEvent), Collect(AimB.OnServerEvent)
Frame(20)
Check(#A>0 and #B>0)
Eq(A[#A][2],5)
Eq(B[#B][2],105)
for _, Row in A do Check(Row[2] <= 5) end
for _, Row in B do Check(Row[2] > 100) end
-- :First
for I = 1,5 do
	Accepted(Aim:TryFireServer(I))
	Accepted(AimB:TryFireServer(100+I))
end

-- @099
-- :Server
local First, Second = 0, 0
Rpc:SetServerHandler(function(Peer)
	First += 1
	return Peer.Slot, Peer.Generation
end)
WaitFor(function() return First>0 end,"peer call")
Rpc:SetPlayerHandler(function(Player)
	Second += 1
	return Player == People[1]
end)
Pipe:FireClient(People[1],"replaced")
WaitFor(function() return Second>0 end,"player call")
Eq(First,1)
Eq(Second,1)
-- :First
local Arrived = Collect(Pipe.OnClientEvent)
local Id, Gen = Rpc:InvokeServer()
Eq(Id,Slot)
Eq(Gen,Generation)
Received(Arrived,1)
Eq(Rpc:InvokeServer(),true)

-- @100
-- :Server
Frame(2)
local Result = table.pack(Rpc:TryInvokeClient(Slot,Generation,2,"hello",nil,4))
Eq(Result.n,4)
Eq(Result[1],true)
Eq(Result[2],"hello")
Eq(Result[3],nil)
Eq(Result[4],4)
-- :First
local N
Rpc:SetClientHandler(function(...)
	N = select("#",...)
	return ...
end)
WaitFor(function() return N end,"explicit invocation")
Eq(N,3)

-- @101
-- :Server
Rpc:SetServerHandler(function() return nil,"result",nil end)
-- :First
local Row = table.pack(Rpc:TryInvokeServer(2))
Eq(Row.n,4)
Eq(Row[1],true)
Eq(Row[2],nil)
Eq(Row[3],"result")
Eq(Row[4],nil)

-- @102
-- :Server
Rpc:SetPlayerHandler(function() return false end)
-- :First
local Row = table.pack(Rpc:InvokeServer())
Eq(Row.n,1)
Eq(Row[1],false)

-- @103
-- :Server
local Ran = false
Rpc:SetPlayerHandler(function() Ran = true error("intentional") end)
WaitFor(function() return Ran end,"failing handler")
Echo()
Pipe:FireClient(People[1],"ready")
-- :First
local Ready = Collect(Pipe.OnClientEvent)
local Ok, Code = Rpc:TryInvokeServer(2)
Eq(Ok,false)
Eq(Code,"remote_error")
Received(Ready,1)
Eq(Rpc:InvokeServer(42),42)

-- @104
-- :Server
local Cache = {[People[1]]="cached"}
Rpc:SetPlayerHandler(function(Player)
	local Allowed = pcall(function() return Player.Name end)
	return Allowed, Cache[Player]
end)
-- :First
local Ok, CanRead, Token = Rpc:TryInvokeServer(2)
Check(Ok)
Eq(CanRead,false)
Eq(Token,"cached")

-- @105
-- :Server
local Object, Count = Folder(game,"untouched"), 0
Rpc:SetServerHandler(function()
	local Changed = pcall(function() Object.Name="changed" end)
	Count += 1
	return Changed, Count
end)
WaitFor(function() return Count==2 end,"handler calls")
Eq(Object.Name,"untouched")
-- :First
for I = 1,2 do
	local Ok, Changed, Count = Rpc:TryInvokeServer(2)
	Eq(Ok,true)
	Eq(Changed,false)
	Eq(Count,I)
end

-- @106
-- :Server
Echo()
-- :First
local Trace = ""
task.defer(function() Trace ..= "b" end)
Trace ..= "a"
local Reply = Rpc:InvokeServer("c")
Trace ..= Reply
Eq(Trace,"abc")

-- @107
-- :Server
NoRequest()
-- :First
Reject(function() Rpc:TryInvokeServer(0,"denied") end)

-- @108
-- :Server
NoRequest()
-- :First
Reject(function() Rpc:TryInvokeServer(0/0,"NaN") end)
Reject(function() Rpc:TryInvokeServer(math.huge,"infinite") end)

-- @109
-- :Server
local Calls = 0
Rpc:SetPlayerHandler(function() Calls += 1 return 42 end)
Frame(24)
Eq(Calls,1)
-- :First
local Ok, Value = Rpc:TryInvokeServer(30)
Check(Ok)
Eq(Value,42)
Reject(function() Rpc:TryInvokeServer(30.001) end)

-- @110
-- :Server
local Calls = 0
Rpc:SetServerHandler(function(_,Token)
	Calls += 1
	if Token == "late" then print("[Edge:Input] Hold") end
	return Token
end)
WaitFor(function() return Calls==2 end,"late and current requests")
Eq(Calls,2)
-- :First
local Completions, Result = 0,nil
task.spawn(Watch(function()
	Result = table.pack(Rpc:TryInvokeServer(0.025,"late"))
	Completions += 1
end))
WaitFor(function() return Result end,"timeout")
Frame(10)
local Ok, Value = Rpc:TryInvokeServer(2,"new")
Check(Ok)
Eq(Value,"new")
Eq(Completions,1)
Eq(Result[1],false)
Eq(Result[2],"timeout")

-- @111
-- :Server
local Count, Result = 0, nil
task.spawn(Watch(function()
	Result = table.pack(Rpc:TryInvokeClient(People[1],2,"pending"))
	Count += 1
end))
Eq(Count,0)
WaitFor(function() return Result end,"disconnect completion")
Frame(4)
Eq(Count,1)
Eq(Result[1],false)
Eq(Result[2],"disconnected")
-- :First
Check(Players.LocalPlayer)
print("[Edge:Input] Leave")

-- @112
-- :Server
Rpc:SetServerHandler(function()
	local Loop = {}
	Loop[1] = Loop
	return "prefix",Loop
end)
-- :First
local Row = table.pack(Rpc:TryInvokeServer(2))
Eq(Row[1],false)
Check(Row[2]=="remote_error" or Row[2]=="protocol_rejected" or Row[2]=="resource_rejected",tostring(Row[2]))
Check(Row.n <= 4 and Row[3] ~= "prefix")
Note("code",Row[2])

-- @113
-- :Server
Echo()
-- :First
local Replies, Completed = {},0
for I = 1,6 do
	task.spawn(Watch(function()
		local Ok, Value = Rpc:TryInvokeServer(2,{Index=I,Square=I*I})
		Check(Ok,tostring(Value))
		Replies[I] = Value
		Completed += 1
	end))
end
WaitFor(function() return Completed==6 end,"six invocations")
for I = 1,6 do
	Eq(Replies[I].Index,I)
	Eq(Replies[I].Square,I*I)
end

-- @114
-- :Before
Storage:SetAttribute("Changing",42)
Storage:SetAttribute("Old",false)
-- :Server
Frame(4)
Storage:SetAttribute("Changing","next")
Storage:SetAttribute("Old",9)
Storage:SetAttribute("Old",nil)
Storage:SetAttribute("Fence",1)
-- :First
Eq(Storage:GetAttribute("Changing"),42)
Eq(Storage:GetAttribute("Old"),false)
WaitFor(function() return Storage:GetAttribute("Fence")==1 end,"attribute commit")
Eq(Storage:GetAttribute("Changing"),"next")
Eq(Storage:GetAttribute("Old"),nil)

-- @115
-- :Before
local A, B = Folder(Storage,"A"), Folder(Storage,"B")
game:GetService("Tags"):Add(A,"Target")
game:GetService("Tags"):Add(B,"Target")
-- :Server
Frame(4)
local Tags = game:GetService("Tags")
Tags:Remove(Storage.A,"Target")
Tags:Add(Pipe,"Target")
Storage.B:Destroy()
-- :First
local Tags = game:GetService("Tags")
SameSet(Tags:GetTagged("Target"),{Storage.A,Storage.B},"initial index")
WaitFor(function() return not Storage:FindFirstChild("B") end,"removal")
SameList(Tags:GetTagged("Target"),{Pipe},"new index")
Check(not Tags:Has(Storage.A,"Target"))

-- @116
-- :Before
local Old = Folder(Storage,"Old")
Folder(Storage,"New")
New("Part",Old,"A").Anchored = true
-- :Server
Frame(5)
local A = Storage.Old.A
A.Name = "B"
A.Parent = Storage.New
-- :First
local Original = Storage.Old.A
WaitFor(function() return Storage.New:FindFirstChild("B") end,"moved Part")
Eq(Storage.New.B,Original)
Eq(#Storage.Old:GetChildren(),0)
Eq(#Storage.New:GetChildren(),1)

-- @117
-- :Server
local Parent = Folder(Storage,"Short")
Folder(Parent,"Ghost")
Parent:Destroy()
Frame(7)
Folder(Storage,"Later")
-- :First
WaitFor(function() return Storage:FindFirstChild("Later") end,"subsequent publication")
Eq(Storage:FindFirstChild("Short"),nil)
Eq(Storage:FindFirstChild("Ghost",true),nil)

-- @118
-- :Before
local Tags = game:GetService("Tags")
local Row = Folder(Storage,"Current")
Row:SetAttribute("Old",false)
Tags:Add(Row,"Gone")
Row:SetAttribute("Old",nil)
Row:SetAttribute("K",V(1,-2,4))
Tags:Remove(Row,"Gone")
Tags:Add(Row,"Now")
-- :Server
Eq(#People,2)
-- :First
Eq(Storage.Current:GetAttribute("K"),V(1,-2,4))
-- :Second
local Row = Storage.Current
Eq(Row:GetAttribute("Old"),nil)
Eq(Row:GetAttribute("K"),V(1,-2,4))
SameList(game:GetService("Tags"):GetTags(Row),{"Now"},"late tags")

-- @119
-- :Server
local RandomIndex, Replies = Sequence(51605), Collect(Pipe.OnPlayerEvent)
local Expected = {[People[1]]={},[People[2]]={}}
for Turn = 1,18 do
	local Target = People[RandomIndex(2)]
	Accepted(Pipe:TryFireClient(Target,Turn))
	table.insert(Expected[Target],Turn)
end
Received(Replies,18)
local Actual = {[People[1]]={},[People[2]]={}}
for _, Packet in Replies do table.insert(Actual[Packet[1]],Packet[2]) end
for _, Player in People do
	Check(#Expected[Player]>0)
	SameList(Actual[Player],Expected[Player],"per-peer echo")
end
-- :First
local Last = 0
Pipe.OnClientEvent:Connect(Watch(function(Value)
	Check(Value > Last)
	Last = Value
	Pipe:FireServer(Value)
end))
Frame(24)
Check(Last>0)
-- :Second
local Last = 0
Pipe.OnClientEvent:Connect(Watch(function(Value)
	Check(Value > Last)
	Last = Value
	Pipe:FireServer(Value)
end))
Frame(24)
Check(Last>0)

-- @120
-- :Before
Folder(Storage,"Rows")
for I = 1,4 do
	local Row = Folder(Storage.Rows,"R"..I)
	Row:SetAttribute("Id",I)
end
-- :Server
local Pick, Tags = Sequence(51606), game:GetService("Tags")
local Rows, Model = {},{}
for I = 1,4 do
	Rows[I] = Storage.Rows["R"..I]
	Model[I] = {Name="R"..I,Marked=false}
end
local Replies = Collect(Pipe.OnPlayerEvent)
for Round = 1,8 do
	Progress(Round)
	for Edit = 1,5 do
		local I, Operation = Pick(4), Pick(4)
		local Row, Record = Rows[I], Model[I]
		if Operation == 1 then
			Record.Name = "R"..I.."v"..Round
			Row.Name = Record.Name
		elseif Operation == 2 then
			Record.Marked = not Record.Marked
			if Record.Marked then Tags:Add(Row,"Mark") else Tags:Remove(Row,"Mark") end
		else
			Record.Value = if Operation==3 then Round+I else nil
			Row:SetAttribute("Value",Record.Value)
		end
	end
	Storage.Rows:SetAttribute("Round",Round)
	WaitFor(function() return #Replies>=Round*2 end,"two reports")
	local Seen = {}
	for Index = Round*2-1,Round*2 do
		local Packet = Replies[Index]
		Eq(Packet[2],Round)
		Check(not Seen[Packet[1]])
		Seen[Packet[1]] = true
		for I, Row in Model do
			local Observed = Packet[3][I]
			Eq(Observed.Name,Row.Name,"name")
			Eq(Observed.Value,Row.Value,"value")
			Eq(Observed.Marked,Row.Marked,"tag")
		end
	end
end
-- :First
ReportRows()
-- :Second
ReportRows()
