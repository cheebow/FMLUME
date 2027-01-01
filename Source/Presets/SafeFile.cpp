#include "Presets/SafeFile.h"
#include "Core/Utf8Path.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <sys/stat.h>
#endif
#if FMLUME_FILE_FAULTS
 #include "Presets/SafeFileFaults.h"
#endif

namespace fmlume::files
{
namespace
{
const std::string nothingChanged = "; nothing was changed";

#if defined (_WIN32)
std::string folderOf (const std::string& path)
{
    const auto slash = path.find_last_of (kPathSeparators);
    if (slash == std::string::npos) return ".";
    return path.substr (0, slash == 0 || (slash == 2 && path[1] == ':') ? slash + 1 : slash); // "C:\" keeps its separator
}

// The volume and the 128-bit file id (inode: the low half, high: the other one; the Kit's FileStamp uses the same).
// Links are followed, as stat does.
bool identity (const std::string& path, std::uint64_t& device, std::uint64_t& inode, std::uint64_t& high)
{
    const auto native = pathFromUtf8 (path);
    if (native.empty()) return false;
    const HANDLE file = ::CreateFileW (native.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr); // (the flag is what opens a folder)
    if (file == INVALID_HANDLE_VALUE) return false;
    FILE_ID_INFO id {};
    const bool ok = ::GetFileInformationByHandleEx (file, FileIdInfo, &id, sizeof (id)) != 0;
    ::CloseHandle (file);
    if (! ok) return false;
    static_assert (sizeof (id.FileId.Identifier) == 2 * sizeof (std::uint64_t));
    device = id.VolumeSerialNumber;
    std::memcpy (&inode, id.FileId.Identifier, sizeof (inode));
    std::memcpy (&high, id.FileId.Identifier + sizeof (inode), sizeof (high));
    return true;
}
#else
std::string folderOf (const std::string& path)
{
    const auto slash = path.find_last_of ('/');
    return slash == std::string::npos ? std::string (".") : (slash == 0 ? std::string ("/") : path.substr (0, slash));
}

bool identity (const std::string& path, std::uint64_t& device, std::uint64_t& inode, std::uint64_t& high)
{
    struct stat info;
    if (::stat (path.c_str(), &info) != 0) return false;
    device = (std::uint64_t) info.st_dev;
    inode = (std::uint64_t) info.st_ino;
    high = 0;
    return true;
}
#endif

// The folders whose FolderLock is held, with the thread that took it (by device and file id). Only that
// thread may use the cooperative new-file fallback in that folder. Never touched by the audio thread.
using Held = std::tuple<const void*, std::uint64_t, std::uint64_t, std::uint64_t, std::thread::id>; // lock, device, inode, its high half, thread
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
    std::uint64_t device = 0, inode = 0, high = 0;
    if (! identity (folderOf (target), device, inode, high)) return false;
    const auto me = std::this_thread::get_id();
    std::lock_guard<std::mutex> g (heldMutex());
    for (const auto& [lock, d, i, h, thread] : heldFolders())
        if (d == device && i == inode && h == high && thread == me) return true;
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
    return target.substr (target.find_last_of (kPathSeparators) + 1) + " was changed or removed by something else in the meantime, so it was not replaced";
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
    std::uint64_t da = 0, ia = 0, ha = 0, db = 0, ib = 0, hb = 0;
    return identity (a, da, ia, ha) && identity (b, db, ib, hb) && da == db && ia == ib && ha == hb;
}

Result removeIfUnchanged (const std::string& path, const FileStamp& agreed)
{
    const auto r = kit::removeIfUnchanged (path, agreed);
    if (r.ok()) return { Status::ok, {} };
    if (r.status == kit::Status::targetChanged)
        return { Status::targetChanged, path.substr (path.find_last_of (kPathSeparators) + 1) + " was changed or removed by something else in the meantime, so it was not deleted" };
    return { Status::failed, "the file could not be deleted: " + path };
}

// ====================================================================================== lock
FolderLock::FolderLock (const std::string& folder, const std::string& what)
{
    std::error_code ec;
    const auto folderPath = pathFromUtf8 (folder);
    // (when two instances create the folder at once, one is told it failed although the folder is there)
    if (! std::filesystem::is_directory (folderPath, ec))
    {
        std::filesystem::create_directories (folderPath, ec);
        if (! std::filesystem::is_directory (folderPath, ec)) { reason = what + " could not be created" + nothingChanged; return; }
    }
    lock = std::make_unique<kit::FolderLock> (folder, kLockFileName, lockWaitMilliseconds());
    if (lock->held())
    {
        held = true;
        if (identity (folder, device, inode, identityHigh))
        {
            std::lock_guard<std::mutex> g (heldMutex());
            heldFolders().emplace_back (this, device, inode, identityHigh, std::this_thread::get_id());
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
#if defined (_MSC_VER)
// (MSVC has no __attribute__ ((used)): the linker is asked to keep it)
extern "C" const char fmlumeFileFaultsMarker[] = "fmlume-file-faults-built-in";
#pragma comment (linker, "/include:fmlumeFileFaultsMarker")
#else
extern "C" __attribute__ ((used)) const char fmlumeFileFaultsMarker[] = "fmlume-file-faults-built-in";
#endif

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
