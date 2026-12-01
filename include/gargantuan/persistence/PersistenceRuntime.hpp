#pragma once

#include "gargantuan/persistence/PersistenceProvider.hpp"

#include <memory>
#include <string_view>

namespace gargantuan {
	class DataModel;
	class Script;
	class PersistenceRuntime;
	struct PersistenceResultBudget;

	// Native owners can have committed content whose bounded write sequence has
	// not yet reached Submit (e.g. immutable leaves before a CAS root). Host leave
	// must flush those owners before snapshotting ordinary in-flight mutations.
	class PersistenceWriteSource {
	public:
		virtual ~PersistenceWriteSource() = default;
		[[nodiscard]] virtual PersistenceStatus Flush() = 0;
		[[nodiscard]] virtual bool CanRetire() const noexcept { return false; }
		[[nodiscard]] virtual std::string_view GetWriteIdentity() const noexcept { return {}; }
	};

	// Native Main-domain handle. A worker never publishes directly to a handle.
	class PersistenceHandle final {
	public:
		PersistenceHandle() = default;
		PersistenceHandle(const PersistenceHandle&) = delete;
		PersistenceHandle& operator=(const PersistenceHandle&) = delete;
		const PersistenceResult& Poll() const noexcept { return Result; }
		bool Cancel();
		void ConsumePayload();
		~PersistenceHandle();

	private:
		friend class PersistenceRuntime;
		void ReleaseReservation() noexcept;
		PersistenceResult Result{.Status = PersistenceStatus::Pending};
		std::stop_source Stop;
		std::shared_ptr<PersistenceResultBudget> Budget;
		std::size_t ReservedBytes = 0;
	};

	class PersistenceRuntime final {
	public:
		static constexpr std::size_t MaximumInFlight = 32;
		static constexpr std::size_t MaximumPerOwner = 8;
		static constexpr std::size_t MaximumUnattributed = 8;
		static constexpr std::size_t MaximumCompletionsPerStep = 8;
		static constexpr std::size_t MaximumReservedResultBytes = 16 * 1024 * 1024;
		static constexpr auto DefaultDeadline = std::chrono::milliseconds(1000);
		static constexpr auto MaximumDeadline = std::chrono::milliseconds(2000);

		PersistenceRuntime(std::shared_ptr<IPersistenceProvider> Provider, std::weak_ptr<DataModel> World);
		~PersistenceRuntime();
		PersistenceRuntime(const PersistenceRuntime&) = delete;
		PersistenceRuntime& operator=(const PersistenceRuntime&) = delete;
		PersistenceCapabilities Capabilities() const;
		std::shared_ptr<PersistenceHandle> Submit(PersistenceRequest Request, std::weak_ptr<Script> Owner = {},
			std::chrono::milliseconds Timeout = DefaultDeadline);
		void Pump();
		[[nodiscard]] std::vector<std::shared_ptr<PersistenceHandle>> GetPendingWrites() const;
		// Suspend authored ticks while polling. Only an exclusive local writer
		// may use a read-back of the requested postcondition for recovery.
		[[nodiscard]] PersistenceStatus PollWriteDrain(bool ExclusiveLocal = false);
		void TrackSessionWrites();
		// Retain native owners until their unsent work can be flushed even if a
		// Terrain/domain retires first. Owners must keep only a weak runtime link.
		[[nodiscard]] bool RegisterWriteSource(std::shared_ptr<PersistenceWriteSource> Source);
		void Shutdown();

	private:
		struct State;
		std::unique_ptr<State> Runtime;
	};
}
