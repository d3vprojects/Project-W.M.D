#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace projectwmd {

class ModRegistry;

struct GameModeEntry {
    std::string id;            // e.g. "standard", "gun_game"
    std::string name;          // Display name in Lobby dropdown, e.g. "Standard", "Gun Game"
    std::string providerModId; // Empty for built-in "standard", otherwise mod ID (e.g. "wild_modes")
    std::string description;
};

class ModeRegistry {
public:
    void Init(const ModRegistry* mods);

    // Register a custom game mode provided by a mod.
    void RegisterMode(const std::string& id,
                      const std::string& name,
                      const std::string& providerModId,
                      const std::string& description = {});

    // Returns currently available modes ("Standard" + all modes whose provider mod is enabled).
    std::vector<const GameModeEntry*> GetAvailableModes() const;

    // True if at least one enabled mod provides a custom game mode.
    bool HasCustomModes() const;

    // Currently selected mode index within GetAvailableModes(), clamped safely.
    int GetSelectedIndex() const;
    void SelectIndex(int idx);

    // Currently active mode ID ("standard" if provider mod was disabled).
    std::string GetActiveModeId() const;

private:
    bool IsProviderEnabled(const std::string& modId) const;

    const ModRegistry* m_mods = nullptr;
    std::vector<GameModeEntry> m_modes;
    std::string m_selectedModeId = "standard";
};

} // namespace projectwmd
