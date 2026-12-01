#include "Presets/SafeFile.h"
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <mutex>
#include <random>
#include <sys/file.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace fmlume::files
{
namespace
{
bool sameFile (const struct stat& a, const struct stat& b) noexcept { return a.st_dev == b.st_dev && a.st_ino == b.st_ino; }

FileStamp stampOf (const struct stat& info) noexcept
{
    FileStamp s;
    s.exists = true;
    s.device = (uint64_t) info.st_dev;
    s.inode = (uint64_t) info.st_ino;
    s.size = (int64_t) info.st_size;
   #if defined (__APPLE__) || defined (__FreeBSD__)
    s.modifiedSeconds = (int64_t) info.st_mtimespec.tv_sec;
    s.modifiedNanoseconds = (int64_t) info.st_mtimespec.tv_nsec;
   #else
    s.modifiedSeconds = (int64_t) info.st_mtim.tv_sec;
    s.modifiedNanoseconds = (int64_t) info.st_mtim.tv_nsec;
   #endif
    return s;
}

std::string folderOf (const std::string& path)
{
    const auto slash = path.find_last_of ('/');
    return slash == std::string::npos ? std::string (".") : (slash == 0 ? std::string ("/") : path.substr (0, slash));
}

std::string randomHex()
{
    static std::mutex m;
    static std::mt19937_64 rng { std::random_device {}() ^ (uint64_t) std::chrono::steady_clock::now().time_since_epoch().count() ^ ((uint64_t) ::getpid() << 32) };
    std::lock_guard<std::mutex> lock (m);
    char buf[24];
    std::snprintf (buf, sizeof (buf), "%016llx", (unsigned long long) rng());
    return buf;
}

// Takes an exclusive flock without waiting for ever. Returns 0, or the errno that explains why not
// (EWOULDBLOCK: another writer held it for the whole wait).
int lockExclusively (int handle, int waitMilliseconds)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (waitMilliseconds > 0 ? waitMilliseconds : 0);
    for (;;)
    {
        int error = fileFaults().lockError.load();
        if (error == 0)
        {
            if (::flock (handle, LOCK_EX | LOCK_NB) == 0) return 0;
            error = errno;
        }
        if (error == EINTR) continue;
        if (error != EWOULDBLOCK || std::chrono::steady_clock::now() >= deadline) return error;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
}

bool lockIsUnsupported (int error) noexcept { return error == ENOTSUP || error == EOPNOTSUPP; }
} // namespace

FileFaults& fileFaults()
{
    static FileFaults faults;
    return faults;
}

void FileFaults::reset()
{
    failWriteAfterBytes = -1;
    failSync = false;
    failClose = false;
    failRename = false;
    temporaryNameCollisions = 0;
    lockError = 0;
    lockWaitMilliseconds = 3000;
    noExclusiveRename = false;
    noHardLinks = false;
    beforeFinalRename = nullptr;
    whileFolderLocked = nullptr;
    beforePublish = nullptr;
}

FileStamp FileStamp::of (const std::string& path)
{
    struct stat info;
    if (::lstat (path.c_str(), &info) != 0) return {};
    return stampOf (info);
}

// ====================================================================================== writer
SafeFileWriter::SafeFileWriter (const std::string& targetToUse) : target (targetToUse)
{
    const std::string folder = folderOf (target);
    auto& faults = fileFaults();
    // O_EXCL: a name in use (another writer's, anything) is not opened, truncated or removed.
    for (int attempt = 0; attempt < 16 && handle < 0; ++attempt)
    {
        temporary = folder + "/" + (attempt < faults.temporaryNameCollisions.load() ? std::string (".fmlume-collision.tmp")
                                                                                     : ".fmlume-" + randomHex() + ".tmp");
        handle = ::open (temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (handle < 0 && errno != EEXIST) break;
    }
    if (handle < 0) temporary.clear();
}

SafeFileWriter::~SafeFileWriter()
{
    if (handle >= 0) ::close (handle);
    // Only this writer's own file is removed. After publishing it has another name.
    if (! temporary.empty() && ! published) ::unlink (temporary.c_str());
}

bool SafeFileWriter::write (const void* data, size_t numBytes)
{
    if (handle < 0 || failed) { failed = true; return false; }
    const char* bytes = static_cast<const char*> (data);
    size_t done = 0;
    while (done < numBytes)
    {
        size_t chunk = numBytes - done;
        if (const auto limit = fileFaults().failWriteAfterBytes.load(); limit >= 0)
        {
            if (bytesWritten >= limit) { failed = true; return false; }
            chunk = (size_t) std::min<int64_t> ((int64_t) chunk, limit - bytesWritten);
        }
        const auto written = ::write (handle, bytes + done, chunk);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { failed = true; return false; }
        done += (size_t) written;
        bytesWritten += (int64_t) written;
    }
    return true;
}

Result SafeFileWriter::finish()
{
    if (finished) return failed ? Result { Status::failed, "the file could not be written" } : Result { Status::ok, {} };
    if (handle < 0) return { Status::failed, "the file could not be created in " + folderOf (target) };
    // fsync is called for the errors it reports (a full disk may only show here), not as a promise
    // against power loss.
    if (! failed && (fileFaults().failSync.load() || ::fsync (handle) != 0)) failed = true;
    const int closed = ::close (handle);
    handle = -1;
    finished = true;
    if (closed != 0 || fileFaults().failClose.load()) failed = true;
    return failed ? Result { Status::failed, "the file could not be written (is the disk full?)" } : Result { Status::ok, {} };
}

Result moveFileAsNew (const std::string& from, const std::string& to)
{
    auto& faults = fileFaults();
    const auto exists = [&to] { return Result { Status::targetExists, "a file with this name already exists: " + to }; };
    const auto cannot = [&to] { return Result { Status::failed, "the file could not be saved to " + to }; };
    if (faults.failRename.load()) return cannot();

    // 1. A rename that refuses to replace: one operation, nothing is overwritten.
   #if defined (__APPLE__)
    if (! faults.noExclusiveRename.load())
    {
        if (::renamex_np (from.c_str(), to.c_str(), RENAME_EXCL) == 0) return { Status::ok, {} };
        if (errno == EEXIST) return exists();
        if (errno != ENOTSUP && errno != EINVAL) return cannot();
    }
   #endif

    // 2. A second name for the file. This fails as well when the name is taken.
    if (! faults.noHardLinks.load())
    {
        if (::link (from.c_str(), to.c_str()) == 0)
        {
            if (::unlink (from.c_str()) == 0) return { Status::ok, {} };
            // The file has both names now. Take the new one back so that the report (nothing moved) is true.
            if (::unlink (to.c_str()) == 0) return cannot();
            return { Status::ok, {} }; // neither name can be removed: the file is at the new name, which is the fact to report
        }
        if (errno == EEXIST) return exists();
        if (errno != ENOTSUP && errno != EOPNOTSUPP && errno != EPERM) return cannot();
    }

    // 3. Neither (exFAT, some network shares): reserve the name with an empty file of our own
    //    (fails when the name is taken) and move the file onto it.
    const int placeholder = ::open (to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (placeholder < 0) return errno == EEXIST ? exists() : cannot();
    const auto stillOurs = [placeholder, &to] {
        struct stat ours, named;
        return ::fstat (placeholder, &ours) == 0 && ::lstat (to.c_str(), &named) == 0 && sameFile (ours, named) && named.st_size == 0 && ours.st_size == 0;
    };
    const int lockError = ::flock (placeholder, LOCK_EX | LOCK_NB) == 0 ? 0 : errno;
    bool moved = false;
    if (lockError == 0 || lockIsUnsupported (lockError))
    {
        if (faults.beforeFinalRename) faults.beforeFinalRename();
        // Checked as late as possible. If something else has the name now it is not ours to replace.
        if (stillOurs()) moved = ::rename (from.c_str(), to.c_str()) == 0;
    }
    if (! moved && stillOurs()) ::unlink (to.c_str()); // give the reserved name back, only if it is still our empty file
    ::close (placeholder);
    return moved ? Result { Status::ok, {} } : cannot();
}

Result SafeFileWriter::publishAsNew()
{
    if (! finished || failed || published) return { Status::failed, "the file could not be written" };
    auto result = moveFileAsNew (temporary, target);
    published = result.ok();
    return result;
}

Result SafeFileWriter::publishOver()
{
    if (! finished || failed || published) return { Status::failed, "the file could not be written" };
    // rename(2) either puts the new file in place or leaves the old one, in one operation.
    if (fileFaults().failRename.load() || ::rename (temporary.c_str(), target.c_str()) != 0)
        return { Status::failed, "the file could not be saved to " + target };
    published = true;
    return { Status::ok, {} };
}

Result writeFile (const std::string& target, const std::string& data, PublishMode mode)
{
    SafeFileWriter writer (target);
    writer.write (data.data(), data.size());
    if (const auto done = writer.finish(); ! done.ok()) return done;
    if (fileFaults().beforePublish) fileFaults().beforePublish (target);
    return mode == PublishMode::asNew ? writer.publishAsNew() : writer.publishOver();
}

bool sameExistingFile (const std::string& a, const std::string& b)
{
    struct stat sa, sb;
    return ::stat (a.c_str(), &sa) == 0 && ::stat (b.c_str(), &sb) == 0 && sameFile (sa, sb);
}

Result removeIfUnchanged (const std::string& path, const FileStamp& agreed)
{
    const auto changed = [&path] {
        return Result { Status::targetChanged, path.substr (path.find_last_of ('/') + 1) + " was changed or removed by something else in the meantime, so it was not deleted" };
    };
    if (! agreed.exists || FileStamp::of (path) != agreed) return changed();
    if (::unlink (path.c_str()) != 0) return { Status::failed, "the file could not be deleted: " + path };
    return { Status::ok, {} };
}

// ====================================================================================== lock
FolderLock::FolderLock (const std::string& folder, const std::string& what)
{
    const std::string nothingChanged = "; nothing was changed";
    std::error_code ec;
    // (when two instances create the folder at once, one is told it failed although the folder is there)
    if (! std::filesystem::is_directory (folder, ec))
    {
        std::filesystem::create_directories (folder, ec);
        if (! std::filesystem::is_directory (folder, ec)) { reason = what + " could not be created" + nothingChanged; return; }
    }
    handle = ::open ((folder + "/.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (handle < 0) { reason = what + " cannot be written to" + nothingChanged; return; }
    const int error = lockExclusively (handle, fileFaults().lockWaitMilliseconds.load());
    if (error == 0)
    {
        held = true;
        if (fileFaults().whileFolderLocked) fileFaults().whileFolderLocked();
        return;
    }
    if (error == EWOULDBLOCK) reason = what + " is in use by another FMLUME" + nothingChanged + ". Please try again";
    else if (lockIsUnsupported (error)) reason = what + " is on a disk without file locks, so it cannot be changed safely" + nothingChanged;
    else if (error == ENOLCK) reason = "the system has no file lock to spare at the moment" + nothingChanged + ". Please try again";
    else reason = what + " could not be locked (error " + std::to_string (error) + ")" + nothingChanged;
}

FolderLock::~FolderLock()
{
    if (handle >= 0) ::close (handle); // releases the lock; the file stays
}
} // namespace fmlume::files
