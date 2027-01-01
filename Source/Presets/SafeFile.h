// FMLUME's way of writing files (LEGACY-006 / LEGACY-012), on top of CheebowAudioKit's Core
// (cheebow/audio/SafeFile.h, cheebow/audio/FolderLock.h; pinned in CMakeLists.txt). User presets,
// favourites, exports and the development tools all go through here.
//
// The Kit does the work: a temporary file of this writer's own (O_EXCL, in the folder of the target),
// every write, fsync and close checked, then the real name in one operation; on any failure only
// this writer's temporary file is removed and the target stays as it was. No copy fallback.
//
// What stays here is what is FMLUME's own:
//   - the messages (unchanged from 0.1.1; the UI shows them),
//   - the lock file ".lock" and the wait of 3 s, shared with FMLUME 0.1.0 / 0.1.1, so that old and
//     new versions keep excluding each other, and the temporary prefix ".fmlume-",
//   - creating the user preset folder before locking it,
//   - which new-file guarantee is used: a new file is created in one operation that can never replace
//     anything (renamex_np RENAME_EXCL or link). Only while this thread holds the FolderLock of the
//     target's folder may it fall back, on a disk that has neither (exFAT), to reserving the name with
//     an empty file (Kit NewFileGuarantee::cooperative). Without the lock such a disk is refused
//     (Status::unsupported); Export then takes the lock of the destination folder and tries again (D-079).
//
// Non-realtime: never call from the audio thread.
#pragma once
#include <cheebow/audio/FolderLock.h>
#include <cheebow/audio/SafeFile.h>
#include <cstdint>
#include <memory>
#include <string>

namespace fmlume::files
{
namespace kit = cheebow::audio::files;

// The file a name pointed to at some moment (existence, device, inode, size, modification time).
// Recorded when the user is asked to replace or delete a file, and compared again at the moment it is
// replaced or deleted (FileStamp::matches).
using FileStamp = kit::FileStamp;

inline constexpr const char* kLockFileName = ".lock";       // shared with FMLUME 0.1.0 / 0.1.1
inline constexpr int kLockWaitMilliseconds = 3000;          // as in 0.1.0 / 0.1.1
inline constexpr const char* kTemporaryPrefix = ".fmlume-"; // temporary files: ".fmlume-<16 hex>.tmp"

enum class Status
{
    ok,
    targetExists,  // asked to create a new file, but the name is taken
    targetChanged, // the file to replace / delete is no longer the one that was agreed on
    unsupported,   // a new file outside the FolderLock of its folder, on a disk that cannot create one in one step (exFAT)
    failed
};

struct Result
{
    Status status = Status::failed;
    std::string message;
    bool ok() const noexcept { return status == Status::ok; }
};

enum class PublishMode
{
    asNew, // only if nothing has that name (see above for disks without an exclusive rename)
    over   // replaces whatever has that name. Only for callers that hold the FolderLock of the target's
           // folder and have checked, inside it, what they replace; or whose user has just confirmed the
           // replacement of exactly this name in the system's file dialog (Export).
};
// Writes everything to a temporary file, checks it and publishes it.
Result writeFile (const std::string& target, const std::string& data, PublishMode mode);

// Replaces `target` only if it is still the file `agreed` describes, compared once more immediately
// before the rename (Kit publishReplacing). Changes made before that last comparison are found
// (targetChanged), also those of programs that do not take FMLUME's lock; a change made between that
// comparison and the rename by such a program cannot be prevented.
Result replaceAgreed (const std::string& target, const std::string& data, const FileStamp& agreed);

// Every instance and process (release and "FMLUME Dev", stand-alone and hosts, and FMLUME 0.1.0 / 0.1.1)
// shares one user preset folder. Whoever changes it does so in this order: take the folder lock
// (others wait up to 3 s), look at the folder as it is now, decide, write, release. The lock is an
// advisory flock on the file ".lock" inside the folder, which is never removed. The folder is created
// if it is missing.
//
// When the lock cannot be taken nothing may be changed: `held` is false and `reason` says why.
// One thread must not hold two locks of the same folder (the second one fails at once). A lock may be
// released on another thread than the one that took it (Kit K-1).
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
    std::unique_ptr<kit::FolderLock> lock;
    std::uint64_t device = 0, inode = 0, identityHigh = 0;
};

// Do both names exist and lead to one file (e.g. "a.FMLUME" and "a.fmlume" on a disk that ignores case)?
bool sameExistingFile (const std::string& a, const std::string& b);

// Removes `path` only if it is still the file `agreed` describes. The caller holds the FolderLock.
Result removeIfUnchanged (const std::string& path, const FileStamp& agreed);
} // namespace fmlume::files
