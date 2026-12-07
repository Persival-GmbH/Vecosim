// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/fmu_interface_cache.h"

#include <exception>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "fmi/load_error.h"

namespace vecosim::editor {

namespace {

InterfaceResult Failure(report::Report report) { return InterfaceResult {nullptr, std::move(report)}; }

}  // namespace

FmuInterfaceCache::FmuInterfaceCache(ReadyCallback on_ready, Reader reader) : on_ready_(std::move(on_ready)), reader_(std::move(reader)) {
    if (!on_ready_) {
        throw std::invalid_argument("FmuInterfaceCache needs a callback");
    }
    if (!reader_) {
        reader_ = [](const std::filesystem::path& fmu) { return fmi::ReadFmuInterface(fmu); };
    }
    worker_ = std::thread([this] { Run(); });
}

FmuInterfaceCache::~FmuInterfaceCache() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
        queue_.clear();
        waiting_.clear();
    }
    wake_.notify_all();
    if (stop_hook_) {
        stop_hook_();
    }
    worker_.join();
}

void FmuInterfaceCache::Request(const std::string& fmu) {
    {
        const std::lock_guard lock(mutex_);
        if (stopping_ || !waiting_.insert(fmu).second) {
            return;
        }
        queue_.push_back(fmu);
    }
    wake_.notify_one();
}

std::shared_ptr<const fmi::FmuInterface> FmuInterfaceCache::Find(const std::string& fmu) const {
    const std::lock_guard lock(mutex_);
    const auto found = entries_.find(fmu);
    return found == entries_.end() ? nullptr : found->second.result.fmu_interface;
}

std::optional<InterfaceResult> FmuInterfaceCache::FindResult(const std::string& fmu) const {
    const std::lock_guard lock(mutex_);
    const auto found = entries_.find(fmu);
    if (found == entries_.end()) {
        return std::nullopt;
    }
    return found->second.result;
}

InterfaceResult FmuInterfaceCache::ReadNow(const std::string& fmu) {
    const std::optional<FileStamp> stamp = Stamp(std::filesystem::u8path(fmu));
    {
        const std::lock_guard lock(mutex_);
        const auto known = entries_.find(fmu);
        if (known != entries_.end() && known->second.stamp == stamp) {
            return known->second.result;
        }
    }
    InterfaceResult result = Read(fmu, stamp.has_value());
    const std::lock_guard lock(mutex_);
    entries_[fmu] = Entry {stamp, result};
    return result;
}

std::optional<FmuInterfaceCache::FileStamp> FmuInterfaceCache::Stamp(const std::filesystem::path& fmu) {
    std::error_code error;
    FileStamp stamp;
    stamp.size = std::filesystem::file_size(fmu, error);
    if (error) {
        return std::nullopt;
    }
    stamp.modified = std::filesystem::last_write_time(fmu, error);
    if (error) {
        return std::nullopt;
    }
    return stamp;
}

InterfaceResult FmuInterfaceCache::Read(const std::string& fmu, const bool accessible) const {
    if (!accessible) {
        return Failure(report::Report {report::Severity::kError, fmu, "The FMU file is not found or cannot be accessed.", "Locate the FMU or remove the node."});
    }
    try {
        return InterfaceResult {std::make_shared<const fmi::FmuInterface>(reader_(std::filesystem::u8path(fmu))), std::nullopt};
    } catch (const fmi::LoadError& error) {
        return Failure(error.Report());
    } catch (const std::exception& error) {
        return Failure(report::Report {report::Severity::kError, fmu, std::string("The FMU cannot be read (") + error.what() + ").",
                                       "Check that the file is an FMU and that you may read it."});
    } catch (...) {
        return Failure(report::Report {report::Severity::kError, fmu, "The FMU cannot be read.", "Check that the file is an FMU and that you may read it."});
    }
}

void FmuInterfaceCache::Run() {
    std::unique_lock lock(mutex_);
    while (ProcessNext(lock)) {
    }
}

// Waits for and handles one request; the lock is held on entry and on return. Returns false when stopping.
bool FmuInterfaceCache::ProcessNext(std::unique_lock<std::mutex>& lock) {
    wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
    if (stopping_) {
        return false;
    }
    const std::string fmu = std::move(queue_.front());
    queue_.pop_front();
    waiting_.erase(fmu);
    lock.unlock();

    const std::optional<FileStamp> stamp = Stamp(std::filesystem::u8path(fmu));
    lock.lock();
    const auto known = entries_.find(fmu);
    if (known != entries_.end() && known->second.stamp == stamp) {
        return true;
    }
    lock.unlock();

    const InterfaceResult result = Read(fmu, stamp.has_value());
    lock.lock();
    if (stopping_) {
        return false;
    }
    entries_[fmu] = Entry {stamp, result};
    lock.unlock();
    on_ready_(fmu, result);
    lock.lock();
    return true;
}

}  // namespace vecosim::editor
