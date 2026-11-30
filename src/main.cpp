#include "rwlock.h"
#include "semaphore.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <semaphore>
#include <shared_mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr std::uint32_t kThreadCount = 8;
constexpr std::uint32_t kOperationsPerThread = 50'000;
constexpr std::uint32_t kRoundCount = 3;
constexpr std::ptrdiff_t kPermitCount = 4;
constexpr std::uint32_t kMixedWritePeriod = 8;

std::atomic<std::uint64_t> g_checksum{0};

template <typename Function>
std::uint64_t RunParallel(std::uint32_t thread_count, std::uint32_t operations, Function&& function) {
  std::atomic<std::uint64_t> checksum{0};
  std::vector<std::thread> workers;
  workers.reserve(thread_count);

  for (std::uint32_t worker = 0; worker < thread_count; ++worker) {
    workers.emplace_back([&, worker] {
      std::uint64_t local = 0;
      for (std::uint32_t operation = 0; operation < operations; ++operation) {
        local += function(worker, operation);
      }
      checksum.fetch_add(local, std::memory_order_relaxed);
    });
  }

  for (auto& worker : workers) {
    worker.join();
  }
  return checksum.load(std::memory_order_relaxed);
}

template <typename Semaphore>
std::uint64_t RunSemaphoreWorkload(Semaphore& semaphore) {
  std::atomic<std::uint64_t> shared_value{0};
  const std::uint64_t result = RunParallel(
      kThreadCount, kOperationsPerThread,
      [&](std::uint32_t, std::uint32_t) -> std::uint64_t {
        semaphore.Acquire();
        shared_value.fetch_add(1, std::memory_order_relaxed);
        const std::uint64_t observed = shared_value.load(std::memory_order_relaxed);
        semaphore.Release();
        return observed;
      });

  const std::uint64_t expected =
      static_cast<std::uint64_t>(kThreadCount) * kOperationsPerThread;
  if (shared_value.load(std::memory_order_relaxed) != expected) {
    throw std::logic_error("semaphore workload lost an update");
  }
  return result;
}

template <std::ptrdiff_t MaxPermits>
class StdSemaphore {
public:
  explicit StdSemaphore(std::ptrdiff_t initial) : m_semaphore(initial) {}

  void Acquire() { m_semaphore.acquire(); }
  void Release() { m_semaphore.release(); }

private:
  std::counting_semaphore<MaxPermits> m_semaphore;
};

class StdMutex {
public:
  void Acquire() { m_mutex.lock(); }
  void Release() { m_mutex.unlock(); }

private:
  std::mutex m_mutex;
};

class StdSharedMutex {
public:
  void AcquireExclusive() { m_mutex.lock(); }
  void ReleaseExclusive() { m_mutex.unlock(); }
  void AcquireShared() { m_mutex.lock_shared(); }
  void ReleaseShared() { m_mutex.unlock_shared(); }

private:
  std::shared_mutex m_mutex;
};

template <typename Lock>
std::uint64_t RunRWLockWorkload(Lock& lock, std::uint32_t write_period) {
  std::uint64_t shared_value = 0;
  const std::uint64_t result = RunParallel(
      kThreadCount, kOperationsPerThread,
      [&](std::uint32_t, std::uint32_t operation) -> std::uint64_t {
        if (write_period != 0 && operation % write_period == 0) {
          lock.AcquireExclusive();
          ++shared_value;
          lock.ReleaseExclusive();
          return 0;
        }
        lock.AcquireShared();
        const std::uint64_t observed = shared_value;
        lock.ReleaseShared();
        return observed;
      });

  std::uint64_t expected_writes = 0;
  if (write_period != 0) {
    expected_writes = static_cast<std::uint64_t>(kThreadCount) *
                      ((static_cast<std::uint64_t>(kOperationsPerThread) + write_period - 1) /
                       write_period);
  }
  if (shared_value != expected_writes) {
    throw std::logic_error("rwlock workload lost an update");
  }
  return result;
}

