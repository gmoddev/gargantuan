-- PopulationSimulation: logical settlement activities, without physical actors.
local RunService = game:GetService("RunService")
local Definition = game.Workspace:FindFirstChild("SettlementPopulation")
assert(Definition and Definition:GetAttribute("PopulationSchemaVersion") == 1)
local WorldKey = Definition:GetAttribute("PopulationKey")
local Count = Definition:GetAttribute("PopulationCount") or 1000
assert(Count >= 100 and Count < 100000 and Count % 1 == 0)

local PopulationRuntime = Population.new(Count + 1, Count + 1, 4)
local Locations = {}
local Templates = {}
local Groups = {}
local Explicit = {}
local Children = Definition:GetChildren()
assert(#Children <= 256)
for _, Child in Children do
	local TemplateKey = Child:GetAttribute("TemplateKey")
	local GroupKey = Child:GetAttribute("GroupKey")
	if Child:GetAttribute("IndividualKey") then
		table.insert(Explicit, Child)
	elseif TemplateKey then
		assert(not Templates[TemplateKey]); Templates[TemplateKey] = true
	elseif GroupKey then
		assert(not Groups[GroupKey]); Groups[GroupKey] = true
	end
end
local TemplateKey = Definition:GetAttribute("DefaultTemplateKey")
local GroupKey = Definition:GetAttribute("DefaultGroupKey")
assert(Templates[TemplateKey] and Groups[GroupKey] and #Explicit == 1)
local ZoneRevision = PopulationRuntime:GetDiagnostics().ZoneRevision
for _, Child in Children do
	local ZoneKey = Child:GetAttribute("ZoneKey")
	if ZoneKey then
		assert(#Locations < 64)
		local Position = Child:GetAttribute("Position")
		local HalfSize = Child:GetAttribute("HalfSize")
		local Center = { X = Position.X, Y = Position.Y, Z = Position.Z }
		local Extents = { X = HalfSize.X, Y = HalfSize.Y, Z = HalfSize.Z }
		local Status, Revision = PopulationRuntime:PutZone(ZoneKey, "Box", Center, Extents, ZoneRevision)
		assert(Status == "Ok")
		ZoneRevision = Revision
		Locations[tonumber(ZoneKey, 16)] = Center
	end
end
assert(#Locations == 4)

local Handles = {}
for Index = 1, Count do
	local Partition = (Index - 1) % 4
	local Status, Handle = PopulationRuntime:Create(WorldKey, string.format("%016x", Index), {
		Template = TemplateKey, Group = GroupKey,
		Partition = Partition, Position = Locations[Partition + 1], Fidelity = "Dormant",
	})
	assert(Status == "Ok")
	Handles[Index] = Handle
	-- Most people are dormant; only a bounded active subset has periodic work.
	if Index <= math.min(100, Count) then
		local Record = PopulationRuntime:Get(Handle)
		assert(PopulationRuntime:Schedule(Handle, Record.Revision, 2, Index / 100,
			string.format("%016x", (Partition + 1) % 4 + 1), false, false) == "Ok")
	end
end
for _, Child in Explicit do
	local IndividualTemplate = Child:GetAttribute("TemplateKey")
	local IndividualGroup = Child:GetAttribute("GroupKey")
	local Position = Child:GetAttribute("LogicalPosition")
	assert(Templates[IndividualTemplate] and Groups[IndividualGroup])
	assert(PopulationRuntime:Create(WorldKey, Child:GetAttribute("IndividualKey"), {
		Template = IndividualTemplate, Group = IndividualGroup,
		Partition = Child:GetAttribute("Partition"), Fidelity = Child:GetAttribute("Fidelity"),
		Position = {X = Position.X, Y = Position.Y, Z = Position.Z},
	}) == "Ok")
end

local Completed = 0
local function Policy(Batch)
	for _, Event in Batch do
		local Record = PopulationRuntime:Get(Event.Handle)
		assert(Record ~= nil)
		local Destination = tonumber(Event.Payload, 16)
		local Patch = if Event.Kind == 0
			then { Position = Locations[Destination], Fidelity = "Abstract" }
			else { Fidelity = if Event.Kind == 1 then "Dormant" else "Reduced" }
		assert(PopulationRuntime:Update(Event.Handle, Record.Revision, Patch) == "Ok")
		-- Acknowledge before changing the exclusive partition owner.
		assert(PopulationRuntime:Complete(Event.Token, "Complete") == "Ok")
		if Event.Kind == 0 then
			Record = PopulationRuntime:Get(Event.Handle)
			assert(PopulationRuntime:Transfer(Event.Handle, Record.Revision, Destination - 1) == "Ok")
		end
		Record = PopulationRuntime:Get(Event.Handle)
		local NextKind = if Event.Kind == 2 then 0 else Event.Kind + 1
		local Delay = if NextKind == 0 then 1 else if NextKind == 1 then 2 else 5
		local NextDestination = if NextKind == 0 then Destination else Destination % 4 + 1
		assert(PopulationRuntime:Schedule(Event.Handle, Record.Revision, NextKind,
			Event.ServiceTime + Delay, string.format("%016x", NextDestination), false, false) == "Ok")
		Completed += 1
	end
end

local Turns = 0
local Connection = RunService.PreSimulation:Connect(function()
	local Status, Detail = PopulationRuntime:Process(Policy, 32, 500000)
	if Status == "Paused" then return end
	assert(Status == "Ok", Detail)
	Turns += 1
	if Turns % 120 == 0 then
		local Diagnostics = PopulationRuntime:GetDiagnostics()
		print("[AI:Population]", Diagnostics.LiveRecords, "records;", Completed, "activities completed")
	end
end)
script.Destroying:Connect(function() Connection:Disconnect() end)
print("[AI:Population] Settlement initialized without physical Characters")
