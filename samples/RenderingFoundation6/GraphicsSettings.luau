-- Require from an Application entry/menu ModuleScript, where local settings are available.
local Application = game:GetService("ApplicationService")
local Fields = {"RenderQuality", "BloomQuality", "AmbientOcclusionQuality", "AtmosphereQuality", "ContactShadowQuality", "ReflectionQuality", "AutoExposure", "Antialiasing", "ShadowQuality"}
local Settings = {}

function Settings.ApplyPreset(Preset)
	return Application:SetPlayerSettings({
		RenderQuality = Preset,
		BloomQuality = "Authored",
		AmbientOcclusionQuality = "Authored",
		AtmosphereQuality = "Authored",
		ContactShadowQuality = "Authored",
		ReflectionQuality = "Authored",
		AutoExposure = "Authored",
	})
end

function Settings.ApplyCustom(Options)
	local Request = {RenderQuality = "Custom"}
	for _, Name in Fields do
		if Name ~= "RenderQuality" and Options[Name] ~= nil then Request[Name] = Options[Name] end
	end
	return Application:SetPlayerSettings(Request)
end

function Settings.Save()
	local Current = Application:GetPlayerSettings()
	if not Current.Ok then return Current end
	local Previous = Application:GetPreferences():Await()
	if not Previous.Ok then return Previous end
	local Values = table.clone(Previous.Value.Values)
	for _, Name in Fields do Values["Rendering6." .. Name] = Current.Value[Name] end
	return Application:SetPreferences({SchemaVersion = math.max(1, Previous.Value.SchemaVersion), ExpectedRevision = Previous.Value.Revision, Values = Values}):Await()
end

function Settings.Load()
	local Previous = Application:GetPreferences():Await()
	if not Previous.Ok then return Previous end
	local Request = {}
	for _, Name in Fields do
		local Value = Previous.Value.Values["Rendering6." .. Name]
		if type(Value) == "string" then Request[Name] = Value end
	end
	return Application:SetPlayerSettings(Request)
end

return Settings
