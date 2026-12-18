-- Run once as an offline/server Script. BuildProject.py supplies the terrain cove.
-- In an empty place the two non-terrain modes remain available.
-- One buoyant hull carries light welded fittings. No script sets its pose after launch.
-- Click the water panel or use 1/2/3 for sea state, P for gauges and V for camera.
local World = game:GetService("Workspace")
local Lighting = game:GetService("Lighting")
local RunService = game:GetService("RunService")
local Actions = game:GetService("ActionMap")
local FollowHull = true -- Set to false for a free camera in the offline example.
local Moored = true -- Switch off to drift with the current across the finite bay.
World.Gravity = 10
World.FluidEnabled = true

local Harbor = Instance.new("Folder")
Harbor.Name = "WaterHarbor"
Harbor.Parent = World

local Sea = Instance.new("WaterBody")
Sea.Name = "OuterBay"
Sea.Width = 640
Sea.Length = 640
Sea.WaveAmplitude = 1.25
Sea.WaveLength = 88
Sea.WaveDirection = 20
Sea.ChopAmplitude = 0.2
Sea.ChopLength = 32
Sea.ChopDirection = -49
Sea.ChopPhase = 56
Sea.WaveSpread = 0.85
Sea.RippleStrength = 0.87
Sea.CurrentX = 0.25
-- Tuned for the mass of this hull and its welded fittings in these world units.
Sea.Density = 1.35
Sea.WaterColor = Color3.new(0.012, 0.21, 0.27)
Sea.Transparency = 0.09
Sea.FixedDepth = 4
Sea.TerrainDepthLimit = 9
Sea.ShallowColor = Color3.new(0.038, 0.50, 0.43)
Sea.ShallowDepth = 7.5
Sea.ShoreFoam = 0.82
Sea.WakeStrength = 0.9
Sea.Parent = Harbor

Lighting.ClockTime = 15.45
Lighting.AtmosphereEnabled = true
Lighting.AtmosphereMie = 0.45
Lighting.AtmosphereDensity = 0.83
Lighting.Ambient = Color3.new(0.38, 0.45, 0.53)
Lighting.Brightness = 1.55
Lighting.ShadowCascadeCount = 2
Lighting.ShadowDistance = 96
Lighting.ExposureCompensation = -0.23
Lighting.SunColor = Color3.new(1, 0.86, 0.62)
Lighting.EnvironmentColor = Color3.new(0.24, 0.52, 0.82)
Lighting.FogColor = Color3.new(0.39, 0.62, 0.78)
Lighting.FogStart = 40
Lighting.FogEnd = 270
Lighting.FogHorizonAngle = 4
Lighting.FogEnabled = true
Lighting.FogSkyEnabled = true

local function Box(Name, Frame, Size, Color, Fixed, Shape)
	local Piece = Instance.new("Part")
	Piece.Name = Name
	if Shape then Piece.Shape = Shape end
	Piece.Size = Size
	Piece.CFrame = Frame
	Piece.Color = Color
	Piece.Anchored = Fixed
	Piece.CanCollide = false
	Piece.CanTouch = false
	Piece.Parent = Harbor
	return Piece
end

local Ivory = Color3.new(0.96, 0.86, 0.65)
local Timber = Color3.new(0.36, 0.17, 0.065)
local Orange = Color3.new(0.97, 0.19, 0.045)
local Navy = Color3.new(0.025, 0.075, 0.13)
local Height, Status = World:GetWaterHeight(Vector3.new(0, 0, 0))
assert(Status == "Ready" and Height ~= nil)
local Origin = CFrame.new(0, Height - 0.17, 0)
local Hull = Box("Hull", Origin, Vector3.new(7, 1.6, 3.4), Navy, false)
Hull.FluidDrag = 2.5
Hull.BuoyancyEnabled = true
Hull.UseBuoyancyColumns = true
Hull.AngularDamping = 0.5

