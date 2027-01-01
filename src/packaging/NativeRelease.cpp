// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "NativeRelease.hpp"

#include "gargantuan/packaging/RuntimeDistribution.hpp"

#include <array>
#include <fstream>
#include <optional>

#ifdef _WIN32
#include <mutex>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <imagehlp.h>
#endif

namespace gargantuan::release {
	namespace {
		[[noreturn]] void InvalidTemplate() {
			throw RuntimeDistributionError("InvalidReleaseTemplate",
				"Standard requires a current, unsigned Player or Server export template. Reinstall the matching runtime SDK.");
		}
	}

	void FillReleaseTemplate(const std::filesystem::path &Template, std::string_view Binding) {
		// Only after the private staged file matched the native SDK inventory and role capability.
		// A single fixed-width data field is reserved by PackagedHost. No resizing or relinking.
		if (Binding.size() != BindingLength) InvalidTemplate();
#ifdef _WIN32
		{
			// ImageHlp requires serialization. Never invalidate a pre-existing embedded signature.
			static std::mutex ImageHlp;
			const std::scoped_lock Guard(ImageHlp);
			const HANDLE Image = CreateFileW(Template.c_str(), GENERIC_READ, FILE_SHARE_READ,
				nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (Image == INVALID_HANDLE_VALUE) InvalidTemplate();
			DWORD Count = 0;
			const bool Inspected = ImageEnumerateCertificates(Image, CERT_SECTION_TYPE_ANY, &Count, nullptr, 0);
			if (!CloseHandle(Image) || !Inspected || Count) InvalidTemplate();
		}
#elif defined(__APPLE__)
		// A signed Mach-O image needs a platform-specific finalization and verification procedure.
		throw RuntimeDistributionError("UnsupportedReleaseTemplate",
			"Standard template binding is not qualified on macOS. Use Advanced with a provisioned manifest digest.");
#endif
		std::fstream File(Template, std::ios::in | std::ios::out | std::ios::binary);
		if (!File) InvalidTemplate();
		const auto Field = std::string(BindingPrefix) + std::string(BindingLength, Unbound) + '/';
		std::array<char, 64 * 1024> Buffer;
		std::optional<std::streamoff> Position;
		std::streamoff Base = 0;
		std::size_t Overlap = 0;
		while (File) {
			File.read(Buffer.data() + Overlap, static_cast<std::streamsize>(Buffer.size() - Overlap));
			const auto Count = File.gcount();
			if (Count < 0) InvalidTemplate();
			const std::string_view Window(Buffer.data(), Overlap + static_cast<std::size_t>(Count));
			const auto Start = Window.find(Field);
			if (Start != std::string_view::npos) {
				if (Position || Window.find(Field, Start + 1) != std::string_view::npos) InvalidTemplate();
				Position = Base + static_cast<std::streamoff>(Start + BindingPrefix.size());
			}
			if (File.eof()) break;
			Overlap = Field.size() - 1;
			if (Window.size() < Overlap) InvalidTemplate();
			Base += static_cast<std::streamoff>(Window.size() - Overlap);
			std::char_traits<char>::move(Buffer.data(), Window.data() + Window.size() - Overlap, Overlap);
		}
		if (!Position || !File.eof() || File.bad()) InvalidTemplate();
		File.clear();
		File.seekp(*Position);
		File.write(Binding.data(), static_cast<std::streamsize>(Binding.size()));
		File.close();
		if (!File) InvalidTemplate();
	}
}
