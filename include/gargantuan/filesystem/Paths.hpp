#pragma once

#include <filesystem>

namespace gargantuan::Paths {
	std::filesystem::path GetExecutableDirectory();

	// Win32 W APIs do not all inherit std::filesystem's long-path handling.
	// This is a spelling conversion, not authorization or root confinement.
	inline std::filesystem::path GetNativePath(const std::filesystem::path &Path) {
#if defined(_WIN32)
		if (Path.is_absolute()) {
			auto Normal = Path.lexically_normal();
			Normal.make_preferred();
			const auto &Text = Normal.native();
			if (Text.starts_with(L"\\\\?\\")) return Normal;
			if (Text.starts_with(L"\\\\")) return std::filesystem::path(L"\\\\?\\UNC\\" + Text.substr(2));
			return std::filesystem::path(L"\\\\?\\" + Text);
		}
#endif
		return Path;
	}

	inline std::string ToUtf8(const std::filesystem::path &path) {
		auto utf8 = path.u8string();
		return std::string(reinterpret_cast<const char *>(utf8.data()), utf8.size());
	}
	inline std::string ToGenericUtf8(const std::filesystem::path &Path) {
		const auto Text = Path.generic_u8string();
		return std::string(reinterpret_cast<const char *>(Text.data()), Text.size());
	}
} // namespace gargantuan::Paths
