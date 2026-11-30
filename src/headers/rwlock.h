#pragma once
#include "semaphore.h"
#include <mutex>

enum class RWLockPriority {
  Read,
  Write,
  Fair
};

template<class Derived>
class IRWLock {
public:
  void AcquireExclusive() {
    static_cast<Derived *>(this)->AcquireExclusiveImpl();
  }
  void ReleaseExclusive() {
    static_cast<Derived *>(this)->ReleaseExclusiveImpl();
  }

  void AcquireShared() {
    static_cast<Derived *>(this)->AcquireSharedImpl();
  }
  void ReleaseShared() {
    static_cast<Derived *>(this)->ReleaseSharedImpl();
  }

protected:
  IRWLock() = default;
  ~IRWLock() = default;

  IRWLock(const IRWLock<Derived>&) = delete;
  IRWLock<Derived>& operator=(const IRWLock<Derived>&) = delete;

  IRWLock(IRWLock<Derived>&&) = delete;
  IRWLock<Derived>& operator=(IRWLock<Derived>&&) = delete;
};

template<RWLockPriority priority>
class RWLock : public IRWLock<RWLock<priority>> { };

template<>
class RWLock<RWLockPriority::Read>
  : public IRWLock<RWLock<RWLockPriority::Read>> {
  friend class IRWLock<RWLock<RWLockPriority::Read>>;

public:
  RWLock()
    : m_active_readers(0) { };

private:
  uint32_t m_active_readers;
  std::mutex m_active_readers_lock;
  Semaphore<SemaphoreType::Binary> m_resource_write_lock;

  void AcquireExclusiveImpl() {
    m_resource_write_lock.Acquire();
  }
  void ReleaseExclusiveImpl() {
    m_resource_write_lock.Release();
  }

  void AcquireSharedImpl() {
    std::lock_guard lock(m_active_readers_lock);
    if (m_active_readers++ == 0) {
      m_resource_write_lock.Acquire();
    }
  }
  void ReleaseSharedImpl() {
    std::lock_guard lock(m_active_readers_lock);
    if (--m_active_readers == 0) {
      m_resource_write_lock.Release();
    }
  }
};

template<>
class RWLock<RWLockPriority::Write>
  : public IRWLock<RWLock<RWLockPriority::Write>> {
  friend class IRWLock<RWLock<RWLockPriority::Write>>;

public:
  RWLock()
    : m_active_readers(0), m_active_writers(0) { };

private:
  uint32_t m_active_readers;
  uint32_t m_active_writers;
  std::mutex m_active_readers_lock;
  std::mutex m_active_writers_lock;
  Semaphore<SemaphoreType::Binary> m_resource_read_lock;
  Semaphore<SemaphoreType::Binary> m_resource_write_lock;

  void AcquireExclusiveImpl() {
    {
      std::lock_guard lock(m_active_writers_lock);
      if (m_active_writers++ == 0) {
        m_resource_read_lock.Acquire();
      }
    }
    m_resource_write_lock.Acquire();
  }
  void ReleaseExclusiveImpl() {
    m_resource_write_lock.Release();
    {
      std::lock_guard lock(m_active_writers_lock);
      if (--m_active_writers == 0) {
        m_resource_read_lock.Release();
      }
    }
  }

  void AcquireSharedImpl() {
    m_resource_read_lock.Acquire();
    {
      std::lock_guard lock(m_active_readers_lock);
      if (m_active_readers++ == 0) {
        m_resource_write_lock.Acquire();
      }
    }
    m_resource_read_lock.Release();
  }
  void ReleaseSharedImpl() {
    std::lock_guard lock(m_active_readers_lock);
    if (--m_active_readers == 0) {
      m_resource_write_lock.Release();
    }
  }
};

template<>
class RWLock<RWLockPriority::Fair>
  : public IRWLock<RWLock<RWLockPriority::Fair>> {
  friend class IRWLock<RWLock<RWLockPriority::Fair>>;

public:
  RWLock()
    : m_active_readers(0) { };

private:
  uint32_t m_active_readers;
  std::mutex m_active_readers_lock;
  Semaphore<SemaphoreType::Binary> m_queue_lock;
  Semaphore<SemaphoreType::Binary> m_resource_write_lock;

  void AcquireExclusiveImpl() {
    m_queue_lock.Acquire();
    m_resource_write_lock.Acquire();
    m_queue_lock.Release();
  }
  void ReleaseExclusiveImpl() {
    m_resource_write_lock.Release();
  }

  void AcquireSharedImpl() {
    m_queue_lock.Acquire();
    {
      std::lock_guard lock(m_active_readers_lock);
      if (m_active_readers++ == 0) {
        m_resource_write_lock.Acquire();
      }
    }
    m_queue_lock.Release();
  }
  void ReleaseSharedImpl() {
    std::lock_guard lock(m_active_readers_lock);
    if (--m_active_readers == 0) {
      m_resource_write_lock.Release();
    }
  }
};

