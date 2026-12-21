(() => {
  /**
   * Mod catalog configuration.
   * - Local/default: fetches "mods.json" from the site root.
   * - GitHub index: point `registryUrl` to a raw GitHub JSON file, e.g.:
   *   "https://raw.githubusercontent.com/<user>/<repo>/main/mods.json"
   * - Direct GitHub repos: add "owner/repo" strings to `githubRepos` to fetch
   *   each repo's `mod.json` and `icon` directly from GitHub.
   */
  const CONFIG = {
    registryUrl: "mods.json",
    githubRepos: [
      // { repo: "owner/my-wmd-mod", branch: "main" }
    ],
    defaultIcon: "assets/img/mods/default.png",
  };

  // Fallback used when opened directly via file:// (where fetch is blocked by CORS)
  // or if the remote registry is temporarily unavailable.
  const DEFAULT_MODS = [
    {
      id: "projectwmd_core",
      name: "ProjectWMD Core",
      version: "0.6.0",
      author: "MTDev",
      type: "Core",
      icon: "assets/img/mods/core.png",
      description: "# ProjectWMD Core\nEssential QoL improvements, startup optimizations, restored content, and native modding runtime for Worms W.M.D.\n\n## Fast Boot & Performance\n- Removes intro videos and boot fade timers\n- Minifies FrontEnd UI and defers unused menus\n\n## Native UI & Restored Content\n- Full Mods Manager, Game Modes Lobby selector, and Language switcher\n- Optional Unlock All Rewards and platform-exclusive items",
      settings: [
        { label: "Unlock All Rewards", description: "Unlocks all rewards & hides the Rewards tab" },
        { label: "Platform Exclusives", description: "Unlocks Steam, Console & Pre-order items" },
        { label: "Golden & Silver Weapons", description: "Enables Golden Bazooka & Silver Grenade" },
        { label: "Fast-Forward (Hold F)", description: "Hold F or RShift to speed up match" },
        { label: "Fast Crate Drops", description: "3x parachute speed & lower drop height" },
        { label: "Skip Worm Reactions", description: "Skips post-blast idle reaction wait" },
        { label: "Skip Turn Delays", description: "Trims pre-damage countdown pauses" }
      ]
    },
    {
      id: "visual_remaster",
      name: "Visual Remaster",
      version: "1.0.0",
      author: "ProjectWMD",
      type: "Visual",
      icon: "assets/img/mods/visual_remaster.png",
      description: "# Visual Remaster (OpenGL GLSL)\nModernizes Worms W.M.D (2016) with a native OpenGL post-processing pipeline.\n\n## Key Features\n- Screen-space explosion shockwaves & crater heat-haze\n- Dynamic 2D radial explosion lighting\n- Multi-pass Dual-Kawase HDR bloom\n- AMD FidelityFX CAS sharpening for crisp 2D art\n- ACES Filmic tone mapping & impact chromatic aberration",
      settings: [
        { label: "Color Grading", description: "ACES filmic tone mapping profile" },
        { label: "CAS Sharpening", description: "Sharpens 2D sprites and terrain" },
        { label: "Vignette", description: "Subtle edge darkening" },
        { label: "Modern Bloom", description: "HDR glow on bright explosions" },
        { label: "Explosion Lighting", description: "Radial light flash on blasts" },
        { label: "Blast Shockwave", description: "Refraction wave and heat-haze" },
        { label: "Impact Aberration", description: "Chromatic split on heavy hits" }
      ]
    },
    {
      id: "camera_shake",
      name: "Camera Shake",
      version: "1.2.0",
      author: "ProjectWMD",
      type: "Camera",
      icon: "assets/img/mods/camera_shake.png",
      description: "# Camera Shake\nAdds visceral additive trauma-based camera shake to explosions and escalating rumble for incoming falling projectiles.\n\n## Key Features\n- Continuous trauma stacking for Armageddon, Air Strikes & Cluster Bombs\n- Incoming missile rumble that escalates until impact or splash\n- Distance falloff & subtle Z-axis impact zoom punch",
      settings: [
        { label: "Shake Intensity", description: "Overall shake amplitude and zoom punch" },
        { label: "Decay Speed", description: "How fast explosion shake fades out" },
        { label: "Incoming Rumble", description: "Tension vibration for falling projectiles" },
        { label: "Distance Falloff", description: "Softens shake for off-screen explosions" }
      ]
    },
    {
      id: "hitstop",
      name: "Hitstop",
      version: "1.0.0",
      author: "ProjectWMD",
      type: "Gameplay",
      icon: "assets/img/mods/hitstop.png",
      description: "# Cinematic Hitstop\nTurns heavy impacts and lethal blows into dramatic action moments with a 3-act choreography.\n\n## Three-Act Choreography\n- Impact Freeze: brief freeze-frame + dry camera jolt on impact\n- Slow-Motion Flight: dramatic slow-mo as worms & debris fly\n- Smooth Recovery: seamless return to full game speed\n\n## Smart Triggering\n- Only triggers on heavy blasts, huge launches (Bat, Fire Punch), and lethal blows.",
      settings: [
        { label: "Hitstop Style", description: "Freeze duration and slow-motion strength" },
        { label: "Freeze Camera Jolt", description: "Crisp dry camera punch during freeze" },
        { label: "Trigger Threshold", description: "Minimum impact strength required" },
        { label: "Trigger On Kill", description: "Always trigger on killing blows" },
        { label: "Cooldown", description: "Minimum time between hitstop moments" }
      ]
    },
    {
      id: "smart_ai",
      name: "Smart AI",
      version: "1.0.0",
      author: "ProjectWMD",
      type: "Gameplay",
      icon: "assets/img/mods/default.png",
      description: "# Smart AI Overhaul\nMakes Worms W.M.D CPU opponents play fast, sharp, and human-like.\n\n## Key Features\n- 12-24x faster AI search (eliminates long thinking stalls)\n- Stops wall-shooting & boosts water/low-HP kill confirmation\n- Stops AI from entering vehicles just to sit idle\n- Deterministic surplus weapon dismantling & crafting\n- Real-time adaptive tactics against human and AI opponents",
      settings: [
        { label: "Fast Thinking", description: "12-24x faster AI search, cuts thinking stalls" },
        { label: "Smart Aim & Finishers", description: "Stops wall-shooting, boosts water & low-HP kills" },
        { label: "Smart Vehicles", description: "Stops AI entering vehicles just to sit idle" },
        { label: "Smart Crafting", description: "Deterministic weapon dismantling & crafting" },
        { label: "Adaptive Tactics", description: "Profiles human & AI opponents in real time" }
      ]
    },
    {
      id: "wild_modes",
      name: "Wild Modes",
      version: "1.0.0",
      author: "ProjectWMD",
      type: "Game Modes",
      icon: "assets/img/mods/wild_modes.png",
      description: "# Wild Modes\nAdds custom game modes selectable directly from the Local Lobby 'Game Mode' dropdown.\n\n## Gun Game (Weapon Escalation)\n- Every team starts on the same infinite weapon\n- Each enemy elimination advances your whole team one tier\n- Score the final kill with Prod or Fire Punch to win",
      settings: [
        { label: "Weapon Ladder", description: "Number of weapon tiers to climb" },
        { label: "Final Kill Weapon", description: "Required weapon for the winning kill" },
        { label: "Disable Crates", description: "Prevents crate drops during Gun Game" },
        { label: "Disable Crafting", description: "Disables weapon crafting for players & AI" }
      ]
    },
    {
      id: "weapon_fusion",
      name: "Weapon Fusion",
      version: "0.1.0",
      author: "ProjectWMD",
      type: "Gameplay",
      tag: "Prototype",
      icon: "assets/img/mods/weapon_fusion.png",
      description: "# Weapon Fusion\nAdds a native FUSION tab to the in-game Weapon Panel where you can combine two weapons from your inventory into a unique hybrid weapon placed into your bottom crafted slots.\n\n## Prototype Recipe\n- Bazooka + Grenade -> Frag Bazooka\n- Fires and explodes like a classic Bazooka\n- Pops out a live bouncing Grenade from the blast that explodes after its fuse runs out",
      settings: [
        { label: "Consume Base Ammo", description: "Consumes 1 ammo from each fused weapon" }
      ]
    }
  ];

  const gridEl = document.getElementById("mods-grid");
  const filterBarEl = document.getElementById("filter-bar");
  const searchEl = document.getElementById("mod-search");
  const searchClearEl = document.getElementById("search-clear");
  const statusEl = document.getElementById("mods-status");
  const statusTextEl = document.getElementById("mods-status-text");
  const spinnerEl = document.getElementById("mods-spinner");

  const modalEl = document.getElementById("mod-modal");
  const modalCloseEl = document.getElementById("modal-close");
  const modalIconEl = document.getElementById("modal-icon");
  const modalTitleEl = document.getElementById("modal-title");
  const modalTagEl = document.getElementById("modal-tag");
  const modalSubEl = document.getElementById("modal-subline");
  const modalBodyEl = document.getElementById("modal-body");
  const modalUrlEl = document.getElementById("modal-url");
  const modalDownloadEl = document.getElementById("modal-download");

  let allMods = [];
  let activeCategory = "all";
  let searchQuery = "";
  let lastFocusedEl = null;

  function extractSummary(raw) {
    if (!raw || typeof raw !== "string") return "";
    const lines = raw.split(/\r?\n/);
    const para = [];
    for (const line of lines) {
      const trimmed = line.trim();
      if (!trimmed) {
        if (para.length > 0) break;
        continue;
      }
      if (trimmed.startsWith("#")) continue;
      if (trimmed.startsWith("-") || trimmed.startsWith("*")) {
        if (para.length > 0) break;
        continue;
      }
      para.push(trimmed);
    }
    return para.join(" ") || raw.trim();
  }

  function normalizeCategory(type) {
    return (type || "Other").trim();
  }

  function categoryKey(type) {
    return normalizeCategory(type).toLowerCase().replace(/\s+/g, "");
  }

  function resolveIcon(mod, baseRawUrl) {
    if (!mod.icon) return CONFIG.defaultIcon;
    if (/^https?:\/\//i.test(mod.icon) || mod.icon.startsWith("assets/")) {
      return mod.icon;
    }
    if (baseRawUrl) {
      return `${baseRawUrl}/${mod.icon.replace(/^\.?\//, "")}`;
    }
    return CONFIG.defaultIcon;
  }

  function normalizeMod(m, baseRawUrl) {
    const rawDesc = m.description || "";
    return {
      ...m,
      type: normalizeCategory(m.type),
      icon: resolveIcon(m, baseRawUrl || m.rawBaseUrl || ""),
      rawDescription: rawDesc,
      description: extractSummary(rawDesc),
    };
  }

  async function fetchRegistry() {
    if (!CONFIG.registryUrl) return [];
    const res = await fetch(CONFIG.registryUrl, { cache: "no-store" });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const data = await res.json();
    const list = Array.isArray(data) ? data : (data.mods || []);
    return list.map((m) => normalizeMod(m, ""));
  }

  async function fetchGitHubRepos() {
    if (!CONFIG.githubRepos.length) return [];
    const tasks = CONFIG.githubRepos.map(async (entry) => {
      const repo = typeof entry === "string" ? entry : entry.repo;
      const branch = (typeof entry === "object" && entry.branch) ? entry.branch : "main";
      const baseRaw = `https://raw.githubusercontent.com/${repo}/${branch}`;
      try {
        const res = await fetch(`${baseRaw}/mod.json`, { cache: "no-store" });
        if (!res.ok) return null;
        const m = await res.json();
        return normalizeMod({
          ...m,
          url: m.url || `https://github.com/${repo}`,
        }, baseRaw);
      } catch {
        return null;
      }
    });
    const results = await Promise.all(tasks);
    return results.filter(Boolean);
  }

  function applyTagStyle(el, label) {
    const norm = (label || "").toLowerCase();
    el.className = "tag" +
      (norm === "core" ? " tag-core" : "") +
      (norm === "prototype" ? " tag-proto" : "");
    el.textContent = (label || "MOD").toUpperCase();
  }

  function renderModalContent(mod) {
    modalBodyEl.innerHTML = "";
    const raw = mod.rawDescription || mod.description || "";
    const lines = raw.split(/\r?\n/);

    let currentList = null;
    const flushList = () => {
      if (currentList) {
        modalBodyEl.appendChild(currentList);
        currentList = null;
      }
    };

    for (let i = 0; i < lines.length; i++) {
      const line = lines[i].trim();
      if (!line) {
        flushList();
        continue;
      }
      if (line.startsWith("# ") && i === 0) {
        continue;
      }
      if (line.startsWith("## ") || line.startsWith("# ")) {
        flushList();
        const h3 = document.createElement("h3");
        h3.className = "modal-section-title";
        h3.textContent = line.replace(/^#+\s*/, "");
        modalBodyEl.appendChild(h3);
      } else if (line.startsWith("- ") || line.startsWith("* ")) {
        if (!currentList) {
          currentList = document.createElement("ul");
          currentList.className = "modal-list";
        }
        const li = document.createElement("li");
        li.textContent = line.slice(2).trim();
        currentList.appendChild(li);
      } else {
        flushList();
        const p = document.createElement("p");
        p.className = "modal-para";
        p.textContent = line;
        modalBodyEl.appendChild(p);
      }
    }
    flushList();

    if (Array.isArray(mod.settings) && mod.settings.length > 0) {
      const h3 = document.createElement("h3");
      h3.className = "modal-section-title";
      h3.textContent = `In-Game Settings (${mod.settings.length})`;
      modalBodyEl.appendChild(h3);

      const list = document.createElement("div");
      list.className = "modal-settings";
      for (const s of mod.settings) {
        const item = document.createElement("div");
        item.className = "modal-setting-item";

        const name = document.createElement("span");
        name.className = "modal-setting-name";
        name.textContent = s.label || s.key || "Setting";

        item.appendChild(name);
        if (s.description) {
          const desc = document.createElement("span");
          desc.className = "modal-setting-desc";
          desc.textContent = s.description;
          item.appendChild(desc);
        }
        list.appendChild(item);
      }
      modalBodyEl.appendChild(list);
    }
  }

  function configureDownloadLink(linkEl, mod) {
    const dlHref = mod.downloadUrl || mod.download || (mod.url ? `${mod.url.replace(/\/$/, "")}/releases/latest` : "");
    if (dlHref) {
      linkEl.href = dlHref;
      linkEl.target = "_blank";
      linkEl.rel = "noopener noreferrer";
      linkEl.onclick = (e) => e.stopPropagation();
    } else {
      linkEl.href = "#";
      linkEl.removeAttribute("target");
      linkEl.removeAttribute("rel");
      linkEl.onclick = (e) => {
        e.preventDefault();
        e.stopPropagation();
        const toastEl = document.getElementById("docs-toast");
        if (toastEl) {
          toastEl.textContent = "DIRECT DOWNLOADS ARE COMING SOON — PROJECT W.M.D IS IN DEVELOPMENT";
          toastEl.classList.add("show");
          clearTimeout(window.__wmdToastTimer);
          window.__wmdToastTimer = setTimeout(() => toastEl.classList.remove("show"), 2600);
        }
      };
    }
  }

  function openModal(mod) {
    lastFocusedEl = document.activeElement;
    modalIconEl.src = mod.icon || CONFIG.defaultIcon;
    modalIconEl.alt = `${mod.name || mod.id} icon`;
    modalIconEl.onerror = () => {
      if (modalIconEl.src !== CONFIG.defaultIcon) modalIconEl.src = CONFIG.defaultIcon;
    };

    modalTitleEl.textContent = (mod.name || mod.id || "Mod").toUpperCase();
    applyTagStyle(modalTagEl, mod.tag || mod.type);

    const author = mod.author ? `by ${mod.author}` : "Community";
    const version = mod.version ? `v${mod.version}` : "";
    modalSubEl.textContent = version ? `${author} \u00b7 ${version}` : author;

    renderModalContent(mod);

    if (mod.url) {
      modalUrlEl.href = mod.url;
      modalUrlEl.hidden = false;
    } else {
      modalUrlEl.hidden = true;
    }

    configureDownloadLink(modalDownloadEl, mod);

    modalEl.hidden = false;
    document.body.classList.add("modal-open");
    modalCloseEl.focus();
  }

  function closeModal() {
    if (modalEl.hidden) return;
    modalEl.hidden = true;
    document.body.classList.remove("modal-open");
    if (lastFocusedEl && typeof lastFocusedEl.focus === "function") {
      lastFocusedEl.focus();
    }
  }

  function renderFilters() {
    const counts = new Map();
    for (const mod of allMods) {
      const cat = normalizeCategory(mod.type);
      counts.set(cat, (counts.get(cat) || 0) + 1);
    }

    filterBarEl.innerHTML = "";

    const makeBtn = (label, filterVal) => {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "filter-btn" + (activeCategory === filterVal ? " active" : "");
      btn.textContent = label;
      btn.addEventListener("click", () => {
        activeCategory = filterVal;
        renderFilters();
        renderMods();
      });
      return btn;
    };

    filterBarEl.appendChild(makeBtn(`ALL (${allMods.length})`, "all"));
    for (const [cat] of counts) {
      filterBarEl.appendChild(makeBtn(cat.toUpperCase(), categoryKey(cat)));
    }
  }

  function createModCard(mod) {
    const card = document.createElement("article");
    card.className = "mod-card";
    card.tabIndex = 0;
    card.setAttribute("role", "button");
    card.setAttribute("aria-label", `View details for ${mod.name || mod.id}`);

    const top = document.createElement("div");
    top.className = "mod-card-top";

    const img = document.createElement("img");
    img.className = "mod-icon";
    img.src = mod.icon || CONFIG.defaultIcon;
    img.alt = `${mod.name || mod.id} icon`;
    img.loading = "lazy";
    img.addEventListener("error", () => {
      if (img.src !== CONFIG.defaultIcon) img.src = CONFIG.defaultIcon;
    });

    const meta = document.createElement("div");
    meta.className = "mod-meta";

    const titleRow = document.createElement("div");
    titleRow.className = "mod-title-row";

    const title = document.createElement("h2");
    title.textContent = (mod.name || mod.id || "Unnamed Mod").toUpperCase();

    const badge = document.createElement("span");
    applyTagStyle(badge, mod.tag || mod.type);

    titleRow.appendChild(title);
    titleRow.appendChild(badge);

    const subline = document.createElement("div");
    subline.className = "mod-subline";
    const author = mod.author ? `by ${mod.author}` : "Community";
    const version = mod.version ? `v${mod.version}` : "";
    subline.textContent = version ? `${author} \u00b7 ${version}` : author;

    meta.appendChild(titleRow);
    meta.appendChild(subline);

    top.appendChild(img);
    top.appendChild(meta);

    const desc = document.createElement("p");
    desc.className = "mod-desc";
    desc.textContent = mod.description || "No description provided.";

    card.appendChild(top);
    card.appendChild(desc);

    const footer = document.createElement("div");
    footer.className = "mod-card-footer";

    const hint = document.createElement("span");
    hint.className = "mod-card-hint";
    hint.textContent = "Click for details";

    const dlBtn = document.createElement("a");
    dlBtn.className = "mod-card-dl";
    dlBtn.textContent = "DOWNLOAD";
    dlBtn.setAttribute("aria-label", `Download ${mod.name || mod.id}`);
    configureDownloadLink(dlBtn, mod);
    dlBtn.addEventListener("keydown", (e) => e.stopPropagation());

    footer.appendChild(hint);
    footer.appendChild(dlBtn);
    card.appendChild(footer);

    card.addEventListener("click", () => openModal(mod));
    card.addEventListener("keydown", (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        openModal(mod);
      }
    });

    return card;
  }

  function renderMods() {
    const q = searchQuery.trim().toLowerCase();
    const filtered = allMods.filter((mod) => {
      const catMatch = activeCategory === "all" || categoryKey(mod.type) === activeCategory;
      if (!catMatch) return false;
      if (!q) return true;
      const hay = `${mod.name || ""} ${mod.author || ""} ${mod.type || ""} ${mod.description || ""}`.toLowerCase();
      return hay.includes(q);
    });

    gridEl.innerHTML = "";
    if (filtered.length === 0) {
      spinnerEl.hidden = true;
      statusTextEl.textContent = "No mods match your current filter.";
      statusEl.hidden = false;
      return;
    }

    statusEl.hidden = true;
    const frag = document.createDocumentFragment();
    for (const mod of filtered) {
      frag.appendChild(createModCard(mod));
    }
    gridEl.appendChild(frag);
  }

  async function init() {
    allMods = DEFAULT_MODS.map((m) => normalizeMod(m, ""));
    renderFilters();
    renderMods();

    const [regRes, repoRes] = await Promise.allSettled([
      fetchRegistry(),
      fetchGitHubRepos(),
    ]);

    const registryMods = regRes.status === "fulfilled" ? regRes.value : [];
    const repoMods = repoRes.status === "fulfilled" ? repoRes.value : [];
    const fetched = [...registryMods, ...repoMods];

    if (fetched.length > 0) {
      const seen = new Set();
      allMods = fetched.filter((m) => {
        const key = m.id || m.name;
        if (!key || seen.has(key)) return false;
        seen.add(key);
        return true;
      });
      renderFilters();
      renderMods();
    }
  }

  if (searchEl) {
    searchEl.addEventListener("input", (e) => {
      searchQuery = e.target.value;
      if (searchClearEl) searchClearEl.hidden = !searchQuery;
      renderMods();
    });
  }

  if (searchClearEl) {
    searchClearEl.addEventListener("click", () => {
      searchEl.value = "";
      searchQuery = "";
      searchClearEl.hidden = true;
      renderMods();
      searchEl.focus();
    });
  }

  if (modalCloseEl) {
    modalCloseEl.addEventListener("click", closeModal);
  }
  if (modalEl) {
    modalEl.addEventListener("click", (e) => {
      if (e.target === modalEl) closeModal();
    });
  }

  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") {
      if (!modalEl.hidden) {
        closeModal();
        return;
      }
      if (searchEl && searchEl.value) {
        searchEl.value = "";
        searchQuery = "";
        if (searchClearEl) searchClearEl.hidden = true;
        renderMods();
      }
      return;
    }

    if (
      e.key === "/" &&
      modalEl.hidden &&
      document.activeElement !== searchEl &&
      !/^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement?.tagName || "")
    ) {
      e.preventDefault();
      searchEl?.focus();
    }
  });

  init();
})();
