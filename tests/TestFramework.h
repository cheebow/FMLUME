// Minimal dependency-free test harness (see docs/DECISIONS.md D-003).
#pragma once
#include <atomic>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace fmtest
{
struct TestCase { const char* group; const char* name; std::function<void()> fn; };
inline std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int c = 0; return c; }
struct Registrar { Registrar (const char* g, const char* n, std::function<void()> f) { registry().push_back ({ g, n, std::move (f) }); } };
inline void report (bool ok, const char* expr, const char* file, int line, const std::string& extra = {})
{
    ++checks();
    if (! ok) { ++failures(); std::printf ("    FAIL %s:%d  %s %s\n", file, line, expr, extra.c_str()); }
}
}

// ---- heap watch (docs/TEST_PLAN.md "リアルタイム安全性") ---------------------------------------
// Two ways of seeing heap use, both active while an AllocationScope is alive on a thread:
//  - operator new is replaced for the whole test program (TestMain.cpp / PluginTestMain.cpp). This
//    also works under the sanitizers, but does not see malloc called directly (juce::HeapBlock,
//    juce::MidiBuffer, long juce::MidiMessages, realloc).
//  - macOS calls `malloc_logger` for every malloc / calloc / realloc / free of the default
//    allocator, whoever calls it (frees included). AddressSanitizer and ThreadSanitizer bring their
//    own allocator and do not call it: there only operator new is seen. heapWatchSeesMalloc() tells
//    which situation this is, and the "realtime" tests print it (never a silent pass).
// On Windows both are CheebowAudioKit's AllocationWatch (cheebow/testing/AllocationWatch.h: operator new and delete,
// and the heap functions in the import tables of the program and of the C runtime).
// Neither sees locks, system calls or memory mapped directly.
#if defined (__APPLE__)
 #include <pthread.h>
extern "C" void (*malloc_logger) (uint32_t type, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t result, uint32_t numHotFramesToSkip);
#endif
#if defined (_WIN32)
 #include <cheebow/testing/AllocationWatch.h>
 #include <memory>
#endif
#if defined (__has_feature)
 #if __has_feature (address_sanitizer) || __has_feature (thread_sanitizer)
  #define FMTEST_SANITIZER_ALLOCATOR 1
 #endif
#endif
#ifndef FMTEST_SANITIZER_ALLOCATOR
 #define FMTEST_SANITIZER_ALLOCATOR 0
#endif

namespace fmtest
{
extern std::atomic<int> g_allocations;      // operator new calls on the watched thread
extern thread_local bool g_trackAllocations;
inline std::atomic<int> g_heapEvents { 0 };  // malloc / calloc / realloc / free on the watched thread
inline std::atomic<uintptr_t> g_watchedThread { 0 };
#if defined (__APPLE__)
// Called inside malloc and free: only compares and counts (no thread_local, nothing that could allocate).
inline void countHeapEvent (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t)
{
    if (g_watchedThread.load (std::memory_order_relaxed) == (uintptr_t) pthread_self()) g_heapEvents.fetch_add (1, std::memory_order_relaxed);
}
#endif
#if defined (_WIN32)
// The same interface as below, on the Kit's watch.
struct AllocationScope
{
    AllocationScope() : watch (std::make_unique<cheebow::audio::test::AllocationWatch>()) {} // (made first, watching afterwards)
    void stop() { if (! stopped) { stopped = true; total = cheebow::audio::test::AllocationWatch::count(); heap = direct(); watch.reset(); } }
    ~AllocationScope() { stop(); }
    int count() const { return stopped ? total : cheebow::audio::test::AllocationWatch::count(); }
    int heapEvents() const { return stopped ? heap : direct(); }
    static int direct() { const auto seen = cheebow::audio::test::AllocationWatch::breakdown(); return seen.crtImports + seen.win32Heap; }
    std::unique_ptr<cheebow::audio::test::AllocationWatch> watch;
    bool stopped = false;
    int total = 0, heap = 0;
};
#else
// Counts heap use on this thread while alive: operator new, and (where visible) every direct
// malloc / calloc / realloc / free. Not nestable; one at a time.
struct AllocationScope
{
    AllocationScope()
    {
        g_allocations.store (0);
        g_heapEvents.store (0);
       #if defined (__APPLE__)
        previous = malloc_logger;
        malloc_logger = countHeapEvent;
        g_watchedThread.store ((uintptr_t) pthread_self());
       #endif
        g_trackAllocations = true;
    }
    ~AllocationScope() { stop(); }
    void stop()
    {
        if (stopped) return;
        stopped = true;
        g_trackAllocations = false;
       #if defined (__APPLE__)
        g_watchedThread.store (0);
        malloc_logger = previous;
       #endif
    }
    // operator new calls + direct heap events (an operator new is seen by both: any use is > 0)
    int count() const { return g_allocations.load() + g_heapEvents.load(); }
    int heapEvents() const { return g_heapEvents.load(); }
    bool stopped = false;
   #if defined (__APPLE__)
    void (*previous) (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) = nullptr;
   #endif
};
#endif
// Does the watch see a malloc / free that does not go through operator new?
bool heapWatchSeesMalloc();
}

#define FM_CAT2(a, b) a##b
#define FM_CAT(a, b) FM_CAT2 (a, b)
#define FM_TEST(group, name) \
    static void FM_CAT (fmtest_fn_, __LINE__)(); \
    static fmtest::Registrar FM_CAT (fmtest_reg_, __LINE__) (group, name, FM_CAT (fmtest_fn_, __LINE__)); \
    static void FM_CAT (fmtest_fn_, __LINE__)()
#define CHECK(expr) fmtest::report (static_cast<bool> (expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, tol) \
    do { const double fm_a = (a), fm_b = (b); \
         fmtest::report (std::fabs (fm_a - fm_b) <= (tol), #a " ~= " #b, __FILE__, __LINE__, \
                         "(" + std::to_string (fm_a) + " vs " + std::to_string (fm_b) + ")"); } while (false)
