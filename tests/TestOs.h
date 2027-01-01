// What the tests need from the operating system. What a test expects is in the test and is the same everywhere; here
// is only how the situation is made. One implementation per system: TestOsPosix.cpp, TestOsWindows.cpp (D-097).
// Paths are UTF-8, as in Presets/SafeFile.h.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fmtest::os
{
// The value for FileFaults::lockError that means the same as this errno (Windows: a GetLastError() value the Kit tells
// apart). An errno that is not in the table gives 0: nothing is injected and the test that relies on it fails.
int nativeError (int posixError) noexcept;

// Holds the folder's ".lock" without FMLUME's or the Kit's code. POSIX: a child process that does exactly what FMLUME
// 0.1.0 / 0.1.1 do (open and flock). Windows (no older version there): the first byte of a handle of its own.
class OldVersionHolder
{
public:
    explicit OldVersionHolder (const std::string& folder);
    ~OldVersionHolder();
    OldVersionHolder (const OldVersionHolder&) = delete;
    OldVersionHolder& operator= (const OldVersionHolder&) = delete;
    bool held = false;

private:
    std::intptr_t process = -1, handle = -1;
};
// Could such a holder take the lock right now, without waiting?
bool oldVersionCouldLockNow (const std::string& folder);

// While this exists, nothing can be created or deleted in the folder (POSIX: the permissions; Windows: its access list).
class ClosedFolder
{
public:
    explicit ClosedFolder (const std::string& folder);
    ~ClosedFolder();
    ClosedFolder (const ClosedFolder&) = delete;
    ClosedFolder& operator= (const ClosedFolder&) = delete;

private:
    std::string path;
    void* before = nullptr; // Windows: the access list to put back
};

// Another program has the file open. Windows: without allowing others to rename, replace or delete it, unless
// shareDelete. POSIX: nothing (an open file can be replaced there).
class OpenedElsewhere
{
public:
    OpenedElsewhere (const std::string& file, bool shareDelete);
    ~OpenedElsewhere();
    OpenedElsewhere (const OpenedElsewhere&) = delete;
    OpenedElsewhere& operator= (const OpenedElsewhere&) = delete;
    bool opened() const noexcept { return handle != -1; }

private:
    std::intptr_t handle = -1;
};

// A symbolic link. False, with a line in the output, if this account may not create one (Windows without the developer
// mode): what the caller then leaves out was not tested.
bool makeSymlink (const std::filesystem::path& target, const std::filesystem::path& link);

// This program once more, with these arguments; not waited for. waitForChild: the exit code, or -1.
std::intptr_t startThisProgram (const std::vector<std::string>& arguments);
int waitForChild (std::intptr_t child);
// The arguments of this process as UTF-8 (argv is in the system's code page on Windows), without the program's name.
std::vector<std::string> commandLineArguments (int argc, char** argv);

// Points what FMLUME takes for the user's folder at this one: HOME (and CFFIXED_USER_HOME), or APPDATA.
void useHome (const std::filesystem::path& folder);
long processId();

// Handles what is waiting for the message thread for this long (the test programs have no message loop of their own).
void runMessageLoopFor (int milliseconds);
} // namespace fmtest::os
