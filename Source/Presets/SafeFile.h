// Writing files without damaging what is already there (LEGACY-006 / LEGACY-012). User presets,
// favourites, exports and the development tools all go through here:
//
//   1. The data is written to a temporary file of this writer's own, created with O_EXCL in the
//      folder of the target. A name that is taken (by another instance, by anything) is neither
//      opened nor removed; another name is tried.
//   2. Every write, the final flush (fsync) and the close are checked.
//   3. Only then does the file get its real name, in one operation: as a new file (nothing is
//      replaced), or in place of a file the caller has identified.
//   4. On any failure only this writer's temporary file is removed; the target stays as it was.
//
// There is no copy fallback (a copy that fails half way turns a good file into a broken one).
// Non-realtime: never call from the audio thread. No JUCE dependency.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace fmlume::files
{
// The file a name pointed to at some moment. Recorded when the user agrees to replace or delete a
// file, and compared again at the moment it is replaced or deleted.
struct FileStamp
{
    bool exists = false;
    uint64_t device = 0, inode = 0;
    int64_t size = 0, modifiedSeconds = 0, modifiedNanoseconds = 0;

    static FileStamp of (const std::string& path);
    bool operator== (const FileStamp& o) const noexcept
    {
        return exists == o.exists && device == o.device && inode == o.inode && size == o.size
            && modifiedSeconds == o.modifiedSeconds && modifiedNanoseconds == o.modifiedNanoseconds;
    }
    bool operator!= (const FileStamp& o) const noexcept { return ! (*this == o); }
};

enum class Status
{
    ok,
    targetExists,  // asked to create a new file, but the name is taken
    targetChanged, // the file to replace / delete is no longer the one that was agreed on
    failed
};

struct Result
{
    Status status = Status::failed;
    std::string message;
    bool ok() const noexcept { return status == Status::ok; }
};

class SafeFileWriter
{
public:
    explicit SafeFileWriter (const std::string& target); // the target's folder must exist
    ~SafeFileWriter();                                    // removes the temporary file unless it was published
    SafeFileWriter (const SafeFileWriter&) = delete;
    SafeFileWriter& operator= (const SafeFileWriter&) = delete;

    bool write (const void* data, size_t numBytes); // a failure is remembered and reported by finish()
    Result finish();                                 // flush + close
    // Gives the file its name only if nothing has that name.
    Result publishAsNew();
    // Replaces whatever has that name. Only for callers that hold the FolderLock of the target's
    // folder and have checked, inside it, what they replace; or whose user has just confirmed the
    // replacement of exactly this name in the system's file dialog (Export).
    Result publishOver();

private:
    std::string target, temporary;
    int handle = -1;
    bool failed = false, finished = false, published = false;
    int64_t bytesWritten = 0;
};

enum class PublishMode { asNew, over };
// Writes everything to a temporary file, checks it and publishes it.
Result writeFile (const std::string& target, const std::string& data, PublishMode mode);

// Gives a file another name in the same folder, only if nothing has that name.
//   - APFS, HFS+: renamex_np (RENAME_EXCL), one operation; nothing is ever replaced.
//   - without it but with hard links: link(2), which fails when the name is taken.
//   - with neither (exFAT, some network shares): the name is reserved with an empty O_EXCL file,
//     which is checked to still be ours immediately before the move. A program that does not take
//     FMLUME's lock could swap the reserved file in that one-system-call window; other FMLUME
//     instances cannot.
Result moveFileAsNew (const std::string& from, const std::string& to);

// Every instance and process (release and "FMLUME Dev", stand-alone and hosts) shares one user
// preset folder. Whoever changes it does so in this order: take the folder lock (others wait),
// look at the folder as it is now, decide, write, release. The lock is an advisory flock on the
// file ".lock" inside the folder; it belongs to the open file, so two instances inside one host
// exclude each other like two programs do, and the system releases it if the process dies.
//
// When the lock cannot be taken nothing may be changed: `held` is false and `reason` says why
// (reading needs no lock). ".lock" stays in the folder for good (removing it while in use would let
// two writers each hold "the" lock). One thread must not hold two locks of the same folder.
class FolderLock
{
public:
    FolderLock (const std::string& folder, const std::string& what); // what: "The preset folder"
    ~FolderLock();
    FolderLock (const FolderLock&) = delete;
    FolderLock& operator= (const FolderLock&) = delete;

    bool held = false;
    std::string reason;

private:
    int handle = -1;
};

// Do both names exist and lead to one file (e.g. "a.FMLUME" and "a.fmlume" on a disk that ignores case)?
bool sameExistingFile (const std::string& a, const std::string& b);

// Removes `path` only if it is still the file `agreed` describes. The caller holds the FolderLock.
Result removeIfUnchanged (const std::string& path, const FileStamp& agreed);

// Test hooks. The plug-in never sets any of them; at their defaults they do nothing.
struct FileFaults
{
    std::atomic<int64_t> failWriteAfterBytes { -1 }; // writing fails once the file holds this many bytes
    std::atomic<bool> failSync { false };
    std::atomic<bool> failClose { false };
    std::atomic<bool> failRename { false };          // the operation that gives the file its name
    std::atomic<int> temporaryNameCollisions { 0 };  // this many times, the temporary name ".fmlume-collision.tmp" is tried first
    std::atomic<int> lockError { 0 };                // errno reported instead of trying to lock
    std::atomic<int> lockWaitMilliseconds { 3000 };  // how long to wait for another writer's lock
    std::atomic<bool> noExclusiveRename { false };   // behave like a disk without renamex_np ...
    std::atomic<bool> noHardLinks { false };         // ... and without link(2)
    std::function<void()> beforeFinalRename;         // placeholder path: just before the last check
    std::function<void()> whileFolderLocked;         // right after a FolderLock was taken
    std::function<void (const std::string&)> beforePublish; // writeFile: data is on disk, name not yet given
    void reset();
};
FileFaults& fileFaults();
} // namespace fmlume::files
