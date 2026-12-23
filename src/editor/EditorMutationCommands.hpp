// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorAuthoring.hpp"

namespace gargantuan::editor_detail {
	// The owner uses the same classification for Play, terrain and revision
	// gates as for dispatch. Team admission remains a separate allowlist.
	enum class ObjectEdit {
		None, ScriptSource, PropertyBatch, Transform, Property, Attribute, Extension, Custom, Structure, Tag
	};

	[[nodiscard]] ObjectEdit GetObjectEdit(std::string_view Method);
	[[nodiscard]] std::string HandleObjectEdit(ObjectEdit Edit, const EditorAuthoring &Authoring, bool HasSnapshot);

	// A successful preflight consumes Message (and therefore Command.Params)
	// before commit. The caller must return immediately.
	[[nodiscard]] std::string HandlePropertyBatch(
		const EditorCommand &Command, DataModel *World, bool HasSnapshot, std::uint64_t TeamAuthor, Json &Message
	);
}
