#include "mod_registry.h"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace projectwmd {

namespace {

// Minimal dependency-free JSON helpers (strings, string arrays, and object arrays)
size_t SkipWs(const std::string& s, size_t pos) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
        ++pos;
    }
    return pos;
}

bool ParseJsonStringAt(const std::string& s, size_t& pos, std::string& out) {
    pos = SkipWs(s, pos);
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < s.size()) {
            char esc = s[pos++];
            switch (esc) {
                case 'n':  out.push_back('\n'); break;
                case 'r':  break;
                case 't':  out.push_back(' '); break;
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                default:   out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

std::string ExtractJsonString(const std::string& json, const char* key) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    if (!ParseJsonStringAt(json, pos, out)) return {};
    return out;
}

std::vector<std::string> ExtractJsonStringArray(const std::string& json, const char* key, int maxItems) {
    std::vector<std::string> items;
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return items;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return items;
    pos = SkipWs(json, pos + 1);
    if (pos >= json.size() || json[pos] != '[') return items;
    ++pos;

    while (pos < json.size() && static_cast<int>(items.size()) < maxItems) {
        pos = SkipWs(json, pos);
        if (pos >= json.size() || json[pos] == ']') break;
        std::string val;
        if (ParseJsonStringAt(json, pos, val)) {
            if (!val.empty()) items.push_back(std::move(val));
        } else {
            break;
        }
        pos = SkipWs(json, pos);
        if (pos < json.size() && json[pos] == ',') ++pos;
    }
    return items;
}

std::vector<ModSetting> ExtractModSettings(const std::string& json) {
    std::vector<ModSetting> out;
    size_t pos = json.find("\"settings\"");
    if (pos == std::string::npos) return out;
    pos = json.find(':', pos + 10);
    if (pos == std::string::npos) return out;
    pos = SkipWs(json, pos + 1);
    if (pos >= json.size() || json[pos] != '[') return out;
    ++pos;

    while (pos < json.size() && static_cast<int>(out.size()) < 32) {
        pos = SkipWs(json, pos);
        if (pos >= json.size() || json[pos] == ']') break;
        if (json[pos] != '{') break;

        // Find matching '}' respecting quoted strings
        size_t objStart = pos;
        int depth = 0;
        bool inStr = false;
        while (pos < json.size()) {
            char c = json[pos++];
            if (inStr) {
                if (c == '\\' && pos < json.size()) { ++pos; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') ++depth;
                else if (c == '}') {
                    --depth;
                    if (depth == 0) break;
                }
            }
        }

        std::string obj = json.substr(objStart, pos - objStart);
        ModSetting st;
        st.key         = ExtractJsonString(obj, "key");
        st.label       = ExtractJsonString(obj, "label");
        st.section     = ExtractJsonString(obj, "section");
        st.description = ExtractJsonString(obj, "description");
        st.type        = ExtractJsonString(obj, "type");
        if (st.label.empty()) st.label = st.key;
        if (st.type.empty()) st.type = "bool";

        if (st.type == "bool") {
            st.options = { "Off", "On" };
            std::string def = ExtractJsonString(obj, "default");
            st.selectedIndex = (def == "true" || _stricmp(def.c_str(), "on") == 0 || def == "1") ? 1 : 0;
        } else {
            st.options = ExtractJsonStringArray(obj, "options", 16);
            if (st.options.empty()) st.options = { "Default" };
            std::string def = ExtractJsonString(obj, "default");
            st.selectedIndex = 0;
            for (size_t i = 0; i < st.options.size(); ++i) {
                if (_stricmp(st.options[i].c_str(), def.c_str()) == 0) {
                    st.selectedIndex = static_cast<int>(i);
                    break;
                }
            }
        }

        if (!st.key.empty()) {
            out.push_back(std::move(st));
        }

        pos = SkipWs(json, pos);
        if (pos < json.size() && json[pos] == ',') ++pos;
    }
    return out;
}

std::string ExtractJsonObject(const std::string& json, const char* key) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = SkipWs(json, pos + 1);
    if (pos >= json.size() || json[pos] != '{') return {};
    size_t start = pos;
    int depth = 0;
    bool inStr = false;
    while (pos < json.size()) {
        char c = json[pos++];
        if (inStr) {
            if (c == '\\' && pos < json.size()) { ++pos; continue; }
            if (c == '"') inStr = false;
        } else {
            if (c == '"') inStr = true;
            else if (c == '{') ++depth;
            else if (c == '}') {
                --depth;
                if (depth == 0) return json.substr(start, pos - start);
            }
        }
    }
    return {};
}

double ExtractJsonNumber(const std::string& json, const char* key, double fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    pos = SkipWs(json, pos + 1);
    if (pos >= json.size()) return fallback;
    char* endPtr = nullptr;
    double val = strtod(json.c_str() + pos, &endPtr);
    if (endPtr == json.c_str() + pos) return fallback;
    return val;
}

bool ExtractJsonBool(const std::string& json, const char* key, bool fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    pos = SkipWs(json, pos + 1);
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return fallback;
}

WeaponModDef ExtractWeaponDef(const std::string& json, const std::string& folder) {
    WeaponModDef w;
    std::string obj = ExtractJsonObject(json, "weapon");
    if (obj.empty()) return w;

    w.slotName  = ExtractJsonString(obj, "slot_name");
    w.baseEquip = ExtractJsonString(obj, "base");
    if (w.slotName.empty()) return w;
    if (w.baseEquip.empty()) w.baseEquip = "Bazooka";

    std::string iconRel = ExtractJsonString(obj, "icon");
    if (!iconRel.empty()) {
        std::string full = folder + "\\" + iconRel;
        if (GetFileAttributesA(full.c_str()) != INVALID_FILE_ATTRIBUTES) {
            w.weaponIconPath = full;
        }
    }

    std::string namesObj = ExtractJsonObject(obj, "names");
    if (!namesObj.empty()) {
        w.nameEn   = ExtractJsonString(namesObj, "en");
        w.namePtBr = ExtractJsonString(namesObj, "pt-BR");
    }
    if (w.nameEn.empty()) w.nameEn = w.slotName;
    if (w.namePtBr.empty()) w.namePtBr = w.nameEn;

    std::string statsObj = ExtractJsonObject(obj, "stats");
    if (!statsObj.empty()) {
        w.damageMultiplier      = static_cast<float>(ExtractJsonNumber(statsObj, "damage_multiplier", 1.5));
        w.blastRadiusMultiplier = static_cast<float>(ExtractJsonNumber(statsObj, "blast_radius_multiplier", 1.5));
    }

    w.defaultAmmo = static_cast<int>(ExtractJsonNumber(obj, "default_ammo", 3));
    w.inCrates    = ExtractJsonBool(obj, "in_crates", true);
    w.present     = true;
    return w;
}

std::string ReadWholeFile(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0 || sz > 256 * 1024) {
        fclose(f);
        return {};
    }
    fseek(f, 0, SEEK_SET);
    std::string buf(static_cast<size_t>(sz), '\0');
    size_t n = fread(buf.data(), 1, static_cast<size_t>(sz), f);
    fclose(f);
    buf.resize(n);
    return buf;
}

