#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// A fixed set of worker threads that sleep until there is work
class ThreadPool {
public:
  // Zero threads means one per hardware thread
  explicit ThreadPool(unsigned threads = 0);
  ~ThreadPool();
  ThreadPool(const ThreadPool &) = delete;
  ThreadPool &operator=(const ThreadPool &) = delete;

  // Calls task(i) once for every i in [0, count), spread over the workers, and
  // returns when all calls are done. The task must not throw. Call it from one
  // thread at a time, and never from inside a task.
  void parallel_for(int count, const std::function<void(int)> &task);

  int size() const { return static_cast<int>(workers.size()); }

private:
  void work();
  void stop();

  std::mutex mutex;
  std::condition_variable work_ready;
  std::condition_variable work_done;

  // The current job. Written under the mutex while all workers are idle.
  const std::function<void(int)> *job = nullptr;
  int job_count = 0;
  std::atomic<int> next_index{0};

  unsigned long generation = 0; // goes up by one for every job
  int busy = 0;                 // workers that have not finished this job
  bool stopping = false;

  std::vector<std::thread> workers;
};
