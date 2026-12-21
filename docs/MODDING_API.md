# ProjectWMD Modding API (Lua 5.4 Runtime v1)

Create a mod in **zero C++ / zero recompilation** by adding a folder under `<game>/mods/<mod_id>/`:

```text
mods/my_mod/
├── mod.json       # Metadata, rich description, sectioned settings (required)
├── mod.lua        # Sandboxed Lua 5.4 runtime script (optional)
├── icon.png       # Optional square icon (auto-rendered with ON/OFF badge)
└── thumbs/        # Optional up to 5 16:9 gallery PNG/JPG screenshots
```

---

## 1. `mod.json` Schema

```json
{
  "id": "my_mod",
  "name": "My Mod",
  "version": "1.0.0",
  "author": "AuthorName",
  "type": "Game Modes",
  "description": "# Main Title\nIntro paragraph.\n\n## Features\n- Bullet one\n- Bullet two",
  "settings": [
    {
      "section": "Gameplay",
      "key": "starting_weapon",
      "label": "Starting Weapon",
      "description": "Weapon granted to every team at match start",
      "type": "choice",
      "options": ["Bazooka", "Shotgun", "HolyHandGrenade"],
      "default": "Bazooka"
    },
    {
      "section": "Rules",
      "key": "disable_crates",
      "label": "Disable Crates",
      "description": "Blocks parachute crate drops",
      "type": "bool",
      "default": "true"
    }
  ]
}
```

- **Rich Description syntax (no colors):** `# Heading` (bold uppercase), `## Subtitle` (bold), `- Bullet`.
- **Settings:** Up to 32 settings per mod. `"section"` groups settings under bold headers; `"description"` adds a short 1-line subtitle. `"type"` is `"bool"` (`"ON"`/`"OFF"`) or `"choice"`.

---

## 2. Embedded Lua 5.4 API (`wmd.*`)

Every `mod.lua` runs in a sandboxed environment with safe standard libraries (`math`, `string`, `table`, `utf8`, `pairs`, `ipairs`, `pcall`, `tonumber`, `tostring`, `type`) plus a mod-scoped `wmd` table. Runtime errors are caught safely and logged to `projectwmd.log` without crashing the game.

### Core & Settings
| Function | Description |
| :--- | :--- |
| `wmd.mod_id` | Current mod's `id` string |
| `wmd.log(msg)` | Writes `[Lua:<mod_id>] <msg>` to `projectwmd.log` |
| `wmd.is_enabled()` | Returns `true` if the mod is enabled in the Mods screen |
| `wmd.get_setting(key)` | Returns current setting value string (e.g. `"Normal"`, `"ON"`) |
| `wmd.get_bool(key)` | Returns `true` if setting is `"ON"` / `"true"` / `"1"` |
| `wmd.register_mode(id, name, desc)` | Registers a custom mode in Local Lobby's **Game Mode** dropdown |
| `wmd.get_active_mode()` | Returns active Lobby mode ID (`"standard"`, `"gun_game"`, etc.) |

### Event Bus (`wmd.on(event, callback)`)
Callbacks only fire while the mod is enabled.

| Event | Payload Table `e` |
| :--- | :--- |
| `"match_start"` | `{ teams_alive = int }` |
| `"match_end"` | `{ winner_team = int }` (`-1` if draw) |
| `"turn_tick"` | `{ active_team = int, tick = int }` (runs ~60Hz during match) |
| `"worm_kill"` | `{ killer_team = int, victim_team = int, kills = int }` |
| `"explosion"` | `{ x = float, y = float, radius = float, damage = float, push_force = float }` |
| `"worm_damage"` | `{ damage = int, is_lethal = bool, active_team = int }` |
| `"worm_impulse"` | `{ impulse_x = float, impulse_y = float, speed = float }` |

### Team & Inventory (`wmd.team.*`)
Teams are indexed `0..5`. Ammo `255` = infinite (`0xFF`).

| Function | Description |
| :--- | :--- |
| `wmd.team.get_active()` | Active team index (`0..5`) or `-1` |
| `wmd.team.get_alive(t)` | Number of living worms on team `t` |
| `wmd.team.get_ammo(t, wep)` | Current ammo (`0..255`) for weapon name or numeric ID |
| `wmd.team.set_ammo(t, wep, amount [, delay])` | Sets ammo & turn delay (`0` = ready) |
| `wmd.team.set_only_weapon(t, wep [, amount])` | Locks team `t` to a single weapon (default `255` infinite) |
| `wmd.team.clear_inventory(t)` | Sets all weapon ammo to `0` |
| `wmd.team.force_win(winnerTeam)` | Ends match in favor of `winnerTeam` |

### Weapons (`wmd.weapon.*`)
- `wmd.weapon.id(nameOrId)` / `wmd.weapon.name(id)`
- Built-in weapon names (case/space insensitive): `"Bazooka"`, `"Grenade"`, `"ClusterBomb"`, `"BananaBomb"`, `"HolyHandGrenade"`, `"Shotgun"`, `"Uzi"`, `"FirePunch"`, `"BaseballBat"`, `"Prod"`, `"Dynamite"`, `"Mine"`, `"Sheep"`, `"HomingMissile"`, `"GoldenBazooka"`, `"SilverGrenade"`.

### Match Rules, Camera & Time Arbitrators
- `wmd.rules.set_crates_enabled(bool)` — enable/disable parachute crate drops (resets on match end)
- `wmd.rules.set_crafting_enabled(bool)` — enable/disable crafting for players & AI (resets on match end)
- `wmd.camera.add_trauma(amount)` — adds camera shake trauma (`0.0..1.35`) via shared Camera Mixer
- `wmd.time.hitstop(freezeSec, slowScale, slowSec)` — triggers cinematic freeze + slow-mo via shared Time Controller

---

## 3. Minimal Example (`mod.lua`)

```lua
wmd.register_mode("shotgun_duel", "Shotgun Duel", "Infinite Shotguns, no crates or crafting!")

local function active()
    return wmd.get_active_mode() == "shotgun_duel"
end

wmd.on("match_start", function()
    if not active() then return end
    wmd.rules.set_crates_enabled(false)
    wmd.rules.set_crafting_enabled(false)
    for t = 0, 5 do
        if wmd.team.get_alive(t) > 0 then
            wmd.team.set_only_weapon(t, "Shotgun", 255)
        end
    end
    wmd.log("Shotgun Duel started!")
end)

wmd.on("worm_kill", function(e)
    if not active() then return end
    wmd.camera.add_trauma(0.6)
    wmd.time.hitstop(0.06, 0.25, 0.45)
end)
```

---

## 4. Validating a Mod

Run the validator before launching the game:
```bash
python3 tools/validate_mod.py mods/my_mod
```
