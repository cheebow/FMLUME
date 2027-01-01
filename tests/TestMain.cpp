#include "TestFramework.h"
#include "TestOs.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <vector>

// ---- allocation tracking for real-time safety tests ---------------------------------------
namespace fmtest
{
std::atomic<int> g_allocations { 0 };
thread_local bool g_trackAllocations = false;
}
#if defined (_WIN32) // the Kit replaces operator new there (AllocationWatch.cpp)
bool fmtest::heapWatchSeesMalloc() { return cheebow::audio::test::AllocationWatch::seesDirectHeapCalls(); }
#else
void* operator new (std::size_t n)
{
    if (fmtest::g_trackAllocations) fmtest::g_allocations.fetch_add (1);
    if (void* p = std::malloc (n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }


// Out of line and through volatile pointers, so that the calls are really made.
bool fmtest::heapWatchSeesMalloc()
{
    int seen = 0;
    {
        AllocationScope scope;
        void* volatile a = std::malloc (64);
        void* volatile b = std::realloc (a, 4096);
        std::free (b);
        void* volatile c = std::calloc (4, 16);
        std::free (c);
        seen = scope.heapEvents();
    }
    return seen >= 5; // malloc, realloc, free, calloc, free
}
#endif

int presetWriterChild (const std::vector<std::string>& arguments); // Integration/PresetPathTests.cpp

int main (int argc, char** argv)
{
    if (argc > 1 && std::strcmp (argv[1], "--preset-writer") == 0)
    {
        auto arguments = fmtest::os::commandLineArguments (argc, argv);
        arguments.erase (arguments.begin());
        return presetWriterChild (arguments);
    }
    const char* filter = argc > 1 ? argv[1] : nullptr;
    if (filter != nullptr && std::strcmp (filter, "--list-groups") == 0) // for scripts that run every group by itself
    {
        std::set<std::string> groups;
        for (auto& t : fmtest::registry()) groups.insert (t.group);
        for (auto& g : groups) std::printf ("%s\n", g.c_str());
        return 0;
    }
    int run = 0;
    for (auto& t : fmtest::registry())
    {
        if (filter != nullptr && std::strcmp (filter, t.group) != 0 && std::strstr (t.name, filter) == nullptr)
            continue;
        const int before = fmtest::failures();
        std::printf ("[%s] %s\n", t.group, t.name);
        std::fflush (stdout);
        t.fn();
        if (fmtest::failures() != before) std::printf ("  -> FAILED\n");
        ++run;
    }
    std::printf ("\n%d test cases, %d checks, %d failures\n", run, fmtest::checks(), fmtest::failures());
    if (run == 0) { std::printf ("no tests matched\n"); return 2; }
    return fmtest::failures() == 0 ? 0 : 1;
}
