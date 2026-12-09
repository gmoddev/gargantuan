-- Native creator fixture: warm sun, cool ambient, atmospheric depth and grounding.
-- Run with the Foundation 6 candidate. Imported PBR/emission/cloth are covered by
-- the native workload and isolated Landscape01 comparison, not invented here.
local Workspace = game:GetService("Workspace")
local Lighting = game:GetService("Lighting")
Lighting.ClockTime = 16
Lighting.SunColor = Color3.new(1, 0.83, 0.64)
Lighting.Ambient = Color3.new(0.08, 0.12, 0.2)
Lighting.Brightness = 2
Lighting.AtmosphereEnabled = true
Lighting.AtmosphereDensity = 1
Lighting.HeightFogDensity = 0.004
Lighting.HeightFogFalloff = 0.08
Lighting.HeightFogBase = 0
Lighting.AmbientOcclusionEnabled = true
Lighting.AmbientOcclusionRadius = 1.5
Lighting.AmbientOcclusionStrength = 0.7
Lighting.ContactShadowsEnabled = true
Lighting.ContactShadowDistance = 0.5
Lighting.BloomEnabled = true
Lighting.BloomIntensity = 0.12
Lighting.ColorSaturation = 1.05
Lighting.ColorContrast = 1.02
Lighting.ShadowCascadeCount = 4
Lighting.ShadowDistance = 250

local function Block(Name, Position, Size, Color)
	local Part = Instance.new("Part")
	Part.Name = Name
	Part.Anchored = true
	Part.Position = Position
	Part.Size = Size
	Part.Color = Color
	Part.Parent = Workspace
	return Part
end

Block("Ground", Vector3.new(0, -1, -15), Vector3.new(80, 1, 80), Color3.new(0.32, 0.4, 0.3))
for Index = 1, 8 do
	Block("Pillar" .. Index, Vector3.new(Index * 3 - 13, 2, -12), Vector3.new(2, 5, 2), Color3.new(0.65, 0.56, 0.43))
end
for Index = 1, 6 do
	Block("DistantMass" .. Index, Vector3.new(Index * 32 - 110, 10, -Index * 65), Vector3.new(25, 24, 28), Color3.new(0.36, 0.42, 0.5))
end
local Camera = Workspace.CurrentCamera
if Camera then Camera.CFrame = CFrame.new(Vector3.new(16, 9, 18), Vector3.new(0, 2, -20)) end
