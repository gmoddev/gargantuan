// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "host/player/PrivateServerChannel.hpp"
#include "packaging/PrivateServerSnapshot.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
    using namespace gargantuan;
    void Require(bool Value, const char *Message) {
        if (!Value) throw std::runtime_error(Message);
    }
    void LaunchHelp(const std::filesystem::path &Executable, const char *Case) {
        const auto ParentWorkingDirectory = std::filesystem::current_path();
        host::PrivateServerChannel Channel;
        const auto Text = Paths::ToUtf8(Executable);
        SetLastError(ERROR_SUCCESS);
        try { Channel.Start(Executable, {Text.c_str(), "--help", nullptr}, {}); }
        catch (SessionAdmissionFailure Failure) {
            const auto Error = GetLastError();
            std::cerr << "[Package:PrivateServerSnapshot] Case=" << Case << " CreateFailed=1 Win32Error=" << Error
                << " Admission=" << static_cast<unsigned>(Failure) << '\n';
            throw;
        }
        const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        std::array<std::byte, 4096> Buffer{};
        int Code = -1;
        while (!Channel.Exited(&Code) && std::chrono::steady_clock::now() < Deadline) {
            try { (void)Channel.Read(Buffer); }
            catch (SessionAdmissionFailure) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const bool Exited = Channel.Exited(&Code);
        Require(std::filesystem::current_path() == ParentWorkingDirectory, "Child launch changed the parent's working directory");
        std::cout << "[Package:PrivateServerSnapshot] Case=" << Case << " Exited=" << Exited
            << " ExitCode=" << static_cast<std::uint32_t>(Code) << '\n';
        Require(Exited && Code == 0, "Owned server help launch failed or exceeded its deadline");
    }
    struct OwnedRoot {
        std::filesystem::path Path;
        bool Created = false;
        ~OwnedRoot() {
            if (Created) {
                std::error_code Error;
                std::filesystem::remove_all(Paths::GetNativePath(Path), Error);
            }
        }
    };
}

int main(int Count, char **Arguments) {
    const char *Phase = "Arguments";
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    try {
        Require(Count == 4, "Expected admitted Server, paired Player and fresh owned output");
        Require(SDL_Init(0), "SDL initialization failed");
        struct SdlLifetime { ~SdlLifetime() { SDL_Quit(); } } Sdl;
        BootstrapNativeRuntimeSchema();
        const auto Server = std::filesystem::absolute(Arguments[1]).lexically_normal();
        const auto Client = std::filesystem::absolute(Arguments[2]).lexically_normal();
        OwnedRoot Output{std::filesystem::absolute(Arguments[3]).lexically_normal()};
        Require(!std::filesystem::exists(Paths::GetNativePath(Output.Path)), "Output must be a fresh owned directory");
        Output.Created = std::filesystem::create_directory(Paths::GetNativePath(Output.Path));
        Require(Output.Created, "Could not create owned output");
        auto Profile = Output.Path / "Profile";
        while (Profile.native().size() <= 300) Profile /= "bounded-profile-segment";
        std::filesystem::create_directories(Paths::GetNativePath(Profile));
        Phase = "PairedAdmission";
        std::vector<PackageDiagnostic> Diagnostics;
        const auto Player = PackageBuilder::Load(Client, Diagnostics);
        Require(Player.has_value(), "Paired Player was not admitted");
        Diagnostics.clear();
        const auto Inspection = PackageBuilder::Inspect(Server, Diagnostics);
        Require(Inspection.has_value(), "Server manifest was not admitted");
        Phase = "ShortChildLaunch";
        LaunchHelp(Server / "GargantuanServer.exe", "ShortBaseline");
        bool Denied = false;
        try {
            (void)PrivateServerSnapshot::Stage(Server, std::string(64, '0'), Player->Inspection, Profile, {}, {});
        } catch (const std::exception &) { Denied = true; }
        Require(Denied, "Forged manifest was accepted");
        Phase = "LongSnapshot";
        auto Snapshot = PrivateServerSnapshot::Stage(Server, Inspection->ManifestSha256, Player->Inspection, Profile, {}, {});
        const auto SnapshotRoot = Snapshot->Root;
        Require(SnapshotRoot.parent_path() == Paths::GetNativePath(Profile), "Snapshot escaped the logical profile");
        Require(SnapshotRoot.native().size() > 300, "Regression did not exercise a long runtime snapshot");
        const auto Validated = PackageBuilder::Validate(SnapshotRoot, PackageAudience::Trusted,
            {.ExpectedManifestSha256 = Inspection->ManifestSha256});
        Require(std::none_of(Validated.begin(), Validated.end(), [](const auto &Item) {
            return Item.Severity == PackageDiagnosticSeverity::Error;
        }), "Long snapshot did not retain exact package admission");
        {
            Phase = "OwnedChildLaunch";
            // Exercise the production owned job, executable and current-directory
            // launch path. Full server startup remains the installed session gate.
            LaunchHelp(SnapshotRoot / "GargantuanServer.exe", "LongSnapshot");
        }
        Phase = "SnapshotCleanup";
        Snapshot.reset();
        Require(!std::filesystem::exists(SnapshotRoot), "Owned long snapshot was not removed");
        std::cout << "[Package:PrivateServerSnapshot] Long profile, exact admission, owned launch and cleanup passed\n";
        return 0;
    } catch (...) {
        // Never print raw package, environment, trust-store or private pipe data.
        std::cerr << "[Package:PrivateServerSnapshot] Failed phase=" << Phase << '\n';
        return 1;
    }
}
