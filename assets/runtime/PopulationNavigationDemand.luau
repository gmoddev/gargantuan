-- Game-owned route demand, not a second native scheduler or movement authority.
-- At most one latest target and one current navigation ticket per explicit handle.
return function(P, Configuration)
	Configuration = Configuration or {}
	local MaximumTracked = Configuration.MaximumTracked or 128
	local MaximumPlanning = Configuration.MaximumPlanning or 4
	local MaximumSubmissions = Configuration.MaximumSubmissions or 2
	local PlanningOnly = Configuration.PlanningOnly == true
	local AllowAbstract = PlanningOnly or Configuration.AllowAbstract == true
	local UseSummaryReads = Configuration.UseSummaryReads ~= false
	local function Integer(Value, Low, High)
		return type(Value) == "number" and Value >= Low and Value <= High and Value % 1 == 0
	end
	local function Finite(Value)
		return type(Value) == "number" and Value == Value and math.abs(Value) < math.huge
	end
	assert(Integer(MaximumTracked, 1, 128) and Integer(MaximumPlanning, 1, 16))
	assert(Integer(MaximumSubmissions, 1, 8))
	local Follow = require("@game/ReplicatedStorage/PopulationAssets/PopulationNavigation")(P, Configuration)
	local Entries, Order = {}, {}
	local Cursor, Serial, Planning, AdmissionSerial = 1, 0, 0, 0
	local Closed, Held = false, false
	local Stats = {Sets=0, Coalesced=0, Unchanged=0, NativeAttempts=0, Submitted=0, DependencyRetries=0,
		Expired=0, Cancelled=0, FairAdmissions=0, MaximumPlanning=0, MaximumWaitSimulationSeconds=0,
		MaximumWaitWallSeconds=0, LastStepMicroseconds=0, MaximumStepMicroseconds=0,
		Priority0=0, Priority1=0, Priority2=0, Priority3=0}
	local function CopyGoal(Goal)
		assert(type(Goal) == "table", "[AI:Demand] Goal table required")
		local X, Y, Z = rawget(Goal,"X"), rawget(Goal,"Y"), rawget(Goal,"Z")
		assert(Finite(X) and Finite(Y) and Finite(Z) and math.max(math.abs(X),math.abs(Y),math.abs(Z)) <= 90000,
			"[AI:Demand] Finite bounded target required")
		return {X=X,Y=Y,Z=Z}
	end
	local function SameGoal(A,B)
		return A.X == B.X and A.Y == B.Y and A.Z == B.Z
	end
	local function RetireRoute(E)
		if E.Ticket then
			Follow.Release(E.Handle)
			E.Ticket = nil
		end
		if E.Planning then Planning -= 1; E.Planning = false end
	end
	local function End(E, Phase)
		RetireRoute(E); E.Phase = Phase; E.WaitReason = "None"
	end
	local function Remove(E)
		RetireRoute(E)
		local Last = Order[#Order]; Order[E.Slot] = Last
		if Last then Entries[Last].Slot = E.Slot end
		Order[#Order] = nil; Entries[E.Handle] = nil
		if Cursor > #Order then Cursor = 1 end
	end
	local function Current(H, Expected)
		local E = Entries[H]
		return E and (Expected == nil or E.Revision == Expected) and E or nil
	end
	local function Dependencies(E, Geometry)
		if UseSummaryReads then
			local V=P:InspectNavigationState(E.Handle,E.Ticket)
			if V.Status~="Ok" or V.World~=E.World or V.Individual~=E.Individual then return nil,"StaleHandle" end
			if V.OwnershipEpoch~=E.Ownership then return nil,"OwnershipChanged" end
			return {Geometry=Geometry.Generation,Epoch=V.Epoch,Intent=V.IntentRevision,IntentKind=V.IntentKind,
				State=V.State,Position=V.Position,Radius=V.Radius,Height=V.Height},nil,V.Route
		end
		local Record = P:Get(E.Handle)
		if not Record or Record.World ~= E.World or Record.Individual ~= E.Individual then return nil, "StaleHandle" end
		if Record.OwnershipEpoch ~= E.Ownership then return nil, "OwnershipChanged" end
		local Body = P:InspectEmbodiment(E.Handle)
		return {Geometry=Geometry.Generation,Epoch=Body.Epoch,Intent=Body.IntentRevision,IntentKind=Body.Intent.Kind,State=Body.State,
			Position=Record.Position,Radius=if Body.Character then Body.Character.CapsuleRadius else 0,
			Height=if Body.Character then Body.Character.CapsuleHeight else 0}
	end
	local function SameDependencies(A,B)
		return A and B and A.Geometry == B.Geometry and A.Epoch == B.Epoch and A.Intent == B.Intent and A.State == B.State and
			A.Radius == B.Radius and A.Height == B.Height and math.abs(A.Position.X-B.Position.X)<.05 and
			math.abs(A.Position.Y-B.Position.Y)<.05 and math.abs(A.Position.Z-B.Position.Z)<.05
	end
	local function Terminal(Phase)
		return Phase == "Arrived" or Phase == "PartialEnd" or Phase == "Obstructed" or Phase == "DeadlineExceeded" or
			Phase == "Cancelled" or Phase == "Superseded" or Phase == "StaleHandle" or Phase == "OwnershipChanged" or Phase == "Stopped"
	end
	local Module = {}
	local function Inspect(H, Summary)
		local E = Entries[H]; if not E then return nil end
		local Clock = P:GetDiagnostics()
		local Native = if E.Ticket then (if Summary then Follow.InspectSummary(H) else Follow.Inspect(H)) else nil
		return {Handle=H, Revision=E.Revision, Phase=E.Phase,
			WaitReason=if (Clock.Paused or Held) and not Terminal(E.Phase) then "Paused" else E.WaitReason,
			Goal={X=E.Goal.X,Y=E.Goal.Y,Z=E.Goal.Z}, Priority=E.Priority, Deadline=E.Deadline,
			QueuedSimulationSeconds=math.max(0,Clock.SimulationTime-E.Queued),
			QueuedWallSeconds=math.max(0,os.clock()-E.QueuedWall),
			ReadyWallSeconds=E.ReadyWallSeconds, ReadySimulationSeconds=E.ReadySimulationSeconds,
			ReadyAtWallSeconds=E.ReadyAtWallSeconds, ReadyAtSimulationTime=E.ReadyAtSimulationTime,
			ReadyNative=if E.ReadyNative then table.clone(E.ReadyNative) else nil,
			Ticket=E.Ticket, NativeStatus=if Native then Native.Status else E.LastNativeStatus, Native=Native}
	end
	function Module.Inspect(H) return Inspect(H,false) end
	function Module.InspectSummary(H) return Inspect(H,true) end
	function Module.Set(H, Goal, Policy, ExpectedRevision)
		if Closed then return {Phase="Stopped"} end
		Goal = CopyGoal(Goal); Policy = Policy or {}
		local Priority = Policy.Priority or 0
		local MaximumWaitSeconds = Policy.MaximumWaitSeconds or 0
		local MaximumExpansions = Policy.MaximumExpansions or 4096
		assert(Integer(Priority,0,3) and Finite(MaximumWaitSeconds) and MaximumWaitSeconds >= 0 and MaximumWaitSeconds <= 300)
		assert(Integer(MaximumExpansions,1,16384))
		local E = Entries[H]
		if ExpectedRevision and (not E or E.Revision ~= ExpectedRevision) then return {Phase="StaleDemand"} end
		if not E and #Order >= MaximumTracked then return {Phase="Capacity"} end
		local Record = if UseSummaryReads then P:InspectNavigationState(H) else P:Get(H)
		if not Record or (UseSummaryReads and Record.Status~="Ok") then return {Phase="StaleHandle"} end
		if E and E.World == Record.World and E.Individual == Record.Individual and E.Ownership == Record.OwnershipEpoch and
			SameGoal(E.Goal,Goal) and E.Priority == Priority and E.MaximumWaitSeconds == MaximumWaitSeconds and
			E.MaximumExpansions == MaximumExpansions then
			Stats.Unchanged += 1; return Module.Inspect(H)
		end
		assert(Serial < 9007199254740991, "[AI:Demand] Policy revision exhausted")
		local ChangedGoal = not E or not SameGoal(E.Goal,Goal)
		if not E then
			table.insert(Order,H); E={Handle=H,Slot=#Order}; Entries[H]=E
		else
			RetireRoute(E); Stats.Coalesced += 1
		end
		Serial += 1; Stats.Sets += 1
		E.Revision=string.format("%016x",Serial); E.Sequence=Serial
		E.World=Record.World; E.Individual=Record.Individual; E.Ownership=Record.OwnershipEpoch
		local Body=if UseSummaryReads then Record else P:InspectEmbodiment(H)
		E.IntentEpoch=Body.Epoch; E.IntentRevision=Body.IntentRevision
		E.Goal=Goal; E.Priority=Priority; E.MaximumWaitSeconds=MaximumWaitSeconds; E.MaximumExpansions=MaximumExpansions
		E.Queued=P:GetDiagnostics().SimulationTime; E.QueuedWall=os.clock()
		E.Deadline=if MaximumWaitSeconds > 0 then E.Queued+MaximumWaitSeconds else nil
		E.ReadyWallSeconds=nil; E.ReadySimulationSeconds=nil; E.Phase="Queued"; E.WaitReason="AdmissionBudget"
		E.ReadyAtWallSeconds=nil; E.ReadyAtSimulationTime=nil; E.ReadyNative=nil
		if ChangedGoal then E.Blocked=nil; E.CapacityAt=nil; E.LastNativeStatus=nil end
		return Module.Inspect(H)
	end
	function Module.Cancel(H, ExpectedRevision)
		local E = Current(H,ExpectedRevision); if not E then return "StaleDemand" end
		End(E,"Cancelled"); Stats.Cancelled += 1; return "Ok"
	end
	function Module.Release(H, ExpectedRevision)
		local E = Current(H,ExpectedRevision); if not E then return "StaleDemand" end
		Remove(E); return "Ok"
	end
	function Module.Close()
		if Closed then return end
		Closed=true
		for _,H in Order do RetireRoute(Entries[H]) end
		table.clear(Entries); table.clear(Order); Cursor=1
	end
	function Module.GetDiagnostics()
		local Result=table.clone(Stats)
		Result.Entries=#Order; Result.Planning=Planning; Result.Closed=Closed
		return Result
	end
	function Module.Step(Delta, Limit)
		if Closed then return "Stopped" end
		assert(Finite(Delta) and Delta >= 0)
		local Clock=P:GetDiagnostics()
		if Clock.Stopped then Module.Close(); return "Stopped" end
		Held=Delta == 0 or Clock.Paused
		if Held then return "Paused" end
		Limit=Limit or 64; assert(Integer(Limit,1,128))
		local Started=os.clock(); local Geometry=P:GetNavigationDiagnostics(); local Candidates={}
		for _=1,math.min(Limit,#Order) do
			local H=Order[Cursor]; Cursor=Cursor % #Order+1
			local E=Entries[H]
			if Terminal(E.Phase) then continue end
			local Dependency, Failure, Route=Dependencies(E,Geometry)
			if Failure then End(E,Failure); continue end
			if E.Deadline and not E.ReadyWallSeconds and Clock.SimulationTime > E.Deadline then
				End(E,"DeadlineExceeded"); Stats.Expired += 1; continue
			end
			if E.Ticket then
				local R=Route or Follow.Inspect(H); E.LastNativeStatus=R.Status
				-- Another failed dependency can mask StaleIntent in native validation.
				local Completed=R.Status=="Arrived" or R.Status=="PartialEnd" or R.Status=="Obstructed"
				if not Completed and ((Dependency.Epoch==R.Epoch and Dependency.Intent~=R.IntentRevision) or
					(Dependency.Epoch~=R.Epoch and Dependency.IntentKind~="Stop")) then
					End(E,"Superseded"); continue
				end
				if R.Status == "Ready" or R.Status == "Partial" or R.Status == "Following" then
					if E.Planning then Planning -= 1; E.Planning=false end
					if not E.ReadyWallSeconds then
						E.ReadyAtWallSeconds=os.clock(); E.ReadyAtSimulationTime=Clock.SimulationTime
						E.ReadyWallSeconds=E.ReadyAtWallSeconds-E.QueuedWall; E.ReadySimulationSeconds=Clock.SimulationTime-E.Queued
						E.ReadyNative={Ticket=R.Ticket,Generation=R.Generation,Epoch=R.Epoch,IntentRevision=R.IntentRevision,
							CharacterId=R.CharacterId,Status=R.Status,RouteStatus=R.RouteStatus,
							QueueSeconds=R.QueueSeconds,WorkerSeconds=R.WorkerSeconds,CompletionSeconds=R.CompletionSeconds}
						Stats.MaximumWaitSimulationSeconds=math.max(Stats.MaximumWaitSimulationSeconds,E.ReadySimulationSeconds)
						Stats.MaximumWaitWallSeconds=math.max(Stats.MaximumWaitWallSeconds,E.ReadyWallSeconds)
					end
					E.Phase=if PlanningOnly then "Ready" else "Following"; E.WaitReason="None"
				elseif R.Status == "Pending" or R.Status == "Running" then
					E.Phase="Planning"; E.WaitReason=R.WaitReason or "NativeService"
				elseif R.Status == "Arrived" or R.Status == "PartialEnd" or R.Status == "Obstructed" then
					End(E,R.Status)
				elseif R.Status == "StaleIntent" then End(E,"Superseded")
				elseif R.Status == "StaleHandle" or R.Status == "StaleTicket" or R.Status == "OwnershipChanged" or R.Status == "Stopped" then
					End(E,if R.Status == "StaleTicket" then "Superseded" else R.Status)
				else
					local ChangedBody=Dependency.Epoch~=R.Epoch
					RetireRoute(E); E.Blocked=if ChangedBody then nil else Dependencies(E,Geometry)
					local Current=Dependencies(E,Geometry)
					if Current then E.IntentEpoch=Current.Epoch; E.IntentRevision=Current.Intent end
					if E.Blocked and R.Status=="GeometryChanged" then E.Blocked.Geometry=R.Generation end
					if R.Status=="StartChanged" then E.Blocked=nil end
					E.Phase="Waiting"; E.WaitReason="DependencyChange"
				end
				continue
			end
			if (Dependency.Epoch==E.IntentEpoch and Dependency.Intent~=E.IntentRevision) or
				(Dependency.Epoch~=E.IntentEpoch and Dependency.IntentKind~="Stop") then
				End(E,"Superseded"); continue
			end
			E.IntentEpoch=Dependency.Epoch; E.IntentRevision=Dependency.Intent
			if Geometry.GeometryStatus ~= "Ready" then E.Phase="Waiting"; E.WaitReason="Geometry"; continue end
			if Dependency.State ~= "Embodied" and not (AllowAbstract and Dependency.State == "Abstract") then
				E.Phase="Waiting"; E.WaitReason="Embodiment"; continue
			end
			if SameDependencies(E.Blocked,Dependency) then E.Phase="Waiting"; E.WaitReason="DependencyChange"; continue end
			if E.CapacityAt and Geometry.Requests >= E.CapacityAt then E.Phase="Waiting"; E.WaitReason="NativeCapacity"; continue end
			if E.Blocked then Stats.DependencyRetries += 1; E.Blocked=nil end
			E.Phase="Queued"; E.WaitReason=if Planning >= MaximumPlanning then "PlanningLimit" else "AdmissionBudget"
			table.insert(Candidates,E)
		end
		local function Earlier(A,B)
			if A.Priority ~= B.Priority then return A.Priority > B.Priority end
			if A.Deadline ~= B.Deadline then return (A.Deadline or math.huge) < (B.Deadline or math.huge) end
			return A.Sequence < B.Sequence
		end
		for _=1,MaximumSubmissions do
			if Planning >= MaximumPlanning or #Candidates == 0 then break end
			local Best=1; local Fair=AdmissionSerial % 4 == 3
			for Index=2,#Candidates do
				if (Fair and Candidates[Index].Sequence < Candidates[Best].Sequence) or
					(not Fair and Earlier(Candidates[Index],Candidates[Best])) then Best=Index end
			end
			local E=table.remove(Candidates,Best)
			if Geometry.Requests >= 128 then E.Phase="Waiting"; E.WaitReason="NativeCapacity"; E.CapacityAt=Geometry.Requests; continue end
			Stats.NativeAttempts += 1
			local R=Follow.Request(E.Handle,E.Goal,E.MaximumExpansions)
			E.LastNativeStatus=R.Status
			if R.Status == "Pending" then
				E.Ticket=R.Ticket; E.Planning=true; E.Phase="Planning"; E.WaitReason=R.WaitReason or "AdmissionBudget"
				Planning += 1; Geometry.Requests += 1; AdmissionSerial += 1; Stats.Submitted += 1
				Stats["Priority"..E.Priority] += 1
				if Fair then Stats.FairAdmissions += 1 end
				Stats.MaximumPlanning=math.max(Stats.MaximumPlanning,Planning)
			elseif R.Status == "Capacity" then
				E.CapacityAt=Geometry.Requests; E.Phase="Waiting"; E.WaitReason="NativeCapacity"
			elseif R.Status == "StaleHandle" then End(E,"StaleHandle")
			else
				E.Blocked=Dependencies(E,Geometry)
				if E.Blocked then E.IntentEpoch=E.Blocked.Epoch; E.IntentRevision=E.Blocked.Intent end
				E.Phase="Waiting"; E.WaitReason="DependencyChange"
			end
		end
		if not PlanningOnly then Follow.Step(Delta,Limit) end
		Stats.LastStepMicroseconds=(os.clock()-Started)*1e6
		Stats.MaximumStepMicroseconds=math.max(Stats.MaximumStepMicroseconds,Stats.LastStepMicroseconds)
		return "Ok"
	end
	return Module
end
