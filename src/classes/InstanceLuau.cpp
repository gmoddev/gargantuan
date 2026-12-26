#include "gargantuan/classes/Instance.hpp"
#include "InstanceSchema.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/ServiceProvider.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/datatypes/UDim.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/datatypes/Vector3.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchema.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/scripting/Userdata.hpp"
#include "gargantuan/scripting/UserdataTag.hpp"

#include <lua.h>
#include <lualib.h>

#include <any>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace gargantuan {
	namespace {
		std::shared_ptr<Instance> ResolveServiceInstance(Instance *InstanceValue, std::string_view Name) {
			auto *Provider = dynamic_cast<ServiceProvider *>(InstanceValue);
			if (!Provider) return nullptr;
			auto Service = Provider->ResolveService(Name);
			return Service ? *Service : nullptr;
		}

		std::optional<WireValue> ReadAttributeWireValue(lua_State *L, int index) {
			if (lua_isnoneornil(L, index)) return std::nullopt;
			if (lua_isboolean(L, index)) return WireValue(lua_toboolean(L, index) != 0);
			if (lua_isnumber(L, index)) return WireValue(static_cast<double>(lua_tonumber(L, index)));
			if (lua_isstring(L, index)) {
				size_t length = 0;
				const char *value = lua_tolstring(L, index, &length);
				return WireValue(std::string(value, length));
			}
			if (StackValue<Vector2>::Is(L, index)) return EncodeNativeWireValue(StackValue<Vector2>::From(L, index));
			if (StackValue<glm::vec3>::Is(L, index)) return EncodeNativeWireValue(StackValue<glm::vec3>::From(L, index));
			if (StackValue<Color3>::Is(L, index)) return EncodeNativeWireValue(StackValue<Color3>::From(L, index));
			if (StackValue<UDim>::Is(L, index)) return EncodeNativeWireValue(StackValue<UDim>::From(L, index));
			if (StackValue<UDim2>::Is(L, index)) return EncodeNativeWireValue(StackValue<UDim2>::From(L, index));
			if (StackValue<CFrame>::Is(L, index)) return EncodeNativeWireValue(StackValue<CFrame>::From(L, index));
			throw std::invalid_argument("Attribute value type is unsupported");
		}

		int PushAttributeWireValue(lua_State *L, const WireValue &value) {
			return std::visit(
				[L](const auto &typed) -> int {
					using Value = std::decay_t<decltype(typed)>;
					if constexpr (std::is_same_v<Value, bool> || std::is_same_v<Value, int> ||
						std::is_same_v<Value, double> || std::is_same_v<Value, std::string>)
						return StackValue<Value>::Push(L, typed);
					else if constexpr (std::is_same_v<Value, WireFloat>) return StackValue<float>::Push(L, typed.Value);
					else if constexpr (std::is_same_v<Value, WireVector2>) return StackValue<Vector2>::Push(L, Vector2(typed.X, typed.Y));
					else if constexpr (std::is_same_v<Value, WireVector3>) return StackValue<glm::vec3>::Push(L, {typed.X, typed.Y, typed.Z});
					else if constexpr (std::is_same_v<Value, WireColor3>) return StackValue<Color3>::Push(L, Color3(typed.R, typed.G, typed.B));
					else if constexpr (std::is_same_v<Value, WireUDim>) return StackValue<UDim>::Push(L, UDim(typed.Scale, typed.Offset));
					else if constexpr (std::is_same_v<Value, WireUDim2>)
						return StackValue<UDim2>::Push(L, UDim2(typed.X.Scale, typed.X.Offset, typed.Y.Scale, typed.Y.Offset));
					else if constexpr (std::is_same_v<Value, WireCFrame>) {
						const auto &c = typed.Components;
						return StackValue<CFrame>::Push(L, CFrame(
							glm::vec3(c[0], c[1], c[2]),
							glm::mat3(glm::vec3(c[3], c[4], c[5]), glm::vec3(c[6], c[7], c[8]), glm::vec3(c[9], c[10], c[11]))
						));
					} else throw std::runtime_error("Stored attribute value type is unsupported");
				},
				value
			);
		}

		WireValue ReadExtensionWireValue(
			lua_State *L,
			int index,
			SchemaExtensionPropertyType type
		) {
			switch (type) {
				case SchemaExtensionPropertyType::Boolean:
					if (lua_type(L, index) != LUA_TBOOLEAN) luaL_typeerrorL(L, index, "boolean");
					return lua_toboolean(L, index) != 0;
				case SchemaExtensionPropertyType::Integer: {
					if (lua_type(L, index) != LUA_TNUMBER) luaL_typeerrorL(L, index, "integer");
					const auto value = lua_tonumber(L, index);
					if (!std::isfinite(value) || std::trunc(value) != value ||
						value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
						throw std::invalid_argument("Extension Integer value must be a signed 32-bit integer");
					return static_cast<int>(value);
				}
				case SchemaExtensionPropertyType::Number: {
					if (lua_type(L, index) != LUA_TNUMBER) luaL_typeerrorL(L, index, "number");
					const auto value = lua_tonumber(L, index);
					if (!std::isfinite(value)) throw std::invalid_argument("Extension Number value must be finite");
					return static_cast<double>(value);
				}
				case SchemaExtensionPropertyType::String: {
					if (lua_type(L, index) != LUA_TSTRING) luaL_typeerrorL(L, index, "string");
					std::size_t length = 0;
					const auto *value = lua_tolstring(L, index, &length);
					return std::string(value, length);
				}
			}
			throw std::invalid_argument("Unknown extension property type");
		}

		std::any CustomWireValueToAny(const WireValue &value) {
			return std::visit([](const auto &typed) -> std::any {
				using Value = std::decay_t<decltype(typed)>;
				if constexpr (std::is_same_v<Value, bool> || std::is_same_v<Value, int> ||
					std::is_same_v<Value, double> || std::is_same_v<Value, std::string>) return typed;
				else throw std::invalid_argument("Custom class property has an unsupported stored value type");
			}, value);
		}

		int PushExtensionWireValue(lua_State *L, const WireValue &value) {
			return std::visit([L](const auto &typed) -> int {
				using Value = std::decay_t<decltype(typed)>;
				if constexpr (std::is_same_v<Value, bool> || std::is_same_v<Value, int> ||
					std::is_same_v<Value, double> || std::is_same_v<Value, std::string>)
					return StackValue<Value>::Push(L, typed);
				else throw std::runtime_error("Stored extension property type is unsupported");
			}, value);
		}
	}

	InstanceProperty MakeCustomClassInstanceProperty(
		SchemaId declaringClassId,
		std::uint32_t definitionVersion,
		const SchemaClassProperty &property
	) {
		InstanceProperty result(property.Name);
		result.ReflectedTypedef = property.Type == SchemaExtensionPropertyType::Boolean ? "boolean" :
			property.Type == SchemaExtensionPropertyType::String ? "string" : "number";
		result.SemanticType = property.Type == SchemaExtensionPropertyType::Boolean ? InstanceProperty::DataType::Bool :
			property.Type == SchemaExtensionPropertyType::Integer ? InstanceProperty::DataType::Integer :
			property.Type == SchemaExtensionPropertyType::Number ? InstanceProperty::DataType::Number :
			InstanceProperty::DataType::String;
		result.WireType = property.Type == SchemaExtensionPropertyType::Boolean ? "Bool" :
			property.Type == SchemaExtensionPropertyType::Integer ? "Int" :
			property.Type == SchemaExtensionPropertyType::Number ? "Double" : "String";
		result.Category = "Data";
		result.Unmodified = CustomWireValueToAny(property.DefaultValue);
		result.PersistencePolicy = InstanceProperty::Persistence::Saved;
		result.ReplicationPolicy = InstanceProperty::Replication::FutureReplicated;
		result.WriteAuthority = InstanceProperty::Authority::Main;
		result.Editable = property.Editable;
		result.DeclaringSchemaId = declaringClassId;
		result.DeclaringDefinitionVersion = definitionVersion;
		result.CustomSchemaPropertyType = static_cast<std::uint8_t>(property.Type);
		result.CustomSchemaDefaultValue = property.DefaultValue;
		const auto name = property.Name;
		result.Read = [declaringClassId, name](Instance *self) {
			return CustomWireValueToAny(self->GetCustomClassPropertyValue(declaringClassId, name));
		};
		result.Write = [](Instance *, std::any) {};
		result.Validate = [type = property.Type](const std::any &value) {
			try {
				(void)ValidateSchemaExtensionPropertyValue(type, InstanceSchema::CustomAnyToWireValue(type, value));
				return true;
			} catch (const std::invalid_argument &) { return false; }
		};
		result.PushStack = [](lua_State *L, std::any value) {
			if (auto *typed = std::any_cast<bool>(&value)) return StackValue<bool>::Push(L, *typed);
			if (auto *typed = std::any_cast<int>(&value)) return StackValue<int>::Push(L, *typed);
			if (auto *typed = std::any_cast<double>(&value)) return StackValue<double>::Push(L, *typed);
			if (auto *typed = std::any_cast<std::string>(&value)) return StackValue<std::string>::Push(L, *typed);
			throw std::invalid_argument("Custom class property cannot be pushed to Luau");
		};
		result.IsStack = [type = property.Type](lua_State *L, int index) {
			return type == SchemaExtensionPropertyType::Boolean ? lua_type(L, index) == LUA_TBOOLEAN :
				type == SchemaExtensionPropertyType::String ? lua_type(L, index) == LUA_TSTRING :
				lua_type(L, index) == LUA_TNUMBER;
		};
		result.FromStack = [type = property.Type](lua_State *L, int index) {
			return CustomWireValueToAny(ReadExtensionWireValue(L, index, type));
		};
		return result;
	}

	G_USERDATA_IMPL(
		Instance,
		.Tag = UserdataTag::Instance,
		.Type = "Instance",
		.Methods = {
			{"__index", Method{&Instance::LIndex}},
			{"__newindex", Method{&Instance::LNewIndex}},
			{"__namecall", Method{&Instance::LNamecall}},
			{"__eq", Method{&Instance::LEqual}},
		}
	);

	int Instance::SetAttribute(lua_State *L, Instance *instance) {
		if (!GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel))
			throw std::runtime_error("Attribute mutation requires MutateDataModel");
		size_t nameLength = 0;
		const char *name = luaL_checklstring(L, 2, &nameLength);
		MutationGateway gateway;
		auto result = gateway.Apply(UpdateAttributeCommand{
			instance->GetObjectId(), std::string(name, nameLength), ReadAttributeWireValue(L, 3)
		});
		if (!result.Succeeded()) throw std::runtime_error(result.Message.empty() ? "Attribute mutation rejected" : result.Message);
		return 0;
	}

	int Instance::GetAttribute(lua_State *L, Instance *instance) {
		size_t nameLength = 0;
		const char *name = luaL_checklstring(L, 2, &nameLength);
		auto value = instance->GetAttributeValue(std::string_view(name, nameLength));
		if (!value) {
			lua_pushnil(L);
			return 1;
		}
		return PushAttributeWireValue(L, *value);
	}

	int Instance::GetAttributes(lua_State *L, Instance *instance) {
		auto attributes = instance->GetAttributeValues();
		lua_createtable(L, 0, static_cast<int>(attributes.size()));
		for (const auto &[name, value] : attributes) {
			PushAttributeWireValue(L, value);
			lua_setfield(L, -2, name.c_str());
		}
		return 1;
	}

	int Instance::GetAttributeChangedSignal(lua_State *L, Instance *instance) {
		size_t nameLength = 0;
		const char *name = luaL_checklstring(L, 2, &nameLength);
		return StackValue<std::shared_ptr<Signal<std::monostate>>>::Push(
			L, instance->GetAttributeSignal(std::string_view(name, nameLength))
		);
	}

	int Instance::GetExtensionProperty(lua_State *L, Instance *instance) {
		std::size_t extensionLength = 0;
		const auto *extensionName = luaL_checklstring(L, 2, &extensionLength);
		std::size_t propertyLength = 0;
		const auto *propertyName = luaL_checklstring(L, 3, &propertyLength);
		auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionByName(
			std::string_view(extensionName, extensionLength)
		);
		if (!extension) throw std::invalid_argument("Extension definition does not exist or is ambiguous");
		return PushExtensionWireValue(L, instance->GetExtensionPropertyValue(
			extension->Id, std::string_view(propertyName, propertyLength)
		));
	}

	int Instance::SetExtensionProperty(lua_State *L, Instance *instance) {
		std::size_t extensionLength = 0;
		const auto *extensionName = luaL_checklstring(L, 2, &extensionLength);
		std::size_t propertyLength = 0;
		const auto *propertyName = luaL_checklstring(L, 3, &propertyLength);
		auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionByName(
			std::string_view(extensionName, extensionLength)
		);
		if (!extension) throw std::invalid_argument("Extension definition does not exist or is ambiguous");
		auto *property = GetActiveRuntimeSchemaRegistry().FindExtensionProperty(
			extension->Id, std::string_view(propertyName, propertyLength)
		);
		if (!property) throw std::invalid_argument("Extension property does not exist");
		MutationGateway gateway;
		auto result = gateway.Apply(UpdateExtensionPropertyCommand{
			instance->GetObjectId(),
			extension->Id,
			extension->DefinitionVersion,
			std::string(propertyName, propertyLength),
			ReadExtensionWireValue(L, 4, property->Type),
		});
		if (!result.Succeeded())
			throw std::runtime_error(result.Message.empty() ? "Extension property mutation rejected" : result.Message);
		return 0;
	}

	const Instance::Self::Method *Instance::FindMethod(std::string name) {
		const InstanceClassDefinition *definition = InstanceClassRegistry::GetDefinition(this);
		if (!definition) return nullptr;

		auto it = definition->AllMethods.find(name);
		return it != definition->AllMethods.end() ? it->second : nullptr;
	}

	int Instance::LIndex(lua_State *L, Instance *self) {
		return InvokeNativeCallback(L, [L, self] {
			const char *key = luaL_checkstring(L, 2);
			if (self && self->GetDestroyed() && std::string_view(key) != "Destroyed")
				luaL_error(L, "Cannot read %s.%s on destroyed Instance '%s'",
					InstanceSchema::GetDiagnosticClassName(self).c_str(), key, self->Name.c_str());

			if (key && self) {
				const auto *property = self->FindProperty(key);
				if (property) {
					if (property->Read) {
						if (!property->CanRead(GetCurrentScriptSecurityContext()))
							luaL_error(L, "Current script context cannot read property %s", key);
						return property->PushStack(L, property->Read(self));
					} else {
						luaL_error(L, "Property %s is write-only", key);
					}
				} else if (auto Service = ResolveServiceInstance(self, key)) {
					StackValue<std::shared_ptr<Instance>>::Push(L, std::move(Service));
					return 1;
				} else if (auto child = self->FindFirstChild(key, std::nullopt)) {
					StackValue<std::shared_ptr<Instance>>::Push(L, child);
					return 1;
				}
			}

			return 0;
		});
	};

	int Instance::LNewIndex(lua_State *L, Instance *self) {
		return InvokeNativeCallback(L, [L, self] {
			const char *key = luaL_checkstring(L, 2);
			if (self && self->GetDestroyed())
				luaL_error(L, "Cannot set %s.%s on destroyed Instance '%s'", InstanceSchema::GetDiagnosticClassName(self).c_str(), key, self->Name.c_str());

			if (key && self) {
				const auto *property = self->FindProperty(key);
				if (property) {
					if (property->Write && property->WritePermission != Enums::Permission::Never) {
						if (!property->CanWrite(GetCurrentScriptSecurityContext()))
							luaL_error(L, "Current script context cannot write property %s", key);
						if (!property->IsStack(L, 3))
							luaL_error(L, "Cannot set %s.%s: expected %s, got %s",
								InstanceSchema::GetDiagnosticClassName(self).c_str(), key, property->ReflectedTypedef.c_str(), luaL_typename(L, 3));
						// Validate enum identity before native conversion loses the source tag.
						if (property->NativeEnumType && StackValue<EnumItem>::Is(L, 3)) {
							const auto Item = StackValue<EnumItem>::From(L, 3);
							if (!Item.EnumType || Item.EnumType->Name != *property->NativeEnumType ||
								!Item.EnumType->FromValue(Item.Value))
								luaL_error(L, "Cannot set %s.%s: expected Enum.%s",
									InstanceSchema::GetDiagnosticClassName(self).c_str(), key, property->NativeEnumType->c_str());
						}
						auto value = property->FromStack(L, 3);
						const auto status = self->ApplyPropertyMutation(key, value);
						if (status != MutationStatus::Success)
							luaL_error(L, "Cannot set %s.%s on '%s': %s",
								InstanceSchema::GetDiagnosticClassName(self).c_str(), key, self->Name.c_str(), GetMutationStatusDescription(status));
						return 0;
					} else {
						luaL_error(L, "Property %s is read-only", key);
					}
				}
			}

			luaL_error(L, "Unknown property %s", key);

			return 0;
		});
	};

	int Instance::LNamecall(lua_State *L, Instance *self) {
		return InvokeNativeCallback(L, [L, self] {
			const char *key = lua_namecallatom(L, nullptr);
			if (self && self->GetDestroyed() && std::string_view(key) != "Destroy")
				luaL_error(L, "Cannot call %s:%s() on destroyed Instance '%s'",
					InstanceSchema::GetDiagnosticClassName(self).c_str(), key, self->Name.c_str());

			if (key && self) {
				const auto *method = self->FindMethod(key);
				if (method) {
					if (!method->CanInvoke(GetCurrentScriptSecurityContext()))
						luaL_error(L, "Current script context cannot invoke method %s", key);
					return method->Call(L, self);
				}
			}

			luaL_error(L, "%s is not a valid method of %s", key, self->Name.data());
			return 0;
		});
	};

	int Instance::LEqual(lua_State *L, Instance *self) {
		return InvokeNativeCallback(L, [L, self] {
			const auto Other = StackValue<std::shared_ptr<Instance>>::From(L, 2);
			// Both wrappers own their allocation. Comparing them must not publish
			// detached objects or require authority to mutate the DataModel.
			return StackValue<bool>::Push(L, self && self == Other.get());
		});
	}
}
