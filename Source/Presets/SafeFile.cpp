#include "Presets/SafeFile.h"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <tuple>
#include <vector>
#if FMLUME_FILE_FAULTS
 #include "Presets/SafeFileFaults.h"
#endif

namespace fmlume::files
{
namespace
{
const std::string nothingChanged = "; nothing was changed";

std::string folderOf (const std::string& path)
{
    const auto slash = path.find_last_of ('/');
    return slash == std::string::npos ? std::string (".") : (slash == 0 ? std::string ("/") : path.substr (0, slash));
}

bool identity (const std::string& path, std::uint64_t& device, std::uint64_t& inode)
{
    struct stat info;
    if (::stat (path.c_str(), &info) != 0) return false;
    device = (std::uint64_t) info.st_dev;
    inode = (std::uint64_t) info.st_ino;
    return true;
}

// The folders whose FolderLock is held, with the thread that took it (by device and inode). Only that
// thread may use the cooperative new-file fallback in that folder. Never touched by the audio thread.
using Held = std::tuple<const void*, std::uint64_t, std::uint64_t, std::thread::id>; // lock, device, inode, thread
std::mutex& heldMutex()
{
    static std::mutex m;
    return m;
}
std::vector<Held>& heldFolders()
{
    static std::vector<Held> v;
    return v;
}

bool folderLockedByThisThread (const std::string& target)
{
    std::uint64_t device = 0, inode = 0;
    if (! identity (folderOf (target), device, inode)) return false;
    const auto me = std::this_thread::get_id();
    std::lock_guard<std::mutex> g (heldMutex());
    for (const auto& [lock, d, i, thread] : heldFolders())
        if (d == device && i == inode && thread == me) return true;
    return false;
}

int lockWaitMilliseconds()
{
   #if FMLUME_FILE_FAULTS
    return fileFaults().lockWaitMilliseconds.load();
   #else
    return kLockWaitMilliseconds;
   #endif
}

void beforePublish ([[maybe_unused]] const std::string& target)
{
   #if FMLUME_FILE_FAULTS
    if (fileFaults().beforePublish) fileFaults().beforePublish (target);
   #endif
}

// The Kit's result, told in FMLUME 0.1.1's words.
Result told (const kit::Result& r, const std::string& target, const std::string& whenChanged)
{
    switch (r.status)
    {
        case kit::Status::ok:            return { Status::ok, {} };
        case kit::Status::targetExists:  return { Status::targetExists, "a file with this name already exists: " + target };
        case kit::Status::targetChanged: return { Status::targetChanged, whenChanged };
        case kit::Status::unsupported:
            return { Status::unsupported, "the file could not be saved to " + target + " (this disk cannot create a file without the risk of replacing another one)" };
        case kit::Status::lockTimeout:
        case kit::Status::lockUnsupported:
        case kit::Status::lockUnavailable:
        case kit::Status::lockRecursive:
        case kit::Status::ioError:
            break;
    }
    if (r.stage == kit::Stage::createTemporary) return { Status::failed, "the file could not be created in " + folderOf (target) };
    if (r.stage == kit::Stage::write || r.stage == kit::Stage::sync || r.stage == kit::Stage::close)
        return { Status::failed, "the file could not be written (is the disk full?)" };
    return { Status::failed, "the file could not be saved to " + target };
}

std::string changedBeforeReplacing (const std::string& target)
{
    return target.substr (target.find_last_of ('/') + 1) + " was changed or removed by something else in the meantime, so it was not replaced";
}
} // namespace

Result writeFile (const std::string& target, const std::string& data, PublishMode mode)
{
    kit::SafeFileWriter writer (target, kit::WriterOptions { kTemporaryPrefix });
    writer.write (data);
    if (const auto done = writer.finish(); ! done.ok()) return told (done, target, {});
    beforePublish (target);
    if (mode == PublishMode::over) return told (writer.publishOver(), target, {});
    const auto guarantee = folderLockedByThisThread (target) ? kit::NewFileGuarantee::cooperative : kit::NewFileGuarantee::atomic;
    return told (writer.publishAsNew (guarantee), target, {});
}

Result replaceAgreed (const std::string& target, const std::string& data, const FileStamp& agreed)
{
    kit::SafeFileWriter writer (target, kit::WriterOptions { kTemporaryPrefix });
    writer.write (data);
    if (const auto done = writer.finish(); ! done.ok()) return told (done, target, {});
    beforePublish (target);
    return told (writer.publishReplacing (agreed, kLockWaitMilliseconds), target, changedBeforeReplacing (target));
}

bool sameExistingFile (const std::string& a, const std::string& b)
{
    struct stat sa, sb;
    return ::stat (a.c_str(), &sa) == 0 && ::stat (b.c_str(), &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

Result removeIfUnchanged (const std::string& path, const FileStamp& agreed)
{
    const auto r = kit::removeIfUnchanged (path, agreed);
    if (r.ok()) return { Status::ok, {} };
    if (r.status == kit::Status::targetChanged)
        return { Status::targetChanged, path.substr (path.find_last_of ('/') + 1) + " was changed or removed by something else in the meantime, so it was not deleted" };
    return { Status::failed, "the file could not be deleted: " + path };
}

// ====================================================================================== lock
FolderLock::FolderLock (const std::string& folder, const std::string& what)
{
    std::error_code ec;
    // (when two instances create the folder at once, one is told it failed although the folder is there)
    if (! std::filesystem::is_directory (folder, ec))
    {
        std::filesystem::create_directories (folder, ec);
        if (! std::filesystem::is_directory (folder, ec)) { reason = what + " could not be created" + nothingChanged; return; }
    }
    lock = std::make_unique<kit::FolderLock> (folder, kLockFileName, lockWaitMilliseconds());
    if (lock->held())
    {
        held = true;
        if (identity (folder, device, inode))
        {
            std::lock_guard<std::mutex> g (heldMutex());
            heldFolders().emplace_back (this, device, inode, std::this_thread::get_id());
        }
       #if FMLUME_FILE_FAULTS
        if (fileFaults().whileFolderLocked) fileFaults().whileFolderLocked();
       #endif
        return;
    }
    const auto& r = lock->outcome();
    switch (r.status)
    {
        case kit::Status::lockTimeout:     reason = what + " is in use by another FMLUME" + nothingChanged + ". Please try again"; break;
        case kit::Status::lockUnsupported: reason = what + " is on a disk without file locks, so it cannot be changed safely" + nothingChanged; break;
        case kit::Status::lockUnavailable: reason = "the system has no file lock to spare at the moment" + nothingChanged + ". Please try again"; break;
        case kit::Status::ok:
        case kit::Status::targetExists:
        case kit::Status::targetChanged:
        case kit::Status::lockRecursive:
        case kit::Status::unsupported:
        case kit::Status::ioError:
            // The Kit tells by the stage what failed (Kit K-2). As in 0.1.1: a lock file that cannot be
            // opened, or a folder that is gone again by then, "cannot be written to"; anything else
            // "could not be locked (error N)".
            if (r.status == kit::Status::ioError && (r.stage == kit::Stage::lockFile || r.stage == kit::Stage::lockFolder))
                reason = what + " cannot be written to" + nothingChanged;
            else
                reason = what + " could not be locked (error " + std::to_string (r.systemError) + ")" + nothingChanged;
            break;
    }
    lock.reset();
}

FolderLock::~FolderLock()
{
    {
        std::lock_guard<std::mutex> g (heldMutex());
        auto& v = heldFolders();
        v.erase (std::remove_if (v.begin(), v.end(), [this] (const Held& h) { return std::get<0> (h) == this; }), v.end());
    }
    // the Kit's lock releases the flock; ".lock" stays
}

// ====================================================================================== test hooks
#if FMLUME_FILE_FAULTS
// Found by the check that the plug-in binaries have no test hooks (tests/no_file_faults.sh).
extern "C" __attribute__ ((used)) const char fmlumeFileFaultsMarker[] = "fmlume-file-faults-built-in";

FileFaults& fileFaults()
{
    static FileFaults faults;
    return faults;
}

void FileFaults::reset()
{
    kit.reset();
    lockWaitMilliseconds = kLockWaitMilliseconds;
    whileFolderLocked = nullptr;
    beforePublish = nullptr;
}
#endif
} // namespace fmlume::files
