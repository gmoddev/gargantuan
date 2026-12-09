-- Resident-world demonstration. No route search or abstract collision proof.
local Definition = game.Workspace.SettlementPopulation
local Assets = game.ReplicatedStorage.PopulationAssets
local LocomotionFactory = require("@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion")
local Count = Definition:GetAttribute("PopulationCount")
local Explicit = {}
for _, Child in Definition:GetChildren() do
	if Child:GetAttribute("IndividualKey") then table.insert(Explicit,Child) end
end
local P = Population.new(Count+#Explicit, 256, 4)
local Handles = {}
local Zones = P:GetDiagnostics().ZoneRevision
for _, Child in Definition:GetChildren() do
	if Child:GetAttribute("ZoneKey") then
		local Position, Extents = Child:GetAttribute("Position"), Child:GetAttribute("HalfSize")
		local Status, Revision = P:PutZone(Child:GetAttribute("ZoneKey"), "Box", {X=Position.X,Y=Position.Y,Z=Position.Z},
			{X=Extents.X,Y=Extents.Y,Z=Extents.Z}, Zones)
		assert(Status == "Ok"); Zones = Revision
	end
end
for Index = 1, Count do
	local Status, Handle = P:Create(Definition:GetAttribute("PopulationKey"), string.format("%016x", Index), {
		Template="0000000000000001", Group="0000000000000001", Partition=(Index-1)%4,
		Position={X=((Index-1)%20)*6,Y=1.5,Z=math.floor((Index-1)/20)*6},
		Fidelity=if Index <= 24 then "Full" else if Index <= 100 then "Abstract" else "Dormant"})
	assert(Status == "Ok")
	if Index <= 100 then
		Handles[Index] = Handle
		assert(P:SetData(Handle,P:Get(Handle).Revision,"v1:resident:"..Index) == "Ok")
		assert(P:Schedule(Handle,P:Get(Handle).Revision,0,Index*.01,"0000000000000001",false,false) == "Ok")
	end
end
for _, Child in Explicit do
	local Position = Child:GetAttribute("LogicalPosition")
	assert(P:Create(Definition:GetAttribute("PopulationKey"),Child:GetAttribute("IndividualKey"),{
		Template=Child:GetAttribute("TemplateKey"),Group=Child:GetAttribute("GroupKey"),
		Partition=Child:GetAttribute("Partition"),Fidelity=Child:GetAttribute("Fidelity"),
		Position={X=Position.X,Y=Position.Y,Z=Position.Z}}) == "Ok")
end
local Locomotion = LocomotionFactory(P,{Gravity=game.Workspace.Gravity})
local Turn, Completed, Repeated, PreparationConflicts = 0, 0, 0, 0
local Epochs = {}
local RequestedRevisions = {}
local Connection = game:GetService("RunService").PreSimulation:Connect(function(Delta)
	if Delta <= 0 then return end
	Turn += 1
	assert(P:Process(function(Batch)
		for _, Event in Batch do
			assert(P:Complete(Event.Token,"Complete") == "Ok")
			assert(P:Schedule(Event.Handle,P:Get(Event.Handle).Revision,0,Event.ServiceTime+.2,Event.Payload,false,false) == "Ok")
			Completed += 1
		end
	end,64,500000) == "Ok")
	local WantsPhysical = Turn % 240 > 0 and Turn % 240 < 120
	local Requests = 0
	for Index = 1, 24 do
		local Handle = Handles[Index]
		local View = P:InspectEmbodiment(Handle)
		if View.State == "Embodied" and Epochs[Handle] ~= View.Epoch then
			assert(P:GetData(Handle) == "v1:resident:"..Index)
			View.Character:SetAttribute("ResidentState",P:GetData(Handle))
			assert(P:SetMovementIntent(Handle,View.Epoch,{Kind="Direction",Vector={X=1,Y=0,Z=0},Speed=1,ArrivalRadius=.1}) == "Ok")
			Epochs[Handle] = View.Epoch
		end
		if WantsPhysical and Requests < 4 then
			local Record = P:Get(Handle)
			if View.State == "Abstract" or (View.State == "Denied" and View.Status == "RevisionConflict"
				and Record.Revision ~= RequestedRevisions[Handle]) then
				local Result = P:RequestEmbodiment(Handle,Record.Revision,Assets.ResidentCharacter,game.Workspace)
				if Result.Status == "Ok" then
					if View.Status == "RevisionConflict" then PreparationConflicts += 1 end
					RequestedRevisions[Handle] = Record.Revision; Requests += 1
				else assert(Result.Status == "Cooldown") end
			end
		elseif not WantsPhysical and Requests < 4 and View.State == "Preparing" then
			assert(P:CancelEmbodiment(Handle,View.Epoch).Status == "Ok"); Requests += 1
		elseif not WantsPhysical and Requests < 4 and View.State == "Embodied" then
			-- The game owns this projection and captures it before requesting
			-- retirement. Native population code does not interpret these bytes.
			assert(P:SetData(Handle,P:Get(Handle).Revision,View.Character:GetAttribute("ResidentState")) == "Ok")
			local Result = P:RequestAbstraction(Handle,View.Epoch)
			if Result.Status == "Ok" then Requests += 1; Repeated += 1 else assert(Result.Status == "Cooldown") end
		end
	end
	local Status = Locomotion.Step(Delta,256)
	assert(Status == "Ok" or Status == "Paused")
	if Turn % 120 == 0 then print("[AI:Embodiment]",Count+#Explicit,"people;",Completed,"activities;",Repeated,"retirements;",PreparationConflicts,"preparation retries") end
end)
script.Destroying:Connect(function() Connection:Disconnect() end)
print("[AI:Embodiment] Authored resident definitions initialized")
