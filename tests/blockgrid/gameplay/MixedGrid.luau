-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- One queryable 3D quarry, a separate sign in front, and several views on the rock itself.
local V, P = Vector3.new, Vector2.new
local Quarry = Instance.new("BlockGrid")
Quarry.Name = "Quarry"
Quarry.Parent = game.Workspace
Quarry:Fill(V(-10, -1, -4), V(10, 4, -1), "Stone")
local Sign = Instance.new("BlockGrid")
Sign.Name = "Sign"
Sign.CanCollide = false
Sign.Parent = game.Workspace
local Board = PixelGrid.new(Sign, V(-10, -1, 2), P(20, 5))
local Face = PixelGrid.new(Quarry, V(-10, -1, -2), P(20, 5))
local Back = PixelGrid.new(Quarry, V(-10, -1, -3), P(20, 5))
local Overlap = PixelGrid.new(Quarry, V(-9, 0, -2), P(12, 3))
local Shelf = PixelGrid.new(Quarry, V(-10, 1, -4), P(20, 3), "XZ")
local Side = PixelGrid.new(Quarry, V(-8, -1, -4), P(5, 3), "YZ")
local Pos = V(-8, 1, -2)
local Tile = P(2, 2)
local Query = RaycastParams.new()
Query.IncludeBlockGrids = true
local Eye, Direction = V(-7.5, 1.5, 8), V(0, 0, -16)
local function Hit(Owner, Cell)
	local Result = game.Workspace:Raycast(Eye, Direction, Query)
	assert(Result and Result.Instance == Owner and Result.GridHit.Cell == Cell)
	assert(Result.GridHit.Revision == Owner:GetRevision())
end

local Wear = {Kind = "UInt8", Default = 0, Persistent = true, Audience = "RelevantPeers", Indexed = true}
Quarry:DefineChannel("wear", Wear)
Sign:DefineChannel("wear", Wear)
Quarry:DefineChannel("reserve", {Kind = "UInt8", Default = 0, Persistent = true, Audience = "Server"})
local Surface, Marker = Face:BeginEdit(), Board:BeginEdit()
Surface:DrawLine(P(0, 2), P(19, 2), "Brick")
Surface:SetValue(Tile, "wear", 83)
Marker:Fill(P(0, 0), P(20, 5), "Brick")
Marker:SetValue(Tile, "wear", 14)
local Visible, Complete = 0, false
local Watch = Quarry:GetPropertyChangedSignal("BlockRevision"):Connect(function()
	Visible += 1
	Complete = Overlap:GetPixel(P(1, 1)).Definition == "Brick" and Side:GetValue(P(2, 2), "wear") == 83
end)
local SignStamp = Marker:Commit()
assert(Visible == 0 and Face:GetPixel(Tile).Definition == "Stone")
local Changed = Surface:Commit()
Watch:Disconnect()
assert(Visible == 1 and Complete and Changed == Shelf:GetRevision() and Board:GetRevision() == SignStamp)
for _, X in {-9, -8, -1, 0, 7, 8} do
	assert(Quarry:GetBlock(V(X, 1, -2)).Definition == "Brick")
	assert(Back:GetPixel(P(X + 10, 2)).Definition == "Stone")
end
assert(Face:PixelToCell(Tile) == Pos and Shelf:PixelToCell(Tile) == Pos and Side:PixelToCell(Tile) == Pos)
assert(Board:GetValue(Tile, "wear") == 14 and Shelf:GetValue(Tile, "wear") == 83)
Hit(Sign, V(-8, 1, 2))
assert(Board:PickPixel(Eye, Direction) == Tile and Face:PickPixel(Eye, Direction) == Tile)
Board:RemovePixel(Tile)
Hit(Quarry, Pos)
assert(Board:PickPixel(Eye, Direction) == Tile and Sign:Raycast(Eye, Direction) == nil)
assert(Quarry:GetRevision() == Changed)
local Stale = Face:BeginEdit(Changed)
Stale:Clear(P(0, 0), P(20, 5))
local Direct = Quarry:BeginEdit(Changed)
Direct:RemoveBlock(Pos)
Direct:SetValue(V(0, 0, -4), "reserve", 37)
Direct:Commit()
assert(not pcall(function() Stale:Commit() end))
assert(not Overlap:GetPixel(P(1, 1)) and not Shelf:GetPixel(Tile) and Face:GetPixel(P(3, 2)))
Hit(Quarry, V(-8, 1, -3))
local Old = Quarry:BeginEdit()
Old:RemoveBlock(V(0, 0, -4))
Back:SetPixel(Tile, "Brick")
assert(not pcall(function() Old:Commit() end))
assert(Quarry:GetValue(V(0, 0, -4), "reserve") == 37 and not Face:GetPixel(Tile))
local Repair = Side:BeginEdit()
Repair:SetPixel(Tile, "Stone")
Repair:SetValue(Tile, "wear", 9)
Repair:Commit()
assert(Shelf:GetValue(Tile, "wear") == 9 and not Board:GetPixel(Tile))
Hit(Quarry, Pos)
-- Query-only surfaces use native providers even with collision disabled.
local QInfo, SInfo = Quarry:GetCollisionInfo(), Sign:GetCollisionInfo()
assert(Quarry.CanCollide and QInfo.Ready and QInfo.InstalledProviders > 0, "missing rock collision")
assert(not Sign.CanCollide and SInfo.Ready and SInfo.InstalledProviders > 0, "missing query-only sign")
Sign.CanQuery = false
Hit(Quarry, Pos)
assert(Sign:GetCollisionInfo().Ready and Sign:GetCollisionInfo().ReservedPieces == 0, "retired sign still participates")
Sign.CanQuery = true
Board:SetPixel(P(15, 4), "Stone")
Board:SetValue(P(15, 4), "wear", 41)
