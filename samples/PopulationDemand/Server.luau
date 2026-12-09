-- Saved authored resident settlement. Navigation policy is replaceable game code.
local Definition = game.Workspace.SettlementPopulation
local Assets = game.ReplicatedStorage.PopulationAssets
local Region = game.Workspace.NavigationRegion
local Explicit = {}
for _, Child in Definition:GetChildren() do
	if Child:GetAttribute("IndividualKey") then table.insert(Explicit, Child) end
end
local P = Population.new(Definition:GetAttribute("PopulationCount") + #Explicit, 128, 4)
local Handles, Epochs, RetryAt, RequestedRevision, Routes, Goals = {}, {}, {}, {}, {}, {}
local Revision = P:GetDiagnostics().ZoneRevision
for _, Child in Definition:GetChildren() do
	if Child:GetAttribute("ZoneKey") then
		local A, B = Child:GetAttribute("Position"), Child:GetAttribute("HalfSize")
		local Status, Next = P:PutZone(Child:GetAttribute("ZoneKey"), "Box", {X=A.X,Y=A.Y,Z=A.Z}, {X=B.X,Y=B.Y,Z=B.Z}, Revision)
		assert(Status == "Ok"); Revision = Next
	end
end
for Index = 1, Definition:GetAttribute("PopulationCount") do
	local Status, Handle = P:Create(Definition:GetAttribute("PopulationKey"), string.format("%016x", Index), {
		Position = {X=-12,Y=1.5,Z=(Index-1)%6*4}, Partition=(Index-1)%4,
		Fidelity = if Index <= 6 then "Full" else if Index <= 48 then "Abstract" else "Dormant"})
	assert(Status == "Ok")
	if Index <= 48 then
		Handles[Index] = Handle
		assert(P:SetData(Handle,P:Get(Handle).Revision,"nav-state-"..Index) == "Ok")
		assert(P:Schedule(Handle,P:Get(Handle).Revision,0,Index*.01,"0000000000000001",Index%2==0,false) == "Ok")
	end
	if Index <= 6 then Goals[Handle] = 12 end
end
for _, Child in Explicit do
	local Position = Child:GetAttribute("LogicalPosition")
	assert(P:Create(Definition:GetAttribute("PopulationKey"),Child:GetAttribute("IndividualKey"),{
		Position={X=Position.X,Y=Position.Y,Z=Position.Z},Partition=Child:GetAttribute("Partition"),Fidelity=Child:GetAttribute("Fidelity")}) == "Ok")
end
local Origin = Region:GetAttribute("Origin")
assert(P:ConfigureNavigation(game.Workspace,{Origin={X=Origin.X,Y=Origin.Y,Z=Origin.Z},
	Width=Region:GetAttribute("Width"),Depth=Region:GetAttribute("Depth"),CellSize=Region:GetAttribute("CellSize")}) == "Preparing")
local Locomotion = require("@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion")(P,{Gravity=game.Workspace.Gravity})
local Navigation = require("@game/ReplicatedStorage/PopulationAssets/PopulationNavigationDemand")(P,{Speed=6,MaximumPlanning=4})
local Arrivals, Completed, Failures = 0, 0, 0
game:GetService("RunService").PreSimulation:Connect(function(Delta)
	if Delta <= 0 or Failures > 0 then return end
	local Ok, Detail = pcall(function()
		local Now = P:GetDiagnostics().SimulationTime
		assert(P:Process(function(Batch)
			for _, Event in Batch do
				assert(P:Complete(Event.Token,"Complete") == "Ok")
				assert(P:Schedule(Event.Handle,P:Get(Event.Handle).Revision,0,Event.ServiceTime+.2,Event.Payload,false,false) == "Ok")
				Completed += 1
			end
		end,64,1000000) == "Ok")
		local Attempts = 0
		for Index = 1, 6 do
			local Handle = Handles[Index]
			local View = P:InspectEmbodiment(Handle)
			if View.State == "Embodied" then
				if Epochs[Handle] ~= View.Epoch then
					assert(P:GetData(Handle) == "nav-state-"..Index)
					View.Character:SetAttribute("ResidentState",P:GetData(Handle)); Epochs[Handle] = View.Epoch
				end
				if not Routes[Handle] and P:GetNavigationDiagnostics().GeometryStatus == "Ready" then
					local R
					for Change = 1, 8 do
						R = Navigation.Set(Handle,{X=Goals[Handle]+Change%2,Y=1.5,Z=(Index-1)*4},{Priority=(Index-1)%4,MaximumWaitSeconds=5})
					end
					assert(R.Phase == "Queued"); Routes[Handle] = R.Revision
				elseif Routes[Handle] then
					local R = Navigation.Inspect(Handle)
					if R.Phase == "Arrived" then
						local Record = P:Get(Handle)
						assert(Record.Individual == string.format("%016x",Index) and Record.Partition == (Index-1)%4,"Route identity/partition changed")
						if Index <= 3 then assert(#Record.Zones >= (if Goals[Handle] > 0 then 2 else 1),"Route endpoint zone membership") end
						Arrivals += 1; Goals[Handle] = -Goals[Handle]
						assert(P:SetData(Handle,P:Get(Handle).Revision,View.Character:GetAttribute("ResidentState")) == "Ok")
						assert(Navigation.Release(Handle,Routes[Handle]) == "Ok"); Routes[Handle] = nil
						local Retired = P:RequestAbstraction(Handle,View.Epoch); assert(Retired.Status == "Ok")
						RetryAt[Handle] = Now+.3
					else assert(R.Phase == "Queued" or R.Phase == "Planning" or R.Phase == "Waiting" or R.Phase == "Following",R.Phase..":"..R.WaitReason) end
				end
			elseif Attempts < 2 and Now >= (RetryAt[Handle] or 0) and (View.State == "Abstract" or
				(View.State == "Denied" and View.Status == "RevisionConflict" and P:Get(Handle).Revision ~= RequestedRevision[Handle])) then
				local R = P:RequestEmbodiment(Handle,P:Get(Handle).Revision,Assets.ResidentCharacter,game.Workspace)
				Attempts += 1; RetryAt[Handle] = Now+.3
				if R.Status == "Ok" then RequestedRevision[Handle] = P:Get(Handle).Revision else assert(R.Status == "Cooldown") end
			end
		end
		assert(Navigation.Step(Delta,32) == "Ok")
		local Status = Locomotion.Step(Delta,256); assert(Status == "Ok" or Status == "Deferred")
		script:SetAttribute("RouteArrivals",Arrivals);script:SetAttribute("CompletedActivities",Completed)
		local D = Navigation.GetDiagnostics()
		script:SetAttribute("DemandNativeAttempts",D.NativeAttempts);script:SetAttribute("DemandCoalesced",D.Coalesced)
		script:SetAttribute("DemandMaximumPlanning",D.MaximumPlanning);script:SetAttribute("DemandExpired",D.Expired)
	end)
	if not Ok then
		Failures += 1;script:SetAttribute("CallbackFailures",Failures)
		script:SetAttribute("RouteFailure",string.sub(tostring(Detail),1,512));error(string.sub(tostring(Detail),1,512))
	end
end)
