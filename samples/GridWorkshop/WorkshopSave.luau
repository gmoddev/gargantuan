-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- This demo owns a small, fixed quarry of unrotated Stone, Brick and air.
-- Store one revision-checked snapshot, including partially mined blocks.
local Save = {}

local function Wait(Operation)
	for _ = 1, 100 do
		local Result = Operation:Poll()
		if Result.Status ~= "Pending" then return Result end
		task.wait(.03)
	end
	Operation:Cancel()
	error("storage outcome unknown")
end

local function Each(Rules, Visit)
	local Low, High = Rules.Min, Rules.MaxExclusive
	for Z = Low.Z, High.Z - 1 do
		for Y = Low.Y, High.Y - 1 do
			for X = Low.X, High.X - 1 do Visit(Vector3.new(X, Y, Z)) end
		end
	end
end

function Save.Open(Grid, Rules)
	local Store = game:GetService("DataStoreService"):GetDocumentStore("GridWorkshop")
	if not Store:GetCapabilities().Documents then return nil end
	local Read = Wait(Store:GetAsync("QuarryV1", 2000))
	local Revision = "0"
	local Names = {s = "Stone", b = "Brick"}
	local Codes = {Stone = "s", Brick = "b"}
	if Read.Status == "Ok" then
		local Value = Read.Record.Value
		assert(Value.Version == 1 and type(Value.Cells) == "string", "incompatible workshop save")
		local Offset = 1
		local Restore = Grid:BeginEdit(Grid:GetRevision())
		Each(Rules, function(Cell)
			local Record = string.sub(Value.Cells, Offset, Offset + 2)
			Offset += 3
			local Existing = Grid:GetBlock(Cell)
			if Record == "---" then
				if Existing then Restore:RemoveBlock(Cell) end
				return
			end
			local Key = Names[string.sub(Record, 1, 1)]
			local Wear = tonumber(string.sub(Record, 2), 16)
			assert(#Record == 3 and Key and Wear and Wear >= 0 and Wear < Rules.Hardness[Key], "invalid quarry cell")
			if not Existing or Existing.Definition ~= Key then Restore:SetBlock(Cell, Key) end
			if Wear > 0 then Restore:SetValue(Cell, "wear", Wear) end
		end)
		assert(Offset == #Value.Cells + 1, "invalid quarry size")
		Restore:Commit()
		Revision = Read.Record.Revision
		print("[GridWorkshop:Save] restored")
	elseif Read.Status ~= "Missing" then
		error("read failed " .. Read.Status)
	end

	return function()
		local Cells = {}
		Each(Rules, function(Cell)
			local Block = Grid:GetBlock(Cell)
			table.insert(Cells, if Block then string.format("%s%02x", Codes[Block.Definition],
				Grid:GetValue(Cell, "wear")) else "---")
		end)
		local Data = {Version = 1, Cells = table.concat(Cells)}
		local Result = Wait(Store:PutAsync("QuarryV1", Data, Revision, 2000))
		if Result.Status ~= "Ok" or not Result.Revision then
			-- No blind retry, including uncertain outcomes and concurrent writers.
			error("save unconfirmed " .. Result.Status)
		end
		Revision = Result.Revision
		print("[GridWorkshop:Save] committed")
	end
end

return Save
