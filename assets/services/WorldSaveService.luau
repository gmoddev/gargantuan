const c = require("@tools/classes").unpack()

local Values = "{[string]: boolean | number | string}"
local Slot = "{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: " .. Values .. ", Preview: string? }"
local function Operation(Value)
	local Result = "{ Ok: true, Value: " .. Value .. " } | { Ok: false, Code: string, Message: string, RecoveryId: string? }"
	return "{ Await: (self: any) -> (" .. Result .. "), GetResult: (self: any) -> (" .. Result .. ")?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
end
return c({
	name = "WorldSaveService", description = "Manages world slots in the local project profile.", since = "0.9.0",
	methods = {
		GetCurrentWorld = { asLuau = true, description = "Reads the selected save in authoritative gameplay.", luauSignature = "(self: WorldSaveService) -> { Ok: true, Value: " .. Slot .. " } | { Ok: false, Code: string, Message: string }" },
		List = { asLuau = true, description = "Lists saved worlds, compatibility and recovery state. Migrating slots expose an opaque RecoveryId and cannot start until native maintenance resolves them.", luauSignature = "(self: WorldSaveService, Cursor: string?) -> " .. Operation("{ Items: {" .. Slot .. "}, NextCursor: string? }") },
		ListDeleted = { asLuau = true, description = "Lists recoverable deleted worlds by their original identities.", luauSignature = "(self: WorldSaveService, Cursor: string?) -> " .. Operation("{ Items: {" .. Slot .. "}, NextCursor: string? }") },
		Create = { asLuau = true, description = "Commits a world slot with an optional seed.", luauSignature = "(self: WorldSaveService, Options: {Name: string, Seed: string?}) -> " .. Operation(Slot) },
		ResolveCreate = { asLuau = true, description = "Reads a world slot after an uncertain create outcome.", luauSignature = "(self: WorldSaveService, RecoveryId: string) -> " .. Operation(Slot) },
		Rename = { asLuau = true, description = "Atomically renames a stable world slot.", luauSignature = "(self: WorldSaveService, Options: {SaveId: string, Name: string}) -> " .. Operation(Slot) },
		Delete = { asLuau = true, description = "Marks an inactive world deleted while retaining its recoverable data. Does not reclaim disk space.", luauSignature = "(self: WorldSaveService, Options: {SaveId: string}) -> " .. Operation(Slot) },
		Restore = { asLuau = true, description = "Restores a deleted slot by its original identity.", luauSignature = "(self: WorldSaveService, Options: {SaveId: string}) -> " .. Operation(Slot) },
		UpdateMetadata = { asLuau = true, description = "Atomically replaces up to 16 scalar metadata fields and an optional preview asset reference.", luauSignature = "(self: WorldSaveService, Options: {SaveId: string, Metadata: " .. Values .. ", Preview: string?}) -> " .. Operation(Slot) },
		AdoptCompatibility = { asLuau = true, description = "Adopts the current baseline only when the trusted package explicitly accepts the exact previous baseline. Does not transform saved data.", luauSignature = "(self: WorldSaveService, Options: {SaveId: string, ExpectedBaseline: string}) -> " .. Operation(Slot) },
	},
})
