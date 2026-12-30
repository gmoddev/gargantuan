-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- Invoke one group per gameplay entry. Time the call only, with checks outside the interval.
local P, V = Vector2.new, Vector3.new
local function Measure(Size, Name, Count, Write, Read)
	local Times = {}
	for I = 1, Count + 8 do
		local Ink = if I % 2 == 0 then "Stone" else "Brick"
		local Start = os.clock()
		Write(Ink)
		local Us = (os.clock() - Start) * 1000000
		assert(Read().Definition == Ink)
		if I > 8 then table.insert(Times, Us) end
	end
	table.sort(Times)
	print(string.format("[PixelGrid:Cost] %d %s %d %.3f %.3f", Size, Name, Count, Times[Count / 2], Times[Count * 95 / 100]))
end

local function Profile(Group)
	for _, Size in { 16, 128 } do
		local G = Instance.new("BlockGrid")
		G.CanCollide = false
		G.Parent = game.Workspace
		local Zero, End = P(0, 0), P(Size, Size)
		local Canvas = PixelGrid.new(G, Vector3.zero, End)
		G:Fill(Vector3.zero, V(Size, Size, 1), "Stone")
		local Pixel = P(8, 8)
		local Cell = Canvas:PixelToCell(Pixel)
		local function Read() return G:GetBlock(Cell) end
		if Group == "Point" then
			Measure(Size, "BlockGrid", 100, function(Ink) G:SetBlock(Cell, Ink) end, Read)
			Measure(Size, "PixelGrid", 100, function(Ink) Canvas:SetPixel(Pixel, Ink) end, Read)
			Measure(Size, "Edit", 100, function(Ink)
				local Batch = Canvas:BeginEdit()
				Batch:SetPixel(Pixel, Ink)
				Batch:Commit()
			end, Read)
		elseif Group == "DrawLine" then
			local Corner = P(Size - 1, Size - 1)
			Measure(Size, Group, 100, function(Ink) Canvas:DrawLine(Zero, Corner, Ink) end, Read)
		elseif Group == "FloodFill" then
			Measure(Size, Group, 40, function(Ink) Canvas:FloodFill(Pixel, Ink) end, Read)
		elseif Group == "WritePacked" then
			local Images = { Stone = Canvas:ReadPacked() }
			Canvas:Fill(Zero, End, "Brick")
			Images.Brick = Canvas:ReadPacked()
			Canvas:Fill(Zero, End, "Stone")
			Measure(Size, Group, 40, function(Ink) Canvas:WritePacked(Zero, End, Images[Ink]) end, Read)
		else
			error("unknown profile group")
		end
		G:Destroy()
	end
end
