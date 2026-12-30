-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- A 96 by 60 sky, sea and lighthouse on one BlockGrid. Run as an authoritative Script.
-- Coordinates start at the lower left. Rectangles exclude the upper right corner.
local Grid = Instance.new("BlockGrid")
Grid.Name = "Harbor"
Grid.CellSize = 0.5
Grid.CFrame = CFrame.new(-24, 1, -12)
Grid.CanCollide = false
Grid.Parent = game.Workspace

local function Paint(Name, R, G, B)
	local Key = "project:" .. Name
	Grid:DefineBlock(Key, { Color = Color3.fromRGB(R, G, B), Collision = "None" })
	return Key
end

local Night = Paint("night", 24, 26, 64)
local Violet = Paint("violet", 67, 56, 125)
local Lilac = Paint("lilac", 126, 85, 161)
local Rose = Paint("rose", 203, 103, 151)
local Coral = Paint("coral", 247, 135, 124)
local Peach = Paint("peach", 255, 178, 117)
local Gold = Paint("gold", 255, 207, 115)
local Cream = Paint("cream", 255, 241, 185)
local Mist = Paint("mist", 224, 169, 187)
local Plum = Paint("plum", 76, 55, 102)
local Sea = Paint("sea", 38, 58, 112)
local Surf = Paint("surf", 64, 104, 156)
local Foam = Paint("foam", 127, 177, 195)
local Ink = Paint("ink", 17, 23, 48)
local Red = Paint("red", 192, 65, 80)
local Rust = Paint("rust", 124, 47, 73)

local V = Vector2.new
local Canvas = PixelGrid.new(Grid, Vector3.zero, V(96, 60), "XY")
local Edit = Canvas:BeginEdit(Canvas:GetRevision())

local function Box(X, Y, Right, Top, Color)
	Edit:Fill(V(X, Y), V(Right, Top), Color)
end

local function Line(X, Y, Right, Top, Color)
	Edit:DrawLine(V(X, Y), V(Right, Top), Color)
end

-- Broad bands cost one command each. Small strokes soften their edges.
Box(0, 52, 96, 60, Night)
Box(0, 46, 96, 52, Violet)
Box(0, 40, 96, 46, Lilac)
Box(0, 35, 96, 40, Rose)
Box(0, 30, 96, 35, Coral)
Box(0, 23, 96, 30, Peach)
Box(0, 0, 96, 23, Sea)
for _, Stripe in {
	{0, 52, 15, Violet}, {32, 51, 57, Night}, {69, 52, 89, Violet},
	{2, 45, 13, Violet}, {18, 46, 39, Lilac}, {69, 45, 88, Violet},
	{0, 40, 8, Rose}, {28, 40, 53, Rose}, {58, 39, 90, Lilac},
	{11, 34, 28, Rose}, {31, 34, 36, Rose}, {58, 35, 79, Coral},
} do
	Line(Stripe[1], Stripe[2], Stripe[3], Stripe[2], Stripe[4])
end
for _, Star in { {3, 56}, {17, 54}, {27, 57}, {39, 53}, {51, 58}, {64, 55}, {82, 57}, {91, 53},
	{5, 49}, {21, 47}, {46, 49}, {60, 50}, {89, 44}, {30, 43}, {54, 42} } do
	Edit:SetPixel(V(Star[1], Star[2]), Mist)
end
for _, Star in { {12, 55}, {40, 47}, {57, 54}, {86, 49} } do
	local X, Y = Star[1], Star[2]
	Line(X - 1, Y, X + 1, Y, Mist)
	Line(X, Y - 1, X, Y + 1, Mist)
	Edit:SetPixel(V(X, Y), Cream)
end

Edit:FillCircle(V(29, 31), 9, Gold)
Edit:FillCircle(V(29, 31), 8, Cream)
Line(18, 31, 27, 31, Peach)
Line(32, 28, 43, 28, Peach)
Line(18, 26, 38, 26, Gold)
for _, Cloud in { {0, 42, 17}, {7, 43, 12}, {15, 38, 23}, {37, 36, 58}, {42, 37, 50}, {82, 39, 95} } do
	Line(Cloud[1], Cloud[2], Cloud[3], Cloud[2], Mist)
end
for _, Bird in { {42, 32}, {48, 34}, {51, 31} } do
	local X, Y = Bird[1], Bird[2]
	Line(X - 2, Y + 1, X, Y, Plum)
	Line(X, Y, X + 2, Y + 1, Plum)
end

-- Distant headlands meet a broken reflection on the water.
local function Ridge(X, Heights, Base, Color)
	for I, Height in Heights do
		Box(X + I - 1, Base, X + I, Base + Height, Color)
	end
