const c, t, p = require("@tools/classes").unpack()

return c({
	name = "ImageLabel",
	extends = "GuiObject",
	description = "A retained GUI object that presents a logical image resource",
	since = "0.2.0",

	defaultOverrides = {
		{ Property = "BackgroundTransparency", Value = 1 },
	},
	properties = {
		Image = {
			description = "Strict AssetService image reference",
			type = t.String,
			unmodified = '""',
			overrideRead = "GetImage",
			overrideWrite = "SetImage",
			serializable = true,
			replicated = true,
			editorHint = "AssetReference:Image",
		},
		ImageColor3 = {
			tweenable = true,
			description = "Image tint color",
			type = t.Color3,
			unmodified = "gargantuan::Color3(1.0f, 1.0f, 1.0f)",
			serializable = true,
			replicated = true,
		},
		ImageTransparency = {
			tweenable = true,
			description = "Image transparency from zero opaque to one transparent",
			type = t.Float,
			unmodified = "0.0f",
			serializable = true,
			replicated = true,
			range = { minimum = 0, maximum = 1 },
		},
		ScaleType = {
			description = "Stretch fills the control; Fit centers the whole image at its original aspect ratio.",
			type = t.EnumItem("GuiImageScaleType"),
			unmodified = "Enums::GuiImageScaleType::Stretch",
			serializable = true,
			replicated = true,
		},
	},
})
