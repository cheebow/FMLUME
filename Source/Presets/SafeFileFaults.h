// Test hooks of FMLUME's file access (tests only). They exist only in the test builds
// (FMLUME_FILE_FAULTS=1, which also compiles the Kit's SafeFile with CHEEBOW_AUDIO_FILE_FAULTS=1;
// CMakeLists.txt FMLUMECoreFaults). The plug-in, fmlume-qa and the tools are built without them
// (CTest fmlume_no_file_faults checks the plug-in binaries).
//
// The names are those of FMLUME 0.1.1's hooks. Most of them are the Kit's own switches
// (cheebow/testing/FileFaults.h), reached through references; three belong to FMLUME's layer.
#pragma once
#if ! FMLUME_FILE_FAULTS
 #error "Presets/SafeFileFaults.h is for the test builds (FMLUME_FILE_FAULTS=1) only"
#endif
#include "Presets/SafeFile.h"
#include <cheebow/testing/FileFaults.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace fmlume::files
{
struct FileFaults
{
    cheebow::audio::files::testing::FileFaults& kit = cheebow::audio::files::testing::fileFaults();

    std::atomic<std::int64_t>& failWriteAfterBytes = kit.failWriteAfterBytes; // writing fails once the file holds this many bytes
    std::atomic<bool>& failSync = kit.failSync;
    std::atomic<bool>& failClose = kit.failClose;
    std::atomic<bool>& failRename = kit.failPublish;                 // the operation that gives the file its name
    std::atomic<int>& temporaryNameCollisions = kit.temporaryNameCollisions; // this many times, collisionName is tried first
    std::atomic<int>& lockError = kit.lockError;                     // errno reported instead of trying to lock
    std::atomic<bool>& noExclusiveRename = kit.noExclusiveRename;    // behave like a disk without renamex_np ...
    std::atomic<bool>& noHardLinks = kit.noHardLinks;                // ... and without link(2)
    std::function<void()>& beforeFinalRename = kit.beforeReservedMove; // reserved-name path: just before the last check
    static constexpr const char* collisionName = cheebow::audio::files::testing::FileFaults::collisionName;

    // FMLUME's layer
    std::atomic<int> lockWaitMilliseconds { kLockWaitMilliseconds }; // how long FolderLock waits (the product's 3 s unless a test changes it)
    std::function<void()> whileFolderLocked;                 // right after a FolderLock was taken
    std::function<void (const std::string&)> beforePublish;  // writeFile / replaceAgreed: data is on disk, name not yet given

    void reset();
};
FileFaults& fileFaults();
} // namespace fmlume::files
