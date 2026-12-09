#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
    namespace ComputeDetail { struct Runtime; struct Pool; struct Job; }
    enum class ComputeStatus { Pending, Ok, Consumed, Unavailable, InvalidInput, Canceled, Retired, DeadlineExceeded,
        MemoryLimitExceeded, ModuleError, RuntimeError, InvalidOutput };
    [[nodiscard]] const char *GetComputeStatusName(ComputeStatus Status) noexcept;
    [[nodiscard]] bool IsComputeModulePath(std::string_view Path) noexcept;
    // Native capture only: bytecode must originate from the current trusted
    // compiler or an already admitted packaged ModuleScript. No source/bytecode
    // strings are accepted by the public Compute namespace.
    struct ComputeModule { std::string Path, Bytecode; };
    struct ComputeProgram { std::vector<ComputeModule> Modules; std::string Entry, Identity; };
    struct ComputeOptions {
        std::size_t Workers{1}, MemoryBytes{64u*1024u*1024u};
        std::chrono::milliseconds Deadline{250};
    };
    struct ComputeRuntimeInfo {
        std::size_t TrackedPools{},TrackedJobs{},ReservedJobs{},ReservedTransferBytes{};
        std::size_t GlobalVmSlots{},GlobalHeapReservation{},GlobalSnapshotReservation{};
    };
    struct ComputeResult {
        // Declared first so destruction releases the reservation after payloads.
        // Also retained through a consumer copy after Consume or worker drain.
        std::shared_ptr<void> Retention;
        ComputeStatus Status{ComputeStatus::Pending};
        std::shared_ptr<const std::vector<std::uint8_t>> Buffer;
        std::string ProgramIdentity, Diagnostic;
        double QueueSeconds{}, ExecutionSeconds{};
        std::size_t PeakVmBytes{};
    };
    class ComputeJob final {
    public:
        [[nodiscard]] ComputeResult Poll() const;
        [[nodiscard]] bool Cancel() noexcept;
        void Consume();
    private:
        friend class ComputePool;
        ComputeJob(std::shared_ptr<ComputeDetail::Job> State,std::weak_ptr<ComputeDetail::Pool> Issuer);
        std::shared_ptr<ComputeDetail::Job> State;
        // Main-only observation fence; never captured by the worker Job state.
        std::weak_ptr<ComputeDetail::Pool> Issuer;
    };
    class ComputePool final {
    public:
        ~ComputePool();
        [[nodiscard]] std::expected<std::shared_ptr<ComputeJob>,ComputeStatus> Submit(std::span<const std::uint8_t> Input);
        void Close() noexcept;
        [[nodiscard]] const std::string &GetIdentity() const noexcept;
    private:
        friend class ComputeRuntime;
        explicit ComputePool(std::shared_ptr<ComputeDetail::Pool> State);
        std::shared_ptr<ComputeDetail::Pool> State;
    };
    class ComputeRuntime final {
    public:
        // Per-pool/executor ceiling. The independent process ledger still owns
        // At most eight VM slots and 512 MiB across all runtime owners. The
        // default pool remains one worker; each VM still has a 64 MiB ceiling.
        static constexpr std::size_t MaximumWorkers=8;
        static constexpr std::size_t MaximumProcessHeapBytes=512u*1024u*1024u;
        static constexpr std::size_t MaximumModules=64,MaximumSnapshotBytes=4u*1024u*1024u;
        static constexpr std::size_t MaximumBufferBytes=1024u*1024u,MaximumJobs=8;
        using Capture = std::function<std::expected<ComputeProgram,ComputeStatus>()>;
        ComputeRuntime();
        ~ComputeRuntime();
        // Reserves process VM/heap/snapshot permits BEFORE invoking Main's
        // capture callback. The callback is never retained or run on a worker.
        [[nodiscard]] std::expected<std::shared_ptr<ComputePool>,ComputeStatus> CreatePool(
            ComputeOptions Options, Capture CaptureProgram, std::function<bool()> OwnerCurrent={});
        void Pump();
        void Shutdown();
        [[nodiscard]] bool IsStopped() const noexcept;
        [[nodiscard]] ComputeRuntimeInfo GetInfo() const;
    private:
        std::shared_ptr<ComputeDetail::Runtime> State;
    };
}
