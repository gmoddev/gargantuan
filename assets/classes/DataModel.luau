const c, t, p = require("@tools/classes").unpack()
const MenuResult = "{ Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }"

return c({
	name = "DataModel",
	extends = "ServiceProvider",
	description = "Class that provides the root hierachy and services",
	since = "0.1.0",
	properties = {
		WorldDataVersion = {
			description = "Creator-owned persistent world data format. Set with WorldGeneratorVersion to declare compatibility across package updates; empty retains strict legacy fingerprint matching.",
			type = t.String,
			unmodified = "std::string()",
			serializable = true,
			replicated = false,
			authoringOnly = true,
			category = "Application",
		},
		WorldGeneratorVersion = {
			description = "Creator-owned persistent baseline and generator contract. Change when existing world records cannot safely replay over a new generator or baseline.",
			type = t.String,
			unmodified = "std::string()",
			serializable = true,
			replicated = false,
			authoringOnly = true,
			category = "Application",
		},
		WorldCompatibleBaselines = {
			description = "JSON array of at most 16 exact predecessor world fingerprints explicitly declared compatible by the creator. This declares data compatibility; it does not transform world records.",
			type = t.String,
			unmodified = "std::string()",
			serializable = true,
			replicated = false,
			authoringOnly = true,
			category = "Application",
		},
		ApplicationEntry = {
			description = "Project-local durable SourceId of the standalone client entry. Empty uses direct startup.",
			type = t.String,
			unmodified = "std::string()",
			serializable = true,
			replicated = false,
			authoringOnly = true,
			category = "Application",
		},
	},
	methods = {
		SetGameplayInputEnabled = {
			description = "Controls local input delivery to the active gameplay session.",
			asLuau = true,
			luauSignature = "(self: DataModel, Enabled: boolean) -> " .. MenuResult,
		},
		SetMainMenu = {
			description = "Registers the application's ScreenGui. Pass nil to clear the selection.",
			asLuau = true,
			luauSignature = "(self: DataModel, Menu: ScreenGui?) -> " .. MenuResult,
		},
		SetMainMenuVisible = {
			description = "Shows or hides the registered application menu.",
			asLuau = true,
			luauSignature = "(self: DataModel, Visible: boolean) -> " .. MenuResult,
		},
		IsMainMenuVisible = {
			description = "Reads the current application's menu visibility.",
			asLuau = true,
			luauSignature = "(self: DataModel) -> boolean",
		},
	},
})