end
Ridge(0, { 8, 8, 7, 7, 6, 5, 5, 6, 7, 8, 8, 7, 6, 6, 5, 4, 4, 3, 2, 2, 2, 1, 1 }, 23, Plum)
Ridge(40, { 1, 1, 2, 3, 3, 4, 5, 4, 4, 5, 6, 6, 7, 7, 6, 5, 5, 5, 4, 3, 3, 2, 2, 2, 1 }, 23, Plum)
Ridge(0, { 8, 8, 7, 6, 6, 6, 5, 4, 4, 3, 3, 2, 2, 1 }, 21, Night)
Line(11, 22, 62, 22, Coral)
for I = 0, 21 do
	local X = (I * 13 + 5) % 61
	Line(X, 21 - I, X + 2 + I % 7, 21 - I, Surf)
	local Shift = (I * 7) % 5 - 2
	local Half = 8 - math.floor(I / 3)
	Line(29 + Shift - Half, 21 - I, 29 + Shift + Half, 21 - I, if I % 3 == 0 then Rose else Coral)
	if I % 4 ~= 1 then
		Line(27 - Shift, 21 - I, 31 + Shift, 21 - I, if I < 10 then Cream else Peach)
	end
end
for _, Wave in { {2, 17, 12}, {7, 16, 14}, {15, 12, 21}, {37, 18, 48}, {43, 9, 55}, {50, 10, 53},
	{4, 4, 22}, {39, 2, 46}, {46, 15, 61}, {80, 3, 88}, {56, 6, 70} } do
	Line(Wave[1], Wave[2], Wave[3], Wave[2], Foam)
end

-- Fill each column of the beam. Separate rays would leave holes as they spread out.
for X = 43, 69 do
	local Distance = 69 - X
	local Middle = 42 + math.floor(Distance / 6)
	local Radius = 1 + math.floor(Distance / 8)
	if X < 50 then
		for Y = Middle - Radius, Middle + Radius do
			if (X + Y) % 2 == 0 and (X > 45 or Y % 3 == 0) then
				Edit:SetPixel(V(X, Y), if X > 46 then Mist else Rose)
			end
		end
	else
		Line(X, Middle - Radius, X, Middle + Radius, Peach)
		Line(X, Middle - Radius + 1, X, Middle + Radius - 1, if X < 55 then Mist else Gold)
	end
	if X > 59 then Edit:SetPixel(V(X, Middle), Cream) end
end
Box(68, 18, 80, 26, Plum)
Box(69, 24, 79, 33, Plum)
Box(70, 31, 78, 41, Plum)
Box(68, 18, 76, 26, Cream)
Box(69, 24, 76, 33, Cream)
Box(70, 31, 76, 41, Cream)
Box(69, 26, 79, 30, Rust)
Box(69, 26, 76, 30, Red)
Box(70, 35, 78, 38, Rust)
Box(70, 35, 76, 38, Red)
Box(72, 31, 74, 34, Night)
Box(72, 21, 75, 25, Night)
Box(68, 39, 80, 41, Ink)
Edit:DrawRect(V(69, 40), V(79, 46), Ink)
Box(70, 41, 78, 45, Gold)
Box(71, 41, 76, 45, Cream)
Box(76, 41, 77, 45, Rust)
Line(68, 40, 68, 42, Ink)
Line(79, 40, 79, 42, Ink)
Box(68, 45, 80, 46, Ink)
Box(70, 46, 78, 47, Red)
Box(71, 47, 77, 48, Red)
Box(72, 48, 76, 49, Rust)
Box(73, 49, 75, 52, Ink)
Edit:SetPixel(V(73, 52), Cream)

-- Foreground rocks, a winding path and silhouettes of the trees.
Ridge(52, { 2, 2, 3, 4, 4, 7, 7, 8, 8, 13, 14, 14, 18, 19, 20, 20, 21, 21, 21, 21, 22, 22,
	22, 22, 22, 21, 21, 20, 20, 19, 19, 19, 17, 17, 17, 19, 19, 20, 21, 22, 22, 23, 23, 24 }, 0, Ink)
Box(65, 18, 82, 20, Plum)
Line(66, 20, 79, 20, Rust)
Line(62, 13, 68, 15, Night)
Line(57, 6, 62, 8, Night)
Line(68, 11, 82, 14, Night)
Line(69, 10, 79, 11, Night)
Line(77, 7, 85, 9, Night)
Line(79, 6, 89, 6, Night)
Line(84, 12, 91, 14, Night)
Line(73, 21, 66, 17, Coral)
Line(66, 17, 72, 15, Rose)
Line(72, 15, 63, 10, Rust)
Line(63, 10, 73, 6, Plum)
Line(64, 10, 75, 6, Plum)
Line(73, 6, 62, 0, Plum)
Line(75, 6, 65, 0, Plum)
Line(74, 6, 64, 0, Plum)
for _, Tree in { {84, 16, 11}, {90, 19, 14}, {95, 21, 15}, {64, 17, 8} } do
	local X, Y, Height = Tree[1], Tree[2], Tree[3]
	Line(X, Y, X, Y + Height, Ink)
	for I = 1, Height - 2 do
		local Width = math.min(3, math.floor(I / 3))
		if I >= 5 and I % 3 == 2 then Width -= 1 end
		Line(X - Width, Y + Height - I, math.min(95, X + Width), Y + Height - I, Ink)
	end
end
for _, Flower in { {78, 16}, {80, 15}, {85, 12}, {87, 13}, {86, 16}, {91, 10}, {95, 12}, {60, 6}, {58, 4},
	{76, 4}, {77, 3}, {81, 2} } do
	local X, Y = Flower[1], Flower[2]
	Edit:SetPixel(V(X, Y), if X % 2 == 0 then Coral else Rust)
	Edit:SetPixel(V(X, Y - 1), Plum)
end

Edit:Commit()