-- A submerged anchor and a compliant distance joint keep the demonstration
-- in the bay. The line acts at the hull center. It permits free pitch and roll.
if Moored then
	local Anchor = Box("MooringBlock", CFrame.new(-4, -2.5, 0), Vector3.new(0.4, 0.4, 0.4), Navy, true)
	Anchor.Transparency = 1
	local FixedEnd = Instance.new("Attachment")
	FixedEnd.Parent = Anchor
	local BoatEnd = Instance.new("Attachment")
	BoatEnd.Parent = Hull
	local Mooring = Instance.new("JointConstraint")
	Mooring.Name = "Mooring"
	Mooring.JointType = "Distance"
	Mooring.RestLength = 3.2
	Mooring.SpringFrequency = 0.075
	Mooring.SpringDamping = 0.55
	Mooring.LowerLimit = 0.01
	Mooring.UpperLimit = 12
	Mooring.EnableLimit = true
	Mooring.Parent = Hull
	Mooring.Attachment0 = FixedEnd
	Mooring.Attachment1 = BoatEnd
end

local function Fit(Name, Frame, Size, Color, Shape)
	local Piece = Box(Name, Origin * Frame, Size, Color, false, Shape)
	local Anchor = Instance.new("Attachment")
	Anchor.CFrame = Frame
	Anchor.Parent = Hull
	local Socket = Instance.new("Attachment")
	Socket.Parent = Piece
	local Weld = Instance.new("JointConstraint")
	Weld.JointType = "Weld"
	Weld.Parent = Piece
	Weld.Attachment0 = Anchor
	Weld.Attachment1 = Socket
	Weld.CollideConnected = false
end

Fit("Deck", CFrame.new(0, 0.82, 0), Vector3.new(6.9, 0.06, 3.3), Timber)
for _, Side in {-1, 1} do
	-- Two tapered bow panels share the box's forward edge. Their mass
	-- rides on the hull. Only the rectangular displacement proxy is buoyant.
	local Turn = CFrame.Angles(0, -math.pi / 2, 0) * CFrame.Angles(0, 0, Side * math.pi / 2)
	Fit("Bow", CFrame.new(-4.0, 0.56, -0.85 * Side) * Turn, Vector3.new(0.48, 1.7, 1.0), Navy, Enum.PartType.Wedge)
	Fit("BowDeck", CFrame.new(-4.0, 0.84, -0.85 * Side) * Turn, Vector3.new(0.08, 1.7, 1.0), Ivory, Enum.PartType.Wedge)
	Fit("Gunwale", CFrame.new(0, 0.94, Side * 1.65), Vector3.new(7, 0.23, 0.13), Ivory)
	Fit("Stripe", CFrame.new(0, 0.64, Side * 1.71), Vector3.new(7, 0.12, 0.05), Orange)
end
for _, X in {-2.5, 2.5} do
	Fit("Seat", CFrame.new(X, 1.04, 0), Vector3.new(0.56, 0.10, 3.1), Timber)
end
Fit("Mast", CFrame.new(-0.6, 4.0, 0), Vector3.new(0.14, 6.3, 0.14), Timber)
Fit("Boom", CFrame.new(1, 1.83, 0), Vector3.new(3.7, 0.12, 0.12), Timber)
Fit("Pennant", CFrame.new(-0.1, 6.92, 0), Vector3.new(1, 0.37, 0.055), Orange)
-- Split the triangular mainsail at the edges of its colored stripe.
local function Panel(Lower, Upper, Color)
	local Start = 3.52 * (1 - Lower)
	local Finish = 3.52 * (1 - Upper)
	local Middle = 1.96 + 4.66 * (Lower + Upper) * 0.5
	local Rise = 4.66 * (Upper - Lower)
	if Finish > 0 then
		Fit("Canvas", CFrame.new(-0.48 + Finish * 0.5, Middle, 0), Vector3.new(Finish, Rise, 0.055), Color)
	end
	Fit("Leech", CFrame.new(-0.48 + (Start + Finish) * 0.5, Middle, 0) * CFrame.Angles(0, math.pi / 2, 0),
		Vector3.new(0.055, Rise, Start - Finish), Color, Enum.PartType.Wedge)
