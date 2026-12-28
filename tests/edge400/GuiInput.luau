-- SPDX-License-Identifier: MPL-2.0

-- @281
local Panel = New("Frame", Screen())
Panel.Position = UDim2.new(0.25, 1, 0.25, 2)
Panel.Size = UDim2.new(0.5, -12, 0.5, 8)
local Child = Button(Panel, 0)
Child.Position = UDim2.new(0.5, -3, 0.25, 7)
Child.Size = UDim2.new(0.25, 5, 0.5, -1)
Frame(2)
Eq(Panel.AbsoluteSize, Point(168, 128), "safe parent")
Eq(Child.AbsoluteSize, Point(47, 63), "logical size")
Eq(Child.AbsolutePosition, Point(182, 121), "inset child")

-- @282
local Parent = Rect(Screen(), 40, 60, 0, 0)
Parent.Size = UDim2.fromScale(0.5, 0.5)
local Child = Button(Parent, 0)
Child.Position = UDim2.new(0.75, -6, 0.5, -2)
Child.Size = UDim2.new(0.5, -8, 0.25, 9)
Child.AnchorPoint = Point(0.25, 0.75)
Frame(2)
Eq(Child.AbsoluteSize, Point(192, 84), "resolved")
Eq(Child.AbsolutePosition, Point(286, 145), "anchored")

-- @283
local Panel = Rect(Screen(), 0, 0, 120, 300)
New("UIListLayout", Panel).Padding = UDim.new(0, 4)
local A, B, C = Button(Panel, 0), Button(Panel, 0), Button(Panel, 0)
C.LayoutOrder = -17
Frame(2)
Eq(C.AbsolutePosition.Y, 0, "negative order")
Eq(A.AbsolutePosition.Y, 64, "first tie")
A.Parent = nil
A.Parent = Panel
Frame(2)
Eq(B.AbsolutePosition.Y, 64, "new first tie")
Eq(A.AbsolutePosition.Y, 128, "reinserted")

-- @284
local Panel = Rect(Screen(), 11, 13, 120, 300)
New("UIListLayout", Panel)
local A, B, C = Button(Panel, 0), Button(Panel, 0), Button(Panel, 0)
Frame(2)
Eq(C.AbsolutePosition.Y, 133, "three slots")
B.Parent = A
B.Position = Offset(3, 5)
Frame(2)
Eq(B.AbsolutePosition, Point(14, 18), "nested offset")
Eq(C.AbsolutePosition.Y, 73, "slot closed")

-- @285
local Panel = Rect(Screen(), 60, 60, 50, 60)
local Child = Button(Panel, 20)
local Count = Observe(Child.Activated)
Panel.ClipsDescendants = true
Frame(2)
Action("Click 0 125 70")
Eq(Count(), 0, "clipped")
Panel.ClipsDescendants = false
Frame(2)
Action("Click 0 125 70")
Eq(Count(), 1, "exposed")

-- @286
local Icon = Rect(Screen(), 10, 10, 100, 100, "ImageButton")
Icon.Image = Strip
Icon.ScaleType = Enum.GuiImageScaleType.Fit
local Count = Observe(Icon.Activated)
Frame(2)
Eq(Icon.AbsoluteSize, Point(100, 100), "fit box")
-- The wide strip only fills y=47.5..72.5.
Action("Click 0 75 18")
Eq(Count(), 1, "top margin")

-- @287
SameList(Route(), {"C1", "C2", "T3", "B2", "B1"}, "nested")

-- @288
SameList(Route("C2"), {"C1", "C2"}, "capture consumption")

-- @289
SameList(Route("T3"), {"C1", "C2", "T3"}, "target consumption")

-- @290
local Panel = Rect(Screen(), 0, 0, 400, 200)
local Child = Button(Panel, 5, 5)
local Count = Observe(Child.PointerDown, function(Event)
	Child.Position = Offset(140, 90)
	Eq(Event.Target, Child, "target through mutation")
end)
local Bubble = 0
Observe(Panel.PointerDown, function(Event)
	if Event.Phase == Enum.GuiEventPhase.Bubble and Event.Target == Child then Bubble += 1 end
end)
Frame(2)
Action("Click 0 12 12")
Frame()
Eq(Child.AbsolutePosition, Point(140, 90), "post-dispatch position")
Eq(Bubble, 1, "bubble target")
Action("Click 0 12 12")
Eq(Count(), 1, "old position vacant")
Action("Click 0 155 105")
Eq(Count(), 2, "new position live")

