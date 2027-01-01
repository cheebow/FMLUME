#include "Presets/PresetManager.h"
#include "Core/Json.h"
#include "Core/Utf8Path.h"
#include "Presets/PresetSerializer.h"
#include <cheebow/audio/SafeFile.h>
#include <algorithm>
#include <unordered_set>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <shlobj.h>
#endif

namespace fs = std::filesystem;

namespace fmlume
{
namespace
{
// Preset-sized files only. The user folder may contain anything (other people's preset packs),
// so: regular files only (no devices, FIFOs or sockets, which would block or never end), a size
// cap checked before and enforced while reading, and nothing is read on a stat error.
constexpr std::uintmax_t kMaxPresetFileBytes = PresetManager::kMaxPresetFileBytes;
constexpr size_t kMaxFilesPerScan = 5000;

bool readFile (const std::string& path, std::string& out, std::string* why = nullptr)
{
    const auto refuse = [why] (const char* msg) { if (why) *why = msg; return false; };
    // The Kit's checked read (independent review 1, K-1 and F-3): the file is opened first and then
    // checked, so what is read is a regular file of at most kMaxPresetFileBytes - a FIFO or a device
    // is refused without waiting - and only as much memory as the file is long is taken (it used to
    // be 4 MB, zero-filled, for every file of every scan). A link to a regular file is followed, as
    // fs::is_regular_file did before.
    namespace kit = cheebow::audio::files;
    switch (kit::readRegularFile (path, (std::int64_t) kMaxPresetFileBytes, kit::LinkPolicy::follow, out))
    {
        case kit::ReadStatus::ok:             return true;
        case kit::ReadStatus::missing:
        case kit::ReadStatus::notRegularFile: return refuse ("not a regular file");
        case kit::ReadStatus::tooLarge:       return refuse ("file too large to be a preset");
        case kit::ReadStatus::changed:        return refuse ("the file changed while it was read");
        case kit::ReadStatus::ioError:        break;
    }
    return refuse ("cannot open file");
}

// On disks that cannot store extended attributes (exFAT, FAT32) macOS keeps them in a companion
// file "._<name>" next to the file (AppleDouble). The companion of "A.fmlume" is "._A.fmlume": it
// has the preset extension but is not a preset. It is recognised by its name AND by the AppleDouble
// signature at its start, so a real preset that somebody named "._something" is still listed.
// Companion files are only left out of the list; they are never changed or removed.
bool isAppleDoubleCompanion (const fs::path& path)
{
    const std::string name = utf8FromPath (path.filename());
    if (name.size() < 3 || name[0] != '.' || name[1] != '_') return false;
    std::error_code ec;
    if (! fs::is_regular_file (path, ec) || ec) return false;
    std::ifstream f (path, std::ios::binary);
    unsigned char magic[4] {};
    f.read (reinterpret_cast<char*> (magic), 4);
    return f.gcount() == 4 && magic[0] == 0x00 && magic[1] == 0x05 && magic[2] == 0x16 && magic[3] == 0x07;
}

// *.fmlume files of a directory, sorted. Iteration errors end the scan instead of throwing.
std::vector<std::string> presetFilesIn (const std::string& dir)
{
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::directory_iterator it (pathFromUtf8 (dir), ec), end; ! ec && it != end && files.size() < kMaxFilesPerScan; it.increment (ec))
    {
        if (it->path().extension() != ".fmlume" || isAppleDoubleCompanion (it->path())) continue;
       #if defined (_WIN32)
        // spelled as userPathFor spells it (a path of the list and a path to be written are compared as text)
        std::string name;
        if (utf8FromPath (it->path().filename(), name)) files.push_back (dir + kPathSeparator + name); // else: a name that is not Unicode text
       #else
        files.push_back (it->path().string());
       #endif
    }
    std::sort (files.begin(), files.end());
    return files;
}

const char* const kFolderName = "The user preset folder";

// The text of a preset, refused when it could not be read back (same limit as readFile).
bool presetText (const Preset& preset, std::string& text, std::string* error)
{
    if (! presetToJson (preset, text, error)) return false;
    if (text.size() > kMaxPresetFileBytes) { if (error) *error = "the preset is too large to be saved"; return false; }
    return true;
}
std::string lower (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    return s;
}
PresetEntry entryFor (const Preset& p)
{
    PresetEntry e;
    e.id = p.meta.patchId;
    e.name = p.meta.displayName;
    e.author = p.meta.author;
    e.description = p.meta.description;
    e.category = p.meta.category;
    e.tags = p.meta.tags;
    return e;
}
} // namespace