end
Panel(0, 0.13, Ivory)
Panel(0.13, 0.29, Orange)
Panel(0.29, 1, Ivory)
Fit("Jib", CFrame.new(-2.24, 3.49, 0) * CFrame.Angles(0, -math.pi / 2, 0),
	Vector3.new(0.055, 4.2, 2.25), Ivory, Enum.PartType.Wedge)
local function Stay(X)
	local Run, Rise = -0.6 - X, 5.86
	local Middle = CFrame.new((X - 0.6) / 2, 3.81, 0)
	Fit("Stay", Middle * CFrame.Angles(0, 0, -math.atan(Run / Rise)),
		Vector3.new(0.038, math.sqrt(Run * Run + Rise * Rise), 0.038), Timber)
end
Stay(-3.64)
Stay(3.4)
Fit("Tiller", CFrame.new(3.1, 1.18, 0) * CFrame.Angles(0, 0, -0.13), Vector3.new(1.7, 0.1, 0.1), Timber)
Fit("Transom", CFrame.new(3.64, 0.38, 0), Vector3.new(0.28, 1.12, 3.4), Navy)
Fit("Rudder", CFrame.new(3.86, 0.02, 0), Vector3.new(0.25, 2.2, 0.11), Timber)

-- A stationary reference makes the swell easy to read.
for I = 1, 18 do
	local X, Z = -47 - 9 * math.sin(I * 3.1), -80 + I * 4
	local Y = 6 + 2 * math.sin(I * 0.7)
	Box("Breakwater", CFrame.new(X, -1.6, Z) * CFrame.Angles(0.2, I, 0.15),
		Vector3.new(8, Y, 7), Color3.new(0.13, 0.17, 0.21), true)
end
for I = 1, 5 do
	local Span = 3.8 - I * 0.35
	Box("Beacon", CFrame.new(-47, I * 1.85, -39), Vector3.new(Span, 1.85, Span),
		if I % 2 == 1 then Ivory else Orange, true)
end
Box("Gallery", CFrame.new(-47, 10.35, -39), Vector3.new(3.1, 0.4, 3.1), Navy, true)
Box("Lantern", CFrame.new(-47, 11.25, -39), Vector3.new(1.6, 1.4, 1.6), Ivory, true)
Box("Cap", CFrame.new(-47, 12.05, -39), Vector3.new(2.5, 0.25, 2.5), Orange, true)

-- One ordered read for four waterline probes. Native buoyancy already applies
-- the force, so use these for diagnostics, effects or a custom controller.
local function ReadWaterline()
	local Pose = Hull.CFrame
	local Positions = {
		Pose:PointToWorldSpace(Vector3.new(-3, 0.37, -2.22)),
		Pose:PointToWorldSpace(Vector3.new(-3, 0.37, 2.22)),
		Pose:PointToWorldSpace(Vector3.new(3, 0.37, -2.22)),
		Pose:PointToWorldSpace(Vector3.new(3, 0.37, 2.22)),
	}
	return World:SampleWaterBatch(Positions), Positions
end
local Probes = ReadWaterline()
assert(Probes.Status == "Ready")
for _, Probe in Probes.Samples do
	assert(Probe.Status == "Ready" and Probe.BodyId == Probes.Samples[1].BodyId)
end

