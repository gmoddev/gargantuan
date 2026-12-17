-- Server Script. Each committed property uses normal physics and replication.
local TweenService = game:GetService("TweenService")
local Door = Instance.new("Part")
Door.Name = "TweenDoor"
Door.Anchored = true
Door.Size = Vector3.new(4, 6, 1)
Door.CFrame = CFrame.new(0, 3, 0)
Door.Parent = workspace

local Motion = TweenService:Create(Door, TweenInfo.new(1.5, Enum.EasingStyle.Sine,
	Enum.EasingDirection.InOut, 2, true, 0.5), {
	CFrame = Door.CFrame * CFrame.new(0, 6, 0) * CFrame.Angles(0, math.pi / 2, 0),
	Color = Color3.fromRGB(40, 180, 100),
	Transparency = 0.35,
})
Motion.Completed:Once(function(State)
	print("[Tween:Door] Playback ended", State)
	Motion:Destroy()
end)
Motion:Play()

-- Call Motion:Pause(), Motion:Play() to resume, or Motion:Cancel() from your
-- gameplay policy. Cancel keeps the current pose and reports Cancelled once.
