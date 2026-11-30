#pragma once

#include <mutex>
#include <condition_variable>

enum class SemaphoreType {
  Counting,
  Binary
};

template <SemaphoreType type>
class Semaphore;

template <>
class Semaphore<SemaphoreType::Counting> {
public:
  explicit Semaphore(uint32_t max_workers)
    : m_workers(max_workers) { }

  Semaphore(const Semaphore&) = delete;
  Semaphore& operator=(const Semaphore&) = delete;

  Semaphore(Semaphore&&) = delete;
  Semaphore& operator=(Semaphore&&) = delete;

  void Acquire() {
    std::unique_lock lock(m_mutex);
    m_not_zero.wait(lock, [this] {
      return m_workers > 0;
    });
    --m_workers;
  }
  void Release() {
    {
      std::lock_guard lock(m_mutex);
      ++m_workers;
    }
    m_not_zero.notify_one();
  }
private:
  uint32_t m_workers;
  std::mutex m_mutex;
  std::condition_variable m_not_zero;
};

template <>
class Semaphore<SemaphoreType::Binary>
  : public Semaphore<SemaphoreType::Counting> {

public:
  explicit Semaphore()
    : Semaphore<SemaphoreType::Counting>(1) { }
};

