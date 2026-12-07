// Moving the file writing onto CheebowAudioKit's Core (Kit 6-1): what must not change, and the two
// things that are new (the last check before a confirmed replacement, the new-file fallback only under
// the lock). Everything happens in a temporary folder of its own.
#include "TestFramework.h"
#include "Core/Templates.h"
#include "Presets/PresetManager.h"
#include "Presets/PresetSerializer.h"
#include "Presets/SafeFile.h"
#include "Presets/SafeFileFaults.h"
#include <cheebow/audio/SafeFile.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using namespace fmlume;
namespace fs = std::filesystem;

namespace
{
struct TempDir
{
    explicit TempDir (const char* tag)
    {
        const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
        path = ((base != nullptr && base[0] != 0 ? fs::path (base) : fs::temp_directory_path()) / (std::string ("fmlume-kit-") + tag + "-" + makePatchId())).string();
        fs::create_directories (path);
    }
    ~TempDir()
    {
        files::fileFaults().reset();
        std::error_code ec;
        fs::permissions (path, fs::perms::owner_all, fs::perm_options::add, ec);
        fs::remove_all (path, ec);
    }
    std::string file (const std::string& name) const { return path + "/" + name; }
    std::string path;
};

std::string slurp (const std::string& path)
{
    std::ifstream f (path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
void spit (const std::string& path, const std::string& text)
{
    std::ofstream f (path, std::ios::binary | std::ios::trunc);
    f << text;
}
int temporaries (const std::string& dir)
{
    int n = 0;
    for (auto& e : fs::directory_iterator (dir)) n += e.path().extension() == ".tmp" ? 1 : 0;
    return n;
}

// FMLUME 0.1.0 / 0.1.1 lock the folder exactly like this (Source/Presets/SafeFile.cpp of 0.1.1):
// open "<folder>/.lock" (O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644) and flock it exclusively.
// A child process does it, so that the old program's lock is held by another process.
struct OldVersionHolder
{
    explicit OldVersionHolder (const std::string& folder)
    {
        int ready[2], release[2];
        if (::pipe (ready) != 0 || ::pipe (release) != 0) return;
        const std::string lockPath = folder + "/.lock";
        pid = ::fork();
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
        ::close (ready[1]);
        ::close (release[0]);
        releaseFd = release[1];
        char ok = 0;
        held = pid > 0 && ::read (ready[0], &ok, 1) == 1 && ok == 1;
        ::close (ready[0]);
    }
    ~OldVersionHolder()
    {
        if (releaseFd >= 0) ::close (releaseFd);
        int status = 0;
        if (pid > 0) ::waitpid (pid, &status, 0);
    }
    pid_t pid = -1;
    int releaseFd = -1;
    bool held = false;
};

// Can another process (an old FMLUME) take the lock right now, without waiting?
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
} // namespace

FM_TEST ("files", "Kit: the messages are those of FMLUME 0.1.1, word for word")
{
    TempDir t ("messages");
    auto& faults = files::fileFaults();
    const std::string target = t.file ("a.txt");
    CHECK (files::writeFile (target, "one", files::PublishMode::asNew).ok());

    const auto exists = files::writeFile (target, "two", files::PublishMode::asNew);
    CHECK (exists.status == files::Status::targetExists);
    CHECK (exists.message == "a file with this name already exists: " + target);

    for (int kind = 0; kind < 3; ++kind)
    {
        faults.reset();
        if (kind == 0) faults.failWriteAfterBytes = 1;
        if (kind == 1) faults.failSync = true;
        if (kind == 2) faults.failClose = true;
        for (auto mode : { files::PublishMode::over, files::PublishMode::asNew })
        {
            const auto r = files::writeFile (mode == files::PublishMode::over ? target : t.file ("n.txt"), "replacement", mode);
            CHECK (r.status == files::Status::failed);
            CHECK (r.message == "the file could not be written (is the disk full?)");
        }
    }
    faults.reset();
    faults.failRename = true;
    CHECK (files::writeFile (target, "x", files::PublishMode::over).message == "the file could not be saved to " + target);
    CHECK (files::writeFile (t.file ("n.txt"), "x", files::PublishMode::asNew).message == "the file could not be saved to " + t.file ("n.txt"));
    faults.reset();

    // the temporary file cannot be created (a folder that cannot be written to)
    const std::string closed = t.file ("closed");
    fs::create_directories (closed);
    fs::permissions (closed, fs::perms::owner_read | fs::perms::owner_exec);
    const auto noTemp = files::writeFile (closed + "/b.txt", "x", files::PublishMode::over);
    CHECK (noTemp.message == "the file could not be created in " + closed);
    spit (t.file ("c.txt"), "c");
    fs::permissions (closed, fs::perms::owner_all);
    spit (closed + "/d.txt", "d");
    fs::permissions (closed, fs::perms::owner_read | fs::perms::owner_exec);
    const auto noDelete = files::removeIfUnchanged (closed + "/d.txt", files::FileStamp::of (closed + "/d.txt"));
    CHECK (noDelete.status == files::Status::failed);
    CHECK (noDelete.message == "the file could not be deleted: " + closed + "/d.txt");
    fs::permissions (closed, fs::perms::owner_all);

    const auto agreed = files::FileStamp::of (t.file ("c.txt"));
    spit (t.file ("c.txt"), "changed by another program");
    const auto changed = files::removeIfUnchanged (t.file ("c.txt"), agreed);
    CHECK (changed.status == files::Status::targetChanged);
    CHECK (changed.message == "c.txt was changed or removed by something else in the meantime, so it was not deleted");

    // the folder lock
    faults.lockWaitMilliseconds = 30;
    {
        OldVersionHolder old (t.path);
        CHECK (old.held);
        files::FolderLock busy (t.path, "The folder");
        CHECK (! busy.held);
        CHECK (busy.reason == "The folder is in use by another FMLUME; nothing was changed. Please try again");
    }
    const std::pair<int, std::string> lockErrors[] = {
        { ENOTSUP, "The folder is on a disk without file locks, so it cannot be changed safely; nothing was changed" },
        { EOPNOTSUPP, "The folder is on a disk without file locks, so it cannot be changed safely; nothing was changed" },
        { ENOLCK, "the system has no file lock to spare at the moment; nothing was changed. Please try again" },
        { EIO, "The folder could not be locked (error " + std::to_string (EIO) + "); nothing was changed" },
    };
    for (const auto& [error, expected] : lockErrors)
    {
        faults.lockError = error;
        files::FolderLock failing (t.path, "The folder");
        CHECK (! failing.held);
        CHECK (failing.reason == expected);
    }
    faults.reset();
    // ".lock" cannot be opened (here it is a folder)
    const std::string odd = t.file ("odd");
    fs::create_directories (odd + "/.lock");
    {
        files::FolderLock failing (odd, "The preset folder");
        CHECK (! failing.held);
        CHECK (failing.reason == "The preset folder cannot be written to; nothing was changed");
    }
    // ".lock" is a symbolic link: never followed, as in 0.1.1 (Kit: Stage::lockFile)
    const std::string linked = t.file ("linked");
    fs::create_directories (linked);
    fs::create_symlink (t.file ("c.txt"), linked + "/.lock");
    {
        files::FolderLock failing (linked, "The preset folder");
        CHECK (! failing.held);
        CHECK (failing.reason == "The preset folder cannot be written to; nothing was changed");
    }
    // the folder cannot be created (a file is in the way)
    {
        files::FolderLock failing (t.file ("c.txt") + "/sub", "The preset folder");
        CHECK (! failing.held);
        CHECK (failing.reason == "The preset folder could not be created; nothing was changed");
    }
    CHECK (temporaries (t.path) == 0);
}

FM_TEST ("files", "Kit K-1: a folder lock may be released on another thread; the thread that took it can lock again")
{
    TempDir t ("lock-threads"); // the product's wait of 3 s: a refusal "at once" is not a timeout
    std::unique_ptr<files::FolderLock> lock;
    std::atomic<int> phase { 0 };
    bool takenAgain = false, refusedAtOnce = false;
    std::thread taker ([&] {
        lock = std::make_unique<files::FolderLock> (t.path, "The folder");
        phase = 1;
        while (phase.load() != 2) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        files::FolderLock again (t.path, "The folder");
        takenAgain = again.held;
        const auto start = std::chrono::steady_clock::now();
        files::FolderLock twice (t.path, "The folder"); // this thread holds it again: refused at once
        refusedAtOnce = ! twice.held && std::chrono::steady_clock::now() - start < std::chrono::milliseconds (500);
    });
    while (phase.load() != 1) std::this_thread::sleep_for (std::chrono::milliseconds (1));
    CHECK (lock->held);
    lock.reset(); // released on this thread, not on the one that took it
    phase = 2;
    taker.join();
    CHECK (takenAgain);
    CHECK (refusedAtOnce);
    files::FolderLock mine (t.path, "The folder");
    CHECK (mine.held);
}

FM_TEST ("files", "Kit: FMLUME 0.1.0 / 0.1.1 and this version exclude each other (\".lock\", 3 s), also across processes")
{
    TempDir t ("old-lock");
    {
        files::FolderLock mine (t.path, "The folder");
        CHECK (mine.held);
        CHECK (fs::is_regular_file (t.file (".lock")));
        CHECK (! oldVersionCouldLockNow (t.path)); // an old FMLUME has to wait while this one writes
    }
    CHECK (oldVersionCouldLockNow (t.path));        // ... and gets it once it is released
    CHECK (fs::is_regular_file (t.file (".lock"))); // the lock file stays

    {
        OldVersionHolder old (t.path);
        CHECK (old.held);
        // the default wait is 3 s, as in 0.1.1
        const auto start = std::chrono::steady_clock::now();
        files::FolderLock waiting (t.path, "The folder");
        const auto waited = std::chrono::steady_clock::now() - start;
        CHECK (! waiting.held);
        CHECK (waited >= std::chrono::milliseconds (2900) && waited < std::chrono::milliseconds (4500));
        // a save of this version while an old one holds the folder changes nothing
        files::fileFaults().lockWaitMilliseconds = 30;
        PresetManager m;
        m.setUserDirectory (t.path);
        std::string err;
        CHECK (m.saveUser (makeCategoryPreset (Category::Bass), "While Old Writes", nullptr, &err) == PresetManager::SaveOutcome::failed);
        CHECK (err.find ("in use by another FMLUME") != std::string::npos);
        CHECK (! fs::exists (t.file ("While Old Writes.fmlume")));
    }
    files::fileFaults().reset();
    files::FolderLock after (t.path, "The folder");
    CHECK (after.held);
}

FM_TEST ("files", "Kit: a confirmed replacement is checked once more right before the rename; a later change is kept")
{
    TempDir t ("late");
    PresetManager a;
    a.setUserDirectory (t.path);
    std::string err;
    CHECK (a.saveUser (makeCategoryPreset (Category::Lead), "Late", nullptr, &err) == PresetManager::SaveOutcome::saved);
    const auto asked = a.saveTarget ("Late"); // what the user was asked about
    const std::string path = t.file ("Late.fmlume");

    // A program that does not take the folder lock rewrites the file after FMLUME checked it inside the
    // lock, but before the new file gets the name.
    const std::string foreign = "{\"written by\":\"another program\"}";
    files::fileFaults().beforePublish = [&] (const std::string& target) { if (target == path) spit (path, foreign); };
    CHECK (a.saveUser (makeCategoryPreset (Category::Pad), "Late", &asked.stamp, &err) == PresetManager::SaveOutcome::changed);
    files::fileFaults().reset();
    CHECK (slurp (path) == foreign);
    CHECK (err == "the preset 'Late' was changed or removed by another FMLUME in the meantime, so it was not replaced. Nothing was written");
    CHECK (temporaries (t.path) == 0);

    // the stamp kept from the question is what counts: a fresh one taken after the change is not used
    CHECK (a.saveUser (makeCategoryPreset (Category::Pad), "Late", &asked.stamp, &err) == PresetManager::SaveOutcome::changed);
    CHECK (slurp (path) == foreign);
    const auto askedAgain = a.saveTarget ("Late");
    CHECK (a.saveUser (makeCategoryPreset (Category::Pad), "Late", &askedAgain.stamp, &err) == PresetManager::SaveOutcome::saved);
    CHECK (slurp (path) != foreign);
}

FM_TEST ("files", "Kit: without the folder lock, a new file on a disk without exclusive rename or links is refused (Export then takes the lock, D-079)")
{
    TempDir t ("nolock");
    auto& faults = files::fileFaults();
    faults.noExclusiveRename = true;
    faults.noHardLinks = true;
    // without the lock (the development tools): refused, nothing created
    std::string err;
    const auto refused = files::writeFile (t.file ("e.fmlume"), "x", files::PublishMode::asNew);
    CHECK (refused.status == files::Status::unsupported);
    CHECK (refused.message.find ("cannot create a file without the risk of replacing another one") != std::string::npos);
    CHECK (! fs::exists (t.file ("e.fmlume")));
    // user presets are saved under the lock: the reserved-name fallback still works there, as in 0.1.1
    PresetManager m;
    m.setUserDirectory (t.path);
    CHECK (m.saveUser (makeCategoryPreset (Category::Keys), "Under Lock", nullptr, &err) == PresetManager::SaveOutcome::saved);
    CHECK (fs::is_regular_file (t.file ("Under Lock.fmlume")));
    CHECK (m.saveUser (makeCategoryPreset (Category::Keys), "Under Lock", nullptr, &err) == PresetManager::SaveOutcome::exists);
    // the lock of another folder does not count
    TempDir other ("nolock-other");
    files::FolderLock lockOfOther (other.path, "x");
    CHECK (lockOfOther.held);
    CHECK (files::writeFile (t.file ("f.txt"), "x", files::PublishMode::asNew).status == files::Status::unsupported);
    CHECK (! fs::exists (t.file ("f.txt")));
    faults.reset();
    CHECK (temporaries (t.path) == 0);
}

// D-079: Export of a new file to a disk without exclusive rename or links (exFAT; simulated, no disk images) works as
// in 0.1.1, under the lock of the destination folder. Nothing that is there is replaced; without the lock nothing
// is written; an ordinary disk takes no lock.
FM_TEST ("files", "Export of a new file on a disk without exclusive rename or links works under the destination folder's lock (D-079)")
{
    TempDir t ("exportlock");
    auto& faults = files::fileFaults();
    faults.noExclusiveRename = true;
    faults.noHardLinks = true;
    faults.lockWaitMilliseconds = 20;
    std::string err;

    // a new file: written, ".lock" left in that folder, no temporary files
    CHECK (PresetManager::exportAsNew (t.file ("e.fmlume"), makeCategoryPreset (Category::Keys), &err));
    CHECK (fs::is_regular_file (t.file ("e.fmlume")));
    Preset back;
    CHECK (PresetManager::importFrom (t.file ("e.fmlume"), back, &err));
    CHECK (fs::exists (t.file (".lock")));
    CHECK (temporaries (t.path) == 0);

    // a file that is there is not replaced
    spit (t.file ("own.fmlume"), "the user's own file");
    CHECK (! PresetManager::exportAsNew (t.file ("own.fmlume"), makeCategoryPreset (Category::Keys), &err));
    CHECK (slurp (t.file ("own.fmlume")) == "the user's own file");

    // made by something else just before the name is given: not replaced
    const auto raced = t.file ("raced.fmlume");
    faults.beforePublish = [&] (const std::string& target) { if (target == raced && ! fs::exists (raced)) spit (raced, "made by something else"); };
    CHECK (! PresetManager::exportAsNew (raced, makeCategoryPreset (Category::Keys), &err));
    faults.beforePublish = nullptr;
    CHECK (slurp (raced) == "made by something else");
    CHECK (temporaries (t.path) == 0);

    // another FMLUME (0.1.0 / 0.1.1 take the same ".lock") holds the folder: nothing is written
    {
        const int handle = ::open (t.file (".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        CHECK (handle >= 0);
        CHECK (::flock (handle, LOCK_EX | LOCK_NB) == 0);
        CHECK (! PresetManager::exportAsNew (t.file ("busy.fmlume"), makeCategoryPreset (Category::Keys), &err));
        CHECK (err == "The folder " + t.path + " is in use by another FMLUME; nothing was changed. Please try again");
        CHECK (! fs::exists (t.file ("busy.fmlume")));
        ::close (handle);
    }
    CHECK (temporaries (t.path) == 0);

    // two at once to the same new name: one creates it, the other replaces nothing
    {
        faults.lockWaitMilliseconds = 3000;
        const auto both = t.file ("both.fmlume");
        std::atomic<bool> go { false };
        std::atomic<int> succeeded { 0 };
        const auto run = [&] (Category c) {
            while (! go.load()) std::this_thread::yield();
            std::string e;
            if (PresetManager::exportAsNew (both, makeCategoryPreset (c), &e)) ++succeeded;
        };
        std::thread a ([&] { run (Category::Keys); }), b ([&] { run (Category::Bell); });
        go = true;
        a.join();
        b.join();
        CHECK (succeeded.load() == 1);
        Preset whole;
        CHECK (PresetManager::importFrom (both, whole, &err));
        CHECK (temporaries (t.path) == 0);
    }
    faults.reset();

    // an ordinary disk: no lock, no ".lock"
    TempDir plain ("exportplain");
    CHECK (PresetManager::exportAsNew (plain.file ("p.fmlume"), makeCategoryPreset (Category::Keys), &err));
    CHECK (! fs::exists (plain.file (".lock")));
}

// SDK 0.5.0 (Kit K-3): the Kit itself now allows its reserved-name fallback only to a thread that holds the
// FolderLock of a folder containing the file (the parent or one above it). FMLUME asks for the fallback only when
// this thread holds the lock of the file's own folder, which is stricter, so FMLUME's own check stays
// (docs/DECISIONS.md). Here: a lock over a folder above is enough for the Kit, but FMLUME still refuses.
FM_TEST ("files", "Kit K-3: the Kit accepts the lock of a folder above the file; FMLUME keeps its own rule (the file's own folder only)")
{
    TempDir t ("k3");
    auto& faults = files::fileFaults();
    fs::create_directories (t.file ("sub"));
    files::FolderLock top (t.path, "The folder");
    CHECK (top.held);
    CHECK (cheebow::audio::files::thisThreadHoldsFolderLockOver (t.file ("sub/f.txt"))); // the Kit alone would accept it
    bool otherThread = true;
    std::thread ([&] { otherThread = cheebow::audio::files::thisThreadHoldsFolderLockOver (t.file ("g.txt")); }).join();
    CHECK (! otherThread);
    faults.noExclusiveRename = true;
    faults.noHardLinks = true;
    const auto refused = files::writeFile (t.file ("sub/f.txt"), "x", files::PublishMode::asNew);
    CHECK (refused.status == files::Status::unsupported);
    CHECK (refused.message.find ("cannot create a file without the risk of replacing another one") != std::string::npos);
    CHECK (! fs::exists (t.file ("sub/f.txt")));
    // in the locked folder itself both agree: the reserved-name fallback works, as in 0.1.1
    CHECK (files::writeFile (t.file ("g.txt"), "x", files::PublishMode::asNew).ok());
    CHECK (slurp (t.file ("g.txt")) == "x");
    CHECK (files::writeFile (t.file ("g.txt"), "y", files::PublishMode::asNew).status == files::Status::targetExists);
    faults.reset();
    CHECK (temporaries (t.path) == 0);
    CHECK (temporaries (t.file ("sub")) == 0);
}

FM_TEST ("files", "Kit: the bytes written are exactly the bytes given (text and binary); temporary files start with .fmlume-")
{
    TempDir t ("bytes");
    std::string binary;
    for (int i = 0; i < 70000; ++i) binary.push_back ((char) (i * 7 % 256));
    CHECK (files::writeFile (t.file ("b.bin"), binary, files::PublishMode::asNew).ok());
    CHECK (slurp (t.file ("b.bin")) == binary);
    // the name of the temporary file, seen just before it gets its real name
    std::string seen;
    files::fileFaults().beforePublish = [&] (const std::string&) {
        for (auto& e : fs::directory_iterator (t.path))
            if (e.path().extension() == ".tmp") seen = e.path().filename().string();
    };
    CHECK (files::writeFile (t.file ("c.txt"), "text\n", files::PublishMode::asNew).ok());
    files::fileFaults().reset();
    CHECK (seen.rfind (".fmlume-", 0) == 0 && seen.size() == std::string (".fmlume-").size() + 16 + 4);
    CHECK (slurp (t.file ("c.txt")) == "text\n");
    CHECK (temporaries (t.path) == 0);
}