-- @291
local A, B = Pair()
local Moves = {}
Observe(A.PointerDown, function(Event) A:CapturePointer(Event.PointerId) end)
Observe(A.PointerMoved, function(Event) table.insert(Moves, "A" .. Event.PointerId) end)
Observe(B.PointerMoved, function(Event) table.insert(Moves, "B" .. Event.PointerId) end)
Action("Down 8 12 10")
Action("Down 9 95 15")
Action("Move 8 110 15")
Action("Move 9 115 15")
Action("Up 8 110 15")
Action("Up 9 115 15")
SameList(Moves, {"A8", "B9"}, "independent contacts")

-- @292
local A, B = Pair()
local CountA, CountB = Observe(A.PointerMoved), Observe(B.PointerMoved)
Action("Down 4 30 20")
A:CapturePointer(4)
Action("Move 4 125 25")
Eq(CountA(), 1, "before release")
A:ReleasePointer(4)
Action("Move 4 118 25")
Action("Up 4 118 25")
Eq(CountA(), 1, "former capture")
Eq(CountB(), 1, "hit after release")

-- @293
local A, B = Pair()
local Text, Image, Lost = Observe(A.Activated), Observe(B.Activated), Observe(A.FocusLost)
A:CaptureFocus()
B:CaptureFocus()
Action("Key Space Press")
Eq(Lost(), 1, "transfer")
Eq(Text(), 0, "former focus")
Eq(Image(), 1, "keyboard image")

-- @294
local A = Pair()
local Count = Observe(A.Activated)
A:CaptureFocus()
A:ReleaseFocus()
Action("Key Return Press")
Eq(Count(), 0, "no focus")
A:CaptureFocus()
Action("Key Return Press")
Eq(Count(), 1, "return")

-- @295
local A = Button(Screen(), 0)
A.AnchorPoint = Point(1, 0.5)
A.Position = UDim2.new(1, -7, 0.5, 3)
Frame(2)
Eq(A.AbsolutePosition, Point(713, 273), "landscape")
Action("Resize")
Frame(2)
Eq(A.AbsolutePosition, Point(393, 333), "portrait")
Action("Resize")
Frame(2)
Eq(A.AbsolutePosition, Point(393, 333), "idempotent reflow")

-- @296
local A = Button(Screen(), 20, 30)
Frame(2)
Reject(function() A.AbsolutePosition = Point(1, 2) end)
Eq(A.Position.X.Scale, 0, "authored X scale")
Eq(A.Position.Y.Scale, 0, "authored Y scale")
Eq(A.Position.X.Offset, 20, "authored X")
Eq(A.Position.Y.Offset, 30, "authored Y")
Eq(A.AbsolutePosition, Point(20, 30), "resolved")

-- @297
local View = Rect(Screen(), 20, 10, 120, 100, "ViewportFrame")
local Outside, Inside = New("Camera", workspace), New("Camera", View)
Reject(function() View.CurrentCamera = Outside end)
Eq(View.CurrentCamera, nil, "foreign reference")
View.CurrentCamera = Inside
Eq(View.CurrentCamera, Inside, "descendant")

-- @298
local View = Rect(Screen(), 20, 10, 120, 100, "ViewportFrame")
View.RenderScale = 0.25
Reject(function() View.RenderScale = 0.249 end)
Eq(View.RenderScale, 0.25, "legal minimum retained")

-- @299
for _, Class in {"ImageButton", "TextButton"} do
	local A = New(Class)
	A.Archivable = true
	local B = A:Clone()
	Check(B ~= A and B.ClassName == Class, Class)
	Check(B.Interactable and B.Selectable, Class .. " defaults")
end

-- @300
local Map = Inputs()
local A, B = Bind(Map, Enum.KeyCode.A), Bind(Map, Enum.KeyCode.B)
Check(A ~= B, "distinct ids")
Check(Map:Unbind(A), "removed once")
Eq(Map:Unbind(A), false, "idempotent")
Action("Key A Down")
Eq(Map:IsDown("Use"), false, "retired")
Action("Key B Down")
Check(Map:IsDown("Use"), "remaining key")

-- @301
local Map = Inputs()
local Context = game:GetService("InputService"):AddContext("Other", {Priority=45})
local Authored = Context:AddAction("Use", {Type=Enum.InputActionType.Bool})
local Key = Authored:AddBinding(Enum.KeyCode.A)
Bind(Map, Enum.KeyCode.B)
Map:UnbindAction("Use")
Eq(Key.Parent, Authored, "definition")
Action("Key B Down")
Eq(Authored:IsDown(), false, "facade removed")
Action("Key A Down")
Check(Authored:IsDown(), "authored survives")

-- @302
local Map = Inputs()
Check(Map:BindPointerDelta("Pan", Point(-2, 5), 0, false) > 0, "pan id")
Action("Delta")
Eq(Map:GetVector("Pan"), Point(-18, 5), "scaled sum")
Frame()
Eq(Map:GetVector("Pan"), Point(0, 0), "reset")

