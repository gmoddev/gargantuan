// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include <string>

namespace gargantuan {
	class DataModel;
	class InstanceProperty;
	struct ScriptSecurityContext;

	namespace editor_detail {
		struct EditorCommand;

		// Discovery and SetPropertyBatch must use the same effective eligibility.
		[[nodiscard]] bool AtomicBatchWritable(const InstanceProperty &Property, const ScriptSecurityContext &Security);
		[[nodiscard]] std::string GetEditorSchema(const EditorCommand &Command, const DataModel *World);
	}
}
