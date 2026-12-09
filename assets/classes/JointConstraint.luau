const c, t = require("@tools/classes").unpack()

return c({
	name = "JointConstraint",
	extends = "Constraint",
	description = "Connects two attachment frames as a weld, ball socket, hinge, slider, or distance joint.",
	since = "0.1.0",
	properties = {
		JointType = { description = "Weld, BallSocket, Hinge, Slider, or Distance.", type = t.String, unmodified = '"BallSocket"', overrideRead = "GetJointType", overrideWrite = "SetJointType", serializable = true, replicated = true, category = "Constraint" },
		CollideConnected = { description = "Whether attached parts may collide.", type = t.Bool, unmodified = "false", serializable = true, replicated = true, category = "Constraint" },
		EnableLimit = { description = "Enable hinge angle, slider translation, or distance limits.", type = t.Bool, unmodified = "false", serializable = true, replicated = true, category = "Constraint" },
		LowerLimit = { description = "Lower limit in radians for a hinge, or world units for a slider or distance joint.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint" },
		UpperLimit = { description = "Upper limit in radians for a hinge, or world units for a slider or distance joint.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint" },
		EnableMotor = { description = "Enable the hinge or slider motor.", type = t.Bool, unmodified = "false", serializable = true, replicated = true, category = "Constraint" },
		MotorSpeed = { description = "Hinge motor radians per second or slider motor world units per second.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint" },
		MaximumMotorForce = { description = "Maximum hinge torque or slider force.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0 } },
		RestLength = { description = "Unstretched distance between attachment points.", type = t.Float, unmodified = "1.0f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0.001 } },
		SpringFrequency = { description = "Distance spring or enabled hinge/slider servo frequency in hertz; zero means a rigid distance joint.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0, maximum = 15 } },
		SpringDamping = { description = "Distance spring or hinge/slider servo damping ratio.", type = t.Float, unmodified = "0.7f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0, maximum = 2 } },
		EnableServo = { description = "Enable native hinge/slider position spring control. Requires positive SpringFrequency and EnableMotor=false; MaximumMotorForce does not cap the spring.", type = t.Bool, unmodified = "false", serializable = true, replicated = true, category = "Constraint" },
		TargetPosition = { description = "Servo hinge angle in radians or slider translation in world units, relative to the attachment frames.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint" },
		BreakForce = { description = "Native reported reaction-force threshold in mass*world-units/second^2; zero disables. The pinned backend excludes a slider's axial servo spring force. An awake joint reaching the reported threshold becomes disabled.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0 } },
		BreakTorque = { description = "Native reported reaction-torque threshold in mass*world-units^2/second^2; zero disables. The pinned backend excludes a hinge's axial servo spring torque. An awake joint reaching the reported threshold becomes disabled.", type = t.Float, unmodified = "0.0f", serializable = true, replicated = true, category = "Constraint", range = { minimum = 0 } },
	},
})
