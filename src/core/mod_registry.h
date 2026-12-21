#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace projectwmd {

static constexpr int kMaxModThumbnails = 5;
static constexpr int kMaxVisibleModSettings = 5;
static constexpr int kMaxRichDescHeadings = 6;
static constexpr int kMaxRichDescBodies   = 6;

struct ModSetting {
    std::string key;
    std::string label;
    std::string section;     // optional category header (e.g. "Visual", "System", "Gameplay")
    std::string description; // optional short 1-line subtitle
    std::string type;        // "bool" or "choice"
    std::vector<std::string> options;
    int selectedIndex = 0;

    std::string CurrentValue() const {
        if (options.empty()) return "";
        if (selectedIndex < 0 || selectedIndex >= static_cast<int>(options.size())) return options[0];
        return options[static_cast<size_t>(selectedIndex)];
    }
};

struct SettingsDisplayRow {
    bool isHeader = false;
    std::string title;
    int settingIdx = -1;
};

struct RichDescBlock {
    enum class Kind { H1, H2, Body };
    Kind kind = Kind::Body;
    std::string text;
};

struct WeaponModDef {
    bool present = false;
    std::string slotName;             // Internal equip name, e.g. "SuperBazooka"
    std::string baseEquip;            // Vanilla base equip name, e.g. "Bazooka"
    std::string weaponIconPath;       // Resolved relative path to weapon_icon.png
    std::string nameEn;               // English display name
    std::string namePtBr;             // Brazilian Portuguese display name
    float damageMultiplier = 1.5f;
    float blastRadiusMultiplier = 1.5f;
    int defaultAmmo = 3;              // 0..9 or 255 (Infinite)
    bool inCrates = true;
};

struct ModEntry {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string type;
    std::string description;
    std::string folderPath;             // empty for built-in core module
    std::string iconPath;               // resolved relative file path (or empty -> procedural badge)
    std::vector<std::string> thumbPaths; // up to kMaxModThumbnails (5)
    std::vector<ModSetting> settings;   // optional editable mod settings
    WeaponModDef weapon;                // optional custom weapon definition (Phase 3)
    bool locked = false;                // true = cannot be disabled (ProjectWMD Core)
    bool enabled = true;

    std::string GetSettingValue(const char* key) const {
        for (const auto& s : settings) {
            if (s.key == key) return s.CurrentValue();
        }
        return {};
    }
};

class ModRegistry {
public:
    void Init(uint32_t& outSavedLangId);
    void SaveConfig(uint32_t savedLangId) const;

    int Count() const { return static_cast<int>(m_mods.size()); }
    const ModEntry* Get(int idx) const;
    bool Toggle(int idx, uint32_t savedLangId);
    bool CycleModSetting(int modIdx, int settingIdx, int delta = 1);

    void FormatRowLabel(int idx, char* outBuf, size_t outSize) const;
    void FormatDetailName(int idx, char* outBuf, size_t outSize) const;
    void FormatDetailMeta(int idx, char* outBuf, size_t outSize) const;
    void FormatDetailDesc(int idx, char* outBuf, size_t outSize) const;
    int CountWrappedDescLines(int idx, int wrapCols) const;
    std::vector<SettingsDisplayRow> BuildSettingsDisplayRows(int modIdx) const;
    std::vector<RichDescBlock> ParseRichDescription(int modIdx) const;
    const char* GetToggleButtonLabel(int idx) const;

    uint32_t Revision() const { return m_revision; }

private:
    void LoadConfigFile(uint32_t& outSavedLangId);
    void RegisterCoreModule();
    void ScanModsDirectory();
    void LoadModUserSettings(ModEntry& mod) const;
    void SaveModUserSettings(const ModEntry& mod) const;
    bool IsIdDisabled(const std::string& id) const;

    std::vector<ModEntry> m_mods;
    std::vector<std::string> m_disabledIds;
    uint32_t m_revision = 1;
};

} // namespace projectwmd