#if defined (_WIN32)
namespace
{
// %APPDATA% (roaming), as UTF-8. The environment variable is what the system sets for every program of the user; when
// it is missing or not an absolute path the system is asked for the folder itself. Empty if neither is known.
std::string roamingAppData()
{
    std::wstring value (32768, L'\0'); // the longest value there is
    const DWORD length = ::GetEnvironmentVariableW (L"APPDATA", value.data(), (DWORD) value.size());
    if (length > 0 && length < value.size())
    {
        value.resize (length);
        const fs::path path (value);
        std::string text;
        if (path.is_absolute() && utf8FromPath (path, text)) return text;
    }
    PWSTR known = nullptr;
    std::string text;
    if (SUCCEEDED (::SHGetKnownFolderPath (FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &known)) && known != nullptr) utf8FromPath (fs::path (known), text);
    ::CoTaskMemFree (known);
    return text;
}
} // namespace

std::string PresetManager::defaultUserDirectory()
{
    std::string folder = roamingAppData();
    if (folder.empty()) return {}; // saving then says that there is no folder; nothing is written anywhere else
    while (! folder.empty() && (folder.back() == '\\' || folder.back() == '/')) folder.pop_back();
    return folder + "\\CHEEBOW\\FMLUME\\Presets";
}
#else
std::string PresetManager::defaultUserDirectory()
{
    const char* home = std::getenv ("HOME");
    return std::string (home != nullptr ? home : ".") + "/Library/Application Support/FMLUME/Presets";
}
#endif

void PresetManager::setUserDirectory (const std::string& dir)
{
    userDir = dir;
    rescanUser();
}

bool PresetManager::addFactoryPreset (const std::string& jsonText, std::string* error)
{
    Preset p;
    if (! presetFromJson (jsonText, p, error)) return false;
    PresetEntry e = entryFor (p);
    e.factory = true;
    e.storeIndex = (int) factoryStore.size();
    factoryStore.push_back (std::move (p));
    factoryEntries.push_back (std::move (e));
    rebuildOrder();
    return true;
}

int PresetManager::loadFactoryDirectory (const std::string& dir, std::vector<std::string>* errors)
{
    const std::vector<std::string> files = presetFilesIn (dir);
    int count = 0;
    for (auto& f : files)
    {
        std::string text, err;
        if (readFile (f, text) && addFactoryPreset (text, &err)) ++count;
        else if (errors) errors->push_back (f + ": " + err);
    }
    return count;
}

void PresetManager::rescanUser (std::vector<std::string>* errors)
{
    loadFavourites(); // another instance may have changed them
    userEntries.clear();
    std::error_code ec;
    if (! userDir.empty() && fs::is_directory (pathFromUtf8 (userDir), ec))
    {
        // Ids in use. Files are scanned in name order, so which of two files with the same id keeps it is stable.
        std::unordered_set<std::string> ids;
        for (auto& o : factoryEntries) ids.insert (o.id);
        for (auto& f : presetFilesIn (userDir))
        {
            std::string text, err;
            Preset p;
            // The stamp must describe the file the entry was read from: read again if the file
            // was replaced while it was being read.
            files::FileStamp stamp = files::FileStamp::of (f);
            bool read = readFile (f, text);
            for (int attempt = 0; attempt < 3 && read; ++attempt)
            {
                const auto after = files::FileStamp::of (f);
                if (stamp.matches (after)) break;
                stamp = after;
                read = readFile (f, text);
            }
            if (read && presetFromJson (text, p, &err))
            {
                PresetEntry e = entryFor (p);
                e.path = f;
                e.stamp = stamp;
                if (e.name.empty()) e.name = fileStemOf (f);
                // A file dropped into the folder by hand may carry the id of a factory preset or of
                // another user file (an export, a Finder copy). Ids must be unique in the list, or
                // that file would pose as the other preset: give it one derived from its file name.
                const auto taken = [&ids] (const std::string& id) { return id.empty() || ids.count (id) > 0; };
                if (taken (e.id)) e.id = "user-file." + fileStemOf (f);
                for (int n = 2; taken (e.id); ++n) e.id = "user-file." + fileStemOf (f) + "." + std::to_string (n);
                ids.insert (e.id);
                userEntries.push_back (std::move (e));
            }
            else if (errors) errors->push_back (f + ": " + err); // broken files are skipped, never fatal
        }
    }
    rebuildOrder();
}

