/*
 * Open-Shell Zero-Dependency Reimplementation
 * Native OS Synchronization & Threading Primitives (zero libwinpthread dependency)
 *
 * Uses Win32 CRITICAL_SECTION / SRWLOCK / CreateThread on Windows (works cleanly
 * on MinGW-w64 win32-threads and MSVC, even down to Windows XP SP3), and POSIX
 * pthread on Linux/macOS for native host unit tests.
 */
#pragma once

#include <cstdint>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#  include <unistd.h>
#  include <time.h>
#endif

namespace openshell {

class Mutex {
public:
    Mutex() {
#ifdef _WIN32
        InitializeCriticalSection(&cs_);
#else
        pthread_mutex_init(&mtx_, nullptr);
#endif
    }
    ~Mutex() {
#ifdef _WIN32
        DeleteCriticalSection(&cs_);
#else
        pthread_mutex_destroy(&mtx_);
#endif
    }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void lock() {
#ifdef _WIN32
        EnterCriticalSection(&cs_);
#else
        pthread_mutex_lock(&mtx_);
#endif
    }
    void unlock() {
#ifdef _WIN32
        LeaveCriticalSection(&cs_);
#else
        pthread_mutex_unlock(&mtx_);
#endif
    }

private:
#ifdef _WIN32
    CRITICAL_SECTION cs_;
#else
    pthread_mutex_t mtx_;
#endif
};

class ScopedLock {
public:
    explicit ScopedLock(Mutex& m) : m_(m) { m_.lock(); }
    ~ScopedLock() { m_.unlock(); }
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;
private:
    Mutex& m_;
};

inline void sleep_ms(uint32_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, nullptr);
#endif
}

inline uint64_t monotonic_us() {
#ifdef _WIN32
    static LARGE_INTEGER freq = {};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return (uint64_t)((now.QuadPart * 1000000ULL) / (uint64_t)(freq.QuadPart ? freq.QuadPart : 1));
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
#endif
}

} // namespace openshell