-- Unlike the hull, the channel marker is anchored. Position its white band
-- at the exact sampled Y once the simulation has published the new pose.
local Column = Vector3.new(-8, 0, -3)
local Band = Box("Waterline", CFrame.new(), Vector3.new(0.7, 0.16, 0.7), Ivory, true)
local Can = Box("ChannelMarker", CFrame.new(), Vector3.new(0.55, 0.74, 0.55), Orange, true)
local Cap = Box("MarkerCap", CFrame.new(), Vector3.new(0.35, 0.13, 0.35), Navy, true)
local Gauges = {}
local LowView = false
local Ripples = true
local RippleAmount = Sea.RippleStrength
local BlendSeconds = 8
local Transition
local Presets = {
	{ Name = "Calm", Action = "HarborCalm", Key = Enum.KeyCode.One, Target = Vector3.new(0, 0, 0.08) },
	{ Name = "Harbor", Action = "HarborWaves", Key = Enum.KeyCode.Two, Target = Vector3.new(1.25, 0.2, 0.87) },
	{ Name = "Swell", Action = "HarborSwell", Key = Enum.KeyCode.Three, Target = Vector3.new(2.75, 0.44, 1) },
}
local Selected = Presets[2]
local SeaState = Selected.Target
local PendingDepth, LastDepthTime = nil, 0
local DepthLevel, FadeSeconds = 1, 2
local ShallowReach, ShoreStrength = Sea.ShallowDepth, Sea.ShoreFoam

local function Smooth(T)
	return T * T * (3 - 2 * T)
end

local Bindings = {
	Actions:BindKey("HarborProbes", Enum.KeyCode.P, 1, 220, true),
	Actions:BindKey("HarborView", Enum.KeyCode.V, 1, 220, true),
}

-- This offline sample owns a single screen. Both input paths call the same
-- actions. Only PostSimulation changes the wave amplitudes, even on a retarget.
local Screen = Instance.new("ScreenGui")
Screen.Name = "HarborControls"
Screen.DisplayOrder = 20
local Ink = Color3.fromRGB(8, 26, 39)
local Surface = Color3.fromRGB(31, 59, 76)
local Text = Color3.fromRGB(241, 250, 252)
local Muted = Color3.fromRGB(174, 202, 216)
local Accent = Color3.fromRGB(86, 224, 200)
local Panel = Instance.new("Frame")
Panel.Name = "WaterPanel"
Panel.AnchorPoint = Vector2.new(1, 0)
Panel.Position = UDim2.new(1, -12, 0, 12)
Panel.Size = UDim2.fromOffset(296, 383)
Panel.BackgroundColor3 = Ink
Panel.BackgroundTransparency = 0.04
Panel.Parent = Screen

local function Label(Name, Value, X, Y, Width, Size, Color)
	local Item = Instance.new("TextLabel")
	Item.Name = Name
	Item.Position = UDim2.fromOffset(X, Y)
	Item.Size = UDim2.fromOffset(Width, 24)
	Item.TextXAlignment = Enum.TextXAlignment.Left
	Item.TextSize = Size
	Item.TextColor3 = Color
	Item.Text = Value
	Item.Parent = Panel
	return Item
end

local function Button(Name, Value, X, Y, Width, Height, Activate)
	local Item = Instance.new("TextButton")
	Item.Name = Name
	Item.Position = UDim2.fromOffset(X, Y)
	Item.Size = UDim2.fromOffset(Width, Height)
	Item.TextSize = 15
	Item.TextColor3 = Text
	Item.Text = Value
	Item.BackgroundColor3 = Surface
	Item.Activated:Connect(Activate)
	Item.Parent = Panel
	return Item
end

local function Highlight(Item, On)
	Item.BackgroundColor3 = if On then Accent else Surface
	Item.TextColor3 = if On then Ink else Text
end