-- @303
local Map, Physical = Inputs()
Bind(Map, Enum.KeyCode.A)
Action("Key A Down")
Check(Physical:IsKeyDown(Enum.KeyCode.A) and Map:IsDown("Use"), "held")
Action("FocusLost")
Eq(Physical:IsKeyDown(Enum.KeyCode.A), false, "physical reset")
Eq(Map:IsDown("Use"), false, "action reset")

-- @304
local Map = Inputs()
Bind(Map, Enum.KeyCode.A)
local Edges = {}
Observe(Map.ActionBegan, function(Name) table.insert(Edges, "+" .. Name) end)
Observe(Map.ActionEnded, function(Name) table.insert(Edges, "-" .. Name) end)
Action("Key A Repeat")
SameList(Edges, {"+Use", "-Use"}, "repeat suppression")

-- @305
local Map = Inputs()
local function Mouse(Kind)
	return Map:BindMouseButton("Select", Kind, 1, 0, false)
end
Check(Mouse(Enum.UserInputType.MouseButton1) > 0, "supported")
Reject(function() Mouse(Enum.UserInputType.MouseMovement) end)
local Begin = Observe(Map.ActionBegan, function(Name) Eq(Name, "Select", "mouse name") end)
Action("Mouse")
Eq(Begin(), 1, "surviving click")

-- @306
local Map = Inputs()
local Name = string.rep(utf8.char(0xe9), 32)
Eq(#Name, 64, "name bytes")
Bind(Map, Enum.KeyCode.A, Name)
Reject(function() Map:BindKey(Name .. "A", Enum.KeyCode.B, 1, 0, false) end)
Action("Key B Down")
Eq(Map:IsDown(Name), false, "no alias")
Action("Key A Down")
Check(Map:IsDown(Name), "exact length")

-- @307
local _, Physical = Inputs()
Action("Key A Down")
local Old = Physical:GetKeysPressed()
Eq(#Old, 1, "original")
Action("Key A Up")
Action("Key B Down")
local NewKeys = Physical:GetKeysPressed()
Eq(#Old, 1, "stable count")
Eq(Old[1].KeyCode, Enum.KeyCode.A, "snapshot")
Eq(#NewKeys, 1, "current count")
Eq(NewKeys[1].KeyCode, Enum.KeyCode.B, "current key")

-- @308
local Mixer, Music, Fx = Mix()
Mixer:SetMasterGain(0.375)
Mixer:SetCategoryGain(Music, 0.5)
Mixer:SetCategoryGain(Fx, 0.125)
Mixer:SetMasterMuted(true)
Check(Mixer:GetMasterMuted(), "master muted")
Eq(Mixer:GetCategoryGain(Fx), 0.125, "effects while muted")
Mixer:SetMasterMuted(false)
Eq(Mixer:GetCategoryGain(Music), 0.5, "music")
Eq(Mixer:GetCategoryGain(Fx), 0.125, "effects")
Eq(Mixer:GetMasterGain(), 0.375, "master")

-- @309
local Mixer, Music = Mix()
Mixer:SetMasterGain(0.75)
Mixer:SetCategoryGain(Music, 0.25)
Mixer:SetCategoryMuted(Music, true)
Reject(function() Mixer:SetCategoryGain(Music, 1.0001) end)
Check(Mixer:GetCategoryMuted(Music), "mute preserved")
Mixer:SetCategoryMuted(Music, false)
Eq(Mixer:GetCategoryGain(Music), 0.25, "old level")
Eq(Mixer:GetMasterGain(), 0.75, "unrelated master")

-- @310
local Pick, Root = Sequence(51612), Screen()
local Controls, Events = {}, {}
for Index = 1, 5 do
	local A = Button(Root, Index * 5, 30)
	A.ZIndex = Index
	Controls[Index] = {Object=A, X=Index * 5, Shown=true}
	Observe(A.Activated, function() table.insert(Events, Index) end)
end
local Hits = 0
for Step = 1, 64 do
	Progress(Step)
	local Item = Controls[Pick(#Controls)]
	if Pick(3) == 1 then
		Item.Shown = not Item.Shown
		Item.Object.Visible = Item.Shown
	else
		Item.X = Pick(120)
		Item.Object.Position = Offset(Item.X, 30)
	end
	Frame(2)
	local X, Top = Pick(220) + 0.5
	for Index, Zone in Controls do
		if Zone.Shown and X > Zone.X and X < Zone.X + 80 then Top = Index end
	end
	table.clear(Events)
	Action("Click 0 " .. X .. " 50")
	if Top then Hits += 1 end
	SameList(Events, Top and {Top} or {}, "topmost")
end
Check(Hits > 0 and Hits < 64, "hit and miss coverage")
Note("hits", Hits)
