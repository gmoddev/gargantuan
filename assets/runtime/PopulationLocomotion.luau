-- Replaceable direct-movement policy. Character:Move remains the physical authority.
-- Destinations are horizontal steering goals, not a claim of a traversable route.
return function(PopulationRuntime, Configuration)
	Configuration = Configuration or {}
	local Gravity = Configuration.Gravity or 196.2
	local MaximumDelta = Configuration.MaximumDelta or 0.1
	local MaximumTracked = Configuration.MaximumTracked or 1024
	assert(Gravity >= 0 and Gravity <= 1000 and MaximumDelta > 0 and MaximumDelta <= 0.1)
	assert(MaximumTracked >= 1 and MaximumTracked <= 4096 and MaximumTracked % 1 == 0)
	local Progress = {}
	local Slots, SlotByHandle = {}, {}
	local Tracked = 0
	local PruneCursor = 1
	local Admissions, AcceptedDistance, Obstructions, Arrivals = 0, 0, 0, 0
	local MaximumServiceGap = 0
	local Module = {}
	local function Vector(Value)
		return Vector3.new(Value.X, Value.Y, Value.Z)
	end
	local function Horizontal(Value)
		return Vector3.new(Value.X, 0, Value.Z)
	end
	local function Desired(Intent, Position, Delta)
		if Intent.Kind == "Stop" then return Vector3.zero, "Stopped" end
		local Direction = Horizontal(Vector(Intent.Vector))
		if Intent.Kind == "Destination" then
			Direction -= Horizontal(Position)
			if Direction.Magnitude <= Intent.ArrivalRadius then return Vector3.zero, "Arrived" end
		end
		if Direction.Magnitude == 0 or Intent.Speed == 0 then return Vector3.zero, "Waiting" end
		local Distance = Intent.Speed * Delta
		if Intent.Kind == "Destination" then Distance = math.min(Distance, math.max(0, Direction.Magnitude - Intent.ArrivalRadius)) end
		return Direction.Unit * Distance, "Moving"
	end
	local function Remember(Handle, Value)
		if not Progress[Handle] then
			if Tracked >= MaximumTracked then return end
			Tracked += 1
			Slots[Tracked] = Handle; SlotByHandle[Handle] = Tracked
		end
		Progress[Handle] = Value
	end
	local function Forget(Handle)
		local Index = SlotByHandle[Handle]
		if not Index then return end
		local Last = Slots[Tracked]
		Slots[Index] = Last; SlotByHandle[Last] = Index
		Slots[Tracked] = nil; SlotByHandle[Handle] = nil; Progress[Handle] = nil; Tracked -= 1
		if PruneCursor > Tracked then PruneCursor = 1 end
	end
	function Module.InspectProgress(Handle)
		local Value = Progress[Handle]
		if not Value then return nil end
		local Current = PopulationRuntime:InspectEmbodiment(Handle)
		if Current.Epoch ~= Value.Epoch or Current.State ~= Value.Representation then
			Forget(Handle)
			local Retired = table.clone(Value)
			Retired.Status = if Current.Status ~= "Ok" and Current.Status ~= "StaleHandle" then "Failure" else "Cancelled"
			Retired.Failure = Current.Status
			return Retired
		end
		return table.clone(Value)
	end
	function Module.Forget(Handle)
		Forget(Handle)
	end
	function Module.GetDiagnostics()
		return {Admissions=Admissions, AcceptedDistance=AcceptedDistance, Obstructions=Obstructions,
			Arrivals=Arrivals, MaximumServiceGapSeconds=MaximumServiceGap, Tracked=Tracked}
	end
	function Module.ResetDiagnostics()
		Admissions, AcceptedDistance, Obstructions, Arrivals, MaximumServiceGap = 0, 0, 0, 0, 0
	end
	function Module.Step(Delta, Limit)
		if Delta <= 0 then return "Paused" end
		Delta = math.min(Delta, MaximumDelta)
		local Now = PopulationRuntime:GetDiagnostics().SimulationTime
		-- Incremental sparse cleanup prevents removed people filling the bounded
		-- progress cache. This never visits dormant population storage.
		for _ = 1, math.min(8, Tracked) do
			if Tracked == 0 then break end
			local Handle = Slots[PruneCursor]
			local Value, Current = Progress[Handle], PopulationRuntime:InspectEmbodiment(Handle)
			if Current.Epoch ~= Value.Epoch or Current.State ~= Value.Representation then Forget(Handle)
			else PruneCursor = PruneCursor % Tracked + 1 end
		end
		local function Process(Batch)
			for _, Entry in Batch do
				local Character = Entry.Character
				if Entry.State == "Embodied" and Character then
					local Previous = Progress[Entry.Handle]
					local Gap = if Previous and Previous.Epoch == Entry.Epoch then math.max(0, Now - Previous.Time) else Delta
					local BodyDelta = math.min(Gap, MaximumDelta)
					if BodyDelta <= 0 then continue end
					MaximumServiceGap = math.max(MaximumServiceGap, Gap)
					local Before = Character.Position
					local Requested, State = Desired(Entry.Intent, Before, BodyDelta)
					local Vertical = Character.Velocity.Y
					if Character.Grounded and Vertical < 0 then Vertical = 0 end
					local Velocity = Requested / BodyDelta + Vector3.new(0, Vertical - Gravity * BodyDelta, 0)
					local Motion = Character:Move(Velocity * BodyDelta, Velocity)
					Character.Velocity = Motion.Velocity
					Character.FloorNormal = Motion.FloorNormal
					Character.Grounded = Motion.HasFloor and Motion.FloorNormal.Y >= 0.55 and Motion.Velocity.Y <= 0.001
					local Accepted = Horizontal(Motion.AppliedTranslation)
					if State == "Moving" and Accepted.Magnitude + 0.001 < Requested.Magnitude then State = "Obstructed" end
					if Entry.Intent.Kind == "Destination" and
						(Horizontal(Vector(Entry.Intent.Vector)) - Horizontal(Character.Position)).Magnitude <= Entry.Intent.ArrivalRadius + 0.001 then
						State = "Arrived"
					end
					Admissions += 1; AcceptedDistance += Accepted.Magnitude
					if State == "Obstructed" then Obstructions += 1 elseif State == "Arrived" then Arrivals += 1 end
					Remember(Entry.Handle, {Epoch = Entry.Epoch, Representation = "Embodied", Status = State,
						Requested = Requested, Accepted = Accepted, Position = Character.Position,
						Velocity = Motion.Velocity, Distance = Accepted.Magnitude, Collided = Motion.Collided,
						RouteProven = false, Time = Now})
				end
			end
		end
		local Status = PopulationRuntime:ProcessEmbodiments(Process, Limit or 256)
		if Status == "StaleEpoch" then Status = PopulationRuntime:ProcessEmbodiments(Process, Limit or 256) end
		return Status
	end
	-- Game scheduling invokes logical progression explicitly. Never run it under a
	-- physical owner or while retirement is capturing the final accepted pose.
	function Module.StepAbstract(Handle, Delta)
		if Delta <= 0 then return "Paused" end
		local Entry = PopulationRuntime:InspectEmbodiment(Handle)
		if Entry.State == "Preparing" or Entry.State == "Embodied" or Entry.State == "Retiring" then return "PhysicalOwner" end
		local Record = PopulationRuntime:Get(Handle)
		if not Record then return "StaleHandle" end
		local Before = Vector(Record.Position)
		local Requested, State = Desired(Entry.Intent, Before, math.min(Delta, MaximumDelta))
		local After = Before + Requested
		local Status = PopulationRuntime:Update(Handle, Record.Revision, {Position = {X = After.X, Y = After.Y, Z = After.Z}})
		if Status == "Ok" then
			Remember(Handle, {Epoch = Entry.Epoch, Representation = Entry.State, Status = State,
				Requested = Requested, Accepted = Requested, Position = After, Velocity = Requested / math.min(Delta, MaximumDelta),
				Distance = Requested.Magnitude, Collided = false, RouteProven = false,
				Time = PopulationRuntime:GetDiagnostics().SimulationTime})
		end
		return Status
	end
	return Module
end
