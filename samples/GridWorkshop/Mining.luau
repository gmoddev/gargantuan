-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- Gameplay policy. Only trusted server code supplies Rules, including View and Allowed.
local Mining = {}

function Mining.new(Grid, Rules)
	assert(Rules.Reach > 0 and Rules.Reach <= 100 and Rules.Power % 1 == 0 and Rules.Power > 0)
	for _, Value in Rules.Hardness do assert(Value > 0 and Value <= 255 and Value % 1 == 0) end
	Grid:DefineChannel("wear", {Kind = "UInt8", Default = 0, Persistent = true, Audience = "RelevantPeers"})
	local Pending, Sequences, NextUse = {}, {}, {}
	local Clock = Rules.Clock or os.clock
	local NextTicket = 0
	local Tool = {}

	local function Inside(Cell)
		local A, B = Rules.Min, Rules.MaxExclusive
		return Cell and Cell.X >= A.X and Cell.Y >= A.Y and Cell.Z >= A.Z
			and Cell.X < B.X and Cell.Y < B.Y and Cell.Z < B.Z
	end

	local function Clear(Cell)
		if Grid:GetBlock(Cell) then return false end
		local Params = RaycastParams.new()
		Params.IncludeBlockGrids = true
		Params.IncludeTerrain = true
		-- Inset the proposed cube to ignore surfaces touching its outer faces.
		local Center = Grid:CellToWorld(Cell)
		local Rotation = Grid.CFrame - Grid.CFrame.Position
		local Parts = game.Workspace:GetPartsInBox(CFrame.new(Center) * Rotation,
			Vector3.one * (Grid.CellSize * .98), Params, 16)
		return not Parts.Truncated and not Parts.Terrain and #Parts.Parts == 0 and #Parts.GridCells == 0
	end

	local function Target(Actor, Action)
		local Eye, Look, Ignore = Rules.View(Actor)
		if not Eye or not Look or Look.Magnitude < .001 then return nil, "NoAvatar" end
		local Params = RaycastParams.new()
		Params.IncludeBlockGrids = true
		Params.IncludeTerrain = true
		if Ignore then
			Params.FilterType = Enum.RaycastFilterType.Exclude
			Params.FilterDescendantsInstances = {Ignore}
		end
		local Ray = game.Workspace:Raycast(Eye, Look.Unit * Rules.Reach, Params)
		if not Ray or Ray.Instance ~= Grid or not Ray.GridHit or Ray.Distance > Rules.Reach then
			return nil, "NoTarget"
		end
		local Hit = Ray.GridHit
		local Cell = if Action == "Place" then Hit.AdjacentCell else Hit.Cell
		if not Inside(Hit.Cell) or not Inside(Cell) or not Rules.Hardness[Hit.Block.Definition] then
			return nil, "Protected"
		end
		if not Rules.Allowed(Actor, Action, Cell) then return nil, "Denied" end
		if Action == "Place" and ((Grid:CellToWorld(Cell) - Eye).Magnitude < Grid.CellSize or not Clear(Cell)) then
			return nil, "Blocked"
		end
		return Hit, nil, Ignore
	end

	function Tool:Prepare(Actor, Sequence, Action)
		if Action ~= "Mine" and Action ~= "Place" and Action ~= "Replace" then return nil, "BadTool" end
		if type(Sequence) ~= "number" or Sequence % 1 ~= 0 or Sequence <= (Sequences[Actor] or 0)
			or Sequence > 2147483647 then return nil, "Duplicate" end
		Sequences[Actor] = Sequence
		Pending[Actor] = nil
		local Now = Clock()
		if Now < (NextUse[Actor] or 0) then return nil, "Cooldown" end
		NextUse[Actor] = Now + Rules.Interval
		local Hit, Error, Avatar = Target(Actor, Action)
		if not Hit then return nil, Error end
		NextTicket += 1
		Pending[Actor] = {Id = NextTicket, Action = Action, Hit = Hit, Avatar = Avatar, Expires = Now + 2}
		return NextTicket
	end

	function Tool:Confirm(Actor, Id)
		local Offer = Pending[Actor]
		if not Offer or Offer.Id ~= Id then return "Expired" end
		Pending[Actor] = nil -- Close before reads, commits and notifications.
		if Clock() >= Offer.Expires then return "Expired" end
		local Hit, Error, Avatar = Target(Actor, Offer.Action)
		if not Hit then return Error end
		if Avatar ~= Offer.Avatar or Hit.Cell ~= Offer.Hit.Cell or Hit.Revision ~= Offer.Hit.Revision
			or Hit.FaceNormal ~= Offer.Hit.FaceNormal then
			return "Stale"
		end
		if Offer.Action == "Place" then
			Grid:PlaceBlock(Hit.AdjacentCell, Rules.Material, Hit.Revision)
			return "Placed", Hit.AdjacentCell
		elseif Offer.Action == "Replace" then
			if Hit.Block.Definition == Rules.Material then return "Unchanged" end
			Grid:ReplaceBlock(Hit.Cell, Rules.Material, Hit.Revision)
			return "Replaced", Hit.Cell
		end
		local Total = Rules.Hardness[Hit.Block.Definition]
		local Wear = Grid:GetValue(Hit.Cell, "wear") + Rules.Power
		if Wear >= Total then
			Grid:BreakBlock(Hit.Cell, Hit.Revision)
			return "Broken", Hit.Cell
		end
		local Edit = Grid:BeginEdit(Hit.Revision)
		Edit:SetValue(Hit.Cell, "wear", Wear)
		Edit:Commit()
		return "Damaged", Hit.Cell, Wear / Total
	end

	function Tool:Forget(Actor)
		Pending[Actor], Sequences[Actor], NextUse[Actor] = nil, nil, nil
	end
	return Tool
end

return Mining
