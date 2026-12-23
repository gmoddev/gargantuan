// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorPlayCommands.hpp"

#include "gargantuan/platform/HostEvent.hpp"
#include "gargantuan/services/InputService.hpp"

#include <cmath>
#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <utility>
#include <variant>

namespace gargantuan {
	using editor_detail::DecodeCanonicalDecimal;
	using editor_detail::Json;
	using JsonCodec::HasOnlyFields;

	namespace {
		[[nodiscard]] constexpr bool IsPlayPhysicalKey(std::uint32_t Value) {
			return Value == static_cast<std::uint32_t>(PhysicalKey::Unknown) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::A) && Value <= static_cast<std::uint32_t>(PhysicalKey::Space)) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::Right) && Value <= static_cast<std::uint32_t>(PhysicalKey::Up)) ||
				(Value >= static_cast<std::uint32_t>(PhysicalKey::LeftControl) && Value <= static_cast<std::uint32_t>(PhysicalKey::RightMeta));
		}

		[[nodiscard]] constexpr bool IsPlayLogicalKey(std::uint32_t Value) {
			return Value == static_cast<std::uint32_t>(LogicalKey::Backspace) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Tab) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::Clear) && Value <= static_cast<std::uint32_t>(LogicalKey::Return)) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Pause) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Escape) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Space) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::QuotedDouble) && Value <= static_cast<std::uint32_t>(LogicalKey::At)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::LeftBracket) && Value <= static_cast<std::uint32_t>(LogicalKey::Delete)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::KeypadZero) && Value <= static_cast<std::uint32_t>(LogicalKey::F15)) ||
				(Value >= static_cast<std::uint32_t>(LogicalKey::NumLock) && Value <= static_cast<std::uint32_t>(LogicalKey::Undo)) ||
				Value == static_cast<std::uint32_t>(LogicalKey::Unknown);
		}

		struct InputError {
			const char *Code;
			const char *Message;
		};
		using DecodedEvent = std::expected<HostEvent, InputError>;

		std::unexpected<InputError> Malformed(const char *Message) {
			return std::unexpected(InputError{"MalformedRequest", Message});
		}

		std::unexpected<InputError> Invalid(const char *Message) {
			return std::unexpected(InputError{"InvalidPlayInput", Message});
		}

		std::optional<ButtonState> DecodeState(std::string_view Value) {
			if (Value == "Pressed") return ButtonState::Pressed;
			if (Value == "Released") return ButtonState::Released;
			return std::nullopt;
		}

		DecodedEvent DecodeKey(const Json &Params) {
			if (!Params.contains("Physical") || !Params["Physical"].is_number_unsigned() ||
				!Params.contains("Logical") || !Params["Logical"].is_number_unsigned() ||
				!Params.contains("State") || !Params["State"].is_string())
				return Malformed("Key input fields are malformed");
			const auto Physical = JsonCodec::DecodeUnsigned32(Params["Physical"]);
			const auto Logical = JsonCodec::DecodeUnsigned32(Params["Logical"]);
			const auto Modifiers = Params.contains("Modifiers") ? JsonCodec::DecodeUnsigned32(Params["Modifiers"])
				: std::optional<std::uint32_t>{0};
			const auto State = DecodeState(Params["State"].get_ref<const std::string &>());
			if (!Physical || !Logical || !Modifiers || *Modifiers > 63 ||
				!IsPlayPhysicalKey(*Physical) || !IsPlayLogicalKey(*Logical) || !State)
				return Invalid("Key input is outside the closed HostEvent vocabulary");
			const auto Repeat = Params.find("Repeat");
			if (Repeat != Params.end() && !Repeat->is_boolean())
				return Malformed("EditorHost JSON fields are malformed");
			return KeyEvent{
				{1}, static_cast<PhysicalKey>(*Physical), static_cast<LogicalKey>(*Logical),
				static_cast<KeyModifier>(*Modifiers), *State, Repeat != Params.end() && Repeat->get<bool>(),
			};
		}

		std::optional<HostPoint> DecodePoint(const Json &Params, const char *X, const char *Y) {
			const auto First = Params.find(X);
			const auto Second = Params.find(Y);
			if (First == Params.end() || !First->is_number() || Second == Params.end() || !Second->is_number())
				return std::nullopt;
			return HostPoint{First->get<float>(), Second->get<float>()};
		}

		bool Finite(HostPoint Point) {
			return std::isfinite(Point.X) && std::isfinite(Point.Y);
		}

		DecodedEvent DecodePointerButton(const Json &Params) {
			const auto Position = DecodePoint(Params, "X", "Y");
			if (!Params.contains("Button") || !Params["Button"].is_string() ||
				!Params.contains("State") || !Params["State"].is_string() || !Position)
				return Malformed("Pointer-button input fields are malformed");
			const auto Button = magic_enum::enum_cast<PointerButton>(Params["Button"].get_ref<const std::string &>());
			const auto State = DecodeState(Params["State"].get_ref<const std::string &>());
			if (!Button || !State || !Finite(*Position))
				return Invalid("Pointer-button input is outside the closed HostEvent vocabulary");
			return PointerButtonEvent{{1}, *Button, *State, *Position};
		}

		DecodedEvent DecodeMotion(const Json &Params, std::string_view Type) {
			if (Type == "Touch" && (!Params.contains("PointerId") || !Params["PointerId"].is_number_unsigned() ||
				!Params.contains("Action") || !Params["Action"].is_string()))
				return Malformed("Touch input fields are malformed");
			const auto Position = DecodePoint(Params, "X", "Y");
			const auto Delta = DecodePoint(Params, "DeltaX", "DeltaY");
			if (!Position || !Delta || !Finite(*Position) || !Finite(*Delta)) {
				if (Type == "Wheel") return Invalid("Wheel input must be finite");
				if (Type == "Touch") return Invalid("Touch input must be finite");
				return Invalid("Pointer input must be finite");
			}
			if (Type == "PointerMove") return PointerMoveEvent{{1}, *Position, *Delta};
			if (Type == "Wheel") return WheelEvent{{1}, *Position, *Delta};
			const auto Pointer = JsonCodec::DecodeUnsigned32(Params["PointerId"]);
			const auto Action = magic_enum::enum_cast<TouchPointerAction>(Params["Action"].get_ref<const std::string &>());
			if (!Pointer || *Pointer == 0 || !Action)
				return Invalid("Touch identity or action is invalid");
			return TouchPointerEvent{{*Pointer}, *Position, *Delta, *Action};
		}

		DecodedEvent DecodeEvent(const Json &Params) {
			const auto &Type = Params["Type"].get_ref<const std::string &>();
			if (Type == "Focus") {
				if (!Params.contains("Focused") || !Params["Focused"].is_boolean())
					return Malformed("Focus input requires Focused");
				return FocusEvent{Params["Focused"].get<bool>()};
			}
			if (Type == "Key") return DecodeKey(Params);
			if (Type == "PointerButton") return DecodePointerButton(Params);
			if (Type == "PointerMove" || Type == "Wheel" || Type == "Touch") return DecodeMotion(Params, Type);
			if (Type == "TextInput") {
				if (!Params.contains("Text") || !Params["Text"].is_string())
					return Malformed("TextInput requires Text");
				const auto Text = BoundedUtf8::From(Params["Text"].get_ref<const std::string &>());
				if (!Text) return Invalid("TextInput is invalid UTF-8 or exceeds its bound");
				return TextInputEvent{{1}, *Text};
			}
			if (Type == "TextEditing") {
				if (!Params.contains("Text") || !Params["Text"].is_string() ||
					!Params.contains("SelectionStart") || !Params["SelectionStart"].is_number_integer() ||
					!Params.contains("SelectionLength") || !Params["SelectionLength"].is_number_integer())
					return Malformed("TextEditing fields are malformed");
				const auto Text = BoundedCompositionUtf8::From(Params["Text"].get_ref<const std::string &>());
				const auto Start = Params["SelectionStart"].get<std::int64_t>();
				const auto Length = Params["SelectionLength"].get<std::int64_t>();
				if (!Text || Start < 0 || Start > std::numeric_limits<std::int32_t>::max() ||
					Length < 0 || Length > std::numeric_limits<std::int32_t>::max())
					return Invalid("TextEditing is outside the bounded composition vocabulary");
				return TextEditingEvent{{1}, *Text, static_cast<std::int32_t>(Start), static_cast<std::int32_t>(Length)};
			}
			return Invalid("Input Type is unsupported");
		}

		Json EncodePlayInputSnapshot(const std::shared_ptr<DataModel> &RuntimeWorld, InputService &Input) {
			const auto Snapshot = Input.Inspect();
			const auto EncodeId = [](ObjectId Id) -> Json {
				return Id.IsValid() ? Json(JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Id))) : Json(nullptr);
			};
			const auto Label = [&](ObjectId Id) -> std::string {
				const auto Object = ObjectRegistry::Get().Lookup(Id);
				if (!Object || Object->GetReplicationScopeId() != RuntimeWorld->GetObjectId()) return {};
				const auto &Name = Object->GetName();
				// Labels are presentation only. Never truncate a UTF-8 sequence or use a label as identity.
				return Name.size() <= 256 ? Name : "[name exceeds inspection limit]";
			};
			Json Result = {
				{"Version", 1}, {"Scope", EncodeId(RuntimeWorld->GetObjectId())},
				{"Revision", Snapshot.Stats.Revision}, {"MemoryBytes", Snapshot.Stats.MemoryBytes},
				{"Modifiers", Snapshot.Modifiers}, {"PressedKeys", Snapshot.PressedKeys},
				{"Contexts", Json::array()}, {"Actions", Json::array()}, {"Bindings", Json::array()},
				{"ValidationErrors", Input.GetValidationErrors()},
			};
			auto &Contexts = Result["Contexts"];
			Contexts.get_ref<Json::array_t &>().reserve(Snapshot.Contexts.size());
			for (const auto &Context : Snapshot.Contexts) Contexts.push_back({
				{"Id", EncodeId(Context.Id)}, {"Name", Label(Context.Id)},
				{"Enabled", Context.Enabled}, {"Priority", Context.Priority}, {"Consume", Context.Consume},
			});
			auto &Actions = Result["Actions"];
			Actions.get_ref<Json::array_t &>().reserve(Snapshot.Actions.size());
			for (const auto &Action : Snapshot.Actions) Actions.push_back({
				{"Id", EncodeId(Action.Definition.Id)}, {"Context", EncodeId(Action.Definition.Context)},
				{"Name", Label(Action.Definition.Id)},
				{"Enabled", Action.Definition.Enabled}, {"Type", magic_enum::enum_name(Action.Definition.ValueType)},
				{"Down", Action.State.Down}, {"Value", Action.State.Value},
				{"Vector", {{"X", Action.State.X}, {"Y", Action.State.Y}}},
				{"LastTransition", Action.State.LastTransition},
				{"LastReason", magic_enum::enum_name(Action.State.LastReason)},
			});
			auto &Bindings = Result["Bindings"];
			Bindings.get_ref<Json::array_t &>().reserve(Snapshot.Bindings.size());
			for (const auto &Binding : Snapshot.Bindings) Bindings.push_back({
				{"Id", EncodeId(Binding.Definition.Id)}, {"Action", EncodeId(Binding.Definition.Action)},
				{"Name", Label(Binding.Definition.Id)},
				{"Enabled", Binding.Definition.Enabled}, {"Type", magic_enum::enum_name(Binding.Definition.InputKind)},
				{"Code", Binding.Definition.Code}, {"Modifiers", Binding.Definition.Modifiers},
				{"ExactModifiers", Binding.Definition.ExactModifiers},
				{"Priority", Binding.Definition.Priority}, {"Consume", Binding.Definition.Consume},
				{"Matched", Binding.Matched}, {"Active", Binding.Active},
				{"Suppressed", Binding.Suppressed}, {"Eligible", Binding.Eligible},
				{"WinningContext", EncodeId(Binding.WinningContext)},
			});
			return Result;
		}
	}

	std::string EditorHost::PlayCommands::InspectInput(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Input inspection requires ReadDataModel");
		if (!HasOnlyFields(Params, {"PlaySessionId"}) || !Params.contains("PlaySessionId"))
			return Command.Fail("MalformedRequest", "GetPlayInputSnapshot requires PlaySessionId");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		if (!Id)
			return Command.Fail("MalformedRequest", "PlaySessionId is invalid");
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "PlaySessionId is not active");
		if (Session->GetState() != PlaySessionState::Running)
			return Command.Fail("PlaySessionNotRunning", "Input inspection requires a running session");
		const auto RuntimeWorld = Session->GetWorld();
		const auto Input = Session->GetInputForInspection();
		if (!Input)
			return Command.Fail("InputInspectionUnavailable", "Runtime input service is unavailable");
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)},
			{"Snapshot", EncodePlayInputSnapshot(RuntimeWorld, *Input)},
		});
	}

	std::string EditorHost::PlayCommands::SendInput(EditorHost &Host, const CommandType &Command) {
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::ViewportControl))
			return Command.Fail("Unauthorized", "Play input requires ViewportControl");
		if (!HasOnlyFields(Params, {"PlaySessionId", "Type", "Focused", "Physical", "Logical", "State", "Repeat",
			"Modifiers", "Button", "X", "Y", "DeltaX", "DeltaY", "PointerId", "Action", "Text",
			"SelectionStart", "SelectionLength"}) ||
			!Params.contains("PlaySessionId") || !Params.contains("Type") || !Params["Type"].is_string())
			return Command.Fail("MalformedRequest", "SendPlayInput fields are malformed");
		const auto Id = DecodeCanonicalDecimal(Params["PlaySessionId"]);
		auto *Session = GetSession(Host, Id);
		if (!Session)
			return Command.Fail("StalePlaySession", "PlaySessionId is not active");

		const auto Event = DecodeEvent(Params);
		if (!Event) return Command.Fail(Event.error().Code, Event.error().Message);
		const auto InputResult = Session->ProcessEvent(*Event);
		Json RelativePointerMode = nullptr;
		Json TextInputState = nullptr;
		if (InputResult.Command) {
			if (const auto *Relative = std::get_if<SetRelativePointerMode>(&*InputResult.Command))
				RelativePointerMode = Relative->Enabled;
			if (const auto *TextInput = std::get_if<SetTextInputState>(&*InputResult.Command))
				TextInputState = {
					{"Active", TextInput->Active}, {"Secure", TextInput->Secure},
					{"Multiline", TextInput->Multiline}, {"AutocorrectEnabled", TextInput->AutocorrectEnabled},
					{"X", TextInput->X}, {"Y", TextInput->Y},
					{"Width", TextInput->Width}, {"Height", TextInput->Height}, {"Cursor", TextInput->Cursor},
				};
		}
		return Command.Reply({
			{"PlaySessionId", std::to_string(*Id)}, {"Accepted", true},
			{"RelativePointerMode", std::move(RelativePointerMode)}, {"TextInputState", std::move(TextInputState)},
		});
	}
}
