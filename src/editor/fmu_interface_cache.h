// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_FMU_INTERFACE_CACHE_H_
#define VECOSIM_EDITOR_FMU_INTERFACE_CACHE_H_

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>

#include "fmi/fmu_interface.h"
#include "report/report.h"

namespace vecosim::editor {

/**
 * @brief The outcome of reading one FMU's interface: the interface, or the error why it cannot be read.
 */
struct InterfaceResult {
    std::shared_ptr<const fmi::FmuInterface> fmu_interface;  ///< The interface; null if it cannot be read.
    std::optional<report::Report> error;                     ///< Why it cannot be read; set exactly when fmu_interface is null.
};

/**
 * @brief Reads the interfaces of FMU files on a worker thread of its own and keeps them in memory.
 *
 * Entries are keyed by the FMU path as given (the absolute path in generic form, as in ssp::SsdComponent::source),
 * the file size and its modification time: a request for a file that has not changed since it was read is answered
 * from memory without a callback; a changed, new or vanished file is read again. Requests for a file that is still
 * waiting are coalesced. Reading never blocks the caller, as FMUs can sit on slow network drives.
 *
 * Qt-free; the GUI re-posts the callback to its own thread with a queued call. Destroying the cache drops waiting
 * requests, lets a read in progress finish without its callback, and joins the worker; a callback that was already
 * under way may still run until the destructor returns, so whatever it uses must outlive the cache.
 */
class FmuInterfaceCache {
   public:
    /**
     * @brief Called on the worker thread when a file's interface was read for the first time, again after the file
     * changed, or when it cannot be read (also when it vanished). Must not throw and must not destroy the cache.
     */
    using ReadyCallback = std::function<void(const std::string& fmu, const InterfaceResult& result)>;

    /// Reads one interface; fmi::ReadFmuInterface() by default, replaceable in tests. Throws on errors.
    using Reader = std::function<fmi::FmuInterface(const std::filesystem::path& fmu)>;

    /**
     * @brief Starts the worker thread.
     * @param on_ready Receives the results; must not be empty.
     * @param reader Reads one interface; empty selects fmi::ReadFmuInterface().
     */
    explicit FmuInterfaceCache(ReadyCallback on_ready, Reader reader = {});

    /// Drops waiting requests and joins the worker thread.
    ~FmuInterfaceCache();

    FmuInterfaceCache(const FmuInterfaceCache&) = delete;
    FmuInterfaceCache(FmuInterfaceCache&&) = delete;
    FmuInterfaceCache& operator=(const FmuInterfaceCache&) = delete;
    FmuInterfaceCache& operator=(FmuInterfaceCache&&) = delete;

    /**
     * @brief Asks for the interface of an FMU file; returns at once. Thread-safe.
     * @param fmu Path of the `.fmu` file (UTF-8).
     */
    void Request(const std::string& fmu);

    /**
     * @brief Returns the last interface read for a file, without checking whether the file changed. Thread-safe.
     * @param fmu Path of the `.fmu` file, as given to Request().
     * @return The interface, or null if it was not read yet or cannot be read.
     */
    [[nodiscard]] std::shared_ptr<const fmi::FmuInterface> Find(const std::string& fmu) const;

    /**
     * @brief Returns the last result for a file, including the error if it cannot be read. Thread-safe.
     * @param fmu Path of the `.fmu` file, as given to Request().
     * @return The result, or no value if the file was not read yet.
     */
    [[nodiscard]] std::optional<InterfaceResult> FindResult(const std::string& fmu) const;

    /**
     * @brief Returns a file's interface at once, reading it on the calling thread unless it is known and unchanged, e.g.
     * when the user adds an FMU and its node needs its ports now. The result is kept like one of the worker; no
     * callback is made. Thread-safe; the reader may then run on two threads at once for one file, so it must be
     * reentrant (fmi::ReadFmuInterface() is).
     * @param fmu Path of the `.fmu` file (UTF-8).
     * @return The result, with the error if it cannot be read.
     */
    InterfaceResult ReadNow(const std::string& fmu);

    /**
     * @brief Test hook: called by the destructor on its thread after the waiting requests were dropped and before it
     * joins the worker, e.g. to release a read in progress at exactly that point. Not thread-safe; set it before
     * destroying the cache.
     * @param hook The function; empty for none (the default).
     */
    void SetStopHook(std::function<void()> hook) { stop_hook_ = std::move(hook); }

   private:
    /// Size and modification time of a file; no value if it cannot be accessed.
    struct FileStamp {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type modified;

        bool operator==(const FileStamp& other) const { return size == other.size && modified == other.modified; }
    };

    struct Entry {
        std::optional<FileStamp> stamp;
        InterfaceResult result;
    };

    static std::optional<FileStamp> Stamp(const std::filesystem::path& fmu);
    [[nodiscard]] InterfaceResult Read(const std::string& fmu, bool accessible) const;
    void Run();
    bool ProcessNext(std::unique_lock<std::mutex>& lock);

    ReadyCallback on_ready_;
    Reader reader_;
    std::function<void()> stop_hook_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    std::deque<std::string> queue_;
    std::set<std::string> waiting_;
    std::map<std::string, Entry> entries_;
    std::thread worker_;  // last member: started after everything it uses is initialized
};

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_FMU_INTERFACE_CACHE_H_
