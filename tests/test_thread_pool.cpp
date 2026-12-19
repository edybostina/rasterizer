#include "third_party/doctest.h"
#include "thread_pool.hpp"
#include <atomic>
#include <vector>

TEST_CASE("thread pool runs every index exactly once, job after job") {
  for (unsigned threads : {1u, 3u, 8u}) {
    ThreadPool pool(threads);
    CHECK(pool.size() == static_cast<int>(threads));
    // many short jobs, including empty ones and fewer items than threads
    for (int job = 0; job < 500; ++job) {
      const int count = job % 17;
      std::vector<std::atomic<int>> calls(count);
      pool.parallel_for(count, [&](int i) { ++calls[i]; });
      for (const auto &c : calls)
        REQUIRE(c == 1);
    }
  }
}

TEST_CASE("thread pool shuts down without ever being given work") {
  for (int i = 0; i < 100; ++i)
    ThreadPool pool(4);
}

TEST_CASE("thread pool picks a size by default") {
  CHECK(ThreadPool().size() >= 1);
}