Label("Title", "Water", 14, 10, 85, 20, Text)
local Phase = Label("Phase", "", 99, 11, 113, 14, Accent)
local Track = Instance.new("Frame")
Track.Name = "Blend"
Track.BackgroundColor3 = Surface
Track.Position = UDim2.fromOffset(14, 91)
Track.Size = UDim2.fromOffset(268, 3)
Track.Parent = Panel
local Fill = Instance.new("Frame")
Fill.Name = "Progress"
Fill.BackgroundColor3 = Accent
Fill.Parent = Track
Label("HeightTitle", "Water height", 14, 100, 132, 14, Muted)
Label("FreeboardTitle", "Freeboard", 154, 100, 128, 14, Muted)
local HeightText = Label("SurfaceY", "--", 14, 124, 130, 21, Text)
local FreeboardText = Label("Freeboard", "--", 154, 124, 128, 21, Text)
local Choices = {}
local ProbeButton, ViewButton, RippleButton, Open, WakeButton, MapButton
local DepthChoices = {}
local Depths = {
	{ Name = "Unbounded", Mode = Enum.WaterDepthMode.Unbounded },
	{ Name = "Fixed", Mode = Enum.WaterDepthMode.Fixed },
	{ Name = "Terrain", Mode = Enum.WaterDepthMode.Terrain },
}
local Overhead = false
local NextPulse = 0
local Warning, WarningUntil = "", 0
local Readings = {}
for Index, Name in { "Bed Y", "Depth", "Keel gap" } do
	local X = 14 + 91 * (Index - 1)
	Label("DepthTitle" .. Index, Name, X, 251, 86, 14, Muted)
	Readings[Index] = Label("DepthValue" .. Index, "--", X, 273, 86, 18, Text)
end
local Detail = Label("DepthStatus", "", 14, 349, 270, 14, Muted)

local function Keel()
	local Pose = Hull.CFrame
	return World:SampleWaterBatch({
		Pose:PointToWorldSpace(Vector3.new(0, -0.8, 0)),
		Pose:PointToWorldSpace(Vector3.new(-3, -0.8, -1.5)),
		Pose:PointToWorldSpace(Vector3.new(-3, -0.8, 1.5)),
		Pose:PointToWorldSpace(Vector3.new(3, -0.8, -1.5)),
		Pose:PointToWorldSpace(Vector3.new(3, -0.8, 1.5)),
		Pose:PointToWorldSpace(Vector3.new(3.86, -1.08, 0)),
	})
end

local function ReadDepth(Time)
	local Samples = Keel().Samples
	local First = Samples[1]
	local Reason
	local Gap = math.huge
	for _, Point in Samples do
		if Point.Status ~= "Ready" then
			Reason = Point.Reason or Point.Status
			break
		end
		if Point.BedHeight then
			local Y = Point.SurfaceHeight - Point.SignedImmersion
			Gap = math.min(Gap, Y - Point.BedHeight)
		end
	end
	Readings[1].Text = if First.BedHeight then string.format("%+.2f", First.BedHeight) else "--"
	Readings[2].Text = if First.ColumnDepth then string.format("%.2f", First.ColumnDepth) else "--"
	Readings[3].Text = if not Reason and Gap < math.huge then string.format("%+.2f", Gap) else "--"
	Readings[3].TextColor3 = if Gap <= 0 then Color3.fromRGB(255, 156, 112) else Text
	Detail.Text = if Time < WarningUntil then Warning elseif Reason then Reason
		elseif PendingDepth then "Changing depth at still water"
		elseif First.BedStatus == "Unbounded" then "Open water. No bed or keel limit."
		elseif Gap <= 0 then "Keel at or below the bed"
		else "Minimum gap across 6 hull probes"
end
local NextReading = 0

