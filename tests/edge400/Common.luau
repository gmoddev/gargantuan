-- SPDX-License-Identifier: MPL-2.0
-- Each case runs as an ordinary managed Script. Assertions in asynchronously
-- invoked callbacks are reported to the host even if the publisher traps them.
local Checks, Last, Notes, StepIndex = 0, "", {}, 0
local Recent, Denials = {}, 0
local function Format(Value)
	if type(Value) == "table" or type(Value) == "function" or type(Value) == "thread"
		or type(Value) == "buffer" then return type(Value) end
	local Text = tostring(Value)
	-- Diagnostics are UTF-8. Keep arbitrary binary samples out of the result
	-- marker, but always compare the complete values in Eq.
	if string.find(Text, "[^ -~]") then
		local Bytes = {}
		for I = 1, math.min(#Text, 14) do Bytes[I] = string.format("%02x", string.byte(Text, I)) end
		return "0x" .. table.concat(Bytes) .. (if #Text > 14 then "..." else "") .. "(" .. #Text .. "B)"
	end
	if #Text > 52 then Text = string.sub(Text, 1, 36) .. "..(" .. #Text .. ")" end
	return Text
end

local function Note(Key, Value)
	table.insert(Notes, Key .. "=" .. Format(Value))
end

local function Check(Condition, Label)
	Checks += 1
	Last = Label or "truth"
	if not Condition then
		error(Last .. " failed at check " .. Checks .. ", sequence step " .. StepIndex, 2)
	end
	Recent[(Checks-1)%4+1] = Format(Last)
	return Condition
end

local function Eq(Actual, Expected, Label)
	Checks += 1
	Last = (Label or "value") .. "=" .. Format(Actual)
	if Actual ~= Expected then
		error(Last .. " expected " .. Format(Expected) .. " at check " .. Checks .. ", sequence step " .. StepIndex, 2)
	end
	Recent[(Checks-1)%4+1] = Last
end

local function Near(Actual, Expected, Tolerance, Label)
	Check(math.abs(Actual - Expected) <= (Tolerance or 1e-4),
		(Label or "near") .. "=" .. Format(Actual) .. " vs " .. Format(Expected))
end

local function Reject(Call, Label)
	local Ok, Why = pcall(Call)
	Check(not Ok, Label or "expected error")
	local Text = tostring(Why)
	if string.find(Text, "attempt to call a nil", 1, true)
		or string.find(Text, "attempt to index nil", 1, true)
		or string.find(Text, "attempt to call missing method", 1, true) then
		error("invalid rejection test " .. Text, 2)
	end
	Denials += 1
	if Denials == 1 then Note("denied", string.sub(Text, -48)) end
	return Text
end

local function Watch(Call)
	return function(...)
		local Ok, Why = pcall(Call, ...)
		if not Ok then warn("[Edge:Fault] " .. tostring(Why)) end
	end
end

local function Finish()
	if StepIndex > 0 then Note("step", StepIndex) end
	if Denials > 0 then Note("rejections", Denials) end
	local Trace = {}
	for I = math.max(1, Checks-3), Checks do table.insert(Trace, Recent[(I-1)%4+1]) end
	print("[Edge:Done] checks=" .. Checks .. " " .. table.concat(Notes, " ") .. " " .. table.concat(Trace, " | "))
end

-- Park-Miller multiplier 48271. Products fit exactly in a Luau double.
local function Sequence(Seed)
	Note("seed", Seed)
	return function(Bound)
		Seed = (Seed * 48271) % 2147483647
		return 1 + Seed % Bound
	end
end

local function Progress(Index)
	StepIndex = Index
end

local function New(Class, Parent, Name)
	local Value = Instance.new(Class)
	if Name then Value.Name = Name end
	if Parent then Value.Parent = Parent end
	return Value
end

local function Folder(Parent, Name)
	return New("Folder", Parent, Name)
end

local function Frame(Count)
	for _ = 1, Count or 1 do game:GetService("RunService").PreSimulation:Wait() end
end

local function WaitFor(Predicate, Label, Limit)
	for _ = 1, Limit or 300 do
		if Predicate() then return end
		Frame()
	end
	error("did not observe " .. Label, 2)
end

local function Action(Command)
	print("[Edge:Input] " .. Command)
	Frame()
end

local function SameList(Actual, Expected, Label)
	Eq(#Actual, #Expected, Label .. " count")
	for Index, Value in Expected do Eq(Actual[Index], Value, Label .. " " .. Index) end
end

local function SameSet(Actual, Expected, Label)
	local Remaining = {}
	for _, Value in Expected do Remaining[Value] = true end
	Eq(#Actual, #Expected, Label .. " count")
	for _, Value in Actual do
		Check(Remaining[Value], Label .. " unknown or duplicate member")
		Remaining[Value] = nil
	end
	Eq(next(Remaining), nil, Label .. " missing")
end

local function Observe(Signal, Call)
	local Count = 0
	local Link = Signal:Connect(Watch(function(...)
		Count += 1
		if Call then Call(...) end
	end))
	return function() return Count end, Link
end

local V, Z = Vector3.new, Vector3.zero
local function Part(Position, Size, Parent, Dynamic)
	local Body = New("Part")
	Body.Anchored = not Dynamic
	Body.Position = Position or Z
	Body.Size = Size or V(2, 2, 2)
	Body.Parent = Parent or workspace
	return Body
end

local function Grid(Parent)
	return New("BlockGrid", Parent or workspace)
end

local function Tween(Target, Goals, Time)
	return game:GetService("TweenService"):Create(Target,
		TweenInfo.new(Time or 0, Enum.EasingStyle.Linear), Goals)
end

local function Pool()
	local Value, Reason = Compute.CreatePool({Kernel=game.Kernel}, "Kernel", {DeadlineMilliseconds=2000})
	Check(Value, "compute pool " .. tostring(Reason))
	return Value
end

local function Complete(Job)
	local Result
	WaitFor(function()
		Result = Job:Poll()
		return Result.Status ~= "Pending"
	end, "compute completion", 2000)
	Eq(Result.Status, "Ok", "compute")
	return Result.Buffer
end