void PresetManager::rebuildOrder()
{
    list.clear();
    list.insert (list.end(), factoryEntries.begin(), factoryEntries.end());
    list.insert (list.end(), userEntries.begin(), userEntries.end());
    std::stable_sort (list.begin(), list.end(), [] (const PresetEntry& a, const PresetEntry& b) {
        if (a.category != b.category) return (int) a.category < (int) b.category;
        if (a.factory != b.factory) return a.factory;
        return false;
    });
}

int PresetManager::findById (const std::string& id) const
{
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].id == id) return (int) i;
    return -1;
}

std::vector<int> PresetManager::search (const std::string& text, int category, const std::string& tag, bool favouritesOnly) const
{
    std::vector<int> result;
    const std::string needle = lower (text), tagL = lower (tag);
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& e = list[i];
        if (category >= 0 && (int) e.category != category) continue;
        if (favouritesOnly && ! isFavourite (e.id)) continue;
        if (! tagL.empty())
        {
            bool has = false;
            for (auto& t : e.tags) has = has || lower (t) == tagL;
            if (! has) continue;
        }
        if (! needle.empty())
        {
            std::string hay = lower (e.name) + " " + lower (e.author) + " " + lower (e.description) + " " + lower (categoryName (e.category));
            for (auto& t : e.tags) hay += " " + lower (t);
            // every whitespace-separated word must match
            std::istringstream words (needle);
            std::string w;
            bool all = true;
            while (words >> w) all = all && hay.find (w) != std::string::npos;
            if (! all) continue;
        }
        result.push_back ((int) i);
    }
    return result;
}

std::vector<std::string> PresetManager::allTags() const
{
    std::set<std::string> tags;
    for (auto& e : list) for (auto& t : e.tags) tags.insert (t);
    return { tags.begin(), tags.end() };
}

bool PresetManager::load (int index, Preset& out, std::string* error) const
{
    if (index < 0 || index >= (int) list.size()) { if (error) *error = "preset index out of range"; return false; }
    const auto& e = list[(size_t) index];
    if (e.factory) { out = factoryStore[(size_t) e.storeIndex]; return true; }
    if (! importFrom (e.path, out, error)) return false;
    out.meta.patchId = e.id; // the list's id (see rescanUser: unique even if the file's own id is not)
    return true;
}

