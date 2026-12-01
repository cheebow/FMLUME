// Factory + user preset library: scanning, search, favourites, save / import / export (SPEC §12).
// Non-realtime; call from the message thread.
#pragma once
#include "Core/Model.h"
#include "Presets/SafeFile.h"
#include <set>
#include <string>
#include <vector>

namespace fmlume
{
struct PresetEntry
{
    std::string id, name, author, description;
    Category category = Category::Keys;
    std::vector<std::string> tags;
    bool factory = false;
    std::string path;     // user presets only
    files::FileStamp stamp; // user presets only: the file as it was when this list was read
    int storeIndex = -1;  // index into the in-memory factory store
};

class PresetManager
{
public:
    static std::string defaultUserDirectory(); // ~/Library/Application Support/FMLUME/Presets

    void setUserDirectory (const std::string& dir); // creates it on demand when saving
    const std::string& getUserDirectory() const { return userDir; }

    // Factory presets are handed over as JSON text (embedded resources) or loaded from a directory.
    bool addFactoryPreset (const std::string& jsonText, std::string* error = nullptr);
    int loadFactoryDirectory (const std::string& dir, std::vector<std::string>* errors = nullptr);
    void rescanUser (std::vector<std::string>* errors = nullptr);

    const std::vector<PresetEntry>& entries() const { return list; }
    int findById (const std::string& id) const;
    // Case-insensitive free text over name / author / tags / description. category < 0 = all.
    std::vector<int> search (const std::string& text, int category = -1, const std::string& tag = {}, bool favouritesOnly = false) const;
    std::vector<std::string> allTags() const;

    bool load (int index, Preset& out, std::string* error = nullptr) const;

    // ---- changing the user folder ---------------------------------------------------------
    // The folder is shared by every instance and process (release and Dev build, stand-alone and
    // hosts). Each of the operations below takes the folder lock, looks at the folder as it is at
    // that moment and only then writes; when the lock cannot be taken nothing is changed
    // (Presets/SafeFile.h, LEGACY-006). Files are written to a temporary file first, so a failed
    // write never damages an existing preset.
    enum class SaveOutcome
    {
        saved,
        exists,  // a file with this name is there and no replacement was agreed: nothing written
        changed, // the file agreed to be replaced is no longer that file: nothing written
        failed
    };
    // Where `name` would be saved, and the file that is there now. The editor shows the overwrite
    // question for it and hands the stamp back to saveUser, so that only the file the user saw is
    // replaced.
    struct SaveTarget
    {
        std::string path;
        files::FileStamp stamp;
    };
    SaveTarget saveTarget (const std::string& name) const;
    // Writes <userDir>/<name>.fmlume. `replacing` == nullptr: only as a new file. Otherwise the
    // existing file is replaced only if it is still the one `replacing` describes.
    // `saved` (optional) receives the preset as stored: its id, name and timestamps.
    SaveOutcome saveUser (Preset preset, const std::string& name, const files::FileStamp* replacing, std::string* error = nullptr, Preset* saved = nullptr);
    // For tools and tests: overwrite = replace whatever has that name at the time of the call.
    bool saveUser (Preset preset, const std::string& name, bool overwrite, std::string* error = nullptr, Preset* saved = nullptr);
    bool userPresetExists (const std::string& name) const;
    // Deletes the user preset only if its file is still the one the entry was listed from (the
    // list may be older than the folder: another instance may have saved over the file since).
    bool deleteUser (const PresetEntry& listed, std::string* error = nullptr);
    bool deleteUser (int index, std::string* error = nullptr);
    // Writes `path`, replacing a file of that name (tools; the caller chose exactly this file).
    static bool exportTo (const std::string& path, const Preset& preset, std::string* error = nullptr);
    // Writes `path` only if nothing has that name.
    static bool exportAsNew (const std::string& path, const Preset& preset, std::string* error = nullptr);
    static bool importFrom (const std::string& path, Preset& out, std::string* error = nullptr, std::vector<std::string>* warnings = nullptr);
    // Import as the browser does it: the file is copied into the user presets under its own name
    // (numbered if that name is taken) and with a new id, so it can never stand in for the factory
    // or user preset it was exported from. Never replaces a file. `out` is the stored user preset.
    bool importIntoUser (const std::string& path, Preset& out, std::string* error = nullptr, std::vector<std::string>* warnings = nullptr);

    bool isFavourite (const std::string& id) const { return favourites.count (id) > 0; }
    // Favourites live in one file shared by all instances: the change is applied to the file as it
    // is now (not to this instance's older copy), under the folder lock. A favourites file that
    // cannot be read is left untouched and the change is refused.
    bool setFavourite (const std::string& id, bool on, std::string* error = nullptr);

    // Largest preset file that is read; nothing larger is ever written either.
    static constexpr size_t kMaxPresetFileBytes = 4u * 1024u * 1024u;

    static std::string sanitiseFileName (const std::string& name);

private:
    void rebuildOrder();
    enum class FavouritesRead { ok, missing, unreadable };
    FavouritesRead readFavourites (std::set<std::string>& out) const;
    void loadFavourites();
    SaveOutcome writeUser (Preset preset, const std::string& name, const std::string& path, const files::FileStamp* replacing,
                           std::string* error, Preset* saved); // the caller holds the folder lock
    std::string userPathFor (const std::string& name) const;
    static constexpr size_t kMaxFileNameBytes = 120;

    std::string userDir;
    std::vector<Preset> factoryStore;
    std::vector<PresetEntry> factoryEntries, userEntries, list;
    std::set<std::string> favourites;
};
} // namespace fmlume
