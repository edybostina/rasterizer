#include "thread_pool.hpp"
#include <algorithm>

ThreadPool::ThreadPool(unsigned threads) {
  // hardware_concurrency() returns 0 if unknown
  if (threads == 0)
    threads = std::max(1u, std::thread::hardware_concurrency());
  try {
    for (unsigned i = 0; i < threads; ++i)
      workers.emplace_back([this] { work(); });
  } catch (...) {
    stop(); // join the threads that did start
    throw;
  }
}

ThreadPool::~ThreadPool() { stop(); }

void ThreadPool::stop() {
  {
    std::lock_guard<std::mutex> lock(mutex);
    stopping = true;
  }
  work_ready.notify_all();
  for (auto &worker : workers)
    worker.join();
}

void ThreadPool::parallel_for(int count,
                              const std::function<void(int)> &task) {
  std::unique_lock<std::mutex> lock(mutex);
  job = &task;
  job_count = count;
  next_index = 0;
  busy = size();
  ++generation;
  work_ready.notify_all();
  // Every worker checks in, so none can still be on this job after we return
  work_done.wait(lock, [this] { return busy == 0; });
}

void ThreadPool::work() {
  unsigned long seen = 0; // the last job this worker ran
  std::unique_lock<std::mutex> lock(mutex);
  while (true) {
    work_ready.wait(lock, [&] { return stopping || generation != seen; });
    if (stopping)
      return;
    seen = generation;

    lock.unlock();
    int i;
    while ((i = next_index.fetch_add(1)) < job_count)
      (*job)(i);
    lock.lock();

    if (--busy == 0)
      work_done.notify_one();
  }
}
