#include "core/mode_registry.h"

#include "core/mod_registry.h"

namespace projectwmd {

void ModeRegistry::Init(const ModRegistry* mods) {
    m_mods = mods;
    m_modes.clear();
    m_selectedModeId = "standard";

    GameModeEntry stdMode;
    stdMode.id = "standard";
    stdMode.name = "Standard";
    stdMode.providerModId = "";
    stdMode.description = "Classic Worms W.M.D match rules.";
    m_modes.push_back(std::move(stdMode));

    GameModeEntry sandboxMode;
    sandboxMode.id = "sandbox";
    sandboxMode.name = "Sandbox";
    sandboxMode.providerModId = "";
    sandboxMode.description = "Free Sandbox (1+ players or AI): infinite timer, all weapons & instant crafting.";
    m_modes.push_back(std::move(sandboxMode));
}

void ModeRegistry::RegisterMode(const std::string& id,
                                const std::string& name,
                                const std::string& providerModId,
                                const std::string& description) {
    for (const auto& m : m_modes) {
        if (m.id == id) return;
    }
    GameModeEntry entry;
    entry.id = id;
    entry.name = name;
    entry.providerModId = providerModId;
    entry.description = description;
    m_modes.push_back(std::move(entry));
}

bool ModeRegistry::IsProviderEnabled(const std::string& modId) const {
    if (modId.empty()) return true;
    if (!m_mods) return false;
    const int n = m_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = m_mods->Get(i);
        if (e && e->id == modId) {
            return e->enabled;
        }
    }
    return false;
}

std::vector<const GameModeEntry*> ModeRegistry::GetAvailableModes() const {
    std::vector<const GameModeEntry*> out;
    for (const auto& m : m_modes) {
        if (IsProviderEnabled(m.providerModId)) {
            out.push_back(&m);
        }
    }
    return out;
}

bool ModeRegistry::HasCustomModes() const {
    return GetAvailableModes().size() > 1;
}

int ModeRegistry::GetSelectedIndex() const {
    auto avail = GetAvailableModes();
    for (size_t i = 0; i < avail.size(); ++i) {
        if (avail[i]->id == m_selectedModeId) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void ModeRegistry::SelectIndex(int idx) {
    auto avail = GetAvailableModes();
    if (idx < 0 || idx >= static_cast<int>(avail.size())) {
        m_selectedModeId = "standard";
        return;
    }
    m_selectedModeId = avail[static_cast<size_t>(idx)]->id;
}

std::string ModeRegistry::GetActiveModeId() const {
    auto avail = GetAvailableModes();
    for (const auto* m : avail) {
        if (m->id == m_selectedModeId) {
            return m->id;
        }
    }
    return "standard";
}

} // namespace projectwmd
