const classes = require("@tools/classes")
const DefaultOverrides = require("@tools/defaultOverrides")
const cli = require("@batteries/cli")
const fs = require("@std/fs")
const luau = require("@std/luau")
const orderedPairs = require("@tools/utils/orderedPairs")
const path = require("@std/path")
const StringBuilder = require("@tools/utils/StringBuilder")
const types = require("@tools/types")
local process = require("@std/process")
local stringext = require("@std/stringext")

type Target = {
	input: path.Pathlike,
	headerImport: path.Pathlike,
	headerOutput: path.Pathlike,
	implOutput: path.Pathlike,
}

type GenerationState = {
	class: classes.Class,
	target: Target,
	superclass: string?,

	definitionProperties: StringBuilder.StringBuilder,
	definitionMethods: StringBuilder.StringBuilder,
	protectedBody: StringBuilder.StringBuilder,
	publicBody: StringBuilder.StringBuilder,

	includes: { [string]: true },
	forwardObjects: { [string]: string },
	DefaultOverrides: { any },
}

const TARGETS: { [string]: Target } = {
	classes = {
		input = "assets/classes",
		headerImport = "gargantuan/classes",
		headerOutput = "include/gargantuan/classes/generated",
		implOutput = "src/classes/generated",
	},
	services = {
		input = "assets/services",
		headerImport = "gargantuan/services",
		headerOutput = "include/gargantuan/services/generated",
		implOutput = "src/services/generated",
	},
}

const args = cli.parser()
args:add("force", "flag", { help = "whether to force regeneration", aliases = { "f" } })
args:parse({ ... })

-- Any declaring/base-class edit can change the type or legality of an inherited
-- override. Include generator inputs in freshness, not only the leaf file.
local GenerationModified = 0
for _, File in { "tools/classgen.luau", "tools/libs/classes.luau", "tools/libs/types.luau", "tools/libs/defaultOverrides.luau" } do
	GenerationModified = math.max(GenerationModified, fs.metadata(File).modified:toSeconds())
end

const function pushTypeDependencies(state: GenerationState, type: types.Type)
	const object = type.optionalValue or type
	if object.forwardObjectHeader and object.cForwardStatement then
		state.forwardObjects[object.forwardObjectHeader] = object.cForwardStatement
	end
	if type.cIncludes then
		for _, include in type.cIncludes do
			state.includes[include] = true
		end
	end
end

