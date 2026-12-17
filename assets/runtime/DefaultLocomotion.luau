local function ReadSpeed(Character, Name, Default)
	local Speed = Character:GetAttribute(Name)
	if type(Speed) == "number" and Speed >= 0 and Speed <= 100 then
		return Speed
	end
	return Default
end

return function(LocalPlayer, ActionMap, Workspace, RunService)
	local JumpRequested = false
	local WalkableFloorY = 0.55
	local StepHeight = 1.25
	local GroundProbeDistance = 0.2
	local MaximumTranslation = 16 -- Character::MaximumMotionTranslation

	local ActionConnection = ActionMap.ActionBegan:Connect(function(ActionName)
		if ActionName == "Jump" then
			JumpRequested = true
		end
	end)

	local SimulationConnection = RunService.PreSimulation:Connect(function(DeltaTime)
		local Character = LocalPlayer.Character
		local Possession = LocalPlayer.PossessedEntity
		if Character == nil or not Character:IsA("KinematicCharacter") or DeltaTime <= 0
			or (Possession and Possession ~= Character) then
			JumpRequested = false
			return
		end
		DeltaTime = math.min(DeltaTime, 0.1)

		local Camera = Workspace.CurrentCamera
		local Forward = Camera.CFrame.LookVector
		Forward = Vector3.new(Forward.X, 0, Forward.Z)
		if Forward.Magnitude == 0 then
			Forward = Vector3.new(0, 0, -1)
		else
			Forward = Forward.Unit
		end
		local Right = Camera.CFrame.RightVector
		Right = Vector3.new(Right.X, 0, Right.Z)
		if Right.Magnitude == 0 then
			Right = Vector3.xAxis
		else
			Right = Right.Unit
		end

		local ForwardValue = (if ActionMap:IsDown("MoveForward") then 1 else 0)
			- (if ActionMap:IsDown("MoveBackward") then 1 else 0)
		local RightValue = (if ActionMap:IsDown("MoveRight") then 1 else 0)
			- (if ActionMap:IsDown("MoveLeft") then 1 else 0)
		local Direction = Forward * ForwardValue + Right * RightValue
		if Direction.Magnitude > 1 then
			Direction = Direction.Unit
		end

		local WasGrounded = Character.Grounded
		local Velocity = Character.Velocity
		local Speed = if ActionMap:IsDown("Run") then ReadSpeed(Character, "RunSpeed", 24)
			else ReadSpeed(Character, "WalkSpeed", 16)
		local GravityStep = Vector3.new(0, -Workspace.Gravity * DeltaTime, 0)
		local FloorNormal = Character.FloorNormal
		if WasGrounded and not JumpRequested and Direction.Magnitude == 0 and Velocity.Y <= 0.001
			and FloorNormal.Y >= WalkableFloorY and FloorNormal.Magnitude > 0 then
			-- Static support supplies friction on a walkable floor. Applying world
			-- down each idle tick makes the neutral mover project gravity into
			-- downhill travel. Keep its normal contact load, not that tangent.
			-- The actual move still detects lost/steep support; airborne gravity,
			-- positive jump velocity and intentional travel keep their old policy.
			local Normal = FloorNormal.Unit
			GravityStep = Normal * GravityStep:Dot(Normal)
		end
		Velocity = Vector3.new(Direction.X * Speed, Velocity.Y, Direction.Z * Speed) + GravityStep
		if JumpRequested and Character.Grounded then
			Velocity = Vector3.new(Velocity.X, ReadSpeed(Character, "JumpSpeed", 50), Velocity.Z)
			Character.Grounded = false
			WasGrounded = false
		end
		JumpRequested = false

		local Translation = Velocity * DeltaTime
		local MotionWorld = Character:GetMotionWorld()
		if MotionWorld then
			if MotionWorld.Terrain:GetSourceInfo().SourceAvailable then
				-- Keep a fast fall's next sweep inside native actor demand. Retain
				-- physical velocity while advancing through bounded covered steps.
				local Limit = math.min(8, (MotionWorld.Terrain:GetGridInfo().SampleSpacing or 1) * 2)
				if Translation.Magnitude > Limit then Translation = Translation.Unit * Limit end
			elseif Translation.Magnitude > MaximumTranslation then
				-- An unsupported character keeps accelerating even in a UI-only world.
				-- Reserve lateral travel first. Leave room for float rounding at admission.
				local Limit = MaximumTranslation - 0.001
				local Horizontal = Vector3.new(Translation.X, 0, Translation.Z)
				if Horizontal.Magnitude >= Limit then
					Translation = Horizontal.Unit * Limit
				else
					local Vertical = math.sqrt(Limit * Limit - Horizontal:Dot(Horizontal))
					Translation = Vector3.new(Translation.X, math.sign(Translation.Y) * Vertical, Translation.Z)
				end
			end
			local Position = Character.Position
			local Extents = Vector3.new(Character.CapsuleRadius, Character.CapsuleHeight * .5 + StepHeight, Character.CapsuleRadius)
			local End = Position + Translation
			if not MotionWorld.Terrain:IsAreaReady(Position:Min(End) - Extents, Position:Max(End) + Extents) then
				return -- Expected residency backpressure; native Move remains fail closed.
			end
		end
		local Motion = Character:Move(Translation, Velocity)

		-- Preview-only capsule queries keep step selection in Luau. Accepted
		-- segments still commit through Character:Move, so Character remains the
		-- sole transform owner and the native primitive remains game-neutral.
		local DesiredHorizontal = Vector3.new(Translation.X, 0, Translation.Z)
		local AppliedHorizontal = Vector3.new(Motion.AppliedTranslation.X, 0, Motion.AppliedTranslation.Z)
		local StepWorld = WasGrounded
			and DesiredHorizontal.Magnitude > 0
			and Motion.Collided
			and AppliedHorizontal.Magnitude + 0.01 < DesiredHorizontal.Magnitude
			and Character:GetMotionWorld()
		if StepWorld then
			local StepOrigin = Character.Position
			local StepUp = StepWorld:MoveKinematicCapsule(
				StepOrigin,
				Character.CapsuleRadius,
				Character.CapsuleHeight,
				Vector3.new(0, StepHeight, 0),
				Velocity
			)
			if StepUp.AppliedTranslation.Y >= StepHeight * 0.8 then
				-- The first Move has already spent part of this tick's budget.
				-- A fixed forward inset turns recurring slope contacts into acceleration.
				local StepTranslation = DesiredHorizontal - AppliedHorizontal
				local AcceptedStep = false
				local StepForward = StepWorld:MoveKinematicCapsule(
					StepUp.Position,
					Character.CapsuleRadius,
					Character.CapsuleHeight,
					StepTranslation,
					Velocity
				)
				local StepDown = StepWorld:MoveKinematicCapsule(
					StepForward.Position,
					Character.CapsuleRadius,
					Character.CapsuleHeight,
					Vector3.new(0, -StepHeight - GroundProbeDistance, 0),
					StepForward.Velocity
				)
				local SteppedHorizontal = Vector3.new(
					StepDown.Position.X - StepOrigin.X,
					0,
					StepDown.Position.Z - StepOrigin.Z
				)
				local TotalHorizontal = AppliedHorizontal + SteppedHorizontal
				if StepDown.HasFloor
					and StepDown.FloorNormal.Y >= WalkableFloorY
					and StepDown.Position.Y > StepOrigin.Y + 0.001
					and TotalHorizontal.Magnitude <= DesiredHorizontal.Magnitude + 0.001
					and TotalHorizontal:Dot(DesiredHorizontal) > AppliedHorizontal:Dot(DesiredHorizontal)
				then
					Character:Move(StepUp.AppliedTranslation, Velocity)
					Character:Move(StepForward.AppliedTranslation, StepForward.Velocity)
					Motion = Character:Move(StepDown.AppliedTranslation, StepDown.Velocity)
					AcceptedStep = true
				end
				-- A short downward mover can slide entirely back off a rounded ledge.
				-- Search for support only after that path fails against an unwalkable
				-- blocking face. Walkable slope contacts keep the original path.
				if not AcceptedStep and Motion.ContactNormal.Y < WalkableFloorY
					and Motion.ContactNormal:Dot(DesiredHorizontal) < 0 then
					local SearchTranslation = DesiredHorizontal.Unit
						* math.max(StepTranslation.Magnitude, Character.CapsuleRadius)
					local SupportForward = StepWorld:MoveKinematicCapsule(
						StepUp.Position, Character.CapsuleRadius, Character.CapsuleHeight, SearchTranslation, Velocity)
					local SupportDown = StepWorld:MoveKinematicCapsule(
						SupportForward.Position, Character.CapsuleRadius, Character.CapsuleHeight,
						Vector3.new(0, -StepHeight - GroundProbeDistance, 0), SupportForward.Velocity)
					local Rise = SupportDown.Position.Y - StepOrigin.Y
					if SupportDown.HasFloor and SupportDown.FloorNormal.Y >= WalkableFloorY
						and Rise > 0.001 and Rise <= StepUp.AppliedTranslation.Y + 0.001 then
						local Lift = Vector3.new(0, Rise, 0)
						local LiftPreview = StepWorld:MoveKinematicCapsule(
							StepOrigin, Character.CapsuleRadius, Character.CapsuleHeight, Lift, Velocity)
						if math.abs(LiftPreview.AppliedTranslation.Y - Rise) <= 0.001 then
							local BudgetedForward = StepWorld:MoveKinematicCapsule(
								LiftPreview.Position, Character.CapsuleRadius, Character.CapsuleHeight, StepTranslation, Velocity)
							local BudgetHorizontal = AppliedHorizontal + Vector3.new(
								LiftPreview.AppliedTranslation.X + BudgetedForward.AppliedTranslation.X, 0,
								LiftPreview.AppliedTranslation.Z + BudgetedForward.AppliedTranslation.Z)
							if BudgetHorizontal.Magnitude <= DesiredHorizontal.Magnitude + 0.001
								and BudgetHorizontal:Dot(DesiredHorizontal) > AppliedHorizontal:Dot(DesiredHorizontal) then
								-- The radius-sized support search is never committed as travel.
								-- Actual movement supplies its own floor facts, including any
								-- brief unsupported interval before the center reaches the ledge.
								Character:Move(LiftPreview.AppliedTranslation, LiftPreview.Velocity)
								Motion = Character:Move(BudgetedForward.AppliedTranslation, BudgetedForward.Velocity)
							end
						end
					end
				end
			end
		end

		Character.Velocity = Motion.Velocity
		Character.FloorNormal = Motion.FloorNormal
		-- Floor solves can return tiny positive roundoff on a horizontal surface.
		Character.Grounded = Motion.HasFloor and Motion.FloorNormal.Y >= WalkableFloorY and Character.Velocity.Y <= 0.001
		if Character.Grounded and Character.Velocity.Y < 0 then
			Character.Velocity = Vector3.new(Character.Velocity.X, 0, Character.Velocity.Z)
		end
	end)

	return function()
		SimulationConnection:Disconnect()
		ActionConnection:Disconnect()
	end
end
