-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0

-- Identical workload per owner whether alone or beside the other grid.
local Volume, Board, Channels = ...
local V, P = Vector3.new, Vector2.new
local function Make(Name, X, Depth)
	local Grid = Instance.new("BlockGrid")
	Grid.Name = Name
	Grid.CFrame = CFrame.new(X, 4, -4)
	Grid.CanCollide = Depth > 1
	Grid.Parent = game.Workspace
	Grid:Fill(V(0,0,0), V(24,24,Depth), "Stone")
	if Channels then
		Grid:DefineChannel("wear", {Kind = "UInt8", Default = 0, Indexed = true,
			Persistent = true, Audience = "RelevantPeers"})
		for Y = 12, 23 do
			local Row = Grid:BeginEdit()
			for I = 0, 23 do
				Row:SetValue(V(I,Y,Depth-1), "wear", (I + 24 * Y) % 255 + 1)
			end
			Row:Commit()
		end
	end
	return Grid
end
local Rock = if Volume then Make("LoadVolume", 112, 8) else nil
local Canvas = if Board then PixelGrid.new(Make("LoadBoard", 137, 1), V(0,0,0), P(24,24)) else nil
local function Bit(Serial, Index)
	return if bit32.btest(Serial, bit32.lshift(1, Index)) then "Brick" else "Stone"
end
return function(Serial)
	-- Marker and visible band change in one transaction. The marker tracks
	-- superseded edits independently of presentation and field revisions.
	local Paint = Bit(Serial, 0)
	if Rock then
		local Cut = Rock:BeginEdit()
		Cut:Fill(V(2,2,6), V(22,11,8), Paint)
		for I = 0, 5 do Cut:SetBlock(V(I,0,0), Bit(Serial, I)) end
		Cut:Commit()
	end
	if Canvas then
		local Stroke = Canvas:BeginEdit()
		Stroke:Fill(P(2,2), P(22,11), Paint)
		for I = 0, 5 do Stroke:SetPixel(P(I,0), Bit(Serial, I)) end
		Stroke:Commit()
	end
end