const function assembleProperties(state: GenerationState)
	if not state.class.properties then
		return
	end

	for key, property in orderedPairs(state.class.properties) do
		pushTypeDependencies(state, property.type)

		const keyString = string.format("%q", key)
		const hasWritePath = if property.overrideRead or property.overrideWrite
			then property.overrideWrite ~= nil
			else property.writable ~= false
		const isEditable = property.editable ~= false and hasWritePath and property.writeLevel ~= "Never"

		state.definitionProperties
			:line(`InstanceProperty({keyString})`)
			:tab()
			:line(`.SetReflectedTypedef({string.format("%q", property.type.luauType)})`)
		if property.type.editorDataType then
			state.definitionProperties:line(`.SetDataType(InstanceProperty::DataType::{property.type.editorDataType}, {string.format("%q", property.type.wireType or "")})`)
		end
		state.definitionProperties:line(`.SetCategory({string.format("%q", property.category or "Data")})`)
		if property.tweenable then
			state.definitionProperties:line(`.SetTweenable({string.format("%q", property.tweenGroup or "")})`)
		end
		if property.editorHint then
			state.definitionProperties:line(`.SetEditorHint({string.format("%q", property.editorHint)})`)
		end
		if property.range then
			const minimum = if property.range.minimum ~= nil then tostring(property.range.minimum) else "std::nullopt"
			const maximum = if property.range.maximum ~= nil then tostring(property.range.maximum) else "std::nullopt"
			state.definitionProperties:line(`.SetNumericRange({minimum}, {maximum})`)
		end
		if property.type.enumName then
			state.definitionProperties:line(`.SetNativeEnumType({string.format("%q", property.type.enumName)})`)
		end
		if property.type.objectClassName then
			state.definitionProperties:line(`.SetObjectReferenceType(SchemaId::FromNativeName("Engine", {string.format("%q", property.type.objectClassName)}), {tostring(property.type.nullable == true)})`)
		end
		-- Materialize the declared native string type in std::any, just as the
		-- backing member does; an unconverted const char* is not a wire value.
		const declaredDefault = if property.type.editorDataType == "String"
			then `static_cast<{property.type.cType}>({property.unmodified})` else property.unmodified
		state.definitionProperties:line(`.SetUnmodified({declaredDefault})`)
		if property.serializable then
			state.definitionProperties:line(`.SetSerializable()`)
		end
		if property.replicated then
			state.definitionProperties:line(`.SetReplication(InstanceProperty::Replication::FutureReplicated)`)
		end
		if property.materializationDependency then
			state.definitionProperties:line(`.SetMaterializationDependency(InstanceProperty::MaterializationDependency::{property.materializationDependency})`)
		end
		if not isEditable then
			state.definitionProperties:line(`.SetEditable(false)`)
		end
		if property.authority then
			state.definitionProperties:line(`.SetAuthority(InstanceProperty::Authority::{property.authority})`)
		end
		if property.readLevel then
			state.definitionProperties:line(`.SetReadPermission(Enums::Permission::{property.readLevel})`)
		end
		if property.writeLevel then
			state.definitionProperties:line(`.SetWritePermission(Enums::Permission::{property.writeLevel})`)
		end
		if property.authoringOnly then
			state.definitionProperties:line(".SetReadDomains({ScriptExecutionDomain::Core, ScriptExecutionDomain::Studio})")
			state.definitionProperties:line(".SetWriteDomains({ScriptExecutionDomain::Core, ScriptExecutionDomain::Studio})")
		end

		if property.overrideRead or property.overrideWrite then
			if property.overrideRead then
				state.publicBody:line(`[[nodiscard]] {property.type.cType} {property.overrideRead}() const;`)
				state.definitionProperties:line(`.UseRead<&{state.class.name}::{property.overrideRead}>()`)
			end

			if property.overrideWrite then
				state.publicBody:line(`void {property.overrideWrite}({property.type.cType} value);`)
				state.definitionProperties:line(`.UseWrite<&{state.class.name}::{property.overrideWrite}>()`)
			end
		else
			const getIdentifier, setIdentifier = `Get{key}`, `Set{key}`
			state.protectedBody:line(`{property.type.cType} {key} = {property.unmodified};`)

			state.publicBody
				:line(`[[nodiscard]] {property.type.cType} {getIdentifier}() const \{`)
				:tab()
				:line(`return {key};`)
				:untab()
				:line(`}`)
				:newline()

			if property.writable ~= false then
				state.publicBody
					:line(`void {setIdentifier}({property.type.cType} value) \{`)
					:tab()
					:line(`AssertCanMutate();`)
					:line(`ValidatePropertyMutation({keyString}, value);`)
					:line(`{key} = value;`)
					:line(`NotifyPropertyCommitted({keyString});`)
					:untab()
					:line(`}`)
					:newline()
			end

			state.definitionProperties:line(`.UseRead<&{state.class.name}::{getIdentifier}>()`)
			if property.writable ~= false then
				state.definitionProperties:line(`.UseWrite<&{state.class.name}::{setIdentifier}>()`)
				if isEditable then
					state.definitionProperties:line(`.UsePreparedStore<&{state.class.name}::{key}>()`)
				end
			end
		end

		state.definitionProperties:line(".IntoPair(),"):untab()
	end
end

const function assembleSignals(state: GenerationState)
	if not state.class.signals then
		return
	end

	for key, signal in orderedPairs(state.class.signals) do
		const signalType = if signal.args then types.Signal(table.unpack(signal.args)) else types.Signal()
		pushTypeDependencies(state, signalType)

		const innerType = string.match(signalType.cType, "std::shared_ptr<(.+)>")

		const typedefIdentifier = `{key}Signal`
		state.publicBody
			:line(`typedef {innerType} {typedefIdentifier};`)
			:line(`std::shared_ptr<{typedefIdentifier}> {key} = std::make_shared<{typedefIdentifier}>();`)

		const keyString = string.format("%q", key)
		state.definitionProperties
			:line(`InstanceProperty({keyString})`)
			:tab()
			:line(`.SetReflectedTypedef({string.format("%q", signalType.luauType)})`)
			:line(`.SetSignal()`)
			:line(`.SetEditable(false)`)
			:line(`.UseRead<&{state.class.name}::{key}>()`)
			:line(`.IntoPair(),`)
			:untab()
	end
end

const function assembleMethods(state: GenerationState)
	if not state.class.methods then
		return
	end

	for key, method in orderedPairs(state.class.methods) do
		state.definitionMethods:push("{"):push(string.format("%q", key)):push(", ")

		if method.asLuau then
			state.publicBody:line(`static int {key}(lua_State* L, Instance* inst);`)

			state.definitionMethods
				:push("Method{.Call = &")
				:push(state.class.name)
				:push("::")
				:push(key)
				:push(", .Signature = ")
				:push(string.format("%q", method.luauSignature or "(...unknown) -> (...unknown)"))
			if method.requiredCapability then
				state.definitionMethods:push(", .RequiredCapability = ScriptCapability::"):push(method.requiredCapability)
			end
			state.definitionMethods:push("}")
		else
			state.publicBody:push(method.returns and method.returns.cType or "void"):push(" "):push(key):push("(")
			if method.params then
				for index, param in method.params do
					pushTypeDependencies(state, param.type)
					state.publicBody:push(param.type.cType):push(" "):push(param.name)
					if index ~= #method.params then
						state.publicBody:push(", ")
					end
				end
			end
			state.publicBody:push(");"):newline()

			state.definitionMethods:push("Method::fromMember<&"):push(state.class.name):push("::"):push(key):push(">(")
			if method.requiredCapability then
				state.definitionMethods:push("ScriptCapability::"):push(method.requiredCapability)
			end
			state.definitionMethods:push(")")
		end

		state.definitionMethods:push("},"):newline()
	end
