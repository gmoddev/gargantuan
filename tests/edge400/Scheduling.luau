-- SPDX-License-Identifier: MPL-2.0

-- @206
local Order = "a"
task.defer(function() Order ..= "d" end)
task.spawn(function() Order ..= "b" end)
Order ..= "c"
Eq(Order,"abc")
Frame(2)
Eq(Order,"abcd")

-- @207
local Found = {}
local function Accept(Key,...)
	Found[Key] = table.pack(...)
end
task.spawn(Accept,"now",nil,false,nil,8,nil)
task.defer(Accept,"later",nil,false,nil,8,nil)
Frame(2)
for _, Key in {"now","later"} do
	local Tuple = Found[Key]
	Eq(Tuple.n,5)
	Eq(Tuple[1],nil)
	Eq(Tuple[2],false)
	Eq(Tuple[3],nil)
	Eq(Tuple[4],8)
	Eq(Tuple[5],nil)
end

-- @208
local Sent, Seen = {9,3,6,1,7}, {}
for _, Token in Sent do task.delay(0,table.insert,Seen,Token) end
Frame(2)
SameList(Seen,Sent,"equal timestamps")

-- @209
local Seen = {}
task.defer(table.insert,Seen,"deferred")
task.delay(0,table.insert,Seen,"due")
Frame(2)
SameList(Seen,{"due","deferred"},"due priority")

-- @210
local Trace = ""
for _ = 1, 4 do
	task.delay(0,function() Trace ..= "t" end)
	task.defer(function() Trace ..= "d" end)
