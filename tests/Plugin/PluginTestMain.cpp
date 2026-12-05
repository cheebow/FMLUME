// Runner of the plug-in level tests (processor + JUCE). Same mini framework as FMLUMETests.
//   FMLUMEPluginTests [group or part of a test name]
// The runner points HOME at a new temporary folder (under FMLUME_TEST_TEMP_DIR if set), so the user
// preset folder the processor uses is never the real one.
#include "TestFramework.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>
#include <new>

namespace fmtest
{
std::atomic<int> g_allocations { 0 };
thread_local bool g_trackAllocations = false;
}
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

int main (int argc, char** argv)
{
    // The processor uses the user preset folder under HOME. The tests never touch the real one:
    // HOME is pointed at a new temporary folder before anything else happens.
    const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
    const std::filesystem::path home = (base != nullptr && base[0] != 0 ? std::filesystem::path (base) : std::filesystem::temp_directory_path())
                                       / ("fmlume-plugin-tests-home-" + std::to_string ((long) ::getpid()));
    std::filesystem::create_directories (home);
    ::setenv ("HOME", home.c_str(), 1);
    ::setenv ("CFFIXED_USER_HOME", home.c_str(), 1);
    struct RemoveHome { std::filesystem::path p; ~RemoveHome() { std::error_code ec; std::filesystem::remove_all (p, ec); } } removeHome { home };

    juce::ScopedJuceInitialiser_GUI gui;
    const char* filter = argc > 1 ? argv[1] : nullptr;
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
