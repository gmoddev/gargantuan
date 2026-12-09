-- Replaceable bounded route following. Locomotion owns actual Character:Move.
return function(PopulationRuntime, Configuration)
	Configuration = Configuration or {}
	local Speed = Configuration.Speed or 8
	local ArrivalRadius = Configuration.ArrivalRadius or .1
	local ObstructionSeconds = Configuration.ObstructionSeconds or 1
	local MaximumTracked = Configuration.MaximumTracked or 128
	local UseSummaryReads = Configuration.UseSummaryReads ~= false
	assert(Speed >= 0 and Speed <= 128 and ArrivalRadius >= .01 and ArrivalRadius <= .25)
	assert(ObstructionSeconds >= .1 and ObstructionSeconds <= 30 and MaximumTracked >= 1 and MaximumTracked <= 128)
	local Tracked, Order, Cursor = {}, {}, 1
	local Module = {}
	local function Forget(Handle)
		local Entry = Tracked[Handle]
		if not Entry then return end
		local Last = Order[#Order]
		Order[Entry.Slot] = Last
		if Last then Tracked[Last].Slot = Entry.Slot end
		Order[#Order] = nil; Tracked[Handle] = nil
		if Cursor > #Order then Cursor = 1 end
	end
	local function Position(Handle, Body)
		if Body.Character then return Body.Character.Position end
		local Record = PopulationRuntime:Get(Handle)
		if not Record then return nil end
		return Vector3.new(Record.Position.X, Record.Position.Y, Record.Position.Z)
	end
	function Module.Request(Handle, Goal, MaximumExpansions)
		if not Tracked[Handle] and #Order >= MaximumTracked then return {Status = "Capacity"} end
		local Body = PopulationRuntime:InspectEmbodiment(Handle)
		-- Hold a physical actor while its copied start is being planned. An abstract
		-- caller holds its own logical progression while Pending/Running; do not mint
		-- a temporary Stop epoch that could expire before a query completes.
		if Body.State == "Embodied" then
			local Status = PopulationRuntime:SetMovementIntent(Handle, Body.Epoch, {Kind = "Stop"})
			if Status ~= "Ok" then return {Status = Status} end
		end
		local Result = PopulationRuntime:RequestNavigation(Handle, Goal, MaximumExpansions or 4096)
		if Result.Status == "Pending" then
			if not Tracked[Handle] then table.insert(Order, Handle); Tracked[Handle] = {Slot = #Order} end
			local Slot = Tracked[Handle].Slot
			Tracked[Handle] = {Slot = Slot, Ticket = Result.Ticket, Status = "Pending", NoProgress = 0}
		end
		return Result
	end
	function Module.Cancel(Handle)
		local Entry = Tracked[Handle]
		if not Entry then return "StaleTicket" end
		local Result = PopulationRuntime:CancelNavigation(Handle, Entry.Ticket)
		Entry.Status = "Cancelled"
		return Result
	end
	function Module.Release(Handle)
		local Entry = Tracked[Handle]
		if not Entry then return "StaleTicket" end
		local Result = PopulationRuntime:ReleaseNavigation(Handle, Entry.Ticket)
		Forget(Handle)
		return Result
	end
	function Module.Inspect(Handle)
		local Entry = Tracked[Handle]
		if not Entry then return nil end
		local Result = PopulationRuntime:InspectNavigation(Handle, Entry.Ticket)
		Result.PolicyStatus = Entry.Status
		Result.PhysicalRepresentation = Entry.Physical == true
		Result.PhysicalTraversalObserved = (Entry.PhysicalDistance or 0) > 0
		Result.ObservedPhysicalDistance = Entry.PhysicalDistance or 0
		Result.ObservedLogicalDistance = Entry.LogicalDistance or 0
		return Result
	end
	function Module.InspectSummary(Handle)
		local Entry=Tracked[Handle];if not Entry then return nil end
		local State=PopulationRuntime:InspectNavigationState(Handle,Entry.Ticket)
		local Result=State.Route or {Status=if State.Status=="Ok" then "StaleTicket" else State.Status}
		Result.PolicyStatus=Entry.Status
		Result.PhysicalRepresentation=Entry.Physical==true
		Result.PhysicalTraversalObserved=(Entry.PhysicalDistance or 0)>0
		Result.ObservedPhysicalDistance=Entry.PhysicalDistance or 0
		Result.ObservedLogicalDistance=Entry.LogicalDistance or 0
		return Result
	end
	function Module.Step(Delta, Limit)
		if Delta <= 0 then return "Paused" end
		Limit = Limit or 32
		assert(Limit >= 1 and Limit <= 128 and Limit % 1 == 0)
		for _ = 1, math.min(Limit, #Order) do
			local Handle = Order[Cursor]; Cursor = Cursor % #Order + 1
			local Entry = Tracked[Handle]
			local State=if UseSummaryReads then PopulationRuntime:InspectNavigationState(Handle,Entry.Ticket) else nil
			local Result=if State then (State.Route or {Status=State.Status}) else PopulationRuntime:InspectNavigation(Handle,Entry.Ticket)
			Entry.Status = Result.Status
			if Result.Status ~= "Ready" and Result.Status ~= "Partial" and Result.Status ~= "Following" then continue end
			local Body=if State then State else PopulationRuntime:InspectEmbodiment(Handle)
			local Current=if State then (if State.PhysicalPosition then Vector3.new(State.PhysicalPosition.X,State.PhysicalPosition.Y,State.PhysicalPosition.Z)
				else Vector3.new(State.Position.X,State.Position.Y,State.Position.Z)) else Position(Handle,Body)
			if not Current then continue end
			Entry.Physical = Body.State == "Embodied"
			if Entry.Previous then
				local A, B = Entry.Previous, Current
				local Distance = (Vector3.new(A.X,0,A.Z)-Vector3.new(B.X,0,B.Z)).Magnitude
				if Entry.Physical then Entry.PhysicalDistance = (Entry.PhysicalDistance or 0) + Distance
				else Entry.LogicalDistance = (Entry.LogicalDistance or 0) + Distance end
			end
			if Result.Waypoint == 0 then
				local Status = PopulationRuntime:ApplyNavigationWaypoint(Handle, Entry.Ticket, 1, Speed, ArrivalRadius)
				if Status ~= "Ok" then Entry.Status = Status end
				continue
			end
			local Index = math.max(1, Result.Waypoint)
			local Point=if State then Result.WaypointPoint else Result.Points[Index]
			if not Point then continue end
			local Target = Vector3.new(Point.X, Point.Y, Point.Z)
			local Distance = (Vector3.new(Current.X, 0, Current.Z) - Vector3.new(Target.X, 0, Target.Z)).Magnitude
			if Distance <= ArrivalRadius + .005 then
				if Index == (if State then Result.PointCount else #Result.Points) then
					local Outcome = if Result.RouteStatus == "Ready" then "Arrived" else "PartialEnd"
					local Status = PopulationRuntime:FinishNavigation(Handle, Entry.Ticket, Outcome)
					Entry.Status = if Status == "Ok" then Outcome else Status
					continue
				end
				Index += 1; Entry.NoProgress = 0
			elseif Entry.Previous and (Current - Entry.Previous).Magnitude < .0001 and Result.Status == "Following" then
				Entry.NoProgress += math.min(Delta, .1)
			else Entry.NoProgress = 0 end
			Entry.Previous = Current
			if Entry.NoProgress >= ObstructionSeconds then
				PopulationRuntime:FinishNavigation(Handle, Entry.Ticket, "Obstructed"); Entry.Status = "Obstructed"
			else
				local Status = PopulationRuntime:ApplyNavigationWaypoint(Handle, Entry.Ticket, Index, Speed, ArrivalRadius)
				if Status ~= "Ok" then Entry.Status = Status end
			end
		end
		return "Ok"
	end
	return Module
end