void TrimCrlf(char* s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n' || s[len - 1] == ' ')) {
        s[--len] = '\0';
    }
}

bool FileExists(const std::string& path) {
    DWORD attr = GetFileAttributesA(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

} // namespace

void ModRegistry::Init(uint32_t& outSavedLangId) {
    m_mods.clear();
    m_disabledIds.clear();
    LoadConfigFile(outSavedLangId);
    RegisterCoreModule();
    ScanModsDirectory();
    ++m_revision;
}

void ModRegistry::LoadConfigFile(uint32_t& outSavedLangId) {
    FILE* f = fopen("projectwmd.ini", "r");
    if (!f) {
        f = fopen("modkit.ini", "r");
    }
    if (!f) return;

    char line[1024] = {};
    while (fgets(line, sizeof(line), f)) {
        TrimCrlf(line);
        if (strncmp(line, "language_id=", 12) == 0) {
            outSavedLangId = static_cast<uint32_t>(strtoul(line + 12, nullptr, 10));
        } else if (strncmp(line, "disabled_mods=", 14) == 0) {
            const char* p = line + 14;
            while (*p) {
                const char* comma = strchr(p, ',');
                std::string token = comma ? std::string(p, static_cast<size_t>(comma - p)) : std::string(p);
                if (!token.empty()) {
                    m_disabledIds.push_back(token);
                }
                if (!comma) break;
                p = comma + 1;
            }
        }
    }
    fclose(f);
}

void ModRegistry::SaveConfig(uint32_t savedLangId) const {
    FILE* f = fopen("projectwmd.ini", "w");
    if (!f) return;
    fprintf(f, "[ProjectWMD]\n");
    if (savedLangId != 0) {
        fprintf(f, "language_id=%u\n", savedLangId);
    }
    fprintf(f, "disabled_mods=");
    bool first = true;
    for (const auto& m : m_mods) {
        if (!m.locked && !m.enabled) {
            fprintf(f, "%s%s", first ? "" : ",", m.id.c_str());
            first = false;
        }
    }
    fprintf(f, "\n");
    fclose(f);
}

void ModRegistry::RegisterCoreModule() {
    ModEntry core;
    core.id = "projectwmd_core";
    core.name = "ProjectWMD Core";
    core.version = "0.6.0";
    core.author = "MTDev";
    core.type = "Core";
    core.folderPath = "mods\\core";
    if (FileExists("mods\\core\\icon.png")) {
        core.iconPath = "mods\\core\\icon.png";
    }
    core.description =
        "# ProjectWMD Core\n"
        "Essential QoL improvements, startup optimizations, restored content, and native modding runtime for Worms W.M.D.\n\n"
        "## Fast Boot & Performance\n"
        "- Removes intro videos and boot fade timers\n"
        "- Minifies FrontEnd UI and defers unused menus\n\n"
        "## Native UI & Restored Content\n"
        "- Full Mods Manager, Game Modes Lobby selector, and Language switcher\n"
        "- Optional Unlock All Rewards and platform-exclusive items\n\n"
        "Cannot be disabled.";
    core.locked = true;
    core.enabled = true;

    ModSetting unlockRewards;
    unlockRewards.section     = "Progression";
    unlockRewards.key         = "unlock_all_rewards";
    unlockRewards.label       = "Unlock All Rewards";
    unlockRewards.description = "Unlocks all rewards & hides the Rewards tab";
    unlockRewards.type        = "bool";
    unlockRewards.options     = { "Off", "On" };
    unlockRewards.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(unlockRewards));

    ModSetting checkUpdates;
    checkUpdates.section     = "System";
    checkUpdates.key         = "check_updates";
    checkUpdates.label       = "Check for Updates";
    checkUpdates.description = "Check GitHub for new releases";
    checkUpdates.type        = "bool";
    checkUpdates.options     = { "Off", "On" };
    checkUpdates.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(checkUpdates));

    ModSetting platExclusives;
    platExclusives.section     = "Restored Content";
    platExclusives.key         = "platform_exclusives";
    platExclusives.label       = "Platform Exclusives";
    platExclusives.description = "Unlocks Steam, Console & Pre-order items";
    platExclusives.type        = "bool";
    platExclusives.options     = { "Off", "On" };
    platExclusives.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(platExclusives));

    ModSetting goldenWeapons;
    goldenWeapons.section     = "Restored Content";
    goldenWeapons.key         = "golden_weapons";
    goldenWeapons.label       = "Golden & Silver Weapons";
    goldenWeapons.description = "Enables Golden Bazooka & Silver Grenade";
    goldenWeapons.type        = "bool";
    goldenWeapons.options     = { "Off", "On" };
    goldenWeapons.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(goldenWeapons));

    ModSetting fastForward;
    fastForward.section     = "Gameplay QoL";
    fastForward.key         = "fast_forward";
    fastForward.label       = "Fast-Forward (Hold F)";
    fastForward.description = "Hold F or RShift to speed up match";
    fastForward.type        = "choice";
    fastForward.options     = { "Off", "2x", "3x", "4x" };
    fastForward.selectedIndex = 2; // 3x by default
    core.settings.push_back(std::move(fastForward));

    ModSetting fastDrops;
    fastDrops.section     = "Gameplay QoL";
    fastDrops.key         = "fast_drops";
    fastDrops.label       = "Fast Crate Drops";
    fastDrops.description = "3x parachute speed & lower drop height";
    fastDrops.type        = "bool";
    fastDrops.options     = { "Off", "On" };
    fastDrops.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(fastDrops));

    ModSetting skipReactions;
    skipReactions.section     = "Gameplay QoL";
    skipReactions.key         = "skip_reactions";
    skipReactions.label       = "Skip Worm Reactions";
    skipReactions.description = "Skips post-blast idle reaction wait";
    skipReactions.type        = "bool";
    skipReactions.options     = { "Off", "On" };
    skipReactions.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(skipReactions));

    ModSetting skipDelays;
    skipDelays.section     = "Gameplay QoL";
    skipDelays.key         = "skip_delays";
    skipDelays.label       = "Skip Turn Delays";
    skipDelays.description = "Trims pre-damage countdown pauses";
    skipDelays.type        = "bool";
    skipDelays.options     = { "Off", "On" };
    skipDelays.selectedIndex = 1; // ON by default
    core.settings.push_back(std::move(skipDelays));

    LoadModUserSettings(core);

    m_mods.push_back(std::move(core));
}

