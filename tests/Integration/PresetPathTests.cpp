// The user preset folder and its files as the file system has them (D-097): Unicode, long and awkward paths, several
// programs at once, and what only Windows has (the default folder, names kept for devices, read-only files, files that
// others hold open). Everything happens in temporary folders of its own. Group "paths".
#include "TestFramework.h"
#include "TestOs.h"
#include "Core/Templates.h"
#include "Core/Utf8Path.h"
#include "Presets/PresetManager.h"
#include "Presets/PresetSerializer.h"
#include "Presets/SafeFile.h"
#include "Presets/SafeFileFaults.h"
#include <cheebow/audio/SafeFile.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace fmlume;
namespace fs = std::filesystem;
namespace os = fmtest::os;

namespace
{
struct TempDir
{
    explicit TempDir (const std::string& tag)
    {
        const char* base = std::getenv ("FMLUME_TEST_TEMP_DIR");
        root = (base != nullptr && base[0] != 0 ? fs::path (base) : fs::temp_directory_path()) / ("fmlume-paths-" + makePatchId());
        path = utf8FromPath (root) + kPathSeparator + tag;
        fs::create_directories (pathFromUtf8 (path));
    }
    ~TempDir()
    {
        files::fileFaults().reset();
        std::error_code ec;
       #if defined (_WIN32)
        fs::remove_all (fs::path (L"\\\\?\\" + root.native()), ec); // what is in it may be longer than 260 characters
       #else
        fs::remove_all (root, ec);
       #endif
        if (ec) std::printf ("    (the temporary folder could not be removed: %s)\n", ec.message().c_str());
    }
    std::string file (const std::string& name) const { return path + kPathSeparator + name; }
    fs::path root;
    std::string path;
};
std::string slurp (const std::string& path)
{
    std::ifstream f (pathFromUtf8 (path), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
void spit (const std::string& path, const std::string& text) { std::ofstream (pathFromUtf8 (path), std::ios::binary | std::ios::trunc) << text; }
bool there (const std::string& path) { std::error_code ec; return fs::exists (pathFromUtf8 (path), ec); }
// name -> content, for the whole tree
std::map<std::string, std::string> snapshot (const std::string& dir)
{
    std::map<std::string, std::string> m;
    for (auto& e : fs::recursive_directory_iterator (pathFromUtf8 (dir)))
    {
        const std::string p = utf8FromPath (e.path());
        m[p] = e.is_regular_file() ? slurp (p) : "<dir>";
    }
    return m;
}
bool hasName (const std::string& dir, const std::string& name) // spelled exactly so
{
    for (auto& e : fs::directory_iterator (pathFromUtf8 (dir))) if (utf8FromPath (e.path().filename()) == name) return true;
    return false;
}
int temporaries (const std::string& dir)
{
    int n = 0;
    for (auto& e : fs::recursive_directory_iterator (pathFromUtf8 (dir)))
    {
        const std::string name = utf8FromPath (e.path().filename());
        if (name[0] == '.' && name != ".lock") ++n;
    }
    return n;
}
Preset sound (const char* description, Category c = Category::Bell)
{
    Preset p = makeCategoryPreset (c);
    p.meta.description = description;
    return p;
}
int indexOf (const PresetManager& m, const std::string& name)
{
    for (size_t i = 0; i < m.entries().size(); ++i) if (! m.entries()[i].factory && m.entries()[i].name == name) return (int) i;
    return -1;
}
std::string descriptionOf (const PresetManager& m, const std::string& name)
{
    Preset p;
    std::string error;
    return m.load (indexOf (m, name), p, &error) ? p.meta.description : "<" + error + ">";
}

// What a user does with presets, in this folder.
void everydayUse (const std::string& folder, const std::string& outside, const std::string& name)
{
    std::string err;
    PresetManager m;
    m.setUserDirectory (folder);
    Preset stored;
    CHECK (m.saveUser (sound ("一つ目"), name, false, &err, &stored));
    if (! err.empty()) std::printf ("    %s\n", err.c_str());
    CHECK (stored.meta.displayName == name);
    CHECK (m.entries().size() == 1);
    CHECK (descriptionOf (m, name) == "一つ目");
    // the same name again: asks (exists), then replaces exactly the file that was seen; the id stays
    CHECK (! m.saveUser (sound ("二つ目"), name, false, &err));
    CHECK (descriptionOf (m, name) == "一つ目");
    const auto target = m.saveTarget (name);
    CHECK (target.stamp.exists);
    Preset again;
    CHECK (m.saveUser (sound ("二つ目"), name, &target.stamp, &err, &again) == PresetManager::SaveOutcome::saved);
    CHECK (again.meta.patchId == stored.meta.patchId);
    // a target that was seen before somebody else saved is not replaced
    CHECK (m.saveUser (sound ("三つ目"), name, &target.stamp, &err) == PresetManager::SaveOutcome::changed);
    CHECK (descriptionOf (m, name) == "二つ目");
    // export, export onto an existing file, import
    const std::string exported = outside + kPathSeparator + "書き出し 先 ✓.fmlume";
    CHECK (PresetManager::exportAsNew (exported, again, &err));
    CHECK (! PresetManager::exportAsNew (exported, sound ("x"), &err));
    Preset in;
    CHECK (PresetManager::importFrom (exported, in, &err));
    CHECK (in.meta.description == "二つ目" && in.meta.displayName == name);
    Preset imported;
    CHECK (m.importIntoUser (exported, imported, &err));
    CHECK (imported.meta.displayName != name && imported.meta.patchId != again.meta.patchId);
    CHECK (m.entries().size() == 2);
    CHECK (m.setFavourite (again.meta.patchId, true, &err));
    // another instance (the plug-in opened again) reads the same
    PresetManager other;
    other.setUserDirectory (folder);
    std::vector<std::string> errors;
    other.rescanUser (&errors);
    CHECK (errors.empty());
    CHECK (other.entries().size() == 2);
    CHECK (descriptionOf (other, name) == "二つ目");
    CHECK (other.isFavourite (again.meta.patchId));
    CHECK (other.deleteUser (indexOf (other, imported.meta.displayName), &err));
    CHECK (other.entries().size() == 1);
    CHECK (temporaries (folder) == 0);
    CHECK (fs::remove (pathFromUtf8 (exported)));
}
} // namespace

// Run by the test below in processes of their own: saves presets and favourites in the folder it shares with the others.
int presetWriterChild (const std::vector<std::string>& arguments)
{
    if (arguments.size() != 3) return 90;
    const int count = std::atoi (arguments[2].c_str());
    for (int i = 0; i < count; ++i)
    {
        PresetManager m;
        m.setUserDirectory (arguments[0]);
        const std::string name = arguments[1] + " " + std::to_string (i);
        std::string err;
        bool saved = false, liked = false;
        // (a lock that is not free for three seconds refuses the save: nothing was written, and the user tries again)
        for (int attempt = 0; attempt < 10 && ! saved; ++attempt) saved = m.saveUser (sound (name.c_str()), name, false, &err);
        for (int attempt = 0; attempt < 10 && ! liked; ++attempt) liked = m.setFavourite ("fav." + name, true, &err);
        if (! saved || ! liked) { std::printf ("    writer %s: %s\n", name.c_str(), err.c_str()); return 91; }
        // everybody replaces this one, too: always a whole file
        for (int attempt = 0; attempt < 10; ++attempt) if (m.saveUser (sound (name.c_str()), "共有", true, &err)) break;
    }
    return 0;
}

FM_TEST ("paths", "Japanese, spaces, symbols and long paths: first save creates the folder; save, list, overwrite, export, import, favourites, delete")
{
    const std::string deep = std::string ("長い名前のフォルダー") + kPathSeparator + std::string (90, 'a') + kPathSeparator + std::string (90, 'b') + kPathSeparator + "奥 の 奥";
    for (const std::string& folder : { std::string ("plain"), std::string ("利用者 太郎") + kPathSeparator + "プリセット 置き場",
                                       std::string ("a b  c & (d) [e] {f} 'g' #1 %TEMP% ;=,+~!@$^"), std::string ("♪ é ü 한글 𠮷野家 🎹"), deep })
    {
        TempDir t ("outside");
        spit (t.file ("other.txt"), "another program's file");
        const auto before = snapshot (t.path);
        const std::string user = utf8FromPath (t.root) + kPathSeparator + folder + kPathSeparator + "Presets";
        CHECK (! there (user));
        for (const std::string& name : { std::string ("明るい ベル ♪ Ünï （全角） 𠮷 🎹"), std::string ("ソ表十能 ~ 予定") }) // (the second: 0x5C as the second byte in Shift_JIS)
        {
            everydayUse (user, t.path, name);
            CHECK (hasName (user, name + ".fmlume"));
            PresetManager m;
            m.setUserDirectory (user);
            m.rescanUser();
            std::string err;
            CHECK (m.deleteUser (indexOf (m, name), &err));
            CHECK (m.entries().empty());
        }
        CHECK (snapshot (t.path) == before);
    }
    // whole path longer than the classic limit of Windows (260)
    TempDir t ("length");
    CHECK (t.path.size() + deep.size() > 260);
}

FM_TEST ("paths", "Names cannot lead out of the folder; a path that is not Unicode text is refused; relative paths follow the current folder")
{
    TempDir t ("presets");
    std::string err;
    PresetManager m;
    m.setUserDirectory (t.path);
    size_t count = 0;
    for (const char* name : { "..\\..\\escaped", "../../escaped2", "C:\\escaped3", "\\\\server\\share\\x", "..", "a:stream", "tab\there", "  . dots .  " })
    {
        CHECK (m.saveUser (sound (name), name, false, &err));
        CHECK (m.entries().size() == ++count);
        CHECK (descriptionOf (m, name) == name);
    }
    size_t filesInFolder = 0;
    for (auto& e : fs::directory_iterator (pathFromUtf8 (t.path))) if (e.path().extension() == ".fmlume") ++filesInFolder;
    CHECK (filesInFolder == count);
    size_t beside = 0;
    for ([[maybe_unused]] auto& e : fs::directory_iterator (t.root)) ++beside;
    CHECK (beside == 1); // only the preset folder itself

   #if defined (_WIN32)
    const auto before = snapshot (t.path);
    CHECK (! m.saveUser (sound ("x"), "broken \xff\xfe name", false, &err));
    CHECK (! PresetManager::exportTo (t.file ("broken \xff.fmlume"), sound ("x"), &err));
    Preset in;
    CHECK (! PresetManager::importFrom (t.file ("broken \xff.fmlume"), in, &err));
    CHECK (snapshot (t.path) == before);
   #endif

    const auto current = fs::current_path();
    fs::current_path (t.root);
    CHECK (PresetManager::exportTo ("相対 パス.fmlume", sound ("relative"), &err));
    fs::current_path (current);
    CHECK (there (utf8FromPath (t.root) + kPathSeparator + "相対 パス.fmlume"));
}

FM_TEST ("paths", "Four programs save presets and favourites in one Japanese folder at the same time: nothing is lost or left")
{
    TempDir t ("同時 に 保存");
    spit (t.file ("メモ.txt"), "another program's file");
    constexpr int kPrograms = 4, kEach = 12;
    std::intptr_t children[kPrograms];
    for (int i = 0; i < kPrograms; ++i) children[i] = os::startThisProgram ({ "--preset-writer", t.path, "音色" + std::to_string (i), std::to_string (kEach) });
    for (const auto child : children) CHECK (os::waitForChild (child) == 0);
    PresetManager m;
    m.setUserDirectory (t.path);
    std::vector<std::string> errors;
    m.rescanUser (&errors);
    CHECK (errors.empty());
    CHECK (m.entries().size() == (size_t) (kPrograms * kEach + 1));
    for (int i = 0; i < kPrograms; ++i)
        for (int n = 0; n < kEach; ++n)
        {
            const std::string name = "音色" + std::to_string (i) + " " + std::to_string (n);
            CHECK (descriptionOf (m, name) == name);
            CHECK (m.isFavourite ("fav." + name));
        }
    CHECK (descriptionOf (m, "共有").rfind ("音色", 0) == 0);
    CHECK (slurp (t.file ("メモ.txt")) == "another program's file");
    CHECK (temporaries (t.path) == 0);
}

FM_TEST ("paths", "A folder that cannot be written and a lock that is not free: refused with the reason, nothing changes, and it works afterwards")
{
    TempDir t ("書けない");
    std::string err;
    PresetManager m;
    m.setUserDirectory (t.path);
    CHECK (m.saveUser (sound ("kept"), "残す", false, &err));
    const auto before = snapshot (t.path);
    {
        const os::ClosedFolder closed (t.path);
        CHECK (! m.saveUser (sound ("new"), "新しい", false, &err));
        CHECK (! err.empty());
        CHECK (! m.saveUser (sound ("over"), "残す", true, &err));
        CHECK (! m.deleteUser (indexOf (m, "残す"), &err));
        CHECK (! m.setFavourite ("x", true, &err));
        CHECK (snapshot (t.path) == before);
    }
    {
        const os::OldVersionHolder other (t.path);
        CHECK (other.held);
        files::fileFaults().lockWaitMilliseconds = 200;
        CHECK (! m.saveUser (sound ("new"), "新しい", false, &err));
        CHECK (err.find ("in use by another FMLUME") != std::string::npos);
        CHECK (! m.saveUser (sound ("over"), "残す", true, &err));
        CHECK (! m.deleteUser (indexOf (m, "残す"), &err));
        CHECK (descriptionOf (m, "残す") == "kept");
        CHECK (temporaries (t.path) == 0);
        files::fileFaults().reset();
    }
    CHECK (m.saveUser (sound ("new"), "新しい", false, &err));
    CHECK (m.saveUser (sound ("over"), "残す", true, &err));
    CHECK (descriptionOf (m, "残す") == "over" && descriptionOf (m, "新しい") == "new");
}

#if defined (_WIN32)
FM_TEST ("paths", "Windows: the default folder is %APPDATA%\\CHEEBOW\\FMLUME\\Presets, also in a Japanese profile; the first save creates it")
{
    TempDir t ("利用者 花子");
    const char* before = std::getenv ("APPDATA"); // the one of the runner; put back below
    const fs::path real = before != nullptr ? fs::path (before) : fs::path();
    os::useHome (pathFromUtf8 (t.path));
    const std::string folder = PresetManager::defaultUserDirectory();
    CHECK (folder == t.path + "\\CHEEBOW\\FMLUME\\Presets");
    CHECK (! there (t.path + "\\CHEEBOW")); // looking creates nothing
    std::string err;
    PresetManager m;
    m.setUserDirectory (folder);
    CHECK (m.entries().empty());
    CHECK (! there (t.path + "\\CHEEBOW"));
    fs::create_directories (pathFromUtf8 (t.path + "\\CHEEBOW\\OTHER PRODUCT"));
    spit (t.path + "\\CHEEBOW\\OTHER PRODUCT\\settings.json", "{}");
    CHECK (m.saveUser (sound ("first"), "最初の音色", false, &err));
    CHECK (there (folder + "\\最初の音色.fmlume"));
    CHECK (slurp (t.path + "\\CHEEBOW\\OTHER PRODUCT\\settings.json") == "{}");
    // not an absolute path: the system's own answer, never a folder relative to the host's
    os::useHome (L"relative");
    const std::string known = PresetManager::defaultUserDirectory();
    CHECK (pathFromUtf8 (known).is_absolute());
    CHECK (known.find ("\\CHEEBOW\\FMLUME\\Presets") != std::string::npos && known.find ("relative") == std::string::npos);
    os::useHome (real);
}

FM_TEST ("paths", "Windows: names kept for devices are saved under a usable file name and keep their name in the list")
{
    TempDir t ("予約 名");
    std::string err;
    PresetManager m;
    m.setUserDirectory (t.path);
    size_t count = 0;
    for (const std::string& name : { std::string ("CON"), std::string ("nul"), std::string ("COM1"), std::string ("LPT9"), std::string ("Aux"), std::string ("PRN"), std::string ("CON.x") })
    {
        CHECK (m.saveUser (sound (name.c_str()), name, false, &err));
        CHECK (m.entries().size() == ++count);
        CHECK (hasName (t.path, "_" + name + ".fmlume"));
        CHECK (descriptionOf (m, name) == name);
        CHECK (! m.saveUser (sound ("again"), name, false, &err)); // the same preset is found again
        CHECK (m.saveUser (sound (name.c_str()), name, true, &err));
        CHECK (m.entries().size() == count);
    }
    for (const char* name : { "A<B>:C\"D|E?F*G", "???", "Ends with a dot.", "Console", "COM10" })
    {
        CHECK (m.saveUser (sound (name), name, false, &err));
        CHECK (descriptionOf (m, name) == name);
    }
    CHECK (hasName (t.path, "Console.fmlume") && hasName (t.path, "COM10.fmlume"));
    for (auto& e : fs::directory_iterator (pathFromUtf8 (t.path)))
        if (e.path().extension() == ".fmlume") CHECK (cheebow::audio::files::fileNameIsUsableOnWindows (utf8FromPath (e.path().filename())));
    // a file with such a name inside comes in as well
    Preset in, out;
    CHECK (m.load (indexOf (m, "CON"), in, &err));
    CHECK (PresetManager::exportAsNew (t.file ("export.txt"), in, &err));
    CHECK (m.importIntoUser (t.file ("export.txt"), out, &err));
}

FM_TEST ("paths", "Windows: names that differ only in case are one file: a second one asks before it replaces")
{
    TempDir t ("大文字 小文字");
    std::string err;
    PresetManager m;
    m.setUserDirectory (t.path);
    CHECK (m.saveUser (sound ("one"), "Lead", false, &err));
    CHECK (m.saveUser (sound ("two"), "LEAD", nullptr, &err) == PresetManager::SaveOutcome::exists);
    CHECK (descriptionOf (m, "Lead") == "one");
    CHECK (files::sameExistingFile (t.file ("Lead.fmlume"), t.file ("LEAD.FMLUME")));
    CHECK (! files::sameExistingFile (t.file ("Lead.fmlume"), t.file ("missing.fmlume")));
}

FM_TEST ("paths", "Windows: a read-only file and a file another program holds open stay as they are; afterwards saving works")
{
    TempDir t ("使用中");
    std::string err;
    PresetManager m;
    m.setUserDirectory (t.path);
    CHECK (m.saveUser (sound ("one"), "音", false, &err));
    const std::string file = t.file ("音.fmlume"), original = slurp (file);
    const auto writable = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write; // (all three are the one attribute)
    fs::permissions (pathFromUtf8 (file), writable, fs::perm_options::remove);
    CHECK (! m.saveUser (sound ("two"), "音", true, &err));
    CHECK (err.find ("could not be saved") != std::string::npos);
    CHECK (! m.deleteUser (indexOf (m, "音"), &err));
    CHECK (slurp (file) == original);
    fs::permissions (pathFromUtf8 (file), writable, fs::perm_options::add);
    {
        const os::OpenedElsewhere other (file, false);
        CHECK (other.opened());
        const auto start = std::chrono::steady_clock::now();
        CHECK (! m.saveUser (sound ("two"), "音", true, &err));
        CHECK (! m.deleteUser (indexOf (m, "音"), &err));
        CHECK (std::chrono::steady_clock::now() - start < std::chrono::seconds (10));
        CHECK (slurp (file) == original);
        CHECK (temporaries (t.path) == 0);
    }
    {
        const os::OpenedElsewhere reader (file, true); // a reader that allows it does not stand in the way
        CHECK (m.saveUser (sound ("three"), "音", true, &err));
    }
    CHECK (descriptionOf (m, "音") == "three");
    CHECK (m.saveUser (sound ("four"), "音", true, &err));
    CHECK (temporaries (t.path) == 0);
}
#endif
