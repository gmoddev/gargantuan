-- SPDX-License-Identifier: MPL-2.0
local Offset, Point = UDim2.fromOffset, Vector2.new
local function Screen()
	return New("ScreenGui", game)
end

local function Rect(Parent, X, Y, W, H, Class)
	local Control = New(Class or "Frame", Parent)
	Control.Position = Offset(X, Y)
	Control.Size = Offset(W, H)
	return Control
end

local function Button(Parent, X, Y, Class)
	return Rect(Parent, X, Y or 0, 80, 60, Class or "TextButton")
end

local function Pair()
	local Root = Screen()
	local A, B = Button(Root, 0), Button(Root, 90, 0, "ImageButton")
	Frame(2)
	return A, B
end

local function Route(StopAt)
	local Root = Screen()
	local Outer = Rect(Root, 40, 60, 200, 140, "TextButton")
	local Mid = Button(Outer, 10, 10)
	local Inner = Rect(Mid, 5, 5, 40, 40, "ImageButton")
	local Events = {}
	for Index, Object in {Outer, Mid, Inner} do
		Observe(Object.PointerDown, function(Event)
			Eq(Event.Target, Inner, "original target")
			Eq(Event.CurrentTarget, Object, "current receiver")
			Eq(Event.PointerId, 3, "touch")
			local Phase = Event.Phase
			local Tag = if Phase == Enum.GuiEventPhase.Capture then "C"
				elseif Phase == Enum.GuiEventPhase.Target then "T"
				elseif Phase == Enum.GuiEventPhase.Bubble then "B" else "?"
			table.insert(Events, Tag .. Index)
			if Tag .. Index == StopAt then
				Event:Consume()
				Check(Event.Handled, "consumed")
			end
		end)
	end
	Frame(2)
	Action("Click 3 60 84")
	return Events
end

local function Inputs()
	return game:GetService("ActionMap"), game:GetService("UserInputService")
end

local function Bind(Map, Code, Name)
	local Id = Map:BindKey(Name or "Use", Code, 1, 0, false)
	Check(Id > 0, "positive binding")
	return Id
end

local function Mix()
	return game:GetService("AudioMixService"), Enum.SoundMixCategory.Music, Enum.SoundMixCategory.Effects
end