bool ModRegistry::IsIdDisabled(const std::string& id) const {
    return std::find(m_disabledIds.begin(), m_disabledIds.end(), id) != m_disabledIds.end();
}

void ModRegistry::LoadModUserSettings(ModEntry& mod) const {
    if (mod.folderPath.empty() || mod.settings.empty()) return;
    std::string cfgPath = mod.folderPath + "\\config.ini";
    FILE* f = fopen(cfgPath.c_str(), "r");
    if (!f) return;

    char line[512] = {};
    while (fgets(line, sizeof(line), f)) {
        TrimCrlf(line);
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        std::string key = line;
        std::string val = eq + 1;
        for (auto& st : mod.settings) {
            if (st.key == key) {
                for (size_t i = 0; i < st.options.size(); ++i) {
                    if (_stricmp(st.options[i].c_str(), val.c_str()) == 0) {
                        st.selectedIndex = static_cast<int>(i);
                        break;
                    }
                }
            }
        }
    }
    fclose(f);
}

void ModRegistry::SaveModUserSettings(const ModEntry& mod) const {
    if (mod.folderPath.empty() || mod.settings.empty()) return;
    std::string cfgPath = mod.folderPath + "\\config.ini";
    FILE* f = fopen(cfgPath.c_str(), "w");
    if (!f) return;
    fprintf(f, "[%s]\n", mod.id.c_str());
    for (const auto& st : mod.settings) {
        fprintf(f, "%s=%s\n", st.key.c_str(), st.CurrentValue().c_str());
    }
    fclose(f);
}