end

const function assembleHeaderFile(state: GenerationState)
	const macroBody = StringBuilder:new()
		:tabHalf()
		:line("public:")
		:tabHalf()
		:line("static const InstanceClassDefinition CLASS_DEFINITION;")
		:untabHalf()
		:line("protected:")
		:tabHalf()
		:pushIndented(stringext.trim(state.protectedBody:build()))
		:untabHalf()
		:newline()
		:line("public:")
		:tabHalf()
		:pushIndented(stringext.trim(state.publicBody:build()))
		:untabHalf()
		:newline()

	const headerBody = StringBuilder:new()
		:line("// This file was procedurally @generated by Gargantuan. Do not edit!")
		:newline()
		:line("#pragma once")
		:newline()

	-- Can't include ourselves here
	state.includes[`"gargantuan/classes/{state.class.name}.hpp"`] = nil
	state.includes[`"gargantuan/services/{state.class.name}.hpp"`] = nil
	for include in orderedPairs(state.includes) do
		headerBody:push("#include "):push(include):push(" // IWYU pragma: keep"):newline()
	end
	for _, declaration in orderedPairs(state.forwardObjects) do
		headerBody:line(`namespace gargantuan \{ {declaration} }`)
	end

	headerBody
		:newline()
		:line(`#define I_{state.class.name} \\`)
		:tab()
		:pushIndented(string.gsub(stringext.trim(macroBody:build()), "\n", "\\\n"))

	return headerBody
end

const function assembleImplFile(state: GenerationState)
	const output = StringBuilder:new()

	output:line("// This file was procedurally @generated by Gargantuan. Do not edit!"):newline()

	const IncludePath = string.gsub(
		path.format(path.join(state.target.headerImport, state.class.name .. ".hpp")),
		"\\",
		"/"
	)
	output:line(`#include {string.format("%q", IncludePath)}`)
	for include in orderedPairs(state.forwardObjects) do
		output:line(`#include {include}`)
	end

	output:line("namespace gargantuan {"):tab()

	output:line(`const InstanceClassDefinition {state.class.name}::CLASS_DEFINITION\{`):tab()
	output:line(`.Id = SchemaId::FromNativeName("Engine", {string.format("%q", state.class.name)}),`)
	output:line(`.Namespace = "Engine",`)
	output:line(`.ClassName = {string.format("%q", state.class.name)},`)
	output:line(`.DefinitionVersion = 1,`)
	output:line(`.Provenance = SchemaProvenance::NativeEngine,`)
	if state.class.customSubclassPolicy then
		output:line(`.ProjectSubclassPolicy = CustomSubclassPolicy::{state.class.customSubclassPolicy},`)
	end
	if state.class.servicePolicy then
		output:line(`.ServicePolicy = SchemaServicePolicy::{state.class.servicePolicy},`)
	end
	if not state.class.abstract then
		output
			:line(`.Constructor = []() -> std::shared_ptr<Instance> \{`)
			:tab()
			:pushIndented(`return std::make_shared<gargantuan::`)
			:push(state.class.name)
			:push(`>();`)
			:newline()
			:untab()
			:line("},")
	end
	output:line(`.Superclass = {state.superclass and string.format("%q", state.superclass) or "std::nullopt"},`)
	const baseSchemaId = if state.superclass
		then `SchemaId::FromNativeName("Engine", {string.format("%q", state.superclass)})`
		else "std::nullopt"
	output:line(`.BaseSchemaId = {baseSchemaId},`)
	if #state.DefaultOverrides > 0 then
		output:line(".DefaultOverrides = {"):tab()
		for _, Override in state.DefaultOverrides do
			output:line(`\{SchemaId::FromNativeName("Engine", "{Override.DeclaringClass}"), 1, "{Override.Property}", {state.class.name}::DefaultOverride{Override.Property}()},`)
		end
		output:untab():line("},")
	end
	output:line(".Properties = {"):tab()
	const Properties = stringext.trim(state.definitionProperties:build())
	if Properties ~= "" then output:pushIndented(Properties) end
	output:newline()
		:untab()
		:pushIndented("},")
		:newline()
	output:line(".Methods = {"):tab()
	const Methods = stringext.trim(state.definitionMethods:build())
	if Methods ~= "" then output:pushIndented(Methods) end
	output:newline()
		:untab()
		:pushIndented("},")
		:newline()
	output:untab():line("};")

	output
		:line("namespace InstanceClassRegistry::__IGNORE__ {")
		:tab()
		:pushIndented("bool ")
		:push(state.class.name)
		:push(" = []() {")
		:newline()
		:tab()
		:pushIndented(`gargantuan::InstanceClassRegistry::Register<gargantuan::{state.class.name}>`)
		:push(`(gargantuan::{state.class.name}::CLASS_DEFINITION);`)
		:newline()
		:line("return true;")
		:untab()
		:line("}();")
	output:untab():line("};"):untab():line("};")

	return output