template <typename Workload>
void Benchmark(std::string_view name, Workload&& workload) {
  g_checksum.fetch_add(workload(), std::memory_order_relaxed);

  auto best = std::chrono::nanoseconds::max();
  for (std::uint32_t round = 0; round < kRoundCount; ++round) {
    const auto start = std::chrono::steady_clock::now();
    g_checksum.fetch_add(workload(), std::memory_order_relaxed);
    const auto finish = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(finish - start);
    if (elapsed < best) {
      best = elapsed;
    }
  }

  const auto operations =
      static_cast<std::uint64_t>(kThreadCount) * kOperationsPerThread;
  const double milliseconds = static_cast<double>(best.count()) / 1'000'000.0;
  const double nanoseconds_per_operation =
      static_cast<double>(best.count()) / static_cast<double>(operations);

  std::cout << std::left << std::setw(36) << name
            << std::right << std::fixed << std::setprecision(2)
            << std::setw(9) << milliseconds << " ms"
            << std::setw(11) << nanoseconds_per_operation << " ns/op\n";
}

}  // namespace

int main() {
  const auto operations =
      static_cast<std::uint64_t>(kThreadCount) * kOperationsPerThread;
  std::cout << "Best of " << kRoundCount << " rounds, " << kThreadCount
            << " threads, " << operations << " Acquire/Release pairs per round\n\n";

  std::cout << "Semaphores\n";
  Benchmark("Semaphore<Counting>", [&] {
    Semaphore<SemaphoreType::Counting> semaphore(static_cast<std::uint32_t>(kPermitCount));
    return RunSemaphoreWorkload(semaphore);
  });
  Benchmark("std::counting_semaphore<4>", [&] {
    StdSemaphore<kPermitCount> semaphore(kPermitCount);
    return RunSemaphoreWorkload(semaphore);
  });
  Benchmark("Semaphore<Binary>", [&] {
    Semaphore<SemaphoreType::Binary> semaphore;
    return RunSemaphoreWorkload(semaphore);
  });
  Benchmark("std::binary_semaphore", [&] {
    StdSemaphore<1> semaphore(1);
    return RunSemaphoreWorkload(semaphore);
  });
  Benchmark("std::mutex", [&] {
    StdMutex mutex;
    return RunSemaphoreWorkload(mutex);
  });

  std::cout << "\nRWLocks, read only\n";
  Benchmark("RWLock<Read>", [&] {
    RWLock<RWLockPriority::Read> lock;
    return RunRWLockWorkload(lock, 0);
  });
  Benchmark("RWLock<Write>", [&] {
    RWLock<RWLockPriority::Write> lock;
    return RunRWLockWorkload(lock, 0);
  });
  Benchmark("RWLock<Fair>", [&] {
    RWLock<RWLockPriority::Fair> lock;
    return RunRWLockWorkload(lock, 0);
  });
  Benchmark("std::shared_mutex", [&] {
    StdSharedMutex lock;
    return RunRWLockWorkload(lock, 0);
  });

  std::cout << "\nRWLocks, one write per eight operations\n";
  Benchmark("RWLock<Read>", [&] {
    RWLock<RWLockPriority::Read> lock;
    return RunRWLockWorkload(lock, kMixedWritePeriod);
  });
  Benchmark("RWLock<Write>", [&] {
    RWLock<RWLockPriority::Write> lock;
    return RunRWLockWorkload(lock, kMixedWritePeriod);
  });
  Benchmark("RWLock<Fair>", [&] {
    RWLock<RWLockPriority::Fair> lock;
    return RunRWLockWorkload(lock, kMixedWritePeriod);
  });
  Benchmark("std::shared_mutex", [&] {
    StdSharedMutex lock;
    return RunRWLockWorkload(lock, kMixedWritePeriod);
  });

  std::cout << "\nRWLocks, write only\n";
  Benchmark("RWLock<Read>", [&] {
    RWLock<RWLockPriority::Read> lock;
    return RunRWLockWorkload(lock, 1);
  });
  Benchmark("RWLock<Write>", [&] {
    RWLock<RWLockPriority::Write> lock;
    return RunRWLockWorkload(lock, 1);
  });
  Benchmark("RWLock<Fair>", [&] {
    RWLock<RWLockPriority::Fair> lock;
    return RunRWLockWorkload(lock, 1);
  });
  Benchmark("std::shared_mutex", [&] {
    StdSharedMutex lock;
    return RunRWLockWorkload(lock, 1);
  });

  std::cout << "\nChecksum: " << g_checksum.load(std::memory_order_relaxed) << '\n';
}