void ModRegistry::ScanModsDirectory() {
    CreateDirectoryA("mods", nullptr);

    WIN32_FIND_DATAA fd = {};
    HANDLE hFind = FindFirstFileA("mods\\*", &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    std::vector<ModEntry> discovered;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;

        std::string folder = std::string("mods\\") + fd.cFileName;
        std::string manifestPath = folder + "\\mod.json";
        std::string content = ReadWholeFile(manifestPath);
        if (content.empty()) continue;

        ModEntry m;
        m.id = ExtractJsonString(content, "id");
        if (m.id.empty()) m.id = fd.cFileName;
        if (m.id == "projectwmd_core") continue;

        m.name = ExtractJsonString(content, "name");
        if (m.name.empty()) m.name = m.id;
        m.version = ExtractJsonString(content, "version");
        if (m.version.empty()) m.version = "1.0.0";
        m.author = ExtractJsonString(content, "author");
        if (m.author.empty()) m.author = "Unknown";
        m.type = ExtractJsonString(content, "type");
        if (m.type.empty()) m.type = "Mod";
        m.description = ExtractJsonString(content, "description");
        if (m.description.empty()) m.description = "No description provided.";
        m.folderPath = folder;

        // Optional icon (falls back to standard default mod icon if missing)
        std::string iconRel = ExtractJsonString(content, "icon");
        if (!iconRel.empty()) {
            std::string full = folder + "\\" + iconRel;
            if (FileExists(full)) m.iconPath = full;
        }
        if (m.iconPath.empty() && FileExists("mods\\core\\default_mod_icon.png")) {
            m.iconPath = "mods\\core\\default_mod_icon.png";
        }

        // Optional thumbnails (max 5)
        auto thumbs = ExtractJsonStringArray(content, "thumbnails", kMaxModThumbnails);
        for (const auto& t : thumbs) {
            std::string full = folder + "\\" + t;
            if (FileExists(full)) {
                m.thumbPaths.push_back(full);
            }
        }

        // Optional editable settings
        m.settings = ExtractModSettings(content);
        LoadModUserSettings(m);

        // Optional custom weapon definition (Phase 3)
        m.weapon = ExtractWeaponDef(content, folder);

        m.locked = false;
        m.enabled = !IsIdDisabled(m.id);

        discovered.push_back(std::move(m));
    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);

    std::sort(discovered.begin(), discovered.end(),
              [](const ModEntry& a, const ModEntry& b) { return a.name < b.name; });

    for (auto& m : discovered) {
        m_mods.push_back(std::move(m));
    }
}

