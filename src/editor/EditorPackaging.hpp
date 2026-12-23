// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace gargantuan::editor_detail {
	struct EditorCommand;

	// Borrowed only during synchronous policy inspection or snapshot capture.
	struct PackageSource final {
		const std::optional<Project> &CurrentProject;
		const std::shared_ptr<DataModel> &World;
		std::uint64_t PersistedRevision;
	};

	[[nodiscard]] std::string InspectPackagePolicy(const EditorCommand &Command, const PackageSource &Source);

	class PackageJob final {
	  public:
		~PackageJob();
		[[nodiscard]] bool Complete() const;
		[[nodiscard]] static std::string Start(
			const EditorCommand &Command, const PackageSource &Source, const std::optional<std::string> &ActivePreRunSource,
			std::unique_ptr<PackageJob> &Active, std::uint64_t &NextId
		);
		[[nodiscard]] static std::string PollOrCancel(const EditorCommand &Command, PackageJob *Active);

	  private:
		void Launch(PackageBuildRequest Request);

		std::uint64_t Id = 0;
		std::uint64_t CapturedRevision = 0;
		bool CapturedUnsavedChanges = false;
		std::atomic<PackagePhase> Phase{PackagePhase::Snapshot};
		PackageCancellationToken Cancellation;
		PackageBuildResult Result;
		// Destroy first so the worker joins before any referenced storage retires.
		std::jthread Worker;
	};
}
