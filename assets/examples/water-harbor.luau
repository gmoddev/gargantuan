-- Run once as an offline/server Script in an empty place.
-- One buoyant hull carries light welded fittings. No script sets its pose after launch.
-- Top row 1/2/3 selects calm, harbor or swell. P shows four height probes. V changes view.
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
local Transition
local Bindings = {
	Actions:BindKey("HarborCalm", Enum.KeyCode.One, 1, 220, true),
	Actions:BindKey("HarborWaves", Enum.KeyCode.Two, 1, 220, true),
	Actions:BindKey("HarborSwell", Enum.KeyCode.Three, 1, 220, true),
	Actions:BindKey("HarborProbes", Enum.KeyCode.P, 1, 220, true),
	Actions:BindKey("HarborView", Enum.KeyCode.V, 1, 220, true),
}

local function SelectSea(Amplitude, Chop, Ripples)
	-- Leave current, wavelength and phase alone so existing crests keep travelling.
	Transition = {
		Start = World:SampleWater(Column).SimulationTime,
		From = Vector3.new(Sea.WaveAmplitude, Sea.ChopAmplitude, Sea.RippleStrength),
		To = Vector3.new(Amplitude, Chop, Ripples),
	}
end

local Input = Actions.ActionBegan:Connect(function(Action)
	if Action == "HarborCalm" then
		SelectSea(0, 0, 0.08)
	elseif Action == "HarborWaves" then
		SelectSea(1.25, 0.2, 0.87)
	elseif Action == "HarborSwell" then
		SelectSea(2.75, 0.44, 1)
	elseif Action == "HarborView" then
		LowView = not LowView
	elseif Action == "HarborProbes" then
		if #Gauges > 0 then
			for _, Gauge in Gauges do Gauge:Destroy() end
			table.clear(Gauges)
		else
			for I = 1, 4 do
				Gauges[I] = Box("Probe" .. I, CFrame.new(), Vector3.new(0.41, 0.13, 0.41),
					Color3.new(1, 0.85, 0.03), true)
			end
		end
	end
end)

local function UpdateView()
	if Transition then
		local T = math.clamp((World:SampleWater(Column).SimulationTime - Transition.Start) / 8, 0, 1)
		local Blend = T * T * (3 - 2 * T)
		local State = Transition.From * (1 - Blend) + Transition.To * Blend
		Sea.WaveAmplitude = State.X
		Sea.ChopAmplitude = State.Y
		Sea.RippleStrength = State.Z
		if T == 1 then Transition = nil end
	end
	if #Gauges > 0 then
		local Batch, Positions = ReadWaterline()
		for Index, Sample in Batch.Samples do
			local Gauge = Gauges[Index]
			local Position = Positions[Index]
			if Sample.Status == "Ready" then
				Gauge.CFrame = CFrame.new(Position.X, Sample.SurfaceHeight, Position.Z)
				Gauge.Transparency = 0
			else
				Gauge.Transparency = 1
			end
		end
	end
	local Level, Coverage = World:GetWaterHeight(Column)
	if Coverage == "Ready" and Level ~= nil then
		Band.CFrame = CFrame.new(Column.X, Level, Column.Z)
		Can.CFrame = CFrame.new(Column.X, Level + 0.45, Column.Z)
		Cap.CFrame = CFrame.new(Column.X, Level + 0.885, Column.Z)
	end
	local Camera = World.CurrentCamera
	if Camera and FollowHull then
		local Position = Hull.CFrame.Position
		local Aim = Vector3.new(Position.X - 0.36, 2.3 + 0.33 * Position.Y, Position.Z)
		Camera.CameraType = Enum.CameraType.Scriptable
		if LowView then
			local Eye = Position + Vector3.new(-8, 0, 9)
			local Waterline = World:GetWaterHeight(Eye)
			local EyeY = math.max(Aim.Y, (Waterline or 0) + 1.1)
			Camera.FieldOfView = 51
			Camera.CFrame = CFrame.new(Vector3.new(Eye.X, EyeY, Eye.Z), Aim)
		else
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
	for _, Binding in Bindings do Actions:Unbind(Binding) end
	for _, Gauge in Gauges do
		if Gauge.Parent then Gauge:Destroy() end
	end
end
Connection = RunService.PostSimulation:Connect(function()
	if not Harbor.Parent or not Hull.Parent or not Sea.Parent then
		Stop()
		return
	end
	UpdateView()
end)
if script then script.Destroying:Connect(Stop) end