const ModEntry* ModRegistry::Get(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(m_mods.size())) return nullptr;
    return &m_mods[static_cast<size_t>(idx)];
}

bool ModRegistry::Toggle(int idx, uint32_t savedLangId) {
    if (idx < 0 || idx >= static_cast<int>(m_mods.size())) return false;
    auto& m = m_mods[static_cast<size_t>(idx)];
    if (m.locked) return false;
    m.enabled = !m.enabled;
    ++m_revision;
    SaveConfig(savedLangId);
    return true;
}

bool ModRegistry::CycleModSetting(int modIdx, int settingIdx, int delta) {
    if (modIdx < 0 || modIdx >= static_cast<int>(m_mods.size())) return false;
    auto& m = m_mods[static_cast<size_t>(modIdx)];
    if (settingIdx < 0 || settingIdx >= static_cast<int>(m.settings.size())) return false;
    auto& st = m.settings[static_cast<size_t>(settingIdx)];
    if (st.options.empty()) return false;
    int n = static_cast<int>(st.options.size());
    st.selectedIndex = ((st.selectedIndex + delta) % n + n) % n;
    ++m_revision;
    SaveModUserSettings(m);
    return true;
}

void ModRegistry::FormatRowLabel(int idx, char* outBuf, size_t outSize) const {
    const ModEntry* m = Get(idx);
    if (!m) {
        snprintf(outBuf, outSize, "---");
        return;
    }
    snprintf(outBuf, outSize, "%s", m->name.c_str());
}

void ModRegistry::FormatDetailName(int idx, char* outBuf, size_t outSize) const {
    const ModEntry* m = Get(idx);
    snprintf(outBuf, outSize, "%s", m ? m->name.c_str() : "");
}

void ModRegistry::FormatDetailMeta(int idx, char* outBuf, size_t outSize) const {
    const ModEntry* m = Get(idx);
    if (!m) {
        outBuf[0] = '\0';
        return;
    }
    const char* status = m->locked ? "ALWAYS ACTIVE" : (m->enabled ? "ENABLED" : "DISABLED");
    snprintf(outBuf, outSize, "by %s   |   v%s   |   %s\nStatus: %s",
             m->author.c_str(), m->version.c_str(), m->type.c_str(), status);
}

void ModRegistry::FormatDetailDesc(int idx, char* outBuf, size_t outSize) const {
    const ModEntry* m = Get(idx);
    snprintf(outBuf, outSize, "%s", m ? m->description.c_str() : "");
}

