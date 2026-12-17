const c, t, p = require("@tools/classes").unpack()

return c({
	name = "Constraint",
	description = "Abstract class for constraint-based instances.",
	since = "0.1.0",
	abstract = true,

	properties = {
		Active = {
			description = "Whether if the constraint and both of its parts are in a WorldRoot and the Constraint.Enabled property is true.",
			type = t.Bool,
			unmodified = "false",
			overrideRead = "GetActive",
		},
		Attachment0 = {
			overrideRead = "GetAttachment0",
			overrideWrite = "SetAttachment0",
			description = "First attachment of this constraint.",
			type = t.Optional(t.Instance("Attachment")),
			unmodified = "std::nullopt",
			serializable = true,
			replicated = true,
		},
		Attachment1 = {
			overrideRead = "GetAttachment1",
			overrideWrite = "SetAttachment1",
			description = "Second attachment of this constraint.",
			type = t.Optional(t.Instance("Attachment")),
			unmodified = "std::nullopt",
			serializable = true,
			replicated = true,
		},
		Enabled = {
			description = "Whether this constraint is enabled.",
			type = t.Bool,
			unmodified = "true",
			serializable = true,
			replicated = true,
		},
	},
})
