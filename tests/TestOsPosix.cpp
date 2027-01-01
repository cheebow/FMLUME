#include "TestOs.h"
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
 #include <mach-o/dyld.h>
#endif

extern char** environ;

namespace fmtest::os
{
namespace fs = std::filesystem;

int nativeError (int posixError) noexcept { return posixError; }

// FMLUME 0.1.0 / 0.1.1 lock the folder exactly like this (Source/Presets/SafeFile.cpp of 0.1.1):
// open "<folder>/.lock" (O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644) and flock it exclusively.
// A child process does it, so that the old program's lock is held by another process.
OldVersionHolder::OldVersionHolder (const std::string& folder)
{
    int ready[2], release[2];
    if (::pipe (ready) != 0 || ::pipe (release) != 0) return;
    const std::string lockPath = folder + "/.lock";
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        ::close (ready[0]);
        ::close (release[1]);
        const int h = ::open (lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
        const char ok = (h >= 0 && ::flock (h, LOCK_EX) == 0) ? 1 : 0;
        (void) ::write (ready[1], &ok, 1);
        char c;
        (void) ::read (release[0], &c, 1); // until the parent closes its end
        ::_exit (0);
    }
    process = pid;
    ::close (ready[1]);
    ::close (release[0]);
    handle = release[1];
    char ok = 0;
    held = pid > 0 && ::read (ready[0], &ok, 1) == 1 && ok == 1;
    ::close (ready[0]);
}

OldVersionHolder::~OldVersionHolder()
{
    if (handle >= 0) ::close ((int) handle);
    int status = 0;
    if (process > 0) ::waitpid ((pid_t) process, &status, 0);
}

bool oldVersionCouldLockNow (const std::string& folder)
{
    const std::string lockPath = folder + "/.lock";
    const pid_t pid = ::fork();
    if (pid == 0)
    {
        const int h = ::open (lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
        ::_exit (h >= 0 && ::flock (h, LOCK_EX | LOCK_NB) == 0 ? 0 : 1);
    }
    int status = 0;
    return pid > 0 && ::waitpid (pid, &status, 0) == pid && WIFEXITED (status) && WEXITSTATUS (status) == 0;
}

ClosedFolder::ClosedFolder (const std::string& folder) : path (folder)
{
    std::error_code ec;
    fs::permissions (path, fs::perms::owner_read | fs::perms::owner_exec, ec);
}
ClosedFolder::~ClosedFolder()
{
    std::error_code ec;
    fs::permissions (path, fs::perms::owner_all, ec);
}

OpenedElsewhere::OpenedElsewhere (const std::string&, bool) {}
OpenedElsewhere::~OpenedElsewhere() = default;

bool makeSymlink (const fs::path& target, const fs::path& link)
{
    fs::create_symlink (target, link);
    return true;
}

std::intptr_t startThisProgram (const std::vector<std::string>& arguments)
{
    std::string program;
   #if defined (__APPLE__)
    char buffer[4096];
    uint32_t size = sizeof (buffer);
    if (::_NSGetExecutablePath (buffer, &size) != 0) return -1;
    program = buffer;
   #else
    program = fs::read_symlink ("/proc/self/exe").string();
   #endif
    std::vector<char*> argv { program.data() };
    std::vector<std::string> copies = arguments;
    for (auto& a : copies) argv.push_back (a.data());
    argv.push_back (nullptr);
    pid_t pid = -1;
    return ::posix_spawn (&pid, program.c_str(), nullptr, nullptr, argv.data(), environ) == 0 ? (std::intptr_t) pid : -1;
}
int waitForChild (std::intptr_t child)
{
    int status = 0;
    return child > 0 && ::waitpid ((pid_t) child, &status, 0) == (pid_t) child && WIFEXITED (status) ? WEXITSTATUS (status) : -1;
}
std::vector<std::string> commandLineArguments (int argc, char** argv)
{
    return argc > 1 ? std::vector<std::string> (argv + 1, argv + argc) : std::vector<std::string>();
}

void useHome (const fs::path& folder)
{
    ::setenv ("HOME", folder.c_str(), 1);
    ::setenv ("CFFIXED_USER_HOME", folder.c_str(), 1);
}
long processId() { return (long) ::getpid(); }

void runMessageLoopFor (int milliseconds)
{
   #if defined (__APPLE__)
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, milliseconds / 1000.0, false);
   #else
    std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds));
   #endif
}
} // namespace fmtest::os
