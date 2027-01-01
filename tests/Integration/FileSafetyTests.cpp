// Regression tests of the maintenance update: safe file writing and the guards of the user preset
// folder (LEGACY-006, LEGACY-012). Everything happens in a temporary folder of its own.
#include "TestFramework.h"
#include "TestOs.h"
#include "Core/Utf8Path.h"
#include "Core/Json.h"
#include "Core/Templates.h"
#include "Presets/PresetManager.h"
#include "Presets/PresetSerializer.h"
#include "Presets/SafeFile.h"
#include "Presets/SafeFileFaults.h"
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>
#include <condition_variable>
#include <mutex>
#if ! defined (_WIN32)
 #include <sys/stat.h>
 #include <unistd.h>
#endif

using namespace fmlume;
namespace fs = std::filesystem;

namespace
{
// A new folder under FMLUME_TEST_TEMP_DIR (or the system's temporary folder), removed at the end.
struct TempDir
{
    explicit TempDir (const char* tag)
    {
        const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
        path = ((base != nullptr && base[0] != 0 ? fs::path (base) : fs::temp_directory_path()) / (std::string ("fmlume-") + tag + "-" + makePatchId())).string();
        fs::create_directories (path);
    }
    ~TempDir()
    {
        files::fileFaults().reset();
        std::error_code ec;
        fs::remove_all (path, ec);
    }
    std::string file (const std::string& name) const { return path + kPathSeparator + name; }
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
// name -> content of every entry of a folder: "nothing changed" means these maps are equal.
std::map<std::string, std::string> snapshot (const std::string& dir)
{
    std::map<std::string, std::string> m;
    for (auto& e : fs::directory_iterator (dir)) m[e.path().filename().string()] = e.is_regular_file() ? slurp (e.path().string()) : "<dir>";
    return m;
}
int temporaries (const std::string& dir)
{
    int n = 0;
    for (auto& e : fs::directory_iterator (dir)) n += e.path().extension() == ".tmp" ? 1 : 0;
    return n;
}
Preset sound (Category c, const char* description)
{
    Preset p = makeCategoryPreset (c);
    p.meta.description = description;
    return p;
}
// Holds the folder lock on a thread of its own until it is destroyed (another instance's save in progress).
struct LockHolder
{
    explicit LockHolder (const std::string& folder)
        : thread ([this, folder] {
              files::FolderLock lock (folder, "x");
              {
                  std::lock_guard<std::mutex> g (m);
                  held = lock.held;
                  ready = true;
              }
              cv.notify_all();
              std::unique_lock<std::mutex> g (m);
              cv.wait (g, [this] { return done; });
          })
    {
        std::unique_lock<std::mutex> g (m);
        cv.wait (g, [this] { return ready; });
    }
    ~LockHolder()
    {
        {
            std::lock_guard<std::mutex> g (m);
            done = true;
        }
        cv.notify_all();
        thread.join();
    }
    std::mutex m;
    std::condition_variable cv;
    bool ready = false, done = false, held = false;
    std::thread thread;
};

std::string descriptionIn (const std::string& path)
{
    Preset p;
    return PresetManager::importFrom (path, p) ? p.meta.description : std::string ("<unreadable>");
}
} // namespace

FM_TEST ("files", "SafeFile: a new file never replaces anything; a failed write leaves the target as it was")
{
    TempDir t ("files");
    const std::string target = t.file ("a.txt");
    CHECK (files::writeFile (target, "one", files::PublishMode::asNew).ok());
    CHECK (slurp (target) == "one");
    const auto again = files::writeFile (target, "two", files::PublishMode::asNew);
    CHECK (again.status == files::Status::targetExists);
    CHECK (slurp (target) == "one");
    CHECK (files::writeFile (target, "three", files::PublishMode::over).ok());
    CHECK (slurp (target) == "three");
    CHECK (temporaries (t.path) == 0);

    auto& faults = files::fileFaults();
    for (int kind = 0; kind < 4; ++kind)
    {
        faults.reset();
        if (kind == 0) faults.failWriteAfterBytes = 2;
        if (kind == 1) faults.failSync = true;
        if (kind == 2) faults.failClose = true;
        if (kind == 3) faults.failRename = true;
        for (auto mode : { files::PublishMode::over, files::PublishMode::asNew })
        {
            const auto r = files::writeFile (target, "a much longer replacement text", mode);
            CHECK (! r.ok());
            CHECK (slurp (target) == "three");   // the existing file is intact, not truncated
            CHECK (temporaries (t.path) == 0);   // and this writer's temporary file is gone
        }
        const auto fresh = files::writeFile (t.file ("never.txt"), "a new file that is never finished", files::PublishMode::asNew);
        CHECK (! fresh.ok());
        CHECK (! fs::exists (t.file ("never.txt")));
    }
    faults.reset();

    // A file that already has the temporary name (another writer's, or anything else) is neither
    // opened nor removed: another name is used. (The name tried first is the Kit's test name.)
    const std::string collision = t.file (files::FileFaults::collisionName);
    spit (collision, "someone else's");
    faults.temporaryNameCollisions = 3;
    CHECK (files::writeFile (target, "four", files::PublishMode::over).ok());
    CHECK (slurp (target) == "four");
    CHECK (slurp (collision) == "someone else's");
    faults.reset();

    // A symbolic link planted under the temporary name is not written through.
    fs::remove (collision);
    spit (t.file ("victim.txt"), "victim");
    if (fmtest::os::makeSymlink (t.file ("victim.txt"), collision))
    {
        faults.temporaryNameCollisions = 2;
        CHECK (files::writeFile (target, "five", files::PublishMode::over).ok());
        CHECK (slurp (t.file ("victim.txt")) == "victim");
    }
    faults.reset();
}

FM_TEST ("files", "SafeFile: the fallbacks for disks without exclusive rename or hard links refuse an existing name too")
{
    TempDir t ("files-fallback");
    auto& faults = files::fileFaults();
    for (int level = 0; level < 3; ++level)
    {
        faults.reset();
        faults.noExclusiveRename = level >= 1;
        faults.noHardLinks = level >= 2;
        // The last fallback (reserving the name) is only used while the folder lock is held.
        std::unique_ptr<files::FolderLock> lock;
       #if defined (_WIN32)
        // (the Kit has no hard link step there: without exclusive rename it goes straight to the last fallback)
        if (level == 1) lock = std::make_unique<files::FolderLock> (t.path, "The folder");
       #endif
        if (level == 2) lock = std::make_unique<files::FolderLock> (t.path, "The folder");
        const std::string target = t.file ("f" + std::to_string (level) + ".txt");
        CHECK (files::writeFile (target, "first", files::PublishMode::asNew).ok());
        CHECK (files::writeFile (target, "second", files::PublishMode::asNew).status == files::Status::targetExists);
        CHECK (slurp (target) == "first");
        CHECK (temporaries (t.path) == 0);
    }
    // Without the lock, a disk that has neither is refused (nothing is created, nothing is left).
    faults.reset();
    faults.noExclusiveRename = true;
    faults.noHardLinks = true;
    {
        const auto refused = files::writeFile (t.file ("unlocked.txt"), "x", files::PublishMode::asNew);
        CHECK (refused.status == files::Status::unsupported);
        CHECK (refused.message.find ("cannot create a file without the risk of replacing another one") != std::string::npos);
        CHECK (! fs::exists (t.file ("unlocked.txt")));
        CHECK (temporaries (t.path) == 0);
    }
    // Last fallback: the reserved name is checked again immediately before the move. Something that
    // took the name in between is not replaced.
    files::FolderLock lock (t.path, "The folder");
    CHECK (lock.held);
    const std::string raced = t.file ("raced.txt");
    faults.beforeFinalRename = [&raced] {
        fs::remove (raced);
        std::ofstream (raced) << "the other program's file";
    };
    CHECK (! files::writeFile (raced, "mine", files::PublishMode::asNew).ok());
    CHECK (slurp (raced) == "the other program's file");
    CHECK (temporaries (t.path) == 0);
    faults.reset();
}

FM_TEST ("files", "FolderLock excludes a second holder, also inside one process, and reports why it could not be taken")
{
    TempDir t ("files-lock");
    auto& faults = files::fileFaults();
    {
        files::FolderLock first (t.path, "The folder");
        CHECK (first.held);
        faults.lockWaitMilliseconds = 60;
        bool secondHeld = true;
        std::string secondReason;
        std::thread other ([&] { files::FolderLock second (t.path, "The folder"); secondHeld = second.held; secondReason = second.reason; });
        other.join();
        CHECK (! secondHeld);
        CHECK (secondReason.find ("in use by another FMLUME") != std::string::npos);
        // the same thread asking again fails at once instead of waiting for itself
        faults.lockWaitMilliseconds = 3000;
        const auto start = std::chrono::steady_clock::now();
        files::FolderLock again (t.path, "The folder");
        CHECK (! again.held);
        CHECK (again.reason.find ("nothing was changed") != std::string::npos);
        CHECK (std::chrono::steady_clock::now() - start < std::chrono::milliseconds (500));
    }
    faults.reset();
    {
        files::FolderLock again (t.path, "The folder"); // released with the first holder
        CHECK (again.held);
    }
    // a waiting writer gets the lock when the holder (another thread) lets go. A lock is released on the
    // thread that took it (the Kit's FolderLock keeps per-thread bookkeeping).
    {
        auto holder = std::make_unique<LockHolder> (t.path);
        CHECK (holder->held);
        std::thread release ([&holder] { std::this_thread::sleep_for (std::chrono::milliseconds (80)); holder.reset(); });
        files::FolderLock waiter (t.path, "The folder");
        CHECK (waiter.held);
        release.join();
    }
    for (int error : { ENOTSUP, ENOLCK, EIO })
    {
        faults.lockError = fmtest::os::nativeError (error);
        files::FolderLock failing (t.path, "The folder");
        CHECK (! failing.held);
        CHECK (failing.reason.find ("nothing was changed") != std::string::npos);
    }
    faults.reset();

    // removeIfUnchanged: only the very file that was agreed on
    const std::string f = t.file ("x.txt");
    spit (f, "one");
    const auto agreed = files::FileStamp::of (f);
    CHECK (agreed.exists);
    CHECK (files::writeFile (f, "two (replaced by another instance)", files::PublishMode::over).ok());
    CHECK (files::removeIfUnchanged (f, agreed).status == files::Status::targetChanged);
    CHECK (fs::exists (f));
    CHECK (files::removeIfUnchanged (f, files::FileStamp::of (f)).ok());
    CHECK (! fs::exists (f));
    CHECK (files::removeIfUnchanged (f, agreed).status == files::Status::targetChanged); // already gone
    CHECK (! files::FileStamp::of (f).exists);
}

FM_TEST ("presetguard", "LEGACY-006: a confirmed overwrite replaces only the file the user was asked about")
{
    TempDir t ("guard-save");
    PresetManager a, b; // two instances (two plug-ins, or the release and the Dev build) on one folder
    a.setUserDirectory (t.path);
    b.setUserDirectory (t.path);
    std::string err;
    CHECK (a.saveUser (sound (Category::Lead, "original"), "Shared", nullptr, &err) == PresetManager::SaveOutcome::saved);
    const std::string path = t.file ("Shared.fmlume");
    Preset original;
    CHECK (PresetManager::importFrom (path, original));

    // A asks "overwrite Shared?" ...
    const auto asked = a.saveTarget ("Shared");
    CHECK (asked.stamp.exists && asked.path == path);
    // ... and while the question is open, B saves over the same preset.
    b.rescanUser();
    CHECK (b.saveUser (sound (Category::Bass, "B's newer version"), "Shared", true, &err));
    // A's confirmed overwrite must not destroy B's version.
    err.clear();
    CHECK (a.saveUser (sound (Category::Pad, "A's version"), "Shared", &asked.stamp, &err) == PresetManager::SaveOutcome::changed);
    CHECK (! err.empty());
    CHECK (descriptionIn (path) == "B's newer version");
    // Asked again (about the file as it is now), the overwrite goes through and keeps the preset's id.
    const auto askedAgain = a.saveTarget ("Shared");
    Preset saved;
    CHECK (a.saveUser (sound (Category::Pad, "A's version"), "Shared", &askedAgain.stamp, &err, &saved) == PresetManager::SaveOutcome::saved);
    CHECK (descriptionIn (path) == "A's version");
    CHECK (saved.meta.patchId == original.meta.patchId);
    CHECK (saved.meta.displayName == "Shared");

    // The file is deleted while the question is open: nothing is written in its place.
    const auto asked3 = a.saveTarget ("Shared");
    b.rescanUser();
    CHECK (b.deleteUser (b.findById (original.meta.patchId), &err));
    CHECK (a.saveUser (sound (Category::Pad, "too late"), "Shared", &asked3.stamp, &err) == PresetManager::SaveOutcome::changed);
    CHECK (! fs::exists (path));

    // A new save never replaces: not a file that is there ...
    CHECK (b.saveUser (sound (Category::Bell, "B was first"), "Fresh", nullptr, &err) == PresetManager::SaveOutcome::saved);
    CHECK (a.saveUser (sound (Category::Pad, "A was second"), "Fresh", nullptr, &err) == PresetManager::SaveOutcome::exists);
    CHECK (descriptionIn (t.file ("Fresh.fmlume")) == "B was first");
    // ... and not one that appears between the check and the moment the file gets its name
    // (written by a program that does not take the lock, e.g. FMLUME 0.1.0).
    const std::string racedPath = t.file ("Raced.fmlume");
    std::string planted;
    CHECK (presetToJson (sound (Category::SFX, "planted in the gap"), planted));
    files::fileFaults().beforePublish = [&] (const std::string& target) { if (target == racedPath && ! fs::exists (racedPath)) spit (racedPath, planted); };
    CHECK (a.saveUser (sound (Category::Pad, "A"), "Raced", nullptr, &err) == PresetManager::SaveOutcome::exists);
    files::fileFaults().reset();
    CHECK (descriptionIn (racedPath) == "planted in the gap");
    CHECK (temporaries (t.path) == 0);
}

FM_TEST ("presetguard", "LEGACY-006: delete removes only the file that was listed; an older list cannot delete a newer preset")
{
    TempDir t ("guard-delete");
    PresetManager a, b;
    a.setUserDirectory (t.path);
    b.setUserDirectory (t.path);
    std::string err;
    Preset first;
    CHECK (a.saveUser (sound (Category::Lead, "listed by A"), "Thing", nullptr, &err, &first) == PresetManager::SaveOutcome::saved);
    CHECK (a.saveUser (sound (Category::Lead, "another"), "Other", nullptr, &err) == PresetManager::SaveOutcome::saved);
    const int index = a.findById (first.meta.patchId);
    CHECK (index >= 0);
    const PresetEntry listed = a.entries()[(size_t) index]; // what A's "Delete?" question shows

    b.rescanUser();
    CHECK (b.saveUser (sound (Category::Bass, "B's update"), "Thing", true, &err));
    err.clear();
    CHECK (! a.deleteUser (listed, &err));           // the confirmed delete is refused ...
    CHECK (err.find ("changed") != std::string::npos);
    CHECK (descriptionIn (t.file ("Thing.fmlume")) == "B's update"); // ... and B's update is still there
    // A's list was refreshed by the refusal: deleting the preset as it is listed now works.
    const int now = a.findById (first.meta.patchId);
    CHECK (now >= 0);
    CHECK (a.deleteUser (now, &err));
    CHECK (! fs::exists (t.file ("Thing.fmlume")));
    CHECK (fs::exists (t.file ("Other.fmlume")));
    // already deleted by the other instance: refused, nothing else touched
    CHECK (! b.deleteUser (b.entries()[(size_t) b.findById (first.meta.patchId)], &err));
    CHECK (fs::exists (t.file ("Other.fmlume")));
    // factory presets and nonsense
    std::string json;
    CHECK (presetToJson (makeCategoryPreset (Category::Keys), json));
    CHECK (a.addFactoryPreset (json));
    int factory = -1;
    for (size_t i = 0; i < a.entries().size(); ++i) if (a.entries()[i].factory) factory = (int) i;
    CHECK (factory >= 0);
    CHECK (! a.deleteUser (factory, &err));
    CHECK (! a.deleteUser (a.entries()[(size_t) factory], &err));
    CHECK (! a.deleteUser (-1, &err));
    CHECK (! a.deleteUser (999, &err));
}

FM_TEST ("presetguard", "Import never replaces a preset, also when its name is taken at the last moment")
{
    TempDir t ("guard-import"), outside ("guard-import-src");
    PresetManager a;
    a.setUserDirectory (t.path);
    std::string err;
    const std::string source = outside.file ("pack.fmlume");
    Preset incoming = sound (Category::Bell, "imported");
    incoming.meta.displayName = "Glass";
    CHECK (PresetManager::exportTo (source, incoming, &err));

    CHECK (a.saveUser (sound (Category::Pad, "mine"), "Glass", nullptr, &err) == PresetManager::SaveOutcome::saved);
    Preset one, two;
    CHECK (a.importIntoUser (source, one, &err));
    CHECK (one.meta.displayName == "Glass 2");
    CHECK (a.importIntoUser (source, two, &err));
    CHECK (two.meta.displayName == "Glass 3");
    CHECK (one.meta.patchId != two.meta.patchId);
    CHECK (descriptionIn (t.file ("Glass.fmlume")) == "mine");

    // "Glass 4" is free when import looks, but taken when the file is about to get that name.
    std::string planted;
    CHECK (presetToJson (sound (Category::SFX, "someone else's Glass 4"), planted));
    const std::string racedPath = t.file ("Glass 4.fmlume");
    files::fileFaults().beforePublish = [&] (const std::string& target) { if (target == racedPath && ! fs::exists (racedPath)) spit (racedPath, planted); };
    Preset three;
    CHECK (a.importIntoUser (source, three, &err));
    files::fileFaults().reset();
    CHECK (three.meta.displayName == "Glass 5");
    CHECK (descriptionIn (racedPath) == "someone else's Glass 4");
    CHECK (descriptionIn (t.file ("Glass 5.fmlume")) == "imported");
    CHECK (temporaries (t.path) == 0);
    // the source file is not changed by importing it
    CHECK (descriptionIn (source) == "imported");
}

FM_TEST ("presetguard", "When the folder lock cannot be taken nothing is changed; a failed write keeps the old preset")
{
    TempDir t ("guard-lock"), outside ("guard-lock-src");
    PresetManager a;
    a.setUserDirectory (t.path);
    std::string err;
    Preset kept;
    CHECK (a.saveUser (sound (Category::Lead, "kept"), "Kept", nullptr, &err, &kept) == PresetManager::SaveOutcome::saved);
    CHECK (a.setFavourite (kept.meta.patchId, true, &err));
    CHECK (PresetManager::exportTo (outside.file ("in.fmlume"), sound (Category::Bell, "in"), &err));
    const auto before = snapshot (t.path);
    const auto stamp = a.saveTarget ("Kept").stamp;
    const PresetEntry listed = a.entries()[(size_t) a.findById (kept.meta.patchId)];

    auto& faults = files::fileFaults();
    for (int kind = 0; kind < 2; ++kind)
    {
        // kind 0: another holder keeps the lock for the whole wait; kind 1: the disk has no locks
        std::unique_ptr<LockHolder> other;
        if (kind == 0) { other = std::make_unique<LockHolder> (t.path); CHECK (other->held); faults.lockWaitMilliseconds = 40; }
        else faults.lockError = fmtest::os::nativeError (ENOTSUP);
        Preset out;
        err.clear();
        CHECK (a.saveUser (sound (Category::Pad, "new"), "New", nullptr, &err) == PresetManager::SaveOutcome::failed);
        CHECK (err.find ("nothing was changed") != std::string::npos);
        CHECK (a.saveUser (sound (Category::Pad, "over"), "Kept", &stamp, &err) == PresetManager::SaveOutcome::failed);
        CHECK (! a.saveUser (sound (Category::Pad, "over"), "Kept", true, &err));
        CHECK (! a.deleteUser (listed, &err));
        CHECK (! a.importIntoUser (outside.file ("in.fmlume"), out, &err));
        CHECK (! a.setFavourite ("other.id", true, &err));
        CHECK (! a.setFavourite (kept.meta.patchId, false, &err));
        other.reset();
        faults.reset();
        CHECK (snapshot (t.path) == before);
        CHECK (a.isFavourite (kept.meta.patchId)); // what is shown is what is on disk
    }

    // The write fails half way (disk full): the old preset is still complete, no temporary file stays.
    for (int kind = 0; kind < 3; ++kind)
    {
        faults.reset();
        if (kind == 0) faults.failWriteAfterBytes = 10;
        if (kind == 1) faults.failSync = true;
        if (kind == 2) faults.failRename = true;
        CHECK (a.saveUser (sound (Category::Pad, "half written"), "Kept", &stamp, &err) == PresetManager::SaveOutcome::failed);
        CHECK (a.saveUser (sound (Category::Pad, "half written"), "Brand New", nullptr, &err) == PresetManager::SaveOutcome::failed);
        CHECK (! a.setFavourite ("x", true, &err));
        faults.reset();
        CHECK (snapshot (t.path) == before);
    }
    CHECK (descriptionIn (t.file ("Kept.fmlume")) == "kept");
}

FM_TEST ("presetguard", "Favourites: two instances do not lose each other's changes; a damaged favourites file is never replaced")
{
    TempDir t ("guard-fav");
    PresetManager a, b;
    a.setUserDirectory (t.path);
    b.setUserDirectory (t.path);
    std::string err;
    CHECK (a.setFavourite ("id.one", true, &err));
    CHECK (b.setFavourite ("id.two", true, &err)); // b read the folder before a's change
    CHECK (a.setFavourite ("id.three", true, &err));
    CHECK (b.setFavourite ("id.one", false, &err));
    PresetManager c;
    c.setUserDirectory (t.path);
    CHECK (! c.isFavourite ("id.one"));
    CHECK (c.isFavourite ("id.two"));
    CHECK (c.isFavourite ("id.three"));
    // an instance sees the others' changes after its next own change or a rescan
    CHECK (b.isFavourite ("id.three"));
    a.rescanUser();
    CHECK (! a.isFavourite ("id.one") && a.isFavourite ("id.two"));

    // the file format is unchanged: a JSON array of strings
    Json j;
    CHECK (Json::parse (slurp (t.file ("favorites.json")), j) && j.isArray() && j.items.size() == 2);

    for (const char* damaged : { "{ \"not\": \"an array\" }", "[ \"cut off", "" })
    {
        spit (t.file ("favorites.json"), damaged);
        err.clear();
        CHECK (! a.setFavourite ("id.four", true, &err));
        CHECK (err.find ("could not be read") != std::string::npos);
        CHECK (slurp (t.file ("favorites.json")) == damaged); // still there for the user to repair
        CHECK (! a.isFavourite ("id.four"));
    }
    // no file at all is not damage: it is created
    fs::remove (t.file ("favorites.json"));
    CHECK (a.setFavourite ("id.five", true, &err));
    CHECK (a.isFavourite ("id.five"));
    CHECK (temporaries (t.path) == 0);
}

// Independent review 1, K-1 / F-3: the scan reads through the Kit's checked read. A FIFO or a link
// to an endless device named like a preset is left out without waiting (the old check asked the
// name first and opened it afterwards); a link to a regular preset file is still listed.
// The alarm ends the test process if a read waits after all.
FM_TEST ("presetguard", "K-1: a FIFO or a device in the user folder does not stop the scan; a link to a preset file is still read")
{
    TempDir t ("guard-special");
    TempDir elsewhere ("guard-special-target");
    PresetManager a;
    a.setUserDirectory (t.path);
    std::string err;
    CHECK (a.saveUser (sound (Category::Lead, "real"), "Real", nullptr, &err) == PresetManager::SaveOutcome::saved);
    const size_t listed = a.entries().size();
   #if defined (_WIN32)
    // No FIFOs in folders and no endless devices there: a folder and, where links can be made, a link to the device NUL.
    fs::create_directories (t.file ("Pipe.fmlume"));
    const bool links = fmtest::os::makeSymlink ("\\\\.\\NUL", t.file ("Zero.fmlume"));
   #else
    const bool links = true;
    ::alarm (30);
    CHECK (::mkfifo (t.file ("Pipe.fmlume").c_str(), 0600) == 0);
    CHECK (::symlink ("/dev/zero", t.file ("Zero.fmlume").c_str()) == 0);
   #endif
    CHECK (PresetManager::exportAsNew (elsewhere.file ("Linked.fmlume"), sound (Category::Bell, "linked"), &err));
    if (links) CHECK (fmtest::os::makeSymlink (elsewhere.file ("Linked.fmlume"), t.file ("Linked.fmlume")));
    std::vector<std::string> errors;
    a.rescanUser (&errors);
    CHECK (a.entries().size() <= listed + 1);   // at most the linked preset: not the FIFO and not the device
    Preset in;
    CHECK (! PresetManager::importFrom (t.file ("Pipe.fmlume"), in, &err));
    CHECK (! PresetManager::importFrom (t.file ("Zero.fmlume"), in, &err));
    if (links)
    {
        CHECK (PresetManager::importFrom (t.file ("Linked.fmlume"), in, &err));
        CHECK (in.meta.description == "linked");
    }
    // saving goes on working with those in the folder
    CHECK (a.saveUser (sound (Category::Pad, "more"), "More", nullptr, &err) == PresetManager::SaveOutcome::saved);
   #if ! defined (_WIN32)
    ::alarm (0);
    ::unlink (t.file ("Pipe.fmlume").c_str());
   #endif
}

FM_TEST ("presetguard", "A preset that could not be read back is not written (same size limit for reading and writing)")
{
    TempDir t ("guard-size");
    PresetManager a;
    a.setUserDirectory (t.path);
    std::string err;
    CHECK (a.saveUser (sound (Category::Lead, "small"), "Big", nullptr, &err) == PresetManager::SaveOutcome::saved);
    const auto before = snapshot (t.path);
    Preset huge = sound (Category::Lead, "");
    huge.meta.description.assign (PresetManager::kMaxPresetFileBytes + 16, 'x');
    const auto stamp = a.saveTarget ("Big").stamp;
    CHECK (a.saveUser (huge, "Big", &stamp, &err) == PresetManager::SaveOutcome::failed);
    CHECK (err.find ("too large") != std::string::npos);
    CHECK (a.saveUser (huge, "Bigger", nullptr, &err) == PresetManager::SaveOutcome::failed);
    CHECK (! PresetManager::exportTo (t.file ("out.fmlume"), huge, &err));
    CHECK (! PresetManager::exportAsNew (t.file ("out2.fmlume"), huge, &err));
    CHECK (snapshot (t.path) == before);
    // just under the limit: written and read back
    Preset large = sound (Category::Lead, "");
    large.meta.description.assign (PresetManager::kMaxPresetFileBytes - 64 * 1024, 'y');
    Preset saved;
    CHECK (a.saveUser (large, "Large", nullptr, &err, &saved) == PresetManager::SaveOutcome::saved);
    CHECK (saved.meta.description.size() == large.meta.description.size());

    // exportAsNew / exportTo
    CHECK (PresetManager::exportAsNew (t.file ("e.fmlume"), sound (Category::Bell, "first"), &err));
    CHECK (! PresetManager::exportAsNew (t.file ("e.fmlume"), sound (Category::Bell, "second"), &err));
    CHECK (descriptionIn (t.file ("e.fmlume")) == "first");
    CHECK (PresetManager::exportTo (t.file ("e.fmlume"), sound (Category::Bell, "third"), &err));
    CHECK (descriptionIn (t.file ("e.fmlume")) == "third");
}

FM_TEST ("presetguard", "N-2: macOS companion files (._name.fmlume, AppleDouble) are not taken for presets; a real preset with such a name is")
{
    TempDir t ("guard-appledouble");
    PresetManager pm;
    pm.setUserDirectory (t.path);
    CHECK (pm.saveUser (sound (Category::Bell, "real"), "A", nullptr) == PresetManager::SaveOutcome::saved);
    // what macOS writes next to "A.fmlume" on exFAT / FAT32: AppleDouble header, version 2, padded
    std::string companion (4096, '\0');
    const unsigned char header[8] = { 0x00, 0x05, 0x16, 0x07, 0x00, 0x02, 0x00, 0x00 };
    companion.replace (0, 8, reinterpret_cast<const char*> (header), 8);
    companion.replace (8, 16, "Mac OS X        ");
    spit (t.file ("._A.fmlume"), companion);
    // a preset somebody really named like that (not AppleDouble inside): still a preset
    spit (t.file ("._B.fmlume"), slurp (t.file ("A.fmlume")));
    // and a file with such a name that is neither: reported as a broken preset, as before
    spit (t.file ("._C.fmlume"), "._");
    const auto before = snapshot (t.path);
    std::vector<std::string> errors;
    pm.rescanUser (&errors);
    CHECK (pm.entries().size() == 2);
    CHECK (errors.size() == 1);
    if (errors.size() == 1) CHECK (errors[0].find ("._C.fmlume") != std::string::npos);
    bool listedB = false;
    for (auto& e : pm.entries()) listedB = listedB || e.path == t.file ("._B.fmlume");
    CHECK (listedB);
    // saving, deleting and scanning leave the companion file alone
    CHECK (pm.saveUser (sound (Category::Lead, "other"), "D", nullptr) == PresetManager::SaveOutcome::saved);
    for (auto& e : std::vector<PresetEntry> (pm.entries()))
        if (e.path == t.file ("D.fmlume")) CHECK (pm.deleteUser (e));
    CHECK (snapshot (t.path) == before);
    CHECK (slurp (t.file ("._A.fmlume")) == companion);
}

FM_TEST ("presetguard", "Many writers on one folder: every save lands in a file of its own, nothing is lost or half written")
{
    TempDir t ("guard-many");
    constexpr int kWriters = 6, kEach = 12;
    std::vector<std::thread> threads;
    std::atomic<int> saved { 0 }, refused { 0 };
    for (int w = 0; w < kWriters; ++w)
        threads.emplace_back ([&, w] {
            PresetManager pm;
            pm.setUserDirectory (t.path);
            for (int i = 0; i < kEach; ++i)
            {
                // every writer wants the same names
                const auto r = pm.saveUser (sound (Category::Lead, ("writer " + std::to_string (w)).c_str()), "Name " + std::to_string (i), nullptr);
                if (r == PresetManager::SaveOutcome::saved) ++saved; else if (r == PresetManager::SaveOutcome::exists) ++refused;
                pm.setFavourite ("fav." + std::to_string (w) + "." + std::to_string (i), true);
            }
        });
    for (auto& th : threads) th.join();
    CHECK (saved.load() == kEach);                          // one winner per name
    CHECK (refused.load() == (kWriters - 1) * kEach);       // everybody else was told
    PresetManager check;
    std::vector<std::string> errors;
    check.setUserDirectory (t.path);
    check.rescanUser (&errors);
    CHECK (errors.empty());                                 // no half-written file
    CHECK (check.entries().size() == (size_t) kEach);
    int favs = 0;
    for (int w = 0; w < kWriters; ++w) for (int i = 0; i < kEach; ++i) favs += check.isFavourite ("fav." + std::to_string (w) + "." + std::to_string (i)) ? 1 : 0;
    CHECK (favs == kWriters * kEach);                       // no favourite lost
    CHECK (temporaries (t.path) == 0);
}