end
Frame()
for Turn = 1, 8 do
	Frame()
	Eq(#Trace,Turn)
	if Turn >= 2 then Check(string.sub(Trace,-2,-2) ~= string.sub(Trace,-1),Trace) end
end
Note("service",Trace)

-- @211
local T, D = 0, 0
for _ = 1, 7 do task.delay(0,function() T += 1 end) end
for _ = 1, 3 do task.defer(function() D += 1 end) end
Frame(2)
Eq(T,2,"timers")
Eq(D,2,"defers")
Frame(3)
Eq(T,7)
Eq(D,3)

-- @212
local Count = 0
local function Advance()
	Count += 1
	if Count < 32 then task.defer(Advance) end
end
task.defer(Advance)
Frame()
Eq(Count,0)
Frame()
Eq(Count,32,"one turn")

-- @213
local Late, Success, Trace = nil, false, ""
task.defer(function() Success = task.cancel(Late) Trace ..= "A" end)
Late = task.defer(function() Trace ..= "B" end)
task.defer(function() Trace ..= "C" end)
Frame(2)
Check(Success,"in-turn cancellation")
Eq(Trace,"AC")

-- @214
local Ran = false
local Job = task.delay(0.25,function() Ran = true end)
Eq(task.cancel(Job),true)
Eq(task.cancel(Job),false)
Frame(21)
Eq(Ran,false)

-- @215
local Outcome, Continued
task.spawn(function()
	Outcome = task.cancel(coroutine.running())
	Continued = true
end)
Eq(Outcome,false)
Eq(Continued,true)

-- @216
local Ran = false
local Finished = task.spawn(function() return 7 end)
local Idle = coroutine.create(function() Ran = true end)
Eq(task.cancel(Finished),false)
Eq(task.cancel(Idle),false)
Eq(coroutine.status(Idle),"suspended")
Eq(Ran,false)

-- @217
local Result, Entries = 0, 0
local Thread = task.spawn(function()
	local Original = 31
	local Supplied = task.wait(0.1)
	Result = Original + Supplied
	Entries += 1
end)
Check(task.cancel(Thread))
Eq(coroutine.status(Thread),"suspended")
Check(coroutine.resume(Thread,11))
Frame(10)
Eq(Entries,1)
Eq(Result,42)

-- @218
local Pulse, Seen = Signal.new(), {}
local Thread = task.spawn(function() table.insert(Seen,Pulse:Wait()) end)
Eq(task.cancel(Thread),false)
Pulse:Fire(3)
Pulse:Fire(4)
SameList(Seen,{3},"signal wake")

-- @219
local Trace = {}
task.delay(0,table.insert,Trace,"first")
Reject(function() task.delay(0/0,table.insert,Trace,"invalid") end)
task.delay(0,table.insert,Trace,"last")
Frame(2)
SameList(Trace,{"first","last"},"timers")

-- @220
local Success, Count = nil, 0
local Thread = task.spawn(function()
	Success = pcall(task.wait,0/0)
	Count += 1
end)
Eq(Success,false)
Eq(task.cancel(Thread),false)
Frame(3)
Eq(Count,1)

-- @221
local Fired = {}
local Early = task.delay(0.07,table.insert,Fired,"early")
task.delay(0.12,table.insert,Fired,"late")
Reject(function() task.defer(table.insert,Fired,"full") end)
Check(task.cancel(Early))
task.defer(table.insert,Fired,"replacement")
Frame(12)
SameList(Fired,{"replacement","late"},"available slot")

-- @222
local Count = 0
for _ = 1, 3 do task.defer(function() Count += 1 end) end
Frame(2)
Eq(Count,3,"above advisory")

-- @223
local Seen = {}
task.defer(table.insert,Seen,1)
task.defer(function() error(string.rep("x",1600) .. "TaskTail") end)
task.defer(table.insert,Seen,2)
Frame(2)
SameList(Seen,{1,2},"survivors")

-- @224
local Calls = 0
local Data = setmetatable({},{__tostring=function() Calls += 1 return "bad" end})
print("[Long]",Data,string.rep("a",600) .. "LongTail")
Eq(Calls,0)

-- @225
local Arguments = table.create(64,string.rep("z",512))
Arguments[1], Arguments[64] = "[Many]", "ManyTail"
warn(table.unpack(Arguments))
Check(#Arguments == 64, "input arity")

-- @226
local SignalValue, Seen = Signal.new(), {}
local Connection = SignalValue:Once(function(Value)
	table.insert(Seen,Value)
	if Value == 1 then SignalValue:Fire(2) end
end)
SignalValue:Fire(1)
SignalValue:Fire(3)
SameList(Seen,{1},"once")
Check(not Connection.Connected)

-- @227
local SignalValue, Trace, Handle = Signal.new(), "", nil
Handle = SignalValue:Connect(function()
	Trace ..= "start"
	Handle:Disconnect()
	SignalValue:Fire()
	Trace ..= "end"
end)
SignalValue:Fire()
SignalValue:Fire()
Eq(Trace,"startend")

-- @228
local Pulse, Seen = Signal.new(), {}
Pulse:Once(function()
	Pulse:Connect(function(Value) table.insert(Seen,Value) end)
end)
Pulse:Fire(17)
table.clear(Seen)
Pulse:Fire(31)
SameList(Seen,{31},"later listener")

-- @229
local Pulse, Seen = Signal.new(), {}
for Index = 1, 4 do
	task.spawn(function() Seen[Index] = table.pack(Pulse:Wait()) end)
end
Pulse:Fire(nil,0,false,nil)
Pulse:Fire(100)
Eq(#Seen,4)
for _, Row in Seen do
	Eq(Row.n,4)
	Eq(Row[1],nil)
	Eq(Row[2],0)
	Eq(Row[3],false)
	Eq(Row[4],nil)
end

-- @230
local Node = Folder(game)
local Calls = Observe(Node.ChildAdded)
Reject(function() Node.ChildAdded:Fire(Node) end)
Eq(Calls(),0)
Folder(Node)
Eq(Calls(),1)

-- @231
local Pulse = Signal.new()
local Calls, Handle = Observe(Pulse)
Reject(function() Handle.Connected = false end)
Pulse:Fire()
Check(Handle.Connected)
Eq(Calls(),1)

-- @232
-- :Owner
local Self, Name = script, script.Name
for Index = 1, 3 do
	game:GetService("RunService").PreSimulation:Wait()
	game:SetAttribute(Name .. Index, script == Self and script.Name == Name)
end
-- :Test
Frame(6)
for _, Name in {"Left","Right"} do
	for Step = 1, 3 do Eq(game:GetAttribute(Name .. Step),true,Name) end
end

-- @233
-- :Owner
local Copy = game:GetService("ReplicatedStorage").Template:Clone()
Copy.Name = "Spawned"
Copy.Parent = game
-- :Test
game:SetAttribute("Frame",1)
Frame(2)
Eq(game:GetAttribute("StartFrame"),nil)
Check(game:FindFirstChild("Spawned"))
game:SetAttribute("Frame",2)
Frame()
Eq(game:GetAttribute("StartFrame"),2)

-- @234
-- :Owner
local Other = game:FindFirstChild(if script.Name == "Left" then "Right" else "Left")
if Other then Other:Destroy() end
game:SetAttribute("Count",(game:GetAttribute("Count") or 0)+1)
local Survivor = game:GetService("ReplicatedStorage").Template:Clone()
Survivor.Parent = game
-- :Test
Frame(4)
Eq(game:GetAttribute("Count"),1)
Eq(game:GetAttribute("Survived"),true)
Check((game:FindFirstChild("Left") == nil) ~= (game:FindFirstChild("Right") == nil))

-- @235
-- :Owner
game:SetAttribute("Count",(game:GetAttribute("Count") or 0)+1)
-- :Test
Frame(2)
Eq(game:GetAttribute("Count"),1,"enabled before turn")
Frame(3)
Eq(game:GetAttribute("Count"),1)

-- @236
-- :Owner
game:SetAttribute("Starts",(game:GetAttribute("Starts") or 0)+1)
-- :Test
Frame(2)
Eq(game:GetAttribute("Starts"),1)
game.Owner.Enabled = false
Frame()
game.Owner.Enabled = true
Frame(4)
Eq(game:GetAttribute("Starts"),1)

-- @237
Reject(function() require("@game/Missing") end)
Eq(require("@game/Good").Number,91)

-- @238
Folder(game,"Decoy")
Reject(function() require("@game/Decoy") end)
Eq(game:GetAttribute("ModuleRan"),nil)
Eq(require("@game/Good").Number,91)
Eq(game:GetAttribute("ModuleRan"),true)

-- @239
local Syntax = Reject(function() require("@game/Syntax") end)
local Runtime = Reject(function() require("@game/Failure") end)
Check(Syntax ~= Runtime, "distinguishable load failures")
local Ran = false
task.defer(function() Ran = true end)
Frame(2)
Check(Ran)

-- @240
local Candidate, Code = Compute.CreatePool({Kernel = "return function(Input) return Input end"},
	"Kernel", {DeadlineMilliseconds=2000})
Eq(Candidate,nil)
Eq(Code,"InvalidInput")

-- @241
local Engine = Pool()
local Data = buffer.fromstring("first\0last")
local Job = assert(Engine:Submit(Data))
buffer.fill(Data,0,0)
local Output = Complete(Job)
Eq(buffer.tostring(Output),"first\0last")
Eq(Job:Poll().Status,"Consumed")
Engine:Close()

-- @242
local Engine = Pool()
local Result = Complete(assert(Engine:Submit(buffer.create(1))))
Eq(buffer.tostring(Result),"\1\1\1","isolated globals")
Engine:Close()

-- @243
local Pick, Threads, Live, Counts = Sequence(51610), {}, {}, {}
for I = 1, 70 do
	Progress(I)
	local function Deliver() Counts[I] = (Counts[I] or 0)+1 end
	Threads[I] = if Pick(2) == 1 then task.defer(Deliver) else task.delay(Pick(4)/60, Deliver)
	Live[I] = true
	if Pick(3) == 1 then
		local Victim = Pick(I)
		Eq(task.cancel(Threads[Victim]),Live[Victim])
		Live[Victim] = false
	end
end
Frame(35)
for I = 1, 70 do
	Progress(I)
	Eq(Counts[I] or 0,if Live[I] then 1 else 0,"executions")
end

-- @244
local Scope, Calls = Reactive.Scope(), 0
local A, B, ChooseA = Scope:Value(1), Scope:Value(2), Scope:Value(true)
local Computed = Scope:Computed(function(Use)
	Calls += 1
	return if Use(ChooseA) then Use(A) else Use(B)
end)
Eq(Reactive.Peek(Computed),1)
ChooseA:Set(false)
Eq(Reactive.Peek(Computed),2)
A:Set(9)
Eq(Reactive.Peek(Computed),2)
Eq(Calls,2)
B:Set(5)
Eq(Reactive.Peek(Computed),5)
Eq(Calls,3)
Scope:Destroy()

-- @245
local Scope, Seen = Reactive.Scope(), {}
local Value = Scope:Value(5)
local Stop = Scope:Observer(Value):OnChange(function() table.insert(Seen,Reactive.Peek(Value)) end)
Reject(function()
	Reactive.Batch(function()
		Value:Set(8)
		Reactive.Batch(function()
			Value:Set(11)
			error("leave batch")
		end)
	end)
end)
Eq(Reactive.Peek(Value),11)
Eq(#Seen,0)
Frame(2)
SameList(Seen,{11},"coalesced")
Stop()
Scope:Destroy()
