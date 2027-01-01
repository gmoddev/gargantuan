#include "host/common/PackagedHost.hpp"

#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "packaging/NativeRelease.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace gargantuan::host {
	namespace {
		std::optional<std::string> NativeReleaseBinding() {
			// A template is unbound. An exported game's native image pins the exact managed build.
			// Volatile ensures the compiler reads the installed field even with whole-program optimization.
			static const volatile char Field[] =
				"Gargantuan.StandardRelease.v1/----------------------------------------------------------------/";
			static_assert(sizeof(Field) == release::BindingPrefix.size() + release::BindingLength + 2);
			std::string Binding(release::BindingLength, release::Unbound);
			for (std::size_t Index = 0; Index < Binding.size(); ++Index)
				Binding[Index] = Field[release::BindingPrefix.size() + Index];
			if (Binding == std::string(release::BindingLength, release::Unbound)) return std::nullopt;
			return Binding;
		}
	}

	void ReportPackagedRuntimeDiagnostic(std::string Code, std::string Message) {
		if (Code != "Information") std::cerr << "[Runtime:Diagnostic] [" << Code << "] " << Message << '\n';
	}

	std::optional<network::TransportEndpoint> ParseEndpoint(std::string_view Value) {
		if (Value.empty() || Value.size() > network::MaximumTransportEndpointBytes) return std::nullopt;
		std::string Host;
		std::string PortText;
		if (Value.front() == '[') {
			const auto End = Value.find(']');
			if (End == std::string_view::npos || End + 2 > Value.size() || Value[End + 1] != ':') return std::nullopt;
			Host = Value.substr(1, End - 1);
			PortText = Value.substr(End + 2);
		} else {
			const auto Separator = Value.rfind(':');
			if (Separator == std::string_view::npos) return std::nullopt;
			Host = Value.substr(0, Separator);
			PortText = Value.substr(Separator + 1);
		}
		if (Host.empty() || PortText.empty()) return std::nullopt;
		std::uint32_t Port = 0;
		for (const auto Character : PortText) {
			if (Character < '0' || Character > '9' || Port > 6553) return std::nullopt;
			Port = Port * 10 + static_cast<std::uint32_t>(Character - '0');
			if (Port > 65535) return std::nullopt;
		}
		network::TransportEndpoint Result{std::move(Host), static_cast<std::uint16_t>(Port)};
		return Result.IsValid() ? std::optional(std::move(Result)) : std::nullopt;
	}

	namespace {
		void ValidateNativeRuntimeClosure(const std::filesystem::path &RuntimeRoot) {
#if defined(_WIN32)
			const auto CanonicalRoot = std::filesystem::weakly_canonical(RuntimeRoot);
			std::wstring SystemPath(32'768, L'\0');
			const auto SystemLength = GetSystemDirectoryW(SystemPath.data(), static_cast<UINT>(SystemPath.size()));
			if (SystemLength == 0 || SystemLength >= SystemPath.size())
				throw std::runtime_error("the system runtime directory is unavailable");
			SystemPath.resize(SystemLength);
			const auto VerifyLocation = [&](HMODULE Module, const std::filesystem::path &ExpectedRoot) {
				std::wstring Buffer(32'768, L'\0');
				const auto Length = Module ? GetModuleFileNameW(Module, Buffer.data(), static_cast<DWORD>(Buffer.size())) : 0;
				if (Length == 0 || Length == Buffer.size())
					throw std::runtime_error("a required native runtime module is unavailable");
				Buffer.resize(Length);
				if (!std::filesystem::equivalent(std::filesystem::path(Buffer).parent_path(), ExpectedRoot))
					throw std::runtime_error("a native module was loaded outside its required directory");
			};
			VerifyLocation(GetModuleHandleW(L"SDL3.dll"), CanonicalRoot);
			for (const auto *Name : {L"MSVCP140.dll", L"VCRUNTIME140.dll", L"VCRUNTIME140_1.dll"})
				VerifyLocation(GetModuleHandleW(Name), SystemPath);
			for (const auto *Name : {L"libcrypto-3-x64.dll", L"libcrypto-3-arm64.dll", L"libcrypto-3.dll"})
				if (const auto Module = GetModuleHandleW(Name)) VerifyLocation(Module, CanonicalRoot);
#else
			(void)RuntimeRoot;
#endif
		}
	}

	std::optional<RuntimePackagePayload> BootstrapPackagedRuntime(
		const std::filesystem::path &PackageRoot,
		const std::filesystem::path &RuntimeRoot,
		std::string_view HostName,
		int &ExitCode,
		const RuntimeDistributionAdmission &Admission,
		PackageRuntimeLoadMode Mode
	) {
		std::vector<PackageDiagnostic> Diagnostics;
		auto Installed = Admission;
		Installed.NativeReleaseBinding = NativeReleaseBinding();
		auto Payload = PackageBuilder::Load(PackageRoot, Diagnostics, Installed, Mode);
		if (!Payload) {
			std::cerr << HostName << " could not validate this game package.\n";
			for (const auto &Diagnostic : Diagnostics)
				if (Diagnostic.Severity == PackageDiagnosticSeverity::Error)
					std::cerr << "[Package:" << Diagnostic.Category << "] " << Diagnostic.Code
						<< " - " << Diagnostic.Message << '\n';
			ExitCode = 3;
			return std::nullopt;
		}
		if (Payload->Inspection.Audience == PackageAudience::DistributedPlayer && HostName != "GargantuanPlayer") {
			std::cerr << "[Package:Audience] This package requires the Player host.\n";
			ExitCode = 3;
			return std::nullopt;
		}
		try {
			ValidateNativeRuntimeClosure(RuntimeRoot);
		} catch (const std::exception &) {
			std::cerr << HostName << " could not establish its packaged native runtime closure.\n";
			ExitCode = 4;
			return std::nullopt;
		}
		try {
			BootstrapPackagedRuntimeSchema(Payload->PreRunSource);
		} catch (const std::exception &) {
			std::cerr << HostName << " could not initialize the packaged runtime schema.\n";
			ExitCode = 5;
			return std::nullopt;
		}
		return Payload;
	}
}