end

const function assembleFile(target: Target, inputFilepath: path.Pathlike)
	const class: classes.Class = luau.loadModule(inputFilepath)
	local inputLastModified = math.max(GenerationModified, fs.metadata(inputFilepath).modified:toSeconds())
	const ResolvedOverrides = DefaultOverrides.Resolve(class, function(Name)
		for _, Target in TARGETS do
			const File = path.join(Target.input, Name .. ".luau")
			if fs.exists(File) then
				inputLastModified = math.max(inputLastModified, fs.metadata(File).modified:toSeconds())
				return luau.loadModule(File)
			end
		end
		return nil
	end)

	local headerOutput = path.join(target.headerOutput, class.name .. ".hpp")
	local isHeaderUpdated = not args:has("force")
		and fs.exists(headerOutput)
		and fs.metadata(headerOutput).modified:toSeconds() >= inputLastModified

	local implOutput = path.join(target.implOutput, class.name .. ".cpp")
	local isImplUpdated = not args:has("force")
		and fs.exists(implOutput)
		and fs.metadata(implOutput).modified:toSeconds() >= inputLastModified

	if isHeaderUpdated and isImplUpdated then
		print(`Skipping {class.name}`)
		return
	end

	print(`Assembling {class.name}`)

	const state: GenerationState = {
		class = class,
		target = target,
		superclass = if class.root then nil else class.extends or "Instance",

		definitionProperties = StringBuilder.new(),
		definitionMethods = StringBuilder.new(),
		protectedBody = StringBuilder.new(),
		publicBody = StringBuilder.new(),

		includes = {
			['"gargantuan/InstanceProperty.hpp"'] = true,
			['"gargantuan/reflection/InstanceClassRegistry.hpp"'] = true,
		},
		forwardObjects = {},
		DefaultOverrides = ResolvedOverrides,
	}

	if state.superclass then
		pushTypeDependencies(state, types.Instance(state.superclass))
	end

	assembleMethods(state)
	assembleProperties(state)
	assembleSignals(state)
	if #ResolvedOverrides > 0 then
		for _, Override in ResolvedOverrides do
			state.protectedBody:line(`static {Override.NativeType} DefaultOverride{Override.Property}() \{ return {Override.Expression}; }`)
		end
		-- Default member initialization runs after the base constructor and before
		-- the handwritten body, including for direct make_shared construction.
		state.protectedBody:line(`const bool {class.name}DefaultOverridesInitialized = [this]() \{`):tab()
		for _, Override in ResolvedOverrides do
			state.protectedBody:line(`{Override.Property} = DefaultOverride{Override.Property}();`)
		end
		state.protectedBody:line("return true;"):untab():line("}();")
	end

	if not isHeaderUpdated then
		fs.writeStringToFile(headerOutput, assembleHeaderFile(state):build())
		if process.run({ "clang-format", "-i", path.format(headerOutput) }).exitcode ~= 0 then
			fs.remove(headerOutput)
			error("[Tools:ClassGen] clang-format failed for generated header")
		end
	end

	if not isImplUpdated then
		fs.writeStringToFile(implOutput, assembleImplFile(state):build())
		if process.run({ "clang-format", "-i", path.format(implOutput) }).exitcode ~= 0 then
			fs.remove(implOutput)
			error("[Tools:ClassGen] clang-format failed for generated implementation")
		end
	end
end

do
	for _, target in orderedPairs(TARGETS) do
		if not fs.exists(target.headerOutput) then
			fs.createDirectory(target.headerOutput, { makeParents = true })
		end

		if not fs.exists(target.implOutput) then
			fs.createDirectory(target.implOutput, { makeParents = true })
		end

		for _, entry in fs.listDirectory(target.input) do
			if entry.type == "file" and entry.name ~= ".config.luau" and string.find(entry.name, ".luau$") ~= nil then
				assembleFile(target, path.join(target.input, entry.name))
			end
		end
	end
end
