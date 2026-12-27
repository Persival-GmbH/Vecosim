// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_WORKER_THREAD_H_
#define VECOSIM_COSIM_WORKER_THREAD_H_

#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

namespace vecosim::cosim {

/**
 * @brief A thread that runs one task at a time for its owner, for the parallel execution mode: each node gets one,
 * so that every call of the node comes from the same thread from Initialize() to Shutdown(). GPU-based FMUs bind
 * their graphics context to the thread that instantiated them.
 *
 * The owner starts a task with Start() and collects its end with Wait(); between the two, the owner may start tasks
 * on other workers, which then run at the same time. An exception of the task is caught on the worker and rethrown by
 * Wait() on the owner's thread. Start() and Wait() must be called from one owner thread.
 */
class WorkerThread {
   public:
    /**
     * @brief Starts the thread.
     * @throws std::system_error if the thread cannot be started.
     */
    WorkerThread();

    /// Lets the thread end and joins it. A running task is waited for (its exception is dropped).
    ~WorkerThread();

    WorkerThread(const WorkerThread&) = delete;
    WorkerThread(WorkerThread&&) = delete;
    WorkerThread& operator=(const WorkerThread&) = delete;
    WorkerThread& operator=(WorkerThread&&) = delete;

    /**
     * @brief Starts a task on the thread and returns at once.
     * @param task The task; must not be empty.
     * @throws std::logic_error if a task is still running (Wait() was not called) or the task is empty.
     */
    void Start(std::function<void()> task);

    /**
     * @brief Waits until the task started last has ended. Returns at once if there is none.
     * @throws Whatever the task threw.
     */
    void Wait();

    /**
     * @brief Runs a task on the thread and waits for it: Start(), then Wait().
     * @param task The task.
     * @throws Whatever the task threw.
     */
    void Run(std::function<void()> task);

    /// @return The ID of the thread.
    [[nodiscard]] std::thread::id Id() const { return thread_.get_id(); }

   private:
    void Loop();

    std::mutex mutex_;
    std::condition_variable changed_;
    std::function<void()> task_;  // guarded by mutex_; set while a task waits to start
    bool busy_ = false;           // guarded by mutex_; a task was started and Wait() has not seen its end
    bool done_ = false;           // guarded by mutex_; the started task has ended
    bool quit_ = false;           // guarded by mutex_
    std::exception_ptr error_;    // guarded by mutex_; what the ended task threw
    std::thread thread_;          // last: started after everything it uses is constructed
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_WORKER_THREAD_H_