std::string PresetManager::sanitiseFileName (const std::string& name)
{
    std::string s;
    for (const char c : name)
    {
        const unsigned char u = (unsigned char) c;
        if (u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') s.push_back ('_');
        else s.push_back (c);
    }
    while (! s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    while (! s.empty() && (s.front() == ' ' || s.front() == '.')) s.erase (s.begin());
    if (s.empty()) s = "Untitled";
    if (s.size() > kMaxFileNameBytes)
    {
        // cut at a character boundary: a split UTF-8 sequence is not a valid file name on APFS
        size_t cut = kMaxFileNameBytes;
        while (cut > 0 && ((unsigned char) s[cut] & 0xC0) == 0x80) --cut;
        s.resize (cut);
    }
    return s;
}

std::string PresetManager::userPathFor (const std::string& name) const
{
    std::string stem = sanitiseFileName (name);
   #if defined (_WIN32)
    // Names Windows keeps for devices (CON, NUL, COM1 ...): only the file is named differently, the preset keeps its name.
    const auto usable = [] (const std::string& s) { return cheebow::audio::files::fileNameIsUsableOnWindows (s + ".fmlume"); };
    if (! usable (stem)) stem = usable ("_" + stem) ? "_" + stem : std::string ("Untitled");
   #endif
    return userDir + kPathSeparator + stem + ".fmlume";
}

PresetManager::SaveTarget PresetManager::saveTarget (const std::string& name) const
{
    SaveTarget t;
    if (userDir.empty()) return t;
    t.path = userPathFor (name);
    t.stamp = files::FileStamp::of (t.path);
    return t;
}

PresetManager::SaveOutcome PresetManager::saveUser (Preset preset, const std::string& name, const files::FileStamp* replacing, std::string* error, Preset* saved)
{
    if (userDir.empty()) { if (error) *error = "no user preset directory configured"; return SaveOutcome::failed; }
    files::FolderLock lock (userDir, kFolderName);
    if (! lock.held) { if (error) *error = lock.reason; return SaveOutcome::failed; }
    return writeUser (std::move (preset), name, userPathFor (name), replacing, error, saved);
}

bool PresetManager::saveUser (Preset preset, const std::string& name, bool overwrite, std::string* error, Preset* saved)
{
    if (userDir.empty()) { if (error) *error = "no user preset directory configured"; return false; }
    files::FolderLock lock (userDir, kFolderName);
    if (! lock.held) { if (error) *error = lock.reason; return false; }
    const std::string path = userPathFor (name);
    const files::FileStamp now = files::FileStamp::of (path); // inside the lock: "whatever is there now"
    return writeUser (std::move (preset), name, path, overwrite && now.exists ? &now : nullptr, error, saved) == SaveOutcome::saved;
}

PresetManager::SaveOutcome PresetManager::writeUser (Preset preset, const std::string& name, const std::string& path, const files::FileStamp* replacing,
                                                     std::string* error, Preset* saved)
{
    // The check of what is there and the write are one exclusive section among FMLUME instances.
    const files::FileStamp now = files::FileStamp::of (path);
    if (replacing == nullptr)
    {
        if (now.exists) { if (error) *error = "a preset named '" + name + "' already exists"; return SaveOutcome::exists; }
    }
    else if (! replacing->exists || ! replacing->matches (now))
    {
        if (error) *error = "the preset '" + name + "' was changed or removed by another FMLUME in the meantime, so it was not replaced. Nothing was written";
        return SaveOutcome::changed;
    }
    preset.meta.displayName = name;
    // A user copy of a factory preset (or a new name) gets its own identity.
    Preset previous;
    std::string prevText;
    const bool exists = replacing != nullptr;
    if (exists && readFile (path, prevText) && presetFromJson (prevText, previous)) preset.meta.patchId = previous.meta.patchId;
    else preset.meta.patchId = makePatchId();
    if (preset.meta.createdAt.empty() || ! exists) preset.meta.createdAt = nowIso8601();
    preset.meta.modifiedAt = nowIso8601();
    std::string text;
    if (! presetText (preset, text, error)) return SaveOutcome::failed;
    // A replacement is checked against the agreed file once more immediately before the rename (it
    // may have been changed meanwhile by a program that does not take the folder lock).
    const auto written = exists ? files::replaceAgreed (path, text, *replacing) : files::writeFile (path, text, files::PublishMode::asNew);
    if (written.status == files::Status::targetChanged)
    {
        if (error) *error = "the preset '" + name + "' was changed or removed by another FMLUME in the meantime, so it was not replaced. Nothing was written";
        return SaveOutcome::changed;
    }
    if (written.status == files::Status::targetExists)
    {
        // (a program that does not take the folder lock created it between the check and the write)
        if (error) *error = "a preset named '" + name + "' already exists";
        return SaveOutcome::exists;
    }
    if (! written.ok()) { if (error) *error = written.message; return SaveOutcome::failed; }
    rescanUser();
    if (saved != nullptr)
    {
        // as the list knows it (its id is the file's own unless that was taken, see rescanUser)
        // The file is written. If it cannot be read back at this moment (removed or replaced by a
        // program that does not take the folder lock), the save still happened: it is not reported
        // as "Save failed" (independent review 1, F-2); the caller gets what was written.
        for (auto& e : userEntries)
            if (e.path == path && load (findById (e.id), *saved, nullptr)) return SaveOutcome::saved;
        *saved = preset;
    }
    return SaveOutcome::saved;
}

bool PresetManager::deleteUser (int index, std::string* error)
{
    if (index < 0 || index >= (int) list.size())
    {
        if (error) *error = "only user presets can be deleted";
        return false;
    }
    const PresetEntry listed = list[(size_t) index]; // a copy: the list is rebuilt below
    return deleteUser (listed, error);
}

bool PresetManager::deleteUser (const PresetEntry& listed, std::string* error)
{
    if (listed.factory || listed.path.empty() || userDir.empty())
    {
        if (error) *error = "only user presets can be deleted";
        return false;
    }
    files::Result result;
    {
        files::FolderLock lock (userDir, kFolderName);
        if (! lock.held) { if (error) *error = lock.reason; return false; }
        result = files::removeIfUnchanged (listed.path, listed.stamp);
    }
    rescanUser(); // also after a refusal: the list was older than the folder
    if (! result.ok()) { if (error) *error = result.message; return false; }
    return true;
}

bool PresetManager::exportTo (const std::string& path, const Preset& preset, std::string* error)
{
    std::string text;
    if (! presetText (preset, text, error)) return false;
    const auto written = files::writeFile (path, text, files::PublishMode::over);
    if (! written.ok()) { if (error) *error = "cannot write " + path + " (" + written.message + ")"; return false; }
    return true;
}

bool PresetManager::exportAsNew (const std::string& path, const Preset& preset, std::string* error)
{
    std::string text;
    if (! presetText (preset, text, error)) return false;
    auto written = files::writeFile (path, text, files::PublishMode::asNew);
    // A disk that cannot create a new file in one step (exFAT and the like): as in 0.1.1 the file is written. Under
    // the lock of the destination folder (".lock"; other FMLUMEs are kept out) the name is reserved with an empty
    // file and the file moved onto it (the Kit's cooperative way; as POLYBRISK's and FXtend's Export, D-079). A file
    // that is there is still never replaced. Without the lock nothing is written. Other disks take no lock.
    if (written.status == files::Status::unsupported)
    {
        const auto folder = utf8FromPath (pathFromUtf8 (path).parent_path());
        const files::FolderLock lock (folder, "The folder " + folder);
        if (! lock.held) { if (error) *error = lock.reason; return false; }
        written = files::writeFile (path, text, files::PublishMode::asNew);
    }
    if (! written.ok()) { if (error) *error = written.message; return false; }
    return true;
}

bool PresetManager::importFrom (const std::string& path, Preset& out, std::string* error, std::vector<std::string>* warnings)
{
    std::string text, why;
    if (! readFile (path, text, &why)) { if (error) *error = why + ": " + path; return false; }
    return presetFromJson (text, out, error, warnings);
}

bool PresetManager::importIntoUser (const std::string& path, Preset& out, std::string* error, std::vector<std::string>* warnings)
{
    Preset p;
    if (! importFrom (path, p, error, warnings)) return false;
    // The numbered name must lead to a different file: shorten the base so that the file name
    // (which is cut to kMaxFileNameBytes) still ends with the number.
    std::string base = p.meta.displayName.empty() ? fileStemOf (path) : p.meta.displayName;
    if (base.size() > kMaxFileNameBytes - 8)
    {
        size_t cut = kMaxFileNameBytes - 8;
        while (cut > 0 && ((unsigned char) base[cut] & 0xC0) == 0x80) --cut;
        base.resize (cut);
    }
    if (userDir.empty()) { if (error) *error = "no user preset directory configured"; return false; }
    files::FolderLock lock (userDir, kFolderName);
    if (! lock.held) { if (error) *error = lock.reason; return false; }
    // Never replaces anything: a name that is taken (now, or by the time the file gets its name) is skipped.
    std::string name = base;
    for (int n = 2;; ++n)
    {
        const auto outcome = writeUser (p, name, userPathFor (name), nullptr, error, &out);
        if (outcome == SaveOutcome::saved) return true;
        if (outcome != SaveOutcome::exists) return false;
        if (n > 9999) { if (error) *error = "too many presets with this name"; return false; }
        name = base + " " + std::to_string (n);
    }
}

PresetManager::FavouritesRead PresetManager::readFavourites (std::set<std::string>& out) const
{
    out.clear();
    if (userDir.empty()) return FavouritesRead::missing;
    const std::string path = userDir + kPathSeparator + "favorites.json";
    if (! files::FileStamp::of (path).exists) return FavouritesRead::missing;
    std::string text;
    Json j;
    if (! readFile (path, text) || ! Json::parse (text, j) || ! j.isArray()) return FavouritesRead::unreadable;
    for (auto& v : j.items) if (v.isString()) out.insert (v.string);
    return FavouritesRead::ok;
}

void PresetManager::loadFavourites()
{
    std::set<std::string> onDisk;
    readFavourites (onDisk); // unreadable: shown as none; the file itself is never replaced (setFavourite)
    favourites = std::move (onDisk);
}

bool PresetManager::setFavourite (const std::string& id, bool on, std::string* error)
{
    if (userDir.empty()) { if (error) *error = "no user preset directory configured"; return false; }
    files::FolderLock lock (userDir, kFolderName);
    if (! lock.held) { if (error) *error = lock.reason; return false; }
    // Start from the file as it is now: another instance may have changed it since this one read it.
    std::set<std::string> onDisk;
    if (readFavourites (onDisk) == FavouritesRead::unreadable)
    {
        if (error) *error = "favorites.json could not be read, so it was not changed";
        return false;
    }
    if (on) onDisk.insert (id); else onDisk.erase (id);
    Json j = Json::array();
    for (auto& f : onDisk) j.push (f);
    const auto written = files::writeFile (userDir + kPathSeparator + "favorites.json", j.dump (2), files::PublishMode::over);
    if (! written.ok()) { if (error) *error = written.message; return false; }
    favourites = std::move (onDisk);
    return true;
}
} // namespace fmlume
