const c, t = require("@tools/classes").unpack()

return c({
	name = "SoftBodyAttachment",
	description = "Pins one stable deformable vertex to a world position or a live rigid Attachment target when parented beneath a DeformableBody.",
	since = "0.1.0",

	properties = {
		Enabled = {
			description = "Whether this pin participates in simulation.",
			type = t.Bool,
			unmodified = "true",
			serializable = true,
			replicated = true,
			category = "Behavior",
		},
		VertexIndex = {
			description = "Zero-based stable topology vertex index pinned by this attachment.",
			type = t.Integer,
			unmodified = "0",
			serializable = true,
			replicated = true,
			category = "Attachment",
			range = { minimum = 0, maximum = 65535 },
		},
		Position = {
			description = "World-space pin position used when Target is absent.",
			type = t.Vector3,
			unmodified = "glm::vec3(0.0f, 0.0f, 0.0f)",
			serializable = true,
			replicated = true,
			category = "Attachment",
		},
		Target = {
			description = "Optional live rigid Attachment target. Unavailable targets release the pin; target destruction disables the pin and clears this reference.",
			type = t.Optional(t.Instance("Attachment")),
			unmodified = "std::nullopt",
			overrideRead = "GetTarget",
			overrideWrite = "SetTarget",
			serializable = true,
			replicated = true,
			category = "Attachment",
		},
	},
})
