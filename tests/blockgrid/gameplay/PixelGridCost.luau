-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- Invoke one group per gameplay entry. Time the call only, with checks outside the interval.
local P, V = Vector2.new, Vector3.new
local function Measure(Size, Name, Count, Write, Read)
	local Times = {}
	local Warmup = if Count < 20 then 2 else 8
	for I = 1, Count + Warmup do
		local Ink = if I % 2 == 0 then "Stone" else "Brick"
		local Start = os.clock()
		Write(Ink)
		local Us = (os.clock() - Start) * 1000000
		assert(Read().Definition == Ink)
		if I > Warmup then table.insert(Times, Us) end
	end
	table.sort(Times)
	print(string.format("[PixelGrid:Cost] %d %s %d %.3f %.3f", Size, Name, Count, Times[Count / 2], Times[math.ceil(Count * 95 / 100)]))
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
		elseif string.sub(Group, 1, 7) == "Channel" then
			-- Keep the last row marked on every call so each sample includes
			-- overrides on the same pages as part of the painted rectangle.
			G:DefineChannel("wear", {Kind = "UInt8", Default = 7, Indexed = true,
				Persistent = true, Audience = "RelevantPeers"})
			local Top = Size - 1
			local Mark = Canvas:BeginEdit()
			for X = 0, Size - 1 do Mark:SetValue(P(X, Top), "wear", X + 10) end
			Mark:Commit()
			local Corner = P(Size, Top)
			-- Keep each profile call within a normal gameplay execution turn.
			if Group == "ChannelPoint" then
				Measure(Size, Group, 100, function(Ink) Canvas:SetPixel(Pixel, Ink) end, Read)
			elseif Group == "ChannelFill" then
				Measure(Size, Group, 10, function(Ink) Canvas:Fill(Zero, Corner, Ink) end, Read)
			else
				local Images = {Stone = Canvas:ReadPacked(Zero, Corner)}
				Canvas:Fill(Zero, Corner, "Brick")
				Images.Brick = Canvas:ReadPacked(Zero, Corner)
				Canvas:Fill(Zero, Corner, "Stone")
				Measure(Size, Group, 10, function(Ink) Canvas:WritePacked(Zero, Corner, Images[Ink]) end, Read)
			end
			for X = 0, Size - 1 do assert(Canvas:GetValue(P(X, Top), "wear") == X + 10) end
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

-- Include setup outside the samples. One mode per VM keeps the gameplay
-- deadline intact. The final atomic gateway call is measured independently.
local function FloodCost(Shape, Mode)
	local G = Instance.new("BlockGrid")
	G.CanCollide = false
	G.Parent = game.Workspace
	local Zero, Size = P(0, 0), P(256, 128)
	local Board = PixelGrid.new(G, V(-128, -64, 0), Size)
	local Diagonal = Shape == "Checker"
	local Changed = 32768
	if Shape == "One" then
		Board:SetPixel(Zero, "Stone")
		Changed = 1
	else
		Board:Fill(Zero, Size, "Stone")
		if Shape == "Ring" then
			Board:Clear(P(1, 1), P(255, 127))
			Changed -= 254 * 126
		elseif Diagonal then
			local Copy = Board:ReadPacked()
			for Y = 0, 127 do
				for X = 1 - Y % 2, 255, 2 do buffer.writeu16(Copy.Cells, 2 * (256 * Y + X), 0) end
			end
			Board:WritePacked(Zero, Size, Copy)
			Changed = 16384
		end
	end
	local Sliced = Mode == "Sliced"
	for I = 1, 14 do
		local Ink = if I % 2 == 0 then "Stone" else "Brick"
		local Before = Board:GetRevision()
		local Work, Steps, Peak = 0, 0, 0
		local Started = os.clock()
		local Commit = Started
		if Sliced then
			local Job = Board:BeginFloodFill(Zero, Ink, nil, Diagonal, Before)
			local Page
			repeat
				local T = os.clock()
				Page = Job:Step(256)
				Peak = math.max(Peak, os.clock() - T)
				Steps += 1
				Work += Page.Work
			until Page.Status == "Ready"
			assert(Page.Changed == Changed and Board:GetRevision() == Before and Work <= 65536)
			Commit = os.clock()
			Job:Commit()
		else
			Board:FloodFill(Zero, Ink, nil, Diagonal)
		end
		local End = os.clock()
		assert(Board:GetRevision() ~= Before and Board:GetPixel(Zero).Definition == Ink)
		if I > 2 then
			print(string.format("[PixelGrid:Flood] %s %s %d %d %d %d %.3f %.3f %.3f", Shape, Mode, I - 2, Changed,
				Work, Steps, (End - Started) * 1e6, Peak * 1e6, (End - Commit) * 1e6))
		end
	end
	G:Destroy()
end

-- Same four nearby leaves for the brush. Vary the number of unrelated
-- immutable leaves in this owner, including sparse backing for a tiled view.
local function Small(Group)
	for _, Leaves in { 4, 256, 1024 } do
		local G = Instance.new("BlockGrid")
		G.CanCollide = false
		G.Parent = game.Workspace
		local Side = if Leaves == 256 then 128 else 16
		G:Fill(Vector3.zero, V(Side, Side, 1), "Stone")
		local Board = PixelGrid.tiled(G, Vector3.zero, P(8192, 128), P(16, 16))
		local Tile = Board:GetTile(P(0, 0))
		if Leaves == 1024 then
			local Seed = G:BeginEdit()
			for I = 4, Leaves - 1 do Seed:SetBlock(V(8 * I, 0, 0), "Stone") end
			Seed:Commit()
			assert(Board:GetPixel(P(8184, 0)).Definition == "Stone")
		end
		local Pixel, Cell = P(8, 8), V(8, 8, 0)
		local function Read() return G:GetBlock(Cell) end
		local Write
		if Group == "Direct" then
			Write = function(Ink) G:SetBlock(Cell, Ink) end
		elseif Group == "Pixel" then
			Write = function(Ink) Tile:SetPixel(Pixel, Ink) end
		elseif Group == "Guard" then
			Write = function(Ink) Tile:ReplacePixel(Pixel, Ink, Tile:GetRevision()) end
		elseif Group == "Batch" then
			Write = function(Ink)
				local Batch = Tile:BeginEdit()
				Batch:SetPixel(Pixel, Ink)
				Batch:Commit()
			end
		elseif Group == "Wear" then
			G:DefineChannel("wear", { Kind = "UInt8", Default = 0, Persistent = true, Audience = "RelevantPeers" })
			Write = function(Ink) Tile:SetValue(Pixel, "wear", if Ink == "Stone" then 1 else 2) end
			Read = function() return { Definition = ({ "Stone", "Brick" })[G:GetValue(Cell, "wear")] } end
		elseif Group == "Stroke" then
			local A, B = P(6, 8), P(10, 8)
			Write = function(Ink) Tile:DrawLine(A, B, Ink) end
		elseif Group == "Brush" then
			Write = function(Ink) Tile:FillCircle(Pixel, 2, Ink) end
		else
			error("unknown small tool group")
		end
		Measure(Leaves, Group, 120, Write, Read)
		G:Destroy()
	end
end