local function Refresh(Time)
	if not Panel.Visible then return end
	local Fraction = if Transition then math.clamp((Time - Transition.Start) / BlendSeconds, 0, 1) else 1
	if PendingDepth or DepthLevel < 1 then
		Fraction = if PendingDepth then (1 - DepthLevel) * 0.5 else (1 + DepthLevel) * 0.5
		Phase.Text = if PendingDepth then "Easing down" else "Restoring"
	else
		Phase.Text = if Transition then string.format("Blending %.1f s", BlendSeconds * (1 - Fraction)) else "Steady"
	end
	Fill.Size = UDim2.fromScale(Fraction, 1)
	-- Measure at the center of the upper hull face, even when the boat heels.
	local Top = Hull.CFrame:PointToWorldSpace(Vector3.new(0, 0.8, 0))
	local SurfaceY, Result = World:GetWaterHeight(Top)
	if Result == "Ready" and SurfaceY ~= nil then
		HeightText.Text = string.format("%+.2f", SurfaceY)
		FreeboardText.Text = string.format("%+.2f", Top.Y - SurfaceY)
	else
		HeightText.Text = Result
		FreeboardText.Text = "--"
	end
	ReadDepth(Time)
	NextReading = Time + 0.1
end

local function ShowState(Time)
	for Index, Item in Choices do Highlight(Item, Presets[Index] == Selected) end
	Highlight(ProbeButton, #Gauges > 0)
	Highlight(ViewButton, LowView)
	Highlight(RippleButton, Ripples)
	for Index, Item in DepthChoices do Highlight(Item, (PendingDepth or Sea.DepthMode) == Depths[Index].Mode) end
	Highlight(WakeButton, Sea.WakeStrength > 0)
	Highlight(MapButton, Overhead)
	Open.Text = "Water  /  " .. Selected.Name
	Refresh(Time)
end

local function Active()
	return not Harbor.Destroyed and not Hull.Destroyed and not Sea.Destroyed and not Screen.Destroyed
		and Harbor.Parent and Hull.Parent and Sea.Parent and Screen.Parent
end

local function ClearGauges()
	for _, Gauge in Gauges do
		if not Gauge.Destroyed then Gauge:Destroy() end
	end
	table.clear(Gauges)
end

local function SetDepth(Mode)
	local Terrain = Mode == Enum.WaterDepthMode.Terrain
	Sea.Width = if Terrain then 64 else 640
	Sea.Length = Sea.Width
	Sea.WaveAttenuationDepth = if Terrain then 6 else 0
	Sea.DepthMode = Mode
end

local function TryDepth(Mode, Time)
	local Previous = Sea.DepthMode
	WarningUntil = 0
	SetDepth(Mode)
	-- A raw script in an empty place has no cove. Test the actual field
	-- and restore the last usable mode before the next physics step.
	local Invalid
	for _, Point in Keel().Samples do
		if Point.Status ~= "Ready" then Invalid = Point.Reason or Point.Status break end
	end
	local Marker = World:SampleWater(Column)
	if Marker.Status ~= "Ready" then Invalid = Marker.Reason or Marker.Status end
	if Invalid then
		SetDepth(Previous)
		Warning = if Invalid == "MissingBed" then "Terrain needs a continuous floor" else "Depth unavailable / " .. Invalid
		WarningUntil = Time + 4
		return false
	end
	return true
end

local function SelectDepth(Mode)
	if not Active() or Mode == PendingDepth then return end
	local Previous = Sea.DepthMode
	local Time = World:SampleWater(Column).SimulationTime
	if TryDepth(Mode, Time) then
		PendingDepth = nil
		-- Fixed depth changes the dispersion of every wave. At the same
		-- world time its crest could replace a trough. Keep the old bed
		-- until wave amplitudes reach zero, then verify the new bed again.
		local Fixed = Enum.WaterDepthMode.Fixed
		if Mode ~= Previous and (Previous == Fixed or Mode == Fixed)
			and (Sea.WaveAmplitude > 0 or Sea.ChopAmplitude > 0) then
			SetDepth(Previous)
			PendingDepth = Mode
		end
		LastDepthTime = Time
	end
	ShowState(Time)
end

local function Act(Action)
	if not Active() then return end
	local Time = World:SampleWater(Column).SimulationTime
	for _, Preset in Presets do
		if Action == Preset.Action then
			if Selected == Preset then return end
			Selected = Preset
			Transition = {
				Start = Time,
				From = SeaState,
				To = Preset.Target,
			}
			ShowState(Time)
			return
		end
	end
	if Action == "HarborRipples" then
		Ripples = not Ripples
		Sea.RippleStrength = if Ripples then RippleAmount else 0
	elseif Action == "HarborView" then
		Overhead = false
		LowView = not LowView
	elseif Action == "HarborMap" then
		LowView = false
		Overhead = not Overhead
	elseif Action == "HarborWakes" then
		Sea.WakeStrength = if Sea.WakeStrength == 0 then 0.9 else 0
	elseif Action == "HarborNudge" then
		if Time < NextPulse then return end
		NextPulse = Time + 2
		local X = Hull.CFrame.Position.X
		Hull:ApplyImpulse(Vector3.new(if X > -3 then -7 else 7, 0, 0) * Hull:GetMass())
	elseif Action == "HarborProbes" then
		if #Gauges > 0 then
			ClearGauges()
		else
			for I = 1, 4 do
				Gauges[I] = Box("Probe" .. I, CFrame.new(), Vector3.new(0.41, 0.13, 0.41),
					Color3.new(1, 0.85, 0.03), true)
				Gauges[I].Transparency = 1
			end
		end
	else
		return
	end
	ShowState(Time)
end

for Index, Preset in Presets do
	table.insert(Bindings, Actions:BindKey(Preset.Action, Preset.Key, 1, 220, true))
	Choices[Index] = Button(Preset.Action, Preset.Name, 14 + 91 * (Index - 1), 46, 86, 37, function()
		Act(Preset.Action)
	end)
end
ProbeButton = Button("HarborProbes", "Gauges", 14, 162, 86, 36, function() Act("HarborProbes") end)
ViewButton = Button("HarborView", "Low view", 105, 162, 86, 36, function() Act("HarborView") end)
RippleButton = Button("HarborRipples", "Ripples", 196, 162, 86, 36, function() Act("HarborRipples") end)
for Index, Depth in Depths do
	DepthChoices[Index] = Button("Depth" .. Depth.Name, Depth.Name, 14 + 91 * (Index - 1), 210, 86, 36, function()
		SelectDepth(Depth.Mode)
	end)
end
WakeButton = Button("HarborWakes", "Wakes", 14, 306, 86, 36, function() Act("HarborWakes") end)
Button("HarborNudge", "Nudge", 105, 306, 86, 36, function() Act("HarborNudge") end)
MapButton = Button("HarborMap", "Above", 196, 306, 86, 36, function() Act("HarborMap") end)
Button("HidePanel", "Hide", 217, 8, 65, 30, function()
	Panel.Visible = false
	Open.Visible = true
end)
Open = Button("OpenPanel", "", 0, 0, 154, 36, function()
	if not Active() then return end
	Open.Visible = false
	Panel.Visible = true
	ShowState(World:SampleWater(Column).SimulationTime)
end)
Open.Visible = false
Open.AnchorPoint = Vector2.new(1, 0)
Open.Position = Panel.Position
Open.Parent = Screen
ShowState(World:SampleWater(Column).SimulationTime)
Screen.Parent = game
local Input = Actions.ActionBegan:Connect(Act)

local function UpdateView()
	local Marker = World:SampleWater(Column)
	local Time = Marker.SimulationTime
	local Level, Coverage = Marker.SurfaceHeight, Marker.Status
	if Transition or PendingDepth or DepthLevel < 1 then
		if Transition then
			local T = math.clamp((Time - Transition.Start) / BlendSeconds, 0, 1)
			local Blend = Smooth(T)
			SeaState = Transition.From * (1 - Blend) + Transition.To * Blend
			RippleAmount = SeaState.Z
			Sea.RippleStrength = if Ripples then RippleAmount else 0
			if T == 1 then
				Transition = nil
				NextReading = 0
			end
		end
		-- Depth and weather use separate envelopes. A new button press
		-- reverses the depth fade from its live value, even mid-preset.
		local Gain = 1
		if PendingDepth or DepthLevel < 1 then
			local Delta = (Time - LastDepthTime) / FadeSeconds
			LastDepthTime = Time
			DepthLevel = math.clamp(DepthLevel + (if PendingDepth then -Delta else Delta), 0, 1)
			Gain = Smooth(DepthLevel)
			-- Both beds use the same deep tint and transmission at the handoff.
			-- A weather change alone never fades the shallow-water material.
			Sea.ShallowDepth = ShallowReach * Gain
			Sea.ShoreFoam = ShoreStrength * Gain
		end
		Sea.WaveAmplitude = SeaState.X * Gain
		Sea.ChopAmplitude = SeaState.Y * Gain
		if PendingDepth and DepthLevel == 0 then
			TryDepth(PendingDepth, Time)
			PendingDepth = nil
			ShowState(Time)
		end
		-- The clock has not advanced, but the authored surface just changed.
		Level, Coverage = World:GetWaterHeight(Column)
	end
	if Time >= NextReading then Refresh(Time) end
	if #Gauges > 0 then
		local Batch, Positions = ReadWaterline()
		for Index, Sample in Batch.Samples do
			local Gauge = Gauges[Index]
			if Gauge.Destroyed then continue end
			local Position = Positions[Index]
			if Sample.Status == "Ready" then
				Gauge.CFrame = CFrame.new(Position.X, Sample.SurfaceHeight, Position.Z)
				Gauge.Transparency = 0
			else
				Gauge.Transparency = 1
			end
		end
	end
	if Coverage == "Ready" and Level ~= nil then
		Band.CFrame = CFrame.new(Column.X, Level, Column.Z)
		Can.CFrame = CFrame.new(Column.X, Level + 0.45, Column.Z)
		Cap.CFrame = CFrame.new(Column.X, Level + 0.885, Column.Z)
	end
	local Camera = World.CurrentCamera
	if Camera and FollowHull then
		local Position = Hull.CFrame.Position
		local Aim = Vector3.new(Position.X - 0.36, 2.3 + 0.33 * Position.Y, Position.Z)
		local Shift = if Panel.Visible then 1 else 0
		Camera.CameraType = Enum.CameraType.Scriptable
		if Overhead then
			Camera.FieldOfView = 48
			local X = -1 + Shift * 5
			Camera.CFrame = CFrame.new(Vector3.new(X, 28, 8), Vector3.new(X, 0, -5))
		elseif LowView then
			local Offset = Vector3.new(1.9, 0, 1.6) * Shift
			Aim += Offset
			local Eye = Position + Offset + Vector3.new(-8, 0, 9)
			local Waterline = World:GetWaterHeight(Eye)
			local EyeY = math.max(Aim.Y, (Waterline or 0) + 1.1)
			Camera.FieldOfView = 51
			Camera.CFrame = CFrame.new(Vector3.new(Eye.X, EyeY, Eye.Z), Aim)
		else
			Aim += Vector3.new(2.1, 0, -1.05) * Shift
			Camera.FieldOfView = 43
			Camera.CFrame = CFrame.new(Aim + Vector3.new(7, 3.2, 14), Aim)
		end
	end
end
UpdateView()
local Connection
local function Stop()
	if not Connection then return end
	Connection:Disconnect()
	Connection = nil
	Input:Disconnect()
	if not Screen.Destroyed then Screen:Destroy() end
	for _, Binding in Bindings do Actions:Unbind(Binding) end
	ClearGauges()
end
Connection = RunService.PostSimulation:Connect(function()
	if not Active() then
		Stop()
		return
	end
	UpdateView()
end)
if script then script.Destroying:Connect(Stop) end
