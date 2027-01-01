// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include <filesystem>
#include <string_view>

namespace gargantuan::release {
	// This is an SDK template field, filled only in the private copy of an unsigned game host.
	// The native runtime reads this data from its own image, never from an adjacent file.
	inline constexpr std::string_view BindingPrefix = "Gargantuan.StandardRelease.v1/";
	inline constexpr std::size_t BindingLength = 64;
	inline constexpr char Unbound = '-';

	void FillReleaseTemplate(const std::filesystem::path &Template, std::string_view Binding);
}
