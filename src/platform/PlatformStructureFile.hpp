// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace gargantuan::platform_detail {
	// Private trusted-provider read. The only leaf is a fixed data filename;
	// neither a Workshop author nor Luau supplies a path. Traverse with native
	// no-follow handles, bound the copied bytes, then validate the owned snapshot.
	inline std::optional<std::string> ReadStructureFile(const std::filesystem::path &Root) {
		if (!Root.is_absolute() || Root.native().size() > 32700) return {};
		const auto Path = Root / "structure.gwstructure.json";
		for (const auto &Part : Path.relative_path()) if (Part.empty() || Part == "." || Part == "..") return {};
#ifdef _WIN32
		struct Handle {
			HANDLE Value;
			~Handle() { if (Value != INVALID_HANDLE_VALUE) CloseHandle(Value); }
			Handle(HANDLE Value) : Value(Value) {}
			Handle(Handle &&Other) noexcept : Value(std::exchange(Other.Value, INVALID_HANDLE_VALUE)) {}
			Handle(const Handle &) = delete;
		};
		std::vector<Handle> Ancestors;
		auto Current = Path.root_path();
		const auto Relative = Path.relative_path();
		for (auto Part = Relative.begin(); Part != Relative.end(); ++Part) {
			const auto &Name = Part->native();
			if (Name.empty() || Name.find(L':') != Name.npos || Name.back() == L'.' || Name.back() == L' ') return {};
			Current /= *Part;
			const bool Leaf = std::next(Part) == Relative.end();
			Handle File(CreateFileW(Current.c_str(), Leaf ? GENERIC_READ : FILE_READ_ATTRIBUTES,
				FILE_SHARE_READ | (Leaf ? 0 : FILE_SHARE_WRITE), nullptr, OPEN_EXISTING,
				FILE_FLAG_OPEN_REPARSE_POINT | (Leaf ? 0 : FILE_FLAG_BACKUP_SEMANTICS), nullptr));
			BY_HANDLE_FILE_INFORMATION Info{};
			if (File.Value == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(File.Value, &Info) ||
				(Info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || ((Info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == Leaf) return {};
			if (!Leaf) { Ancestors.push_back(std::move(File)); continue; }
			if (GetFileType(File.Value) != FILE_TYPE_DISK || Info.nNumberOfLinks != 1 || Info.nFileSizeHigh || !Info.nFileSizeLow || Info.nFileSizeLow > 1'048'576) return {};
			std::string Bytes(Info.nFileSizeLow, '\0'); DWORD Count = 0;
			if (!ReadFile(File.Value, Bytes.data(), Info.nFileSizeLow, &Count, nullptr) || Count != Info.nFileSizeLow) return {};
			return Bytes;
		}
#else
		struct Handle {
			int Value;
			~Handle() { if (Value >= 0) close(Value); }
		} Directory{open(Path.root_path().c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY)};
		if (Directory.Value < 0) return {};
		const auto Relative = Path.relative_path();
		for (auto Part = Relative.begin(); Part != Relative.end(); ++Part) {
			const bool Leaf = std::next(Part) == Relative.end();
			const int Next = openat(Directory.Value, Part->c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | (Leaf ? O_NONBLOCK : O_DIRECTORY));
			if (Next < 0) return {};
			close(Directory.Value); Directory.Value = Next;
		}
		struct stat Before{};
		if (fstat(Directory.Value, &Before) || !S_ISREG(Before.st_mode) || Before.st_nlink != 1 || Before.st_size <= 0 || Before.st_size > 1'048'576) return {};
		std::string Bytes(static_cast<std::size_t>(Before.st_size), '\0');
		std::size_t Offset = 0;
		while (Offset < Bytes.size()) {
			const auto Count = read(Directory.Value, Bytes.data() + Offset, Bytes.size() - Offset);
			if (Count < 0 && errno == EINTR) continue;
			if (Count <= 0) return {};
			Offset += static_cast<std::size_t>(Count);
		}
		struct stat After{};
		if (fstat(Directory.Value, &After) || Before.st_size != After.st_size || Before.st_mtime != After.st_mtime || Before.st_ctime != After.st_ctime) return {};
		return Bytes;
#endif
		return {};
	}
}
