#include "serialization/JsonCodec.hpp"

#include "gargantuan/runtime/ProtocolInput.hpp"

#include <exception>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace gargantuan::JsonCodec {
	namespace {
		Json ParseUnique(std::string_view Encoded) {
			// Compare decoded keys and retain only open objects. A repeated
			// field could otherwise replace a valid reference or translation.
			using Event = Json::parse_event_t;
			std::vector<std::unordered_set<std::string>> Names;
			return Json::parse(Encoded, [&](int, Event Kind, Json &Value) {
				if (Kind == Event::object_start) Names.emplace_back();
				else if (Kind == Event::object_end) Names.pop_back();
				else if (Kind == Event::key && !Names.back().emplace(Value.get_ref<const std::string &>()).second)
					throw std::invalid_argument("Duplicate JSON object key");
				return true;
			});
		}

		SerializationErrorCode ClassifyValidationError(std::string_view Message) {
			if (Message.find("limit") != std::string_view::npos ||
				Message.find("length") != std::string_view::npos)
				return SerializationErrorCode::LimitExceeded;
			return SerializationErrorCode::InvalidValue;
		}
	}

	SerializationResult<Json> Parse(
		std::string_view Encoded,
		std::size_t MaximumBytes,
		std::string_view DocumentName,
		ObjectKeys Keys
	) {
		try {
			ValidateProtocolJsonDocument(Encoded, MaximumBytes);
		} catch (const std::invalid_argument &Error) {
			return SerializationFailure(
				ClassifyValidationError(Error.what()),
				std::string(DocumentName) + " JSON was rejected before parsing",
				"$",
				Error.what()
			);
		}

		try {
			auto Document = Keys == ObjectKeys::Unique ? ParseUnique(Encoded) : Json::parse(Encoded);
			ValidateTree(Document);
			return Document;
		} catch (const nlohmann::json::parse_error &Error) {
			const std::string_view Diagnostic = Error.what();
			const auto Code = Diagnostic.find("unexpected end") != std::string_view::npos
				? SerializationErrorCode::TruncatedInput
				: SerializationErrorCode::InvalidSyntax;
			return SerializationFailure(
				Code,
				std::string(DocumentName) + " contains invalid JSON syntax",
				"$",
				Error.what()
			);
		} catch (const std::invalid_argument &Error) {
			return SerializationFailure(
				ClassifyValidationError(Error.what()),
				std::string(DocumentName) + " JSON violates protocol validation",
				"$",
				Error.what()
			);
		} catch (const nlohmann::json::exception &Error) {
			return SerializationFailure(
				SerializationErrorCode::InvalidType,
				std::string(DocumentName) + " JSON has an invalid structural type",
				"$",
				Error.what()
			);
		} catch (const std::exception &Error) {
			return SerializationFailure(
				SerializationErrorCode::InternalFailure,
				std::string(DocumentName) + " JSON parsing failed",
				"$",
				Error.what()
			);
		}
	}

	SerializationResult<std::string> Encode(const Json &Value, std::string_view DocumentName) {
		try {
			return Value.dump();
		} catch (const nlohmann::json::exception &Error) {
			return SerializationFailure(
				SerializationErrorCode::InternalFailure,
				std::string(DocumentName) + " JSON encoding failed",
				"$",
				Error.what()
			);
		} catch (const std::exception &Error) {
			return SerializationFailure(
				SerializationErrorCode::InternalFailure,
				std::string(DocumentName) + " JSON encoding failed",
				"$",
				Error.what()
			);
		}
	}
}
