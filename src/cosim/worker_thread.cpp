// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/worker_thread.h"

#include <stdexcept>
#include <utility>

namespace vecosim::cosim {

WorkerThread::WorkerThread() : thread_([this] { Loop(); }) {}

WorkerThread::~WorkerThread() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void WorkerThread::Start(std::function<void()> task) {
    if (!task) {
        throw std::logic_error("A worker thread cannot run an empty task.");
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (busy_) {
            throw std::logic_error("A worker thread runs one task at a time.");
        }
        task_ = std::move(task);
        busy_ = true;
        done_ = false;
        error_ = nullptr;
    }
    changed_.notify_all();
}

void WorkerThread::Wait() {
    std::exception_ptr error;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!busy_) {
            return;
        }
        changed_.wait(lock, [this] { return done_; });
        busy_ = false;
        error = std::exchange(error_, nullptr);
    }
    if (error) {
        std::rethrow_exception(error);
    }
}

void WorkerThread::Run(std::function<void()> task) {
    Start(std::move(task));
    Wait();
}

void WorkerThread::Loop() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
        // Finishes a started task before quitting, so the destructor never abandons one.
        changed_.wait(lock, [this] { return quit_ || static_cast<bool>(task_); });
        if (!task_) {
            return;
        }
        std::function<void()> task = std::exchange(task_, nullptr);
        lock.unlock();
        std::exception_ptr error;
        try {
            task();
        } catch (...) {
            error = std::current_exception();
        }
        task = nullptr;  // destroys what the task captured on this thread, before the owner sees the end
        lock.lock();
        error_ = error;
        done_ = true;
        changed_.notify_all();
    }
}

}  // namespace vecosim::cosim
