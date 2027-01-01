// Runner of the plug-in level tests (processor + JUCE). Same mini framework as FMLUMETests.
//   FMLUMEPluginTests [group or part of a test name]
// The runner points HOME (on Windows: APPDATA) at a new temporary folder (under FMLUME_TEST_TEMP_DIR if set), so the user
// preset folder the processor uses is never the real one.
#include "TestFramework.h"
#include "TestOs.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <new>
#include <set>
#include <string>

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

int main (int argc, char** argv)
{
    const char* filter = argc > 1 ? argv[1] : nullptr;
    if (filter != nullptr && std::strcmp (filter, "--list-groups") == 0) // for scripts that run every group by itself
    {
        std::set<std::string> groups;
        for (auto& t : fmtest::registry()) if (std::strcmp (t.group, "uidialogs") != 0) groups.insert (t.group); // (the "uikit" group starts those)
        for (auto& g : groups) std::printf ("%s\n", g.c_str());
        return 0;
    }
    // The processor uses the user preset folder under HOME. The tests never touch the real one:
    // HOME (on Windows: APPDATA) is pointed at a new temporary folder before anything else happens.
    const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
    const std::filesystem::path home = (base != nullptr && base[0] != 0 ? std::filesystem::path (base) : std::filesystem::temp_directory_path())
                                       / ("fmlume-plugin-tests-home-" + std::to_string (fmtest::os::processId()));
    std::filesystem::create_directories (home);
    fmtest::os::useHome (home);
    struct RemoveHome { std::filesystem::path p; ~RemoveHome() { std::error_code ec; std::filesystem::remove_all (p, ec); } } removeHome { home };

    juce::ScopedJuceInitialiser_GUI gui;
    // The dialog tests open windows on the desktop (AppKit threads): they run only in a child process that the
    // "uikit" test starts (tests/Plugin/UiKitTests.cpp), never next to the heap watch of the realtime tests.
    const bool dialogChild = filter != nullptr && std::strcmp (filter, "--ui-dialogs-child") == 0;
    int run = 0;
    for (auto& t : fmtest::registry())
    {
        const bool dialogTest = std::strcmp (t.group, "uidialogs") == 0;
        if (dialogChild ? ! dialogTest : dialogTest) continue;
        if (! dialogChild && filter != nullptr && std::strcmp (filter, t.group) != 0 && std::strstr (t.name, filter) == nullptr)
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
