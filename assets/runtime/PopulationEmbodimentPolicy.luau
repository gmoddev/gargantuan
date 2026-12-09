-- Explicit bounded candidate policy. Candidate discovery is game-owned; the
-- existing zone query scans a bounded page and is not a nearest-neighbour index.
return function(PopulationRuntime, ResolveDefinition, Configuration)
	Configuration = Configuration or {}
	local PromoteDistance = Configuration.PromoteDistance or 40
	local DemoteDistance = Configuration.DemoteDistance or 60
	local MaximumRequests = Configuration.MaximumRequests or 8
	local PageLimit = Configuration.PageLimit or 64
	assert(PromoteDistance >= 0 and DemoteDistance > PromoteDistance)
	assert(MaximumRequests >= 1 and MaximumRequests <= 64 and MaximumRequests % 1 == 0)
	assert(PageLimit >= 1 and PageLimit <= 256 and PageLimit % 1 == 0)
	local Cursor = nil
	local Module = {}
	local function Distance(Position, Focus)
		local X, Z = Position.X - Focus.X, Position.Z - Focus.Z
		return math.sqrt(X * X + Z * Z)
	end
	function Module.Step(Candidates, Focus, Relevant)
		assert(#Candidates <= 256)
		local Requested = 0
		local Attempts = 0
		for _, Candidate in Candidates do
			if Attempts >= MaximumRequests then break end
			local Record = PopulationRuntime:Get(Candidate.Handle)
			if Record and Distance(Record.Position, Focus) <= PromoteDistance and
				(Record.Fidelity == "Full" or Record.Fidelity == "Reduced" or (Relevant and Relevant(Record))) then
				local Entry = PopulationRuntime:InspectEmbodiment(Record.Handle)
				if Entry.State == "Abstract" then
					local Definition, World = ResolveDefinition(Record)
					if Definition and World then
						Attempts += 1
						local Result = PopulationRuntime:RequestEmbodiment(Record.Handle, Record.Revision, Definition, World)
						if Result.Status == "Ok" then Requested += 1 end
					end
				end
			end
		end
		local Status, Page = PopulationRuntime:ReadEmbodiments(Cursor, PageLimit)
		if Status == "StaleEpoch" then Cursor = nil; return Requested, Status end
		if Status ~= "Ok" then return Requested, Status end
		Cursor = Page.Cursor
		if Page.Complete then Cursor = nil end
		for _, Entry in Page.Entries do
			if Attempts >= MaximumRequests then break end
			if Entry.State == "Embodied" and not Entry.Pinned then
				local Record = PopulationRuntime:Get(Entry.Handle)
				if Record and Distance(Record.Position, Focus) >= DemoteDistance then
					Attempts += 1
					local Result = PopulationRuntime:RequestAbstraction(Entry.Handle, Entry.Epoch)
					if Result.Status == "Ok" then Requested += 1 end
				end
			end
		end
		return Requested, "Ok"
	end
	return Module
end