int ModRegistry::CountWrappedDescLines(int idx, int wrapCols) const {
    const ModEntry* m = Get(idx);
    if (!m || m->description.empty() || wrapCols < 10) return 0;

    int lineCount = 0;
    const std::string& text = m->description;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string para = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        if (para.empty()) {
            ++lineCount;
        } else {
            size_t p = 0;
            while (p < para.size()) {
                while (p < para.size() && para[p] == ' ' && p > 0) ++p;
                if (p >= para.size()) break;
                size_t rem = para.size() - p;
                if (static_cast<int>(rem) <= wrapCols) {
                    ++lineCount;
                    break;
                }
                size_t cut = p + static_cast<size_t>(wrapCols);
                size_t sp = para.rfind(' ', cut);
                if (sp != std::string::npos && sp > p) {
                    ++lineCount;
                    p = sp + 1;
                } else {
                    ++lineCount;
                    p += static_cast<size_t>(wrapCols);
                }
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lineCount;
}

std::vector<SettingsDisplayRow> ModRegistry::BuildSettingsDisplayRows(int modIdx) const {
    std::vector<SettingsDisplayRow> rows;
    const ModEntry* m = Get(modIdx);
    if (!m || m->settings.empty()) return rows;

    bool anySection = false;
    for (const auto& st : m->settings) {
        if (!st.section.empty()) { anySection = true; break; }
    }

    if (!anySection) {
        for (int i = 0; i < static_cast<int>(m->settings.size()); ++i) {
            rows.push_back({ false, {}, i });
        }
        return rows;
    }

    // Group settings in order of first appearance of each section
    std::vector<std::string> sectionOrder;
    for (const auto& st : m->settings) {
        const std::string sec = st.section.empty() ? "General" : st.section;
        if (std::find(sectionOrder.begin(), sectionOrder.end(), sec) == sectionOrder.end()) {
            sectionOrder.push_back(sec);
        }
    }

    for (const auto& sec : sectionOrder) {
        rows.push_back({ true, sec, -1 });
        for (int i = 0; i < static_cast<int>(m->settings.size()); ++i) {
            const std::string s = m->settings[static_cast<size_t>(i)].section.empty()
                ? "General"
                : m->settings[static_cast<size_t>(i)].section;
            if (s == sec) {
                rows.push_back({ false, {}, i });
            }
        }
    }
    return rows;
}

std::vector<RichDescBlock> ModRegistry::ParseRichDescription(int modIdx) const {
    std::vector<RichDescBlock> blocks;
    const ModEntry* m = Get(modIdx);
    if (!m || m->description.empty()) return blocks;

    const std::string& src = m->description;
    std::string curBody;

    auto flushBody = [&]() {
        while (!curBody.empty() && (curBody.back() == '\n' || curBody.back() == ' ')) {
            curBody.pop_back();
        }
        if (!curBody.empty()) {
            blocks.push_back({ RichDescBlock::Kind::Body, curBody });
            curBody.clear();
        }
    };

    size_t pos = 0;
    while (pos <= src.size()) {
        size_t nl = src.find('\n', pos);
        std::string line = (nl == std::string::npos) ? src.substr(pos) : src.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();

        size_t lead = 0;
        while (lead < line.size() && line[lead] == ' ') ++lead;
        std::string trimmed = line.substr(lead);

        if (trimmed.rfind("## ", 0) == 0 && trimmed.size() > 3) {
            flushBody();
            blocks.push_back({ RichDescBlock::Kind::H2, trimmed.substr(3) });
        } else if (trimmed.rfind("# ", 0) == 0 && trimmed.size() > 2) {
            flushBody();
            blocks.push_back({ RichDescBlock::Kind::H1, trimmed.substr(2) });
        } else {
            if (trimmed.rfind("- ", 0) == 0 || trimmed.rfind("* ", 0) == 0) {
                line = "  - " + trimmed.substr(2);
            }
            if (!curBody.empty()) {
                curBody.push_back('\n');
            } else if (trimmed.empty()) {
                // Skip leading blank lines right after a heading
                if (nl == std::string::npos) break;
                pos = nl + 1;
                continue;
            }
            curBody += line;
        }

        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    flushBody();
    return blocks;
}

const char* ModRegistry::GetToggleButtonLabel(int idx) const {
    const ModEntry* m = Get(idx);
    if (!m) return "MOD";
    if (m->locked) return "ALWAYS ACTIVE";
    return m->enabled ? "DISABLE MOD" : "ENABLE MOD";
}

} // namespace projectwmd
