(() => {
  "use strict";

  const TILE_BASE = "https://objmap-totk.zeldamods.org/game_files/map";
  const LAYER_PATH = { sky: "Sky", surface: "Ground", depths: "Depths" };
  const CORE_MAP_CATS = new Set([
    "shrine", "lightroot", "hidden_korok", "carry_korok",
    "cave", "well", "chasm", "skyview_tower", "location", "dragon_tear", "great_fairy"
  ]);
  const BOSS_CATS = new Set(["hinox", "talus", "molduga", "flux_construct", "frox", "gleeok"]);
  const CAVE_CATS = new Set(["cave", "well", "bubbul", "chasm"]);
  const SKY_CATS = new Set(["outfit_chest", "treasure_chest", "shrine", "hidden_korok", "sages_will", "old_map", "flux_construct", "gleeok", "location", "voice_memory"]);
  const DEPTHS_CATS = new Set(["outfit_chest", "treasure_chest", "lightroot", "yiga_schematic", "schema_stone", "frox", "hinox", "talus", "flux_construct", "gleeok", "location", "voice_memory"]);

  const CAT_META = {
    shrine:         { label: "Shrines",         color: "#4ce3c6", icon: "shrine.svg",         radius: 6 },
    lightroot:      { label: "Lightroots",      color: "#5ed0ff", icon: "lightroot.svg",      radius: 6 },
    hidden_korok:   { label: "Koroks (Hidden)", color: "#7fe06c", icon: "korok_hidden.svg",   radius: 4 },
    carry_korok:    { label: "Korok Friends",   color: "#b4f079", icon: "korok_carry.svg",    radius: 5 },
    bubbul:         { label: "Bubbulfrogs",     color: "#a7f0d8", icon: "bubbul.svg",         radius: 5 },
    cave:           { label: "Caves",           color: "#d49b6a", icon: "cave.svg",           radius: 5 },
    well:           { label: "Wells",           color: "#7fb4e8", icon: "well.svg",           radius: 5 },
    chasm:          { label: "Chasms",          color: "#e65b5b", icon: "chasm.svg",          radius: 6 },
    skyview_tower:  { label: "Skyview Towers",  color: "#f2d58b", icon: "skyview_tower.svg",  radius: 7 },
    location:       { label: "Named Locations", color: "#9daec0", icon: "location.svg",       radius: 4 },
    sages_will:     { label: "Sage's Wills",    color: "#ffd166", icon: "sages_will.svg",     radius: 6 },
    old_map:        { label: "Old Maps",        color: "#e5c07b", icon: "old_map.svg",        radius: 5 },
    addison_sign:   { label: "Addison Signs",   color: "#f4a261", icon: "addison_sign.svg",   radius: 5 },
    dragon_tear:    { label: "Dragon's Tears",  color: "#9be7ff", icon: "dragon_tear.svg",    radius: 6 },
    great_fairy:    { label: "Fairy Fountains", color: "#f6a5e0", icon: "great_fairy.svg",    radius: 7 },
    schema_stone:   { label: "Schema Stones",   color: "#6ad1c2", icon: "schema_stone.svg",   radius: 6 },
    yiga_schematic: { label: "Yiga Schematics", color: "#ec6a6a", icon: "yiga_schematic.svg", radius: 5 },
    hinox:          { label: "Hinox & Stalnox", color: "#e07a5f", icon: "hinox.svg",          radius: 5 },
    talus:          { label: "Stone Talus",     color: "#c2926d", icon: "talus.svg",          radius: 5 },
    molduga:        { label: "Molduga",         color: "#e9c46a", icon: "molduga.svg",        radius: 6 },
    flux_construct: { label: "Flux Construct",  color: "#70d6ff", icon: "flux_construct.svg", radius: 6 },
    frox:           { label: "Frox",            color: "#b5838d", icon: "frox.svg",           radius: 5 },
    gleeok:         { label: "Gleeok",          color: "#ff595e", icon: "gleeok.svg",         radius: 6 },
    outfit_chest:   { label: "Outfit Chests",   color: "#f78fb3", icon: "armor_chest.svg",    radius: 6 },
    treasure_chest: { label: "Treasure Chests", color: "#ffb347", icon: "treasure_chest.svg", radius: 5 },
    voice_memory:   { label: "Voice Memories",  color: "#f2d58b", icon: "voice_memory.svg",   radius: 6 },
  };
  // Filled only by the optional mod overlay (/api/mods); hidden while no mod is switched on.
  const MOD_CATS = ["outfit_chest", "treasure_chest"];
  const MOD_MODES = ["auto", "on", "off"];

  function loadActiveCats() {
    const saved = JSON.parse(localStorage.getItem("zeldaNotesCats") || "null");
    const cats = new Set(saved || Object.keys(CAT_META));
    if (!localStorage.getItem("zeldaNotesModCats")) {
      // Filters saved before mod chests existed: show the new categories once.
      MOD_CATS.forEach((c) => cats.add(c));
      localStorage.setItem("zeldaNotesModCats", "1");
      if (saved) localStorage.setItem("zeldaNotesCats", JSON.stringify([...cats]));
    }
    if (!localStorage.getItem("zeldaNotesVoiceCats")) {
      cats.add("voice_memory");
      localStorage.setItem("zeldaNotesVoiceCats", "1");
      if (saved) localStorage.setItem("zeldaNotesCats", JSON.stringify([...cats]));
    }
    return cats;
  }

  const NEAR_TITLES = ["What's Closest", "Closest Outfits", "Closest Weapons & Shields", "Closest Old Maps", "Closest Sage's Wills", "Closest Other Chests", "Closest Chests", "Closest Koroks", "Closest Addison Signs", "Closest Voice Memories"];

  const state = {
    items: [],
    stockItems: [],
    mods: [],
    modItems: [],
    moved: [],
    modModes: JSON.parse(localStorage.getItem("zeldaNotesModModes") || "{}"),
    itemsById: new Map(),
    notes: [],
    itembox: [],
    autobuilds: [],
    photos: [],
    serverState: null,
    doneSet: new Set(),
    laterSet: new Set(),
    discSet: new Set(),
    overrides: JSON.parse(localStorage.getItem("zeldaNotesOverrides") || "{}"),
    heardVoices: new Set(JSON.parse(localStorage.getItem("zeldaNotesVoices") || "[]")),
    voices: [],
    voiceById: new Map(),
    voiceHeardSet: new Set(),
    voiceLocal: {},
    voiceRemoteSet: new Set(),
    voiceRemoteMode: "",
    voiceCaptions: {},
    voicePortraits: new Set(),
    voicePackVersion: 0,
    voiceTtsFallback: localStorage.getItem("vmTtsFallback") !== "0",
    voicePreferTts: localStorage.getItem("vmPreferTts") === "1",
    voiceTtsLang: localStorage.getItem("vmTtsLang") || "",
    voiceRev: 0,
    voiceConfig: { base_url: "", pattern: "{id}.mp3", auto_play: true, replay_heard: false, name: "", lang: "" },
    voiceFilterSpeaker: "all",
    voiceFilterUnheard: false,
    voiceSearch: "",
    voiceInside: new Set(),
    voicePlayingId: null,
    voiceAudioPlaying: false,
    voiceDlTimer: null,
    layer: localStorage.getItem("zeldaNotesLayer") || "surface",
    hideDone: localStorage.getItem("zeldaNotesHideDone") === "1",
    spoilerFree: localStorage.getItem("zeldaNotesSpoilerFree") === "1",
    showQuests: localStorage.getItem("zeldaNotesQuests") !== "0",
    followLink: false,
    dropNoteMode: false,
    pendingNoteCoords: null,
    search: "",
    activeCats: loadActiveCats(),
    selectedItem: null,
    selectedNote: null,
    nearOff: new Set(JSON.parse(localStorage.getItem("zeldaNotesNearOff") || "[]")), // kinds that "What's Closest" leaves out
    skips: new Set(JSON.parse(localStorage.getItem("zeldaNotesSkips") || "[]").filter((k) => /^[0-9a-f]{16}$/.test(k))),
    choice: JSON.parse(localStorage.getItem("zeldaNotesChoice") || '{"rev":0,"goal":0,"only":0}'), // the last one shared with the Switch
    goal: loadGoal(), // what the player follows, see "Following a goal"
    goalStop: null,
    navTarget: null,
    navArrived: false,
    lastNavBucket: null,
    lastNavLayerWarn: null,
    voiceOn: false,
    lastSpokenAt: 0,
    activeMemoryId: null,
    memoryAction: null,
    dismissedMemoryId: null,
    testGps: false,
    activeTab: "home",
    tabHistory: ["home"],
    questGuide: {}, // what to do in each step, by quest id
    openQuest: null, // the quest whose page is open
    questAhead: false, // its later steps are shown
    activePhoto: null,
    cheaterMode: localStorage.getItem("zeldaNotesCheater") === "1",
    actorNameToId: new Map(),
    actorNamesLoaded: false,
    player: { x: -298.85, y: 123.9, z: -142.85, layer: "surface", heading: 0, active: false, source: "none", packet_count: 0, epoch: 0 },
    lastSaveTs: null,
    lastSharingRev: null,
  };

  let map = null;
  let canvasRenderer = null;
  let tileLayers = {};
  let markerLayerGroup = null;
  let noteLayerGroup = null;
  let routeLine = null;
  let playerMarker = null;

  const $ = (id) => document.getElementById(id);

  function isDone(item) {
    if (item.cat === "voice_memory") return state.voiceHeardSet.has(item.id);
    if (Object.prototype.hasOwnProperty.call(state.overrides, item.id)) {
      return Boolean(state.overrides[item.id]);
    }
    return state.doneSet.has(item.id);
  }

  // A chest that a quest has yet to make appear.
  const isLater = (item) => state.laterSet.has(item.id) && !isDone(item);

  // Shapes for the stamps of the in-game map (24 x 24).
  const STAMPS = {
    sword: ["Sword", "M12 2l2.5 3v9h3v2.5h-4V21h-3v-4.5h-4V14h3V5z"],
    pot: ["Pot", "M4 9h16l-1.5 9a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2zM7 4h10v3H7z"],
    face: ["Person", "M12 3a4.5 4.5 0 1 1 0 9a4.5 4.5 0 1 1 0-9zM4 21c0-5 3.5-7 8-7s8 2 8 7z"],
    diamond: ["Diamond", "M12 2l7 10-7 10-7-10z"],
    heart: ["Heart", "M12 21C5 15.5 3 12 3 8.7A4.7 4.7 0 0 1 12 6.6A4.7 4.7 0 0 1 21 8.7C21 12 19 15.5 12 21z"],
    star: ["Star", "M12 2l3 6.6 7.1.8-5.3 4.8 1.5 7-6.3-3.6-6.3 3.6 1.5-7L1.9 9.4 9 8.6z"],
    chest: ["Chest", "M4 5h16l1 5H3zM3 11.5h7V14h4v-2.5h7V20H3z"],
    skull: ["Skull", "M12 2c5 0 8.5 3.3 8.5 7.8c0 2.8-1.2 4.7-3 5.9V20h-11v-4.3c-1.8-1.2-3-3.1-3-5.9C3.5 5.3 7 2 12 2zM8.5 8.5a2 2 0 1 0 0 4a2 2 0 1 0 0-4zM15.5 8.5a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"],
    leaf: ["Leaf", "M20 3C9 3 4 8 4 15c0 1.5.3 2.7.8 3.7L3 21l1.5 1 2-2.2C12 21.8 20.5 18.5 20 3z"],
    crystal: ["Crystal", "M9 2l4 4v15H6V6zM15 9l3 3v9h-3z"],
  };
  const stampKey = (s) => `${s.icon}:${s.x}:${s.z}:${s.layer}`;
  const stampIconOf = (note) => {
    const icon = (note.stamp || "").split(":")[0];
    return Object.prototype.hasOwnProperty.call(STAMPS, icon) ? icon : null;
  };

  // Saved notes, then the in-game stamps nobody added details to. A note on a stamp replaces it,
  // and stays when the stamp is removed in the game.
  function allNotes() {
    const taken = new Set(state.notes.map((n) => n.stamp).filter(Boolean));
    const stamps = (state.serverState?.stamps || [])
      .filter((s) => STAMPS[s.icon] && !taken.has(stampKey(s)))
      .map((s) => ({
        id: `stamp:${stampKey(s)}`, stamp: stampKey(s), bare: true, tag: "In-game stamp",
        title: `${STAMPS[s.icon][0]} Stamp`, body: "", x: s.x, z: s.z, layer: s.layer,
      }));
    // A tap on the map has no height, and neither has a stamp, so navigation must not show one.
    return [...state.notes.map((n) => ({ ...n, y: undefined })), ...stamps];
  }

  // --- Quests -----------------------------------------------------------------
  const QUEST_KINDS = { main: "Main Quest", adventure: "Side Adventure", shrine: "Shrine Quest", side: "Side Quest" };
  const QUEST_PIN = "M12 2.5l3.4 3.7-1.8 9.3h-3.2L8.6 6.2zM12 17l2.4 2.4-2.4 2.4-2.4-2.4z";
  // Not started yet, but the game would let you.
  const readyQuests = () => state.serverState?.quests?.ready || [];
  const questById = (id) => startedQuests().find((q) => q.id === id) || readyQuests().find((q) => q.id === id);

  const startedQuests = () => state.serverState?.quests?.started || [];

  // The places the current step of a quest leads to, nearest to Link first.
  function questPlaces(q) {
    // A part that is a quest of its own and under way leads to where that quest is now.
    const spots = q.at.map((t) => {
      const own = t.quest && startedQuests().find((x) => x.id === t.quest);
      return own?.at.length ? { ...t, ...own.at[0], name: t.name, when: `Under way: ${own.name}`, own: own.id } : t;
    });
    const places = spots.map((t, i) => ({
      ...t, y: t.y || undefined, quest: q.id, id: `quest:${q.id}:${i}`, title: q.name, tag: QUEST_KINDS[q.kind], starts: q.start ? { who: q.who } : undefined,
      body: [q.mod ? `From ${q.mod}.` : "", q.start ? howToStart(q) : t.name ? `${q.parts ? "Still to do: " : "Go to "}${[t.name, t.when].filter(Boolean).join(". ")}.` : q.at.length > 1 ? `This step has ${q.at.length} places.` : ""].filter(Boolean).join(" "),
    }));
    return hasPosition() ? places.sort((a, b) => distance2D(state.player, a) - distance2D(state.player, b)) : places;
  }

  // The named place around a spot, unless spoiler-free mode hides its name.
  function placeName(spot) {
    let best = null, bestDist = 400;
    for (const it of state.items) {
      if (it.cat !== "location" || it.layer !== spot.layer) continue;
      const d = distance2D(it, spot);
      if (d < bestDist) [best, bestDist] = [it, d];
    }
    return best && itemDisplayName(best) === best.name ? best.name : "";
  }

  const noPlace = (q) => (q.start ? "Where it starts isn't known" : "No fixed place for this step");
  const howToStart = (q) => (!q.at.length ? "You can start this quest, but the app doesn't know where." :
    [q.who ? `Starts here, with ${q.who}.` : "This quest starts here.", q.at[0].when ? `There from ${q.at[0].when}.` : ""].filter(Boolean).join(" "));

  function questWhere(places, q) {
    if (!places.length) return noPlace(q);
    const p = places[0], near = placeName(p);
    return [
      p.name ? (q.parts ? `${places.length} left, next ${p.name}` : p.name) : places.length > 1 ? `${places.length} places` : "",
      p.layer.toUpperCase(),
      hasPosition() ? `${Math.round(distance2D(state.player, p))} m ${cardinalDir(bearingDeg(state.player, p))}` : `X:${p.x.toFixed(0)} Z:${p.z.toFixed(0)}`,
      near ? `near ${near}` : "",
    ].filter(Boolean).join(" • ");
  }

  function openQuestPage(id) {
    if (state.openQuest !== id) state.questAhead = false;
    state.openQuest = id;
    renderQuests();
    if (id) $("quest-page").scrollIntoView({ block: "start" }); // "nearest" can stop at the end of a long page
  }

  // One quest: the step it is on, the ones before it, and the later ones when asked for.
  function renderQuestPage() {
    const page = $("quest-page");
    const q = questById(state.openQuest);
    page.classList.toggle("hidden", !q);
    $("quest-overview").classList.toggle("hidden", Boolean(q));
    page.replaceChildren();
    if (!q) return;
    const places = questPlaces(q);
    const guide = state.questGuide[q.id] || [];
    const add = (cls, text, parent = page) => {
      const el = document.createElement("div");
      el.className = cls;
      el.textContent = text;
      parent.appendChild(el);
      return el;
    };
    // The game counts some steps more than once ("3 of 8 given", "1 of 3 done"): those are one step here.
    const same = (line) => line.replace(/^\d+ of \d+ (given|done)\. /, "");
    const steps = []; // { from, to, text }, numbered as the game counts
    for (let n = 1; n <= q.of; n++) {
      const text = guide[n - 1] || "", last = steps[steps.length - 1];
      if (text && last && same(last.text) === same(text)) last.to = n;
      else steps.push({ from: n, to: n, text });
    }
    const at = q.done ? steps.length : steps.findIndex((x) => q.step >= x.from && q.step <= x.to);

    page.appendChild(smallButton("‹ All Quests", () => openQuestPage(null)));
    add("quest-title", q.name);
    add("check-meta", [QUEST_KINDS[q.kind], q.mod, q.done ? "Complete" : q.start ? "Can start now" : at >= 0 ? `Step ${at + 1} of ${steps.length}` : "Under way"].filter(Boolean).join(" • "));

    const row = (label, text, kind) => {
      const el = add(`quest-step ${kind}`, "");
      add("quest-dot", label, el);
      const info = add("check-info", "", el);
      if (kind === "now") add("goal-label", q.start ? "TO START" : "NOW", info);
      add("quest-text", text, info);
      return info;
    };
    if (!q.done) {
      const now = row(at >= 0 ? String(at + 1) : "•", q.start ? howToStart(q) : guide[q.step - 1] || "No written help for this step yet. Your adventure log in the game says what to do.", "now");
      add("check-meta", questWhere(places, q), now);
      const buttons = add("quest-buttons", "", now);
      if (places.length) buttons.appendChild(smallButton("Map", () => showSpot(questPlaces(q)[0])));
      buttons.appendChild(followButton({ type: "quest", id: q.id }));
      // What is left, closest first, then what is done.
      for (const p of places.filter((x) => x.name)) {
        const el = add("quest-part-left", "", now);
        const who = add("check-info", "", el);
        add("quest-text", p.name, who);
        add("check-meta", [p.when, hasPosition() ? `${Math.round(distance2D(state.player, p))} m ${cardinalDir(bearingDeg(state.player, p))}` : ""].filter(Boolean).join(" • "), who);
        el.appendChild(smallButton("Map", () => showSpot(p)));
      }
      const finished = (q.parts || []).filter((x) => x.done).map((x) => x.name);
      if (finished.length) add("quest-finished", `Done: ${finished.join(", ")}`, now);
      const later = at < 0 ? [] : steps.slice(at + 1);
      if (later.length && !state.questAhead) {
        page.appendChild(smallButton(`Show ${later.length} later step${later.length > 1 ? "s" : ""} (spoilers)`, () => {
          state.questAhead = true;
          renderQuests();
        }));
      } else {
        later.forEach((x, i) => row(String(at + 2 + i), same(x.text) || "No written help for this step yet.", "later"));
      }
    }
    const past = steps.slice(0, Math.max(at, 0)).filter((x) => x.text);
    if (past.length) add("quest-part", "Done so far");
    past.forEach((x) => row("✓", same(x.text), "past"));
  }

  function renderQuests() {
    renderQuestPage();
    const list = $("quest-list");
    list.innerHTML = "";
    const all = startedQuests();
    const total = state.serverState?.quests?.total || 0;
    const done = all.filter((q) => q.done).length;
    $("quest-summary").textContent = total ? `${done} of ${total} complete • ${all.length - done} under way • ${readyQuests().length} can start now` : "";
    const search = $("quest-search").value.trim().toLowerCase();
    const kind = $("quest-kind").value;
    const status = $("quest-status").value;
    const wantDone = status === "done", wantReady = status === "ready";
    const shown = (wantReady ? readyQuests() : all.filter((q) => q.done === wantDone)).filter((q) => (kind === "all" || q.kind === kind) && q.name.toLowerCase().includes(search));
    if (total && status === "active" && kind === "all" && !search) {
      const row = document.createElement("div");
      row.className = "check-row near-row";
      row.innerHTML = `
        <div class="check-info">
          <div class="check-name">What's Closest</div>
          <div class="check-meta">Leads you from one to the next on your layer</div>
          <div class="near-kinds" role="group" aria-label="What to lead to"></div>
        </div>
      `;
      const kinds = row.querySelector(".near-kinds");
      for (const [kind, label] of Object.entries(NEAR_KINDS)) {
        const b = smallButton(label, () => setNear(kind, !nearOn(kind)));
        b.classList.toggle("on", nearOn(kind));
        b.setAttribute("aria-pressed", String(nearOn(kind)));
        kinds.appendChild(b);
      }
      if (state.skips.size) row.querySelector(".check-info").appendChild(smallButton(`Bring back ${state.skips.size} skipped`, bringBackSkipped));
      row.appendChild(followButton({ type: "near" }));
      list.appendChild(row);
    }
    if (!shown.length) {
      list.innerHTML = `<div class="muted">${total ? "No quests match." : "Quests show up here once a save is loaded."}</div>`;
      return;
    }
    const placesOf = new Map(shown.map((q) => [q, questPlaces(q)]));
    if (wantReady && hasPosition()) { // closest first, the ones without a place last
      const far = (q) => (placesOf.get(q).length ? distance2D(state.player, placesOf.get(q)[0]) : Infinity);
      shown.sort((a, b) => (far(a) === far(b) ? 0 : far(a) - far(b)));
    }
    for (const q of shown) {
      const places = placesOf.get(q);
      const row = document.createElement("div");
      row.className = "check-row" + (q.done ? " done" : "");
      row.innerHTML = `
        <div class="check-info">
          <div class="check-name">${escapeHtml(q.name)} <span class="badge">${QUEST_KINDS[q.kind]}</span></div>
          <div class="check-meta">${escapeHtml([q.done ? "Complete" : questWhere(places, q), q.who, q.mod].filter(Boolean).join(" • "))}</div>
        </div>
      `;
      const info = row.querySelector(".check-info");
      info.classList.add("quest-link");
      info.setAttribute("role", "button");
      info.tabIndex = 0;
      info.addEventListener("click", () => openQuestPage(q.id));
      info.addEventListener("keydown", (ev) => {
        if (ev.key === "Enter") openQuestPage(q.id);
      });
      if (places.length) row.appendChild(smallButton("Map", () => showSpot(questPlaces(q)[0]))); // Link may have moved since
      if (!q.done) row.appendChild(followButton({ type: "quest", id: q.id }));
      list.appendChild(row);
    }
  }

  function smallButton(label, onClick) {
    const b = document.createElement("button");
    b.className = "btn-secondary small-btn";
    b.textContent = label;
    b.addEventListener("click", onClick);
    return b;
  }

  // Opens a quest's place or a chest on the map.
  function showSpot(spot) {
    switchTab("nav");
    setLayer(spot.layer);
    if (map) map.setView([spot.z, spot.x], 6);
    if (spot.quest) {
      openNoteDetail(spot);
      renderNoteMarkers();
    } else if (state.itemsById.has(spot.id)) {
      openItemDetail(spot);
    }
  }

  // A new save can move a quest on while its details are open.
  function refreshOpenQuest() {
    const open = state.selectedNote;
    if (!open?.quest) return;
    const q = questById(open.quest);
    const places = q ? questPlaces(q) : [];
    const next = places.find((p) => p.x === open.x && p.z === open.z) || places[0];
    if (next) openNoteDetail(next);
    else closeDetail();
  }

  // --- Following a goal ---------------------------------------------------------
  // One goal at a time: { type: "quest", id, at? } or { type: "near" }, the closest of the kinds
  // that are switched on, one after another. It always leads to one
  // stop, the next place to go, or says why there is none.
  // Same kinds as the overlay on the Switch.
  const NEAR_KINDS = {
    quests: "Quests", koroks: "Koroks", outfits: "Outfits", weapons: "Weapons & Shields",
    old_map: "Old Maps", sages_will: "Sage's Wills", other: "Other Chests",
    addison_sign: "Addison Signs", voice_memory: "Voice Memories",
  };
  function nearKind(item) {
    if (item.cat === "voice_memory") return "voice_memory";
    if (item.cat === "outfit_chest") return "outfits";
    if (item.cat === "treasure_chest") return item.internal?.startsWith("Weapon_") ? "weapons" : "other";
    if (item.cat === "hidden_korok" || item.cat === "carry_korok") return "koroks";
    return ["old_map", "sages_will", "addison_sign"].includes(item.cat) ? item.cat : null;
  }
  const nearOn = (kind) => !state.nearOff.has(kind);
  // `only` of a goal, as in the overlay: 0 what is switched on, 1-5 one kind of chest, 6 all chests, 7 koroks,
  // 8 Addison's signs, 9 voice memories.
  function nearWanted(only) {
    const all = Object.keys(NEAR_KINDS), chests = all.slice(2, 7);
    return !only ? all.filter(nearOn) : only === 9 ? ["voice_memory"] : only === 8 ? ["addison_sign"] : only === 7 ? ["koroks"] : only === 6 ? chests : [chests[only - 1]];
  }

  function setNear(kind, on) {
    if (on) state.nearOff.delete(kind);
    else state.nearOff.add(kind);
    localStorage.setItem("zeldaNotesNearOff", JSON.stringify([...state.nearOff]));
    shareChoice({ [on ? "on" : "off"]: 1 << Object.keys(NEAR_KINDS).indexOf(kind) });
    goalChanged();
  }

  const hex8 = (n) => (n >>> 0).toString(16).padStart(8, "0");

  // Skipped stops, named as in the overlay: a chest by its guid, a korok by its flag, a place of a
  // quest by the quest's flag and the step it is on, so it counts again on the next step.
  function skipKey(spot) {
    if (spot.quest) {
      const q = questById(spot.quest);
      const words = new Uint32Array([q?.now || 0, 0, 0, 0]);
      new Float32Array(words.buffer).set([spot.x, spot.y || 0, spot.z], 1);
      return hex8(q?.flag || 0) + hex8(words.reduce((h, w) => Math.imul(h ^ w, 0x01000193), 0x811c9dc5));
    }
    const it = state.itemsById.get(spot.chest || spot.id) || spot;
    if (it.cat === "voice_memory") return "564f4943" + hex8(it.voiceIndex);
    return it.guid ? BigInt(it.guid).toString(16).padStart(16, "0") : "4b4f524b" + hex8(it.hash || 0);
  }
  const isSkipped = (spot) => state.skips.has(skipKey(spot));

  function saveSkips() {
    while (state.skips.size > 64) state.skips.delete(state.skips.values().next().value); // the oldest one comes back
    localStorage.setItem("zeldaNotesSkips", JSON.stringify([...state.skips]));
  }

  function skipStop() {
    if (!state.goalStop) return;
    const key = skipKey(state.goalStop);
    state.skips.add(key);
    saveSkips();
    shareChoice({ skip: key });
    goalChanged();
  }

  function bringBackSkipped() {
    state.skips.clear();
    saveSkips();
    shareChoice({ skips: [] });
    goalChanged();
  }

  // What is followed, switched on and skipped is the same in the overlay on the Switch: the newest
  // change counts on both. The phone's server and the bridge pass it on. Only what was changed here is
  // sent, one change after another; the answer also has what the Switch changed since the last look.
  let sharing = Promise.resolve(), shares = 0, answered = 0;
  function shareChoice(change) {
    const mine = ++shares;
    sharing = sharing.then(async () => {
      try {
        const r = await fetch("/api/choice", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(change) });
        const c = r.ok && await r.json();
        if (c && mine === shares) takeChoice(c); // else the next answer has both changes
      } catch (_) {
        // stays on this phone until the next change
      } finally {
        answered = mine;
      }
    });
    return sharing;
  }

  // Asks for a change made on the Switch, unless something is being changed here at the same time.
  async function fetchChoice() {
    const before = shares;
    if (answered !== before) return;
    const c = await getJson("/api/choice");
    if (shares === before) takeChoice(c);
  }

  // `waiting`: a quest was picked on the Switch that the last save here doesn't have yet.
  function keepChoice(c) {
    state.choice = c;
    localStorage.setItem("zeldaNotesChoice", JSON.stringify({ rev: c.rev, goal: c.goal, only: c.only, waiting: c.waiting }));
  }

  // Follows what was picked on the Switch; a quest this save doesn't have is looked for again in the next.
  function followShared() {
    const c = state.choice;
    if (!c.waiting) return;
    const q = c.goal && [...startedQuests(), ...readyQuests()].find((x) => x.flag === c.goal);
    if (c.goal && !q) return;
    keepChoice({ ...c, waiting: false });
    const goal = q ? { type: "quest", id: q.id } : { type: "near", only: c.only };
    if (sameGoal(goal, state.goal)) return;
    state.goalStop = null;
    saveGoal(goal);
  }

  // What both sides have now.
  function takeChoice(c) {
    const was = state.choice;
    if (c.rev === was.rev) return;
    // Only a goal that changed starts something here: after Stop on this phone it stays stopped.
    keepChoice({ ...c, waiting: c.goal !== was.goal || c.only !== was.only || Boolean(was.waiting) });
    state.nearOff = new Set(Object.keys(NEAR_KINDS).filter((_, i) => !((c.kinds >> i) & 1)));
    localStorage.setItem("zeldaNotesNearOff", JSON.stringify([...state.nearOff]));
    state.skips = new Set(c.skips);
    saveSkips();
    followShared();
    goalChanged();
  }

  function goalChanged() {
    if (state.goal) {
      updateGoal();
      renderPlayerAndNav();
      renderNoteMarkers();
    }
    renderQuests();
  }

  const CLEARLY_CLOSER = 0.85; // another place takes over only when it is this much closer
  const AT_DOOR = 12; // metres from a cave's entrance that count as going in

  function loadGoal() {
    try {
      const g = JSON.parse(localStorage.getItem("zeldaNotesGoal") || "null");
      if (g?.type === "chests") return { type: "near" }; // what it was called before
      return (g?.type === "near" && (g.only ?? 0) in NEAR_TITLES) || (g?.type === "quest" && g.id) ? g : null;
    } catch (_) {
      return null;
    }
  }

  // Live from the Switch, or else where Link stood at the last save.
  const hasPosition = () => state.player.active || state.testGps || state.player.source === "save_pos";

  const sameGoal = (a, b) => Boolean(a && b) && a.type === b.type && a.id === b.id && (a.only || 0) === (b.only || 0);

  function distance3D(a, b) {
    const up = typeof a.y === "number" && typeof b.y === "number" ? a.y - b.y : 0;
    return Math.hypot(distance2D(a, b), up);
  }

  // The nearest of some places; stays with the last one until another is clearly closer.
  function nearestStop(places, last) {
    if (!places.length) return null;
    if (!hasPosition()) return last || places[0];
    const far = (p) => distance3D(state.player, p);
    const best = places.reduce((a, b) => (far(b) < far(a) ? b : a));
    return last && far(best) > CLEARLY_CLOSER * far(last) ? last : best;
  }

  // Remembers the cave Link walked into, whichever chest is the stop. The caves' shapes aren't known
  // here: he counts as inside from its entrance, or a chest in it, until he is well past both.
  function noteCave() {
    const near = (place, reach) => distance3D(state.player, place) < reach;
    const caves = state.items.filter((it) => it.way?.in.length && it.layer === state.player.layer);
    const doors = (it) => it.way.in.map(([x, y, z]) => ({ x, y, z }));
    const entered = caves.find((it) => near(it, AT_DOOR) || doors(it).some((d) => near(d, AT_DOOR)));
    if (entered) state.goalCave = entered.way.name;
    else if (!caves.some((it) => it.way.name === state.goalCave && doors(it).some((d) => near(d, distance3D(d, it) + 40)))) state.goalCave = null;
  }

  // Where the goal leads now: { title, line, stop, done }.
  function goalNow(goal) {
    const last = state.goalStop;
    if (goal.type === "quest") {
      const q = questById(goal.id);
      const title = q?.name || goal.name || "Quest";
      if (!q) return { title, line: state.serverState?.loaded ? "Can't be started yet in this save" : "Waiting for a save" };
      if (q.done) return { title, line: "Quest complete", done: true };
      const all = questPlaces(q), places = all.filter((p) => !isSkipped(p));
      const same = (spot) => spot && places.find((p) => p.x === spot.x && p.z === spot.z);
      const stop = same(goal.at) || nearestStop(places, same(last));
      return stop ? { title, stop } : { title, line: all.length ? "Skipped for now" : noPlace(q) };
    }
    const title = NEAR_TITLES[goal.only || 0];
    const wanted = nearWanted(goal.only);
    if (!hasPosition()) return { title, line: "Waiting for Link's position" };
    const covered = coveredTest(state.player.layer);
    if (!wanted.length) return { title, line: "Everything is switched off" };
    const left = state.items.filter((it) => {
      const kind = nearKind(it);
      return wanted.includes(kind) && it.layer === state.player.layer && !isDone(it) && !isLater(it) && !covered(it.x, it.z) && !isSkipped(it);
    });
    if (wanted.includes("quests")) {
      for (const q of startedQuests()) if (!q.done) left.push(...questPlaces(q).filter((p) => !p.own && p.layer === state.player.layer && !isSkipped(p))); // a part that is a quest is listed as that quest
    }
    noteCave();
    const same = (it) => (last.quest ? it.quest === last.quest && it.x === last.x && it.z === last.z : it.id === (last.chest || last.id));
    const chest = nearestStop(left, last && left.find(same));
    if (!chest) return { title, line: state.skips.size ? "Nothing left here except what you skipped" : "Nothing left to find here" };
    if (chest.quest) return { title, stop: chest };
    const door = wayIn(chest);
    if (!door) return { title, stop: chest };
    // Outside its cave: the way in first.
    return { title, stop: state.goalCave === chest.way.name ? chest : { ...door, chest: chest.id } };
  }

  // Looks at the goal again after Link moved or a save came in, and moves the navigation along.
  function updateGoal() {
    if (!state.goal) return renderGoal(null);
    const now = goalNow(state.goal);
    if (now.stop && now.title !== state.goal.name && state.goal.type === "quest") saveGoal({ ...state.goal, name: now.title });
    const before = state.goalStop;
    const stop = now.stop || null;
    const moved = !(before && stop && before.x === stop.x && before.z === stop.z);
    state.goalStop = stop;
    state.navTarget = stop;
    if (moved) {
      state.navArrived = false;
      state.lastNavBucket = null;
      state.lastNavLayerWarn = null;
      if (before) speakGuidance(stop ? `Next stop: ${spotName(stop)}` : `${now.title}: ${now.line}`, true);
    }
    renderGoal(now);
  }

  const spotName = (spot) => (spot.cat ? itemDisplayName(spot) : spot.name || spot.title);

  function saveGoal(goal) {
    state.goal = goal;
    if (goal) localStorage.setItem("zeldaNotesGoal", JSON.stringify(goal));
    else localStorage.removeItem("zeldaNotesGoal");
  }

  function follow(goal) {
    state.goalStop = null;
    const change = { goal: goal.type === "quest" ? questById(goal.id)?.flag || 0 : 0, only: goal.only || 0 };
    keepChoice({ ...state.choice, ...change, waiting: false });
    if (goal.type === "quest") { // picked by hand: its skipped places count again
      change.unskip = hex8(change.goal);
      for (const key of [...state.skips]) if (key.startsWith(change.unskip)) state.skips.delete(key);
      saveSkips();
    }
    saveGoal(goal);
    shareChoice(change);
    updateGoal();
    if (state.goalStop) startNavigation(state.goalStop, true);
    else renderPlayerAndNav();
    renderQuests();
    renderNoteMarkers();
  }

  function stopFollowing() {
    if (!state.goal) return;
    keepChoice({ ...state.choice, waiting: false });
    saveGoal(null);
    state.goalStop = null;
    state.navTarget = null;
    renderGoal(null);
    renderPlayerAndNav();
    renderQuests();
    renderNoteMarkers();
  }

  const followsSpot = (spot) => state.goal?.id === spot.quest && state.goalStop?.x === spot.x && state.goalStop?.z === spot.z;

  function followButton(goal) {
    const on = sameGoal(goal, state.goal);
    const b = smallButton(on ? "Following" : "Follow", () => (on ? stopFollowing() : follow(goal)));
    b.classList.toggle("following", on);
    b.title = on ? "Stop following" : "Follow this until you stop it";
    return b;
  }

  // The Following card on Home and above the lists. Drawn again only when it changes.
  let goalDrawn = "";
  function renderGoal(now) {
    const stop = now?.stop;
    const lines = [];
    if (stop) {
      const near = stop.quest ? placeName(stop) : "";
      if (stop.quest && state.goal?.type === "near") lines.push(`Quest: ${stop.title}`);
      lines.push(stop.starts ? `Starts ${near ? `near ${near}` : "here"}${stop.starts.who ? `, with ${stop.starts.who}` : ""}${stop.when ? `. ${stop.when}` : ""}` : stop.name && stop.quest ? `Next stop: ${[stop.name, stop.when].filter(Boolean).join(". ")}` : near ? `Next stop: near ${near}` : stop.quest ? "Next stop" : spotName(stop));
      lines.push([
        hasPosition() ? `${Math.round(distance2D(state.player, stop))} m ${cardinalDir(bearingDeg(state.player, stop))}` : "",
        { sky: "in the Sky", surface: "on the Surface", depths: "in the Depths" }[stop.layer],
      ].filter(Boolean).join(", "));
    } else if (now) {
      lines.push(now.line);
    }
    const key = now ? JSON.stringify([now.title, lines, now.done]) : "";
    if (key === goalDrawn) return;
    goalDrawn = key;
    document.querySelectorAll(".goal-card").forEach((card) => {
      card.classList.toggle("hidden", !now);
      card.replaceChildren();
      if (!now) return;
      const info = document.createElement("div");
      info.className = "check-info";
      info.innerHTML = `<div class="goal-label">${now.done ? "FINISHED" : "FOLLOWING"}</div>
        <div class="goal-title">${escapeHtml(now.title)}</div>
        ${lines.map((l) => `<div class="check-meta">${escapeHtml(l)}</div>`).join("")}`;
      card.appendChild(info);
      if (stop) {
        card.appendChild(smallButton("Map", () => state.goalStop && showSpot(state.goalStop)));
        card.appendChild(smallButton("Skip", skipStop));
      }
      card.appendChild(smallButton(now.done ? "OK" : "Stop", stopFollowing));
    });
  }

  function modDetected(id) {
    return Boolean((state.serverState?.mods || []).find((m) => m.id === id)?.detected);
  }

  function modEnabled(id) {
    const mode = state.modModes[id] || "auto";
    return mode === "auto" ? modDetected(id) : mode === "on";
  }

  function rebuildItems() {
    const on = new Set(state.mods.filter((m) => modEnabled(m.id)).map((m) => m.id));
    // Base-game items that a mod in this save put somewhere else.
    const moved = new Map(state.moved.filter((m) => modDetected(m.mod)).map((m) => [m.id, m]));
    const stock = moved.size ? state.stockItems.map((it) => (moved.has(it.id) ? { ...it, ...moved.get(it.id), mod: undefined } : it)) : state.stockItems;
    const voiceItems = state.voices.map((v) => ({
      id: v.id,
      cat: "voice_memory",
      name: v.name,
      region: `${v.speaker} #${String(v.num).padStart(3, "0")} • ${v.place}`,
      x: v.x,
      y: v.y,
      z: v.z,
      layer: v.layer,
      voiceIndex: v.index,
      speaker: v.speaker,
      place: v.place,
      num: v.num,
    }));
    state.items = [...stock, ...state.modItems.filter((it) => on.has(it.mod)), ...voiceItems];
    state.itemsById = new Map(state.items.map((x) => [x.id, x]));
    if (state.selectedItem && !state.itemsById.has(state.selectedItem.id)) closeDetail();
    buildFilterDrawer();
    populateChecklistSelect();
  }

  // Categories that currently have something to show.
  function visibleCats() {
    const present = new Set(state.items.map((it) => it.cat));
    return Object.keys(CAT_META).filter((c) => !MOD_CATS.includes(c) || present.has(c));
  }

  function saveOverrides() {
    localStorage.setItem("zeldaNotesOverrides", JSON.stringify(state.overrides));
    if (state.goal) { // a chest ticked off by hand is not the next stop any more
      updateGoal();
      renderPlayerAndNav();
    }
  }

  function formatPlaytime(sec) {
    const h = Math.floor(sec / 3600);
    const m = Math.floor((sec % 3600) / 60);
    return `${h}h ${String(m).padStart(2, "0")}m`;
  }

  function distance2D(a, b) {
    return Math.hypot(a.x - b.x, a.z - b.z);
  }

  function bearingDeg(from, to) {
    const dx = to.x - from.x;
    const dyNorth = from.z - to.z;
    return ((Math.atan2(dx, dyNorth) * 180) / Math.PI + 360) % 360;
  }

  function cardinalDir(deg) {
    const dirs = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
    return dirs[Math.round(deg / 45) % 8];
  }

  function spokenDir(deg) {
    const dirs = ["north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"];
    return dirs[Math.round(deg / 45) % 8];
  }

  function elevationPhrase(from, to) {
    if (to.layer && from.layer && to.layer !== from.layer) {
      return `in the ${to.layer}`;
    }
    if (typeof to.y === "number" && typeof from.y === "number") {
      const dy = Math.round(to.y - from.y);
      if (dy > 30) return `${dy} meters above you`;
      if (dy < -30) return `${Math.abs(dy)} meters below you`;
    }
    return "";
  }

  function speakGuidance(text, force = false) {
    if (!state.voiceOn || state.voiceAudioPlaying) return;
    const now = Date.now();
    if (!force && now - state.lastSpokenAt < 5000) return;
    state.lastSpokenAt = now;
    if (window.AndroidBridge && typeof window.AndroidBridge.speak === "function") {
      try {
        window.AndroidBridge.speak(text);
        return;
      } catch (_) {}
    }
    if (!("speechSynthesis" in window)) return;
    try {
      window.speechSynthesis.cancel();
      const u = new SpeechSynthesisUtterance(text);
      u.rate = 1.05;
      window.speechSynthesis.speak(u);
    } catch (_) {}
  }

  function initMap() {
    if (typeof L === "undefined") {
      $("map").innerHTML = '<div style="padding:24px;color:#8ea1b0">Leaflet offline unavailable. Other tabs work normally.</div>';
      return;
    }

    const crs = L.Util.extend({}, L.CRS.Simple);
    crs.transformation = new L.Transformation(4 / 256, 24000 / 256, 4 / 256, 20000 / 256);
    const bounds = L.latLngBounds([-5000, -6000], [5000, 6000]);

    map = L.map("map", {
      crs,
      minZoom: 2,
      maxZoom: 9,
      zoom: 3,
      center: [0, 0],
      maxBounds: bounds.pad(0.15),
      zoomControl: false,
      attributionControl: false,
      preferCanvas: true,
    });

    canvasRenderer = L.canvas({ padding: 0.4 });
    for (const [key, area] of Object.entries(LAYER_PATH)) {
      tileLayers[key] = L.tileLayer(`${TILE_BASE}/${area}/maptex/{z}/{x}/{y}.webp`, {
        maxNativeZoom: 7,
        minZoom: 2,
        maxZoom: 9,
        bounds,
        errorTileUrl: "",
      });
    }
    tileLayers[state.layer].addTo(map);
    map.createPane("fog").style.cssText += "z-index:250;pointer-events:none";
    fogLayer = new (L.GridLayer.extend({ createTile: fogTile }))({ pane: "fog", minZoom: 2, maxZoom: 9, bounds });
    markerLayerGroup = L.layerGroup().addTo(map);
    noteLayerGroup = L.layerGroup().addTo(map);

    map.on("click", (ev) => {
      const x = Math.max(-6000, Math.min(6000, ev.latlng.lng));
      const z = Math.max(-5000, Math.min(5000, ev.latlng.lat));
      const y = state.layer === "sky" ? 1200 : state.layer === "depths" ? -500 : 150;

      if (state.dropNoteMode) {
        state.pendingNoteCoords = { x, y, z, layer: state.layer };
        state.dropNoteMode = false;
        $("btn-drop-note").classList.remove("active");
        $("btn-drop-note").textContent = "+ Note Pin";
        openNoteModal(state.pendingNoteCoords);
        return;
      }

      if (state.testGps) {
        setPlayerPos({ x, y, z, layer: state.layer, active: true }, true);
        return;
      }
      selectAtPoint(ev.containerPoint, tapReach(ev.originalEvent));
    });
    map.on("mousemove", (ev) => {
      if (window.matchMedia("(hover: hover)").matches) {
        map.getContainer().style.cursor = itemsNear(ev.containerPoint, TAP_REACH_MOUSE).length ? "pointer" : "";
      }
    });
    map.on("zoomend", () => {
      if (markerGrowth() !== drawnGrowth) renderMapMarkers();
    });
  }

  // --- Spoiler-free map cover -------------------------------------------------
  // Like the game: a Skyview Tower uncovers its region on the Surface and in the
  // Sky, a Lightroot uncovers the Depths around it. regions.png stores the tower
  // number (x16) for every spot on the map.
  const MAP_W = 12000;
  const MAP_H = 10000;
  const LIGHTROOT_RADIUS = 560;
  const FOG_SCALE = 0.09; // fog canvas px per map unit
  const FOG_COLORS = {
    sky: [[150, 176, 200], [226, 236, 244]],
    surface: [[84, 82, 74], [164, 160, 146]],
    depths: [[5, 5, 9], [22, 19, 30]],
  };
  let fogLayer = null;
  let regions = null; // { w, h, at: Uint8Array }
  const fogCache = {}; // layer -> { key, canvas }
  const cloudCache = {};

  const regionsReady = new Promise((resolve) => {
    const img = new Image();
    img.onload = () => {
      const c = document.createElement("canvas");
      c.width = img.width;
      c.height = img.height;
      const ctx = c.getContext("2d");
      ctx.drawImage(img, 0, 0);
      const px = ctx.getImageData(0, 0, c.width, c.height).data;
      const at = new Uint8Array(c.width * c.height);
      for (let i = 0; i < at.length; i++) at[i] = Math.round(px[i * 4] / 16);
      regions = { w: c.width, h: c.height, at };
      resolve();
    };
    img.onerror = resolve;
    img.src = "/regions.png";
  });

  function regionAt(x, z) {
    if (!regions) return 0;
    const cx = Math.min(regions.w - 1, Math.max(0, Math.floor(((x + 6000) / MAP_W) * regions.w)));
    const cy = Math.min(regions.h - 1, Math.max(0, Math.floor(((z + 5000) / MAP_H) * regions.h)));
    return regions.at[cy * regions.w + cx];
  }

  const openTowers = () =>
    new Set(state.items.filter((i) => i.cat === "skyview_tower" && isDone(i)).map((i) => Number(i.internal.slice(-2))));
  const openLightroots = () => state.items.filter((i) => i.cat === "lightroot" && isDone(i));

  // Returns a test for "still covered on the player's map".
  function coveredTest(layer) {
    if (!state.spoilerFree) return () => false;
    if (layer === "depths") {
      const roots = openLightroots();
      return (x, z) => !roots.some((r) => Math.hypot(r.x - x, r.z - z) < LIGHTROOT_RADIUS);
    }
    const open = openTowers();
    return (x, z) => !open.has(regionAt(x, z));
  }

  function cloudTexture(layer, w, h) {
    if (cloudCache[layer]) return cloudCache[layer];
    const c = document.createElement("canvas");
    const sw = (c.width = Math.round(w / 3));
    const sh = (c.height = Math.round(h / 3));
    const rnd = (x, y) => {
      const s = Math.sin(x * 127.1 + y * 311.7) * 43758.5453;
      return s - Math.floor(s);
    };
    const smooth = (t) => t * t * (3 - 2 * t);
    const noise = (x, y) => {
      const ix = Math.floor(x), iy = Math.floor(y), fx = smooth(x - ix), fy = smooth(y - iy);
      const top = rnd(ix, iy) * (1 - fx) + rnd(ix + 1, iy) * fx;
      const bottom = rnd(ix, iy + 1) * (1 - fx) + rnd(ix + 1, iy + 1) * fx;
      return top * (1 - fy) + bottom * fy;
    };
    const ctx = c.getContext("2d");
    const out = ctx.createImageData(sw, sh);
    const [dark, light] = FOG_COLORS[layer];
    for (let y = 0; y < sh; y++) {
      for (let x = 0; x < sw; x++) {
        const u = x / 34, v = y / 24;
        const warp = noise(u * 0.7 + 9, v * 0.7) * 1.6;
        let n = noise(u + warp, v + warp) * 0.5 + noise(u * 2.1 + warp, v * 2.1) * 0.27;
        n += noise(u * 4.3, v * 4.3 + warp) * 0.15 + noise(u * 8.7, v * 8.7) * 0.08;
        const t = smooth(Math.min(1, Math.max(0, (n - 0.25) * 2)));
        const i = (y * sw + x) * 4;
        for (let k = 0; k < 3; k++) out.data[i + k] = dark[k] + (light[k] - dark[k]) * t;
        out.data[i + 3] = 255;
      }
    }
    ctx.putImageData(out, 0, 0);
    return (cloudCache[layer] = c);
  }

  function fogCanvas(layer) {
    const opened = layer === "depths" ? openLightroots().map((r) => r.id) : [...openTowers()].sort();
    const key = `${regions ? 1 : 0}|${opened.join()}`;
    if (fogCache[layer]?.key === key) return fogCache[layer].canvas;

    const w = MAP_W * FOG_SCALE, h = MAP_H * FOG_SCALE, pad = 40;
    const mask = document.createElement("canvas");
    let mctx;
    if (layer === "depths" || !regions) {
      mask.width = w;
      mask.height = h;
      mctx = mask.getContext("2d");
      mctx.fillRect(0, 0, w, h);
      mctx.globalCompositeOperation = "destination-out";
      for (const r of layer === "depths" ? openLightroots() : []) {
        const x = (r.x + 6000) * FOG_SCALE, y = (r.z + 5000) * FOG_SCALE, rad = LIGHTROOT_RADIUS * 1.15 * FOG_SCALE;
        const g = mctx.createRadialGradient(x, y, rad * 0.72, x, y, rad);
        g.addColorStop(0, "#000");
        g.addColorStop(1, "transparent");
        mctx.fillStyle = g;
        mctx.fillRect(x - rad, y - rad, rad * 2, rad * 2);
      }
    } else {
      const open = openTowers();
      mask.width = regions.w;
      mask.height = regions.h;
      mctx = mask.getContext("2d");
      const px = mctx.createImageData(regions.w, regions.h);
      for (let i = 0; i < regions.at.length; i++) px.data[i * 4 + 3] = open.has(regions.at[i]) ? 0 : 255;
      mctx.putImageData(px, 0, 0);
    }

    // Soften the edge on a padded copy, so the map border itself does not fade.
    const soft = document.createElement("canvas");
    soft.width = w + pad * 2;
    soft.height = h + pad * 2;
    const sctx = soft.getContext("2d");
    sctx.filter = "blur(5px)";
    sctx.drawImage(mask, 0, 0, soft.width, soft.height);
    sctx.clearRect(pad, pad, w, h);
    sctx.drawImage(mask, pad, pad, w, h);

    const canvas = document.createElement("canvas");
    canvas.width = w;
    canvas.height = h;
    const ctx = canvas.getContext("2d");
    ctx.drawImage(soft, -pad, -pad);
    ctx.globalCompositeOperation = "source-in";
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(cloudTexture(layer, w, h), 0, 0, w, h);
    fogCache[layer] = { key, canvas };
    return canvas;
  }

  function fogTile(coords) {
    const tile = document.createElement("canvas");
    tile.width = tile.height = 256;
    const span = (16384 / 2 ** coords.z) * FOG_SCALE;
    const ctx = tile.getContext("2d");
    ctx.imageSmoothingQuality = "high";
    ctx.drawImage(fogCanvas(state.layer), coords.x * span, coords.y * span, span, span, 0, 0, 256, 256);
    return tile;
  }

  let fogShown = "";
  let notesFog = "off";
  function updateFog() {
    if (!map || !fogLayer) return;
    // The small maps in the notes list only change when the cover itself does.
    const cover = state.spoilerFree
      ? `${regions ? 1 : 0}|${[...openTowers()].sort()}|${openLightroots().map((r) => r.id)}`
      : "off";
    if (cover !== notesFog) {
      notesFog = cover;
      renderNotesList();
    }
    let key = "off";
    if (state.spoilerFree) {
      fogCanvas(state.layer);
      key = `${state.layer}|${fogCache[state.layer].key}`;
    }
    if (key === fogShown) return;
    fogShown = key;
    if (key === "off") map.removeLayer(fogLayer);
    else if (map.hasLayer(fogLayer)) fogLayer.redraw();
    else fogLayer.addTo(map);
  }
  regionsReady.then(() => {
    if (map && state.items.length) renderMapMarkers();
  });

  // Small picture of the map around a note, drawn from the same tiles and cover.
  const thumbWatcher = "IntersectionObserver" in window
    ? new IntersectionObserver((seen) => {
        for (const e of seen) {
          if (!e.isIntersecting) continue;
          thumbWatcher.unobserve(e.target);
          drawNoteThumb(e.target);
        }
      }, { rootMargin: "200px" })
    : null;

  function noteThumb(note) {
    const c = document.createElement("canvas");
    c.className = "note-thumb";
    c.width = 640;
    c.height = 300;
    c.note = note;
    if (thumbWatcher) thumbWatcher.observe(c);
    else drawNoteThumb(c);
    return c;
  }

  async function drawNoteThumb(c) {
    const n = c.note;
    const ctx = c.getContext("2d");
    const z = 6; // 1 px per map unit
    const left = n.x + 6000 - c.width / 2, top = n.z + 5000 - c.height / 2;
    ctx.fillStyle = "#0e161d";
    ctx.fillRect(0, 0, c.width, c.height);
    const jobs = [];
    for (let ty = Math.floor(top / 256); ty * 256 < top + c.height; ty++) {
      for (let tx = Math.floor(left / 256); tx * 256 < left + c.width; tx++) {
        if (tx < 0 || ty < 0 || tx * 256 >= MAP_W || ty * 256 >= MAP_H) continue;
        jobs.push(new Promise((done) => {
          const img = new Image();
          img.onload = () => { ctx.drawImage(img, tx * 256 - left, ty * 256 - top, 256, 256); done(); };
          img.onerror = done;
          img.src = `${TILE_BASE}/${LAYER_PATH[n.layer]}/maptex/${z}/${tx}/${ty}.webp`;
        }));
      }
    }
    await Promise.all([regionsReady, ...jobs]);
    if (state.spoilerFree) {
      const s = FOG_SCALE;
      ctx.drawImage(fogCanvas(n.layer), left * s, top * s, c.width * s, c.height * s, 0, 0, c.width, c.height);
    }
    ctx.translate(c.width / 2, c.height / 2);
    const stamp = stampIconOf(n);
    if (stamp) {
      ctx.shadowColor = "rgba(0,0,0,0.8)";
      ctx.shadowBlur = 14;
      ctx.fillStyle = "#0b1116";
      ctx.beginPath();
      ctx.arc(0, 0, 30, 0, Math.PI * 2);
      ctx.fill();
      ctx.shadowBlur = 0;
      ctx.lineWidth = 4;
      ctx.strokeStyle = ctx.fillStyle = "#f2d58b";
      ctx.stroke();
      ctx.scale(1.6, 1.6);
      ctx.translate(-12, -12);
      ctx.fill(new Path2D(STAMPS[stamp][1]), "evenodd");
      return;
    }
    ctx.rotate(Math.PI / 4);
    ctx.shadowColor = "rgba(0,0,0,0.8)";
    ctx.shadowBlur = 14;
    ctx.fillStyle = "#f2d58b";
    ctx.fillRect(-15, -15, 30, 30);
    ctx.shadowBlur = 0;
    ctx.lineWidth = 5;
    ctx.strokeStyle = "#0b1116";
    ctx.strokeRect(-15, -15, 30, 30);
  }

  // --- Voice recordings on notes ---------------------------------------------
  const VOICE_MAX_MS = 120000;
  const MIC_ICON = '<svg viewBox="0 0 24 24"><rect x="9" y="3" width="6" height="11" rx="3"/><path d="M5.5 11.5a6.5 6.5 0 0 0 13 0M12 18v3"/></svg>';
  const PLAY_ICON = '<svg viewBox="0 0 24 24"><path class="solid" d="M8 5.5v13l10.5-6.5z"/></svg>';
  const STOP_ICON = '<svg viewBox="0 0 24 24"><rect class="solid" x="7" y="7" width="10" height="10" rx="1.5"/></svg>';
  const clock = (ms) => `${Math.floor(ms / 60000)}:${String(Math.floor(ms / 1000) % 60).padStart(2, "0")}`;
  const voice = { rec: null, stream: null, chunks: [], blob: null, ms: 0, started: 0, timer: null, stopped: null, session: 0 };
  let playing = null; // { audio, url, button, label }

  function stopVoicePlayback() {
    if (!playing) return;
    playing.audio.pause();
    URL.revokeObjectURL(playing.url);
    playing.button.innerHTML = playing.label;
    playing = null;
  }

  async function toggleVoicePlayback(button, getBlob) {
    const same = playing && playing.button === button;
    stopVoicePlayback();
    if (same) return;
    const label = button.innerHTML;
    try {
      const url = URL.createObjectURL(await getBlob());
      const audio = new Audio(url);
      playing = { audio, url, button, label };
      button.innerHTML = `${STOP_ICON}<span>Stop</span>`;
      audio.onended = stopVoicePlayback;
      await audio.play();
    } catch (err) {
      stopVoicePlayback();
      alert("Could not play this recording.");
    }
  }

  function voicePlayButton(note) {
    const b = document.createElement("button");
    b.className = "btn-secondary voice-btn";
    b.innerHTML = `${PLAY_ICON}<span>${clock(note.audio_ms || 0)}</span>`;
    b.title = "Play voice recording";
    b.addEventListener("click", () => toggleVoicePlayback(b, async () => {
      const r = await fetch(`/api/notes/${encodeURIComponent(note.id)}/audio`);
      if (!r.ok) throw new Error("missing");
      return r.blob();
    }));
    return b;
  }

  function renderVoiceRecorder() {
    const recording = voice.rec && voice.rec.state === "recording";
    const b = $("btn-voice-note");
    b.classList.toggle("recording", !!recording);
    b.innerHTML = recording
      ? `${STOP_ICON}<span>Stop ${clock(Date.now() - voice.started)}</span>`
      : `${MIC_ICON}<span>${voice.blob ? "Record again" : "Record voice"}</span>`;
    $("btn-voice-preview").classList.toggle("hidden", !voice.blob || !!recording);
    $("btn-voice-discard").classList.toggle("hidden", !voice.blob || !!recording);
    if (!playing) $("btn-voice-preview").innerHTML = `${PLAY_ICON}<span>${clock(voice.ms)}</span>`;
  }

  async function startVoiceRecording() {
    if (!navigator.mediaDevices?.getUserMedia || !window.MediaRecorder) {
      alert("Voice recording works in the Android app, or in a browser on the computer running Link Notes.");
      return;
    }
    stopVoicePlayback();
    const session = voice.session;
    let stream;
    try {
      stream = await navigator.mediaDevices.getUserMedia({ audio: true });
    } catch (err) {
      alert("Link Notes needs microphone access to record. You can allow it in your phone's app settings.");
      return;
    }
    if (session !== voice.session || voice.rec) { // closed, or tapped twice, while asking
      stream.getTracks().forEach((t) => t.stop());
      return;
    }
    const type = ["audio/webm;codecs=opus", "audio/ogg;codecs=opus", "audio/mp4"].find((t) => MediaRecorder.isTypeSupported(t));
    const rec = new MediaRecorder(stream, { ...(type ? { mimeType: type } : {}), audioBitsPerSecond: 32000 });
    Object.assign(voice, { rec, stream, chunks: [], blob: null, ms: 0, started: Date.now() });
    rec.ondataavailable = (ev) => { if (ev.data.size) voice.chunks.push(ev.data); };
    voice.stopped = new Promise((resolve) => {
      rec.onstop = () => {
        clearInterval(voice.timer);
        stream.getTracks().forEach((t) => t.stop());
        if (voice.rec === rec) {
          voice.ms = Date.now() - voice.started;
          voice.blob = voice.chunks.length ? new Blob(voice.chunks, { type: rec.mimeType }) : null;
          voice.rec = null;
          renderVoiceRecorder();
        }
        resolve();
      };
    });
    rec.start();
    voice.timer = setInterval(() => {
      if (Date.now() - voice.started >= VOICE_MAX_MS) stopVoiceRecording();
      else renderVoiceRecorder();
    }, 250);
    renderVoiceRecorder();
  }

  async function stopVoiceRecording() {
    if (!voice.rec) return;
    if (voice.rec.state !== "inactive") voice.rec.stop();
    await voice.stopped;
  }

  function discardVoice() {
    voice.session++;
    const rec = voice.rec;
    voice.rec = null;
    if (rec && rec.state !== "inactive") rec.stop();
    stopVoicePlayback();
    Object.assign(voice, { chunks: [], blob: null, ms: 0 });
    renderVoiceRecorder();
  }

  function closeNoteModal() {
    discardVoice();
    $("note-modal").classList.add("hidden");
  }

  const blobToBase64 = (blob) => new Promise((resolve, reject) => {
    const r = new FileReader();
    r.onload = () => resolve(String(r.result).split(",")[1] || "");
    r.onerror = reject;
    r.readAsDataURL(blob);
  });

  const escapeHtml = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);

  // How far (screen px) from a marker's centre a tap may land and still select it.
  const TAP_REACH_TOUCH = 30;
  const TAP_REACH_MOUSE = 12;
  const STACK_PX = 10; // markers this close together count as one pile
  let drawnItems = [];
  let drawnGrowth = 0;

  function tapReach(ev) {
    const touch = ev?.pointerType ? ev.pointerType !== "mouse" : window.matchMedia("(pointer: coarse)").matches;
    return touch ? TAP_REACH_TOUCH : TAP_REACH_MOUSE;
  }

  // Dots stay small on the overview and grow once there is room for them.
  function markerGrowth() {
    const zoom = map.getZoom();
    return zoom >= 6 ? 4 : zoom >= 5 ? 2 : zoom >= 4 ? 1 : 0;
  }

  // Category icons replace the dots once zoomed in. 0 = still dots.
  function markerIconSize() {
    const zoom = map.getZoom();
    return zoom >= 6 ? 34 : zoom >= 5 ? 28 : zoom >= 4 ? 22 : 0;
  }

  // Each icon is drawn once to a small canvas; stamping that for every marker
  // is far cheaper than drawing the SVG thousands of times per pan.
  const ICON_SPRITE_PX = 128;
  const iconSprites = {};
  function iconSprite(file) {
    if (!(file in iconSprites)) {
      iconSprites[file] = null;
      const img = new Image();
      img.onload = () => {
        const c = document.createElement("canvas");
        c.width = c.height = ICON_SPRITE_PX;
        const ctx = c.getContext("2d");
        ctx.imageSmoothingQuality = "high";
        ctx.drawImage(img, 0, 0, ICON_SPRITE_PX, ICON_SPRITE_PX);
        iconSprites[file] = c;
        clearTimeout(iconSprites.redraw);
        iconSprites.redraw = setTimeout(renderMapMarkers, 30);
      };
      img.src = `/icons/${file}`;
    }
    return iconSprites[file];
  }

  let IconMarker = null; // made on first use: Leaflet may be missing offline
  function makeIconMarker(latlng, options) {
    IconMarker ||= L.CircleMarker.extend({
      _updatePath() {
        const r = this._renderer;
        if (!r._drawing || this._empty()) return;
        const { sprite, size, dim, ring } = this.options;
        const { x, y } = this._point;
        const ctx = r._ctx;
        ctx.save();
        ctx.globalAlpha = dim ? 0.38 : 1;
        ctx.imageSmoothingQuality = "high";
        ctx.drawImage(sprite, x - size / 2, y - size / 2, size, size);
        if (ring) {
          ctx.beginPath();
          ctx.arc(x, y, size / 2 + 1.5, 0, Math.PI * 2);
          ctx.lineWidth = 3;
          ctx.strokeStyle = ring;
          ctx.stroke();
        }
        ctx.restore();
      },
    });
    return new IconMarker(latlng, options);
  }

  function itemsNear(point, reach) {
    return drawnItems
      .map((item) => ({ item, at: map.latLngToContainerPoint([item.z, item.x]) }))
      .map((c) => ({ ...c, d: c.at.distanceTo(point) }))
      .filter((c) => c.d <= reach)
      .sort((a, b) => a.d - b.d);
  }

  // Pick the marker closest to the tap; tapping a pile again steps through it.
  function selectAtPoint(point, reach) {
    const near = itemsNear(point, reach);
    if (!near.length) return;
    const pile = near.filter((c) => c.at.distanceTo(near[0].at) <= STACK_PX).map((c) => c.item);
    pile.sort((a, b) => a.id.localeCompare(b.id));
    const current = state.selectedItem ? pile.findIndex((it) => it.id === state.selectedItem.id) : -1;
    const next = current >= 0 ? (current + 1) % pile.length : pile.indexOf(near[0].item);
    openItemDetail(pile[next]);
    if (pile.length > 1) $("detail-cat").textContent += ` • ${next + 1} of ${pile.length}, tap for next`;
  }

  function setLayer(layer) {
    if (!LAYER_PATH[layer]) return;
    state.layer = layer;
    localStorage.setItem("zeldaNotesLayer", layer);
    document.querySelectorAll(".layer-btn").forEach((b) => {
      b.classList.toggle("active", b.dataset.layer === layer);
    });
    if (map) {
      for (const [k, tl] of Object.entries(tileLayers)) {
        if (k === layer && !map.hasLayer(tl)) tl.addTo(map);
        if (k !== layer && map.hasLayer(tl)) map.removeLayer(tl);
      }
    }
    renderMapMarkers();
    renderNoteMarkers();
    renderPlayerAndNav();
  }

  function itemDisplayName(item) {
    if (!state.spoilerFree || isDone(item)) return item.name;
    const dist = state.player.active ? distance2D(state.player, item) : Infinity;
    if (dist < 140) return item.name;
    return `Unexplored ${(CAT_META[item.cat] || { label: "Target" }).label}`;
  }

  function renderMapMarkers() {
    if (!map || !markerLayerGroup) return;
    markerLayerGroup.clearLayers();
    drawnItems = [];
    drawnGrowth = markerGrowth();
    const iconSize = markerIconSize();
    const q = state.search.trim().toLowerCase();
    updateFog();
    const covered = coveredTest(state.layer);

    for (const item of state.items) {
      if (item.layer !== state.layer) continue;
      if (!state.activeCats.has(item.cat)) continue;
      const done = isDone(item);
      if (state.hideDone && done) continue;
      if (!done && covered(item.x, item.z)) continue;
      if (q && !item.name.toLowerCase().includes(q) && !(item.region || "").toLowerCase().includes(q)) {
        continue;
      }

      const catMeta = CAT_META[item.cat] || { color: "#d9b468", radius: 5 };
      const meta = item.color ? { ...catMeta, color: item.color } : catMeta;
      const isSelected = state.selectedItem && state.selectedItem.id === item.id;
      const masked = state.spoilerFree && !done;
      // Spoiler-free markers stay grey dots so the icon gives nothing away.
      const sprite = iconSize && !masked && catMeta.icon ? iconSprite(catMeta.icon) : null;
      if (sprite) {
        const size = iconSize + (isSelected ? 8 : 0);
        drawnItems.push(item);
        markerLayerGroup.addLayer(makeIconMarker([item.z, item.x], {
          renderer: canvasRenderer,
          interactive: false,
          radius: size / 2 + 3,
          sprite,
          size,
          dim: (done || isLater(item)) && !isSelected,
          ring: isSelected ? "#ffffff" : null,
        }));
        continue;
      }
      const m = L.circleMarker([item.z, item.x], {
        renderer: canvasRenderer,
        interactive: false, // taps are matched to the nearest marker in selectAtPoint
        radius: drawnGrowth + (isSelected ? meta.radius + 3 : masked ? 4 : meta.radius),
        color: isSelected ? "#ffffff" : done ? "#3b4c58" : masked ? "#8ea1b0" : meta.color,
        weight: isSelected ? 2.5 : 1.3,
        fillColor: done ? "#26333d" : masked ? "#354654" : meta.color,
        fillOpacity: done ? 0.32 : isLater(item) ? 0.2 : masked ? 0.55 : 0.85,
      });
      drawnItems.push(item);
      markerLayerGroup.addLayer(m);
    }
  }

  function renderNoteMarkers() {
    if (!map || !noteLayerGroup) return;
    noteLayerGroup.clearLayers();
    const q = state.search.trim().toLowerCase();
    // Switched off in the filters, the quest you opened or follow still shows.
    const wanted = (q) => state.showQuests || q.id === state.selectedNote?.quest || q.id === state.goal?.id;
    const opened = readyQuests().filter((q) => q.id === state.selectedNote?.quest || q.id === state.goal?.id);
    const quests = [...startedQuests().filter(wanted), ...opened].flatMap(questPlaces);
    for (const n of [...allNotes(), ...quests]) {
      if (n.layer !== state.layer) continue;
      if (q && !n.title.toLowerCase().includes(q) && !n.body.toLowerCase().includes(q)) continue;
      const icon = L.divIcon({
        className: "note-pin",
        html: n.quest
          ? `<div class="stamp-pin quest"><svg viewBox="0 0 24 24"><path d="${QUEST_PIN}"/></svg></div>`
          : stampIconOf(n)
          ? `<div class="stamp-pin"><svg viewBox="0 0 24 24"><path fill-rule="evenodd" d="${STAMPS[stampIconOf(n)][1]}"/></svg></div>`
          : `<div style="width:14px;height:14px;margin:13px;transform:rotate(45deg);background:#f2d58b;border:2px solid #0b1116;box-shadow:0 0 8px rgba(242,213,139,0.7)"></div>`,
        iconSize: [40, 40], // the pin itself is 14px; the rest is touch area
        iconAnchor: [20, 20],
      });
      const m = L.marker([n.z, n.x], { icon });
      m.on("click", (ev) => {
        if (state.testGps || state.dropNoteMode) return;
        L.DomEvent.stopPropagation(ev);
        openNoteDetail(n);
      });
      noteLayerGroup.addLayer(m);
    }
  }

  // Navigation target for the closest entrance of the cave a chest is in, or null.
  function wayIn(item) {
    if (!item.way?.in.length || (state.spoilerFree && itemDisplayName(item) !== item.name)) return null;
    const doors = item.way.in.map(([x, y, z]) => ({ title: `Way in: ${item.way.name}`, x, y, z, layer: item.layer }));
    const from = state.player.active ? state.player : item;
    return doors.sort((a, b) => distance2D(from, a) - distance2D(from, b))[0];
  }

  // Story requirement and the rest of the outfit, for mod chests.
  function modChestText(item) {
    if (!item.mod) return "";
    const parts = [];
    if (isLater(item)) parts.push("This chest isn't there yet.");
    if (item.note) parts.push(`${item.note}.`);
    if (item.way && !(state.spoilerFree && itemDisplayName(item) !== item.name)) {
      const under = item.way.in.length && item.way.in[0][1] - item.y > 25 ? `, about ${Math.round(item.way.in[0][1] - item.y)} m below its entrance` : "";
      parts.push(`Inside ${/Temple$/.test(item.way.name) ? "the " : ""}${item.way.name}${under}.`);
    }
    const masked = state.spoilerFree && itemDisplayName(item) !== item.name;
    if (item.set && !masked) {
      const rest = state.items.filter((o) => o.mod === item.mod && o.set === item.set && o.id !== item.id);
      if (rest.length) {
        parts.push(`Same outfit: ${rest.map((o) => `${isDone(o) ? "✓ " : ""}${itemDisplayName(o)} (${o.layer})`).join(", ")}`);
      }
    }
    return parts.join(" ");
  }

  function openItemDetail(item) {
    $("detail-voice").replaceChildren();
    state.selectedItem = item;
    state.selectedNote = null;
    const meta = CAT_META[item.cat] || { label: item.cat };
    $("detail-cat").textContent = meta.label;
    $("detail-name").textContent = itemDisplayName(item);
    $("detail-coords").textContent =
      `${item.layer.toUpperCase()} • X: ${item.x.toFixed(0)}, Y: ${item.y.toFixed(0)}, Z: ${item.z.toFixed(0)}` +
      (item.region ? ` • ${item.region}` : "");
    const isVm = item.cat === "voice_memory";
    const extra = isVm ? `${item.speaker} #${String(item.num).padStart(3, "0")} — ${item.place}` : modChestText(item);
    $("detail-body").textContent = extra;
    $("detail-body").classList.toggle("hidden", !extra);
    if (isVm) {
      const vm = state.voiceById.get(item.id);
      if (vm && resolveVoiceUrl(vm)) {
        const pb = smallButton("▶ Play Memory", () => playVoiceMemory(vm, false));
        $("detail-voice").replaceChildren(pb);
      }
    }
    $("btn-detail-toggle").classList.remove("hidden");
    $("btn-detail-delete").classList.add("hidden");
    $("btn-detail-note").classList.add("hidden");
    $("btn-detail-navigate").textContent = "Navigate Here";
    $("btn-detail-way").classList.toggle("hidden", !wayIn(item));
    $("btn-detail-toggle").textContent = isVm ? (isDone(item) ? "Mark Unheard" : "Mark Heard") : (isDone(item) ? "Mark Incomplete" : "Mark Complete");
    $("detail-sheet").classList.remove("hidden");
    renderMapMarkers();
  }

  function openNoteDetail(note) {
    state.selectedNote = note;
    state.selectedItem = null;
    $("detail-cat").textContent = note.bare || note.quest ? note.tag : `Map Note • ${note.tag || "Reminder"}`;
    $("detail-name").textContent = note.title;
    $("detail-coords").textContent = `${note.layer.toUpperCase()} • X: ${note.x.toFixed(0)}, Z: ${note.z.toFixed(0)}`;
    if (note.body) {
      $("detail-body").textContent = note.body;
      $("detail-body").classList.remove("hidden");
    } else {
      $("detail-body").classList.add("hidden");
    }
    $("btn-detail-navigate").textContent = !note.quest ? "Navigate Here" : followsSpot(note) ? "Stop Following" : "Follow Quest";
    $("detail-voice").replaceChildren(...(note.audio ? [voicePlayButton(note)] : []));
    $("btn-detail-toggle").classList.add("hidden");
    $("btn-detail-delete").classList.toggle("hidden", Boolean(note.bare || note.quest)); // stamps are removed in the game
    $("btn-detail-note").classList.toggle("hidden", !note.bare);
    $("btn-detail-way").classList.add("hidden");
    $("detail-sheet").classList.remove("hidden");
  }

  function closeDetail() {
    stopVoicePlayback();
    state.selectedItem = null;
    state.selectedNote = null;
    $("detail-sheet").classList.add("hidden");
    renderMapMarkers();
  }

  function openNoteModal(coords) {
    $("note-modal-coords").textContent = `${coords.layer.toUpperCase()} • X: ${coords.x.toFixed(0)}, Z: ${coords.z.toFixed(0)}`;
    $("note-title").value = "";
    $("note-body").value = "";
    discardVoice();
    $("note-modal").classList.remove("hidden");
    $("note-title").focus();
  }

  function addStampDetails(note) {
    state.pendingNoteCoords = { x: note.x, z: note.z, layer: note.layer, stamp: note.stamp };
    openNoteModal(state.pendingNoteCoords);
  }

  // Going somewhere else ends following: there is one arrow.
  function startNavigation(target, following = false) {
    if (!following) stopFollowing();
    state.navTarget = target;
    state.navArrived = false;
    state.lastNavBucket = null;
    state.lastNavLayerWarn = null;
    if (target.layer && target.layer !== state.layer) {
      setLayer(target.layer);
    }
    if (state.followLink && target.layer && state.player.layer && target.layer !== state.player.layer) {
      state.followLink = false;
      const btnFollow = $("btn-follow");
      if (btnFollow) {
        btnFollow.classList.remove("active");
        btnFollow.textContent = "Follow: Off";
      }
    }
    if (map) {
      setTimeout(() => {
        map.invalidateSize();
        map.setView([target.z, target.x], Math.max(map.getZoom(), 5), { animate: true });
      }, 80);
    }
    const label = target.cat ? itemDisplayName(target) : target.title;
    const dist = Math.round(distance2D(state.player, target));
    const dir = spokenDir(bearingDeg(state.player, target));
    const elev = elevationPhrase(state.player, target);
    speakGuidance(`Navigating to ${label}, ${dist} meters ${dir}${elev ? `, ${elev}` : ""}`, true);
    renderPlayerAndNav();
  }

  let playerDrawn = "";
  function renderPlayerAndNav() {
    const at = state.player, to = state.navTarget;
    const key = at.active || state.testGps ? [at.x, at.z, at.heading, to?.x, to?.z].join() : "";
    if (map && key !== playerDrawn) {
      playerDrawn = key;
      if (playerMarker) {
        map.removeLayer(playerMarker);
        playerMarker = null;
      }
      if (routeLine) {
        map.removeLayer(routeLine);
        routeLine = null;
      }
      if (state.player.active || state.testGps) {
        const deg = state.player.heading || 0;
        const icon = L.divIcon({
          className: "link-pin",
          html: `
            <div style="position:relative;width:36px;height:36px;display:grid;place-items:center;transform:rotate(${deg}deg)">
              <div style="position:absolute;top:0;width:0;height:0;border-left:10px solid transparent;border-right:10px solid transparent;border-bottom:18px solid rgba(76,227,198,0.38)"></div>
              <div style="width:14px;height:14px;border-radius:50%;background:#4ce3c6;border:2.5px solid #fff;box-shadow:0 0 12px #4ce3c6"></div>
            </div>
          `,
          iconSize: [36, 36],
          iconAnchor: [18, 18],
        });
        playerMarker = L.marker([state.player.z, state.player.x], { icon, interactive: false }).addTo(map);
      }
      if (state.navTarget && (state.player.active || state.testGps)) {
        routeLine = L.polyline(
          [[state.player.z, state.player.x], [state.navTarget.z, state.navTarget.x]],
          { color: "#4ce3c6", weight: 2.5, dashArray: "6 6", opacity: 0.9 }
        ).addTo(map);
      }
    }

    if (state.navTarget) {
      const t = state.navTarget;
      const dist = Math.round(distance2D(state.player, t));
      const deg = bearingDeg(state.player, t);
      let elevTag = "";
      if (typeof t.y === "number" && typeof state.player.y === "number") {
        const dy = Math.round(t.y - state.player.y);
        if (Math.abs(dy) >= 15) elevTag = dy > 0 ? ` • ▲+${dy}m` : ` • ▼${dy}m`;
      }
      $("nav-hud").classList.remove("hidden");
      $("nav-hud-name").textContent = spotName(t);
      const known = hasPosition();
      $("nav-hud-meta").textContent = known ? `${dist} m ${cardinalDir(deg)}${elevTag} • ${t.layer.toUpperCase()}`
        : `Waiting for Link's position • ${t.layer.toUpperCase()}`;
      $("nav-hud-arrow").style.transform = `rotate(${deg.toFixed(0)}deg)`;
      $("nav-hud-arrow").style.visibility = known ? "" : "hidden";
    } else {
      $("nav-hud").classList.add("hidden");
    }

    const isLive = (state.player.packet_count || 0) > 0 && (Date.now() / 1000 - (state.player.epoch || 0)) < 15;
    const pill = $("live-pill");
    $("live-pill-text").textContent = isLive ? "Live" : "Standby";
    pill.classList.toggle("online", isLive);
    const homeHint = $("home-bridge-hint");
    if (homeHint) homeHint.textContent = isLive ? "Switch 2 Connected" : "Local Bridge Ready";

    $("live-coords-box").textContent =
      `${state.player.layer.toUpperCase()} • X:${state.player.x.toFixed(1)} Y:${state.player.y.toFixed(1)} Z:${state.player.z.toFixed(1)} • Hdg:${(state.player.heading || 0).toFixed(0)}° • UDP:${state.player.packet_count || 0}`;
  }

  function setPlayerPos(pos, pushToServer) {
    const prevLayer = state.player.layer;
    state.player = { ...state.player, ...pos, active: true };
    if (state.goal) updateGoal();
    checkVoiceProximity();
    if (state.followLink && map) {
      if (state.player.layer !== prevLayer && state.player.layer !== state.layer) {
        setLayer(state.player.layer);
      }
      map.panTo([state.player.z, state.player.x], { animate: true });
    }
    renderPlayerAndNav();
    if (state.navTarget && state.voiceOn) {
      const t = state.navTarget;
      const label = t.cat ? itemDisplayName(t) : t.title;
      const dist = Math.round(distance2D(state.player, t));
      const dir = spokenDir(bearingDeg(state.player, t));
      if (t.layer && state.player.layer && t.layer !== state.player.layer) {
        if (state.lastNavLayerWarn !== `${state.player.layer}->${t.layer}`) {
          state.lastNavLayerWarn = `${state.player.layer}->${t.layer}`;
          speakGuidance(`${label} is in the ${t.layer}`);
        }
      } else {
        state.lastNavLayerWarn = null;
        if (dist < 25) {
          if (!state.navArrived) {
            state.navArrived = true;
            const elev = elevationPhrase(state.player, t);
            speakGuidance(elev ? `At ${label}, ${elev}` : `Arrived near ${label}`, true);
          }
        } else {
          state.navArrived = false;
          const bucket = dist <= 50 ? 50 : Math.ceil(dist / 100) * 100;
          if (state.lastNavBucket !== null && bucket < state.lastNavBucket) {
            const elev = elevationPhrase(state.player, t);
            speakGuidance(`${dist} meters ${dir}${elev ? `, ${elev}` : ""}`);
          }
          state.lastNavBucket = bucket;
        }
      }
    }
    if (pushToServer) {
      fetch("/api/live", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ ...state.player, source: "test_gps" }),
      }).catch(() => {});
    }
  }

  function findNearestUncollected() {
    let best = null;
    let bestDist = Infinity;
    const covered = coveredTest(state.layer);
    for (const item of state.items) {
      if (item.layer !== state.layer) continue;
      if (!state.activeCats.has(item.cat)) continue;
      if (isDone(item) || isLater(item) || covered(item.x, item.z)) continue;
      const d = distance2D(state.player, item);
      if (d < bestDist) {
        bestDist = d;
        best = item;
      }
    }
    if (!best) {
      alert(state.spoilerFree
        ? "Nothing left in the parts of this layer you have uncovered. Activate more Skyview Towers or Lightroots, or turn off Spoiler-Free."
        : "No uncollected items match your current filters on this layer!");
      return;
    }
    openItemDetail(best);
    startNavigation(best);
  }

  function setFilterPreset(catSet) {
    state.activeCats = new Set(catSet);
    localStorage.setItem("zeldaNotesCats", JSON.stringify([...state.activeCats]));
    buildFilterDrawer();
    renderMapMarkers();
  }

  function buildFilterDrawer() {
    const grid = $("filter-grid");
    grid.innerHTML = "";
    const counts = {};
    for (const item of state.items) counts[item.cat] = (counts[item.cat] || 0) + 1;
    for (const cat of visibleCats()) {
      const meta = CAT_META[cat];
      const chip = document.createElement("button");
      chip.className = "filter-chip" + (state.activeCats.has(cat) ? " on" : "");
      chip.innerHTML = `
        <img src="/icons/${meta.icon}" alt="" />
        <span>${meta.label}</span>
        <span class="filter-count">${counts[cat] || 0}</span>
      `;
      chip.addEventListener("click", () => {
        if (state.activeCats.has(cat)) state.activeCats.delete(cat);
        else state.activeCats.add(cat);
        localStorage.setItem("zeldaNotesCats", JSON.stringify([...state.activeCats]));
        buildFilterDrawer();
        updateFilterBadge();
        renderMapMarkers();
      });
      grid.appendChild(chip);
    }
    const quests = document.createElement("button");
    quests.className = "filter-chip" + (state.showQuests ? " on" : "");
    quests.innerHTML = `
      <img src="/icons/quest.svg" alt="" />
      <span>Quests Under Way</span>
      <span class="filter-count">${startedQuests().filter((q) => q.at.length).length}</span>
    `;
    quests.addEventListener("click", () => {
      state.showQuests = !state.showQuests;
      localStorage.setItem("zeldaNotesQuests", state.showQuests ? "1" : "0");
      buildFilterDrawer();
      renderNoteMarkers();
    });
    grid.prepend(quests);
    buildModChips();
    updateFilterBadge();
  }

  function buildModChips() {
    const wrap = $("mod-chips");
    $("mod-section").classList.toggle("hidden", !state.mods.length);
    wrap.innerHTML = "";
    for (const mod of state.mods) {
      const mode = state.modModes[mod.id] || "auto";
      const label = mode === "on" ? "On" : mode === "off" ? "Off" : `Auto: ${modDetected(mod.id) ? "found" : "not found"}`;
      const chip = document.createElement("button");
      chip.className = "filter-chip mod-chip" + (modEnabled(mod.id) ? " on" : "");
      chip.title = "Tap to switch between Auto, On and Off";
      chip.innerHTML = `
        <span class="filter-dot" style="background:${mod.color}"></span>
        <span>${mod.name}</span>
        <span class="filter-count">${label}</span>
      `;
      chip.addEventListener("click", () => {
        state.modModes[mod.id] = MOD_MODES[(MOD_MODES.indexOf(mode) + 1) % MOD_MODES.length];
        localStorage.setItem("zeldaNotesModModes", JSON.stringify(state.modModes));
        rebuildItems();
        renderPlayData();
        renderMapMarkers();
        renderChecklist();
      });
      wrap.appendChild(chip);
    }
  }

  function updateFilterBadge() {
    const cats = visibleCats();
    const total = cats.length;
    const n = cats.filter((c) => state.activeCats.has(c)).length;
    $("active-filter-badge").textContent = n === total ? "All" : `${n}/${total}`;
  }

  function formatClock(sec) {
    if (!Number.isFinite(sec) || sec < 0) return "0:00";
    const s = Math.floor(sec);
    return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
  }

  function formatVoicePattern(pattern, v) {
    const sp = v.speaker === "Zelda" ? "zelda" : v.speaker === "Master Kohga" ? "kohga" : "rauru";
    const num = String(v.num);
    const num3 = num.padStart(3, "0");
    const idx1 = String(v.index + 1);
    const idx1_3 = idx1.padStart(3, "0");
    return (pattern || "{id}.mp3")
      .replace(/\{id\}/g, v.id)
      .replace(/\{speaker\}/g, sp)
      .replace(/\{num3\}/g, num3)
      .replace(/\{num\}/g, num)
      .replace(/\{index1_3\}/g, idx1_3)
      .replace(/\{index1\}/g, idx1);
  }

  function resolveVoiceUrl(vm) {
    if (!vm) return null;
    if ((state.voiceLocal && state.voiceLocal[vm.id]) || (state.voiceRemoteSet && state.voiceRemoteSet.has(vm.id))) {
      return `/api/voices/audio/${encodeURIComponent(vm.id)}`;
    }
    const base = (state.voiceConfig?.base_url || "").trim();
    if (!base) return null;
    const low = base.split("?", 1)[0].toLowerCase();
    if (low.endsWith(".zip") || low.endsWith(".json")) return null;
    const rel = formatVoicePattern(state.voiceConfig.pattern || "{id}.mp3", vm);
    return base.replace(/\/+$/, "") + "/" + rel.replace(/^\/+/, "");
  }

  function stopTtsNow() {
    if (window.AndroidBridge && typeof window.AndroidBridge.stopSpeaking === "function") {
      try { window.AndroidBridge.stopSpeaking(); } catch (_) {}
    }
    if ("speechSynthesis" in window) {
      try { window.speechSynthesis.cancel(); } catch (_) {}
    }
  }

  let vmCaptionWords = [];
  let vmCaptionTimer = null;
  let vmCaptionUserScrollUntil = 0;

  let vmTtsMode = false;
  let vmTtsPlaying = false;
  let vmTtsText = "";
  let vmTtsOffset = 0;
  let vmTtsCurrentChar = 0;
  let vmTtsUttSeq = 0;
  let vmTtsBoundarySeen = false;
  let vmTtsFallbackTimer = null;

  const VM_TTS_PROFILES = {
    zelda: { pitch: 1.14, rate: 0.96 },
    rauru: { pitch: 0.82, rate: 0.92 },
    kohga: { pitch: 1.04, rate: 1.08 },
  };

  function syncVoiceBackdrop() {
    const banner = $("voice-memory-banner");
    const backdrop = $("voice-memory-backdrop");
    if (!banner || !backdrop) return;
    const show = !banner.classList.contains("hidden") && !banner.classList.contains("compact");
    backdrop.classList.toggle("hidden", !show);
  }

  function setVoiceCompact(compact) {
    const banner = $("voice-memory-banner");
    if (!banner) return;
    banner.classList.toggle("compact", Boolean(compact));
    const btn = $("btn-vm-expand");
    if (btn) btn.textContent = compact ? "▴" : "▾";
    syncVoiceBackdrop();
  }

  function speakerKey(speaker) {
    if (speaker === "Zelda") return "zelda";
    if (speaker === "Master Kohga") return "kohga";
    return "rauru";
  }

  function speakerPortraitUrl(speaker) {
    const k = speakerKey(speaker);
    if (state.voicePortraits && state.voicePortraits.has(k)) {
      return `/api/voices/portrait/${k}?v=${state.voicePackVersion || 0}`;
    }
    return `/icons/speaker_${k}.svg`;
  }

  function applyPortraitWithFallback(imgEl, speaker) {
    if (!imgEl) return;
    const k = speakerKey(speaker);
    const fallback = `/icons/speaker_${k}.svg`;
    imgEl.onerror = () => {
      imgEl.onerror = null;
      imgEl.src = fallback;
    };
    imgEl.src = speakerPortraitUrl(speaker);
  }

  function renderFollowAlongCaption(text) {
    const capWrap = $("vm-caption-wrap");
    const capText = $("vm-caption-text");
    vmCaptionWords = [];
    if (!capWrap || !capText) return;
    capText.innerHTML = "";
    const trimmed = (text || "").trim();
    vmTtsText = trimmed;
    if (!trimmed) {
      capWrap.classList.add("hidden");
      return;
    }
    capWrap.classList.remove("hidden");
    const matches = [];
    const wordRe = /\S+/g;
    let m;
    while ((m = wordRe.exec(trimmed)) !== null) {
      matches.push({ word: m[0], c0: m.index, c1: m.index + m[0].length });
    }
    const weights = matches.map((item) => {
      const w = item.word;
      let wt = Math.max(1.5, w.replace(/[^a-zA-Z0-9]/g, "").length);
      if (/[.!?]["'”’)]?$/.test(w)) wt += 6;
      else if (/[,;:]["'”’)]?$/.test(w)) wt += 3;
      else if (/—|\.\.\./.test(w)) wt += 4;
      return wt;
    });
    const total = weights.reduce((a, b) => a + b, 0) || 1;
    let acc = 0;
    const frag = document.createDocumentFragment();
    matches.forEach((item, idx) => {
      const t0 = acc / total;
      acc += weights[idx];
      const t1 = acc / total;
      const span = document.createElement("span");
      span.className = "vm-word";
      span.textContent = item.word;
      span.addEventListener("click", () => {
        if (vmTtsMode) {
          const curVm = state.voicePlayingId ? state.voiceById.get(state.voicePlayingId) : null;
          if (curVm) startCaptionTts(curVm, item.c0);
          return;
        }
        const audio = $("vm-audio");
        if (audio && audio.duration > 0) {
          audio.currentTime = t0 * audio.duration;
          updateCaptionHighlight(audio.currentTime, audio.duration, true);
        }
      });
      frag.appendChild(span);
      if (idx < matches.length - 1) frag.appendChild(document.createTextNode(" "));
      vmCaptionWords.push({ el: span, t0, t1, c0: item.c0, c1: item.c1, state: 0 });
    });
    capText.appendChild(frag);
    capText.scrollTop = 0;
  }

  function scrollCurrentCaptionWord(curItem, forceScroll) {
    if (!curItem || (!forceScroll && Date.now() <= vmCaptionUserScrollUntil)) return;
    const container = $("vm-caption-text");
    if (container && container.scrollHeight > container.clientHeight + 4) {
      const elTop = curItem.el.offsetTop - container.offsetTop;
      const targetTop = elTop - container.clientHeight * 0.38;
      if (Math.abs(container.scrollTop - targetTop) > 18) {
        container.scrollTop = Math.max(0, targetTop);
      }
    }
  }

  function updateCaptionHighlight(currentTime, duration, forceScroll = false) {
    if (!vmCaptionWords.length || !(duration > 0)) return;
    const frac = Math.max(0, Math.min(1, currentTime / duration));
    let curItem = null;
    for (let i = 0; i < vmCaptionWords.length; i++) {
      const item = vmCaptionWords[i];
      let nextState = 0; // 0=dim, 1=spoken, 2=current
      if (frac >= item.t1) nextState = 1;
      else if (frac >= item.t0) {
        nextState = 2;
        curItem = item;
      }
      if (item.state !== nextState) {
        item.state = nextState;
        item.el.classList.toggle("spoken", nextState === 1);
        item.el.classList.toggle("current", nextState === 2);
      }
    }
    scrollCurrentCaptionWord(curItem, forceScroll);
  }

  function updateCaptionHighlightByChar(charIndex, forceScroll = false) {
    if (!vmCaptionWords.length) return;
    const totalLen = vmTtsText.length || 1;
    const ch = Math.max(0, Math.min(totalLen, charIndex));
    let curItem = null;
    for (let i = 0; i < vmCaptionWords.length; i++) {
      const item = vmCaptionWords[i];
      let nextState = 0;
      if (ch >= item.c1) nextState = 1;
      else if (ch >= item.c0) {
        nextState = 2;
        curItem = item;
      }
      if (item.state !== nextState) {
        item.state = nextState;
        item.el.classList.toggle("spoken", nextState === 1);
        item.el.classList.toggle("current", nextState === 2);
      }
    }
    if (!curItem && ch < totalLen) {
      for (let i = 0; i < vmCaptionWords.length; i++) {
        if (vmCaptionWords[i].c0 >= ch) {
          curItem = vmCaptionWords[i];
          curItem.state = 2;
          curItem.el.classList.add("current");
          break;
        }
      }
    }
    if ($("vm-seek")) $("vm-seek").value = String(Math.round((ch / totalLen) * 1000) / 10);
    scrollCurrentCaptionWord(curItem, forceScroll);
  }

  function clearTtsFallbackTimer() {
    if (vmTtsFallbackTimer) {
      clearInterval(vmTtsFallbackTimer);
      vmTtsFallbackTimer = null;
    }
  }

  function finishCaptionTts(completed = false) {
    clearTtsFallbackTimer();
    vmTtsPlaying = false;
    state.voiceAudioPlaying = false;
    const banner = $("voice-memory-banner");
    if (banner) banner.classList.remove("playing");
    if ($("btn-vm-play-pause")) $("btn-vm-play-pause").textContent = "▶";
    if (completed) {
      vmTtsCurrentChar = 0;
      for (const item of vmCaptionWords) {
        item.state = 1;
        item.el.classList.add("spoken");
        item.el.classList.remove("current");
      }
      if ($("vm-seek")) $("vm-seek").value = "100";
    }
    renderVoiceMemories();
  }

  function stopCaptionTts(keepOffset = false) {
    vmTtsUttSeq += 1;
    clearTtsFallbackTimer();
    stopTtsNow();
    if (!keepOffset) vmTtsCurrentChar = 0;
    if (vmTtsPlaying || (vmTtsMode && state.voiceAudioPlaying)) {
      vmTtsPlaying = false;
      state.voiceAudioPlaying = false;
      const banner = $("voice-memory-banner");
      if (banner) banner.classList.remove("playing");
      if ($("btn-vm-play-pause")) $("btn-vm-play-pause").textContent = "▶";
    }
  }

  function startCaptionTts(vm, startChar = 0) {
    const audio = $("vm-audio");
    const banner = $("voice-memory-banner");
    const msgEl = $("vm-player-msg");
    if (!vm || !banner) return;
    const fullText = (state.voiceCaptions[vm.id] || "").trim();
    if (!fullText) return;

    if (audio) {
      audio.pause();
      audio.removeAttribute("src");
      delete audio.dataset.vmId;
    }
    stopCaptionTimer();
    clearTtsFallbackTimer();

    let offset = Math.max(0, Math.min(fullText.length, startChar || 0));
    if (offset >= fullText.length - 1) offset = 0;
    const sub = fullText.slice(offset);
    if (!sub.trim()) return;

    const seq = ++vmTtsUttSeq;
    const spKey = speakerKey(vm.speaker);
    const prof = VM_TTS_PROFILES[spKey] || { pitch: 1.0, rate: 0.96 };
    const lang = (state.voiceTtsLang || state.voiceConfig?.lang || navigator.language || "en").trim();

    vmTtsMode = true;
    vmTtsPlaying = true;
    vmTtsText = fullText;
    vmTtsOffset = offset;
    vmTtsCurrentChar = offset;
    vmTtsBoundarySeen = false;
    state.voiceAudioPlaying = true;

    if (msgEl) msgEl.classList.add("hidden");
    banner.classList.add("playing");
    if ($("btn-vm-play-pause")) $("btn-vm-play-pause").textContent = "⏸";
    if ($("vm-time")) $("vm-time").textContent = `TTS • ${lang.toUpperCase()}`;
    updateCaptionHighlightByChar(offset, true);

    if (window.AndroidBridge && typeof window.AndroidBridge.speakCaption === "function") {
      try {
        window.AndroidBridge.speakCaption(sub, lang, prof.pitch, prof.rate, String(seq));
      } catch (_) {
        finishCaptionTts(false);
        return;
      }
      renderVoiceMemories();
      return;
    }

    if ("speechSynthesis" in window) {
      try { window.speechSynthesis.cancel(); } catch (_) {}
      const utt = new SpeechSynthesisUtterance(sub);
      utt.lang = lang;
      utt.pitch = prof.pitch;
      utt.rate = prof.rate;
      const startedAt = Date.now();
      const estCharsPerSec = 14.5 * prof.rate;
      utt.onboundary = (ev) => {
        if (seq !== vmTtsUttSeq) return;
        vmTtsBoundarySeen = true;
        clearTtsFallbackTimer();
        if (typeof ev.charIndex === "number") {
          vmTtsCurrentChar = offset + ev.charIndex;
          updateCaptionHighlightByChar(vmTtsCurrentChar);
        }
      };
      utt.onend = () => {
        if (seq !== vmTtsUttSeq) return;
        finishCaptionTts(true);
      };
      utt.onerror = () => {
        if (seq !== vmTtsUttSeq) return;
        finishCaptionTts(false);
      };
      window.speechSynthesis.speak(utt);
      // Soft fallback timer only if Web speechSynthesis never emits onboundary
      vmTtsFallbackTimer = setInterval(() => {
        if (seq !== vmTtsUttSeq || !vmTtsPlaying || vmTtsBoundarySeen) {
          clearTtsFallbackTimer();
          return;
        }
        const elapsed = (Date.now() - startedAt) / 1000;
        if (elapsed > 0.9) {
          vmTtsCurrentChar = Math.min(fullText.length, offset + Math.round(elapsed * estCharsPerSec));
          updateCaptionHighlightByChar(vmTtsCurrentChar);
        }
      }, 150);
      renderVoiceMemories();
      return;
    }

    finishCaptionTts(false);
    if (msgEl) {
      msgEl.textContent = "On-device TTS is unavailable on this browser.";
      msgEl.classList.remove("hidden");
    }
  }

  window.__onAndroidTtsEvent = (type, uttId, start) => {
    if (uttId !== `vm_cap_${vmTtsUttSeq}`) return;
    if (type === "range") {
      const startPos = Number(start || 0);
      vmTtsBoundarySeen = true;
      vmTtsCurrentChar = vmTtsOffset + startPos;
      updateCaptionHighlightByChar(vmTtsCurrentChar);
    } else if (type === "end") {
      finishCaptionTts(true);
    } else if (type === "stop" || type === "error") {
      if (vmTtsPlaying) finishCaptionTts(false);
    }
  };

  function stopCaptionTimer() {
    if (vmCaptionTimer) {
      clearInterval(vmCaptionTimer);
      vmCaptionTimer = null;
    }
  }

  function startCaptionTimer() {
    stopCaptionTimer();
    vmCaptionTimer = setInterval(() => {
      const audio = $("vm-audio");
      if (!audio || audio.paused) {
        stopCaptionTimer();
        return;
      }
      updateCaptionHighlight(audio.currentTime, audio.duration || 0);
    }, 120);
  }

  function playVoiceMemory(vm, isAuto = false) {
    if (!vm) return;
    const banner = $("voice-memory-banner");
    const audio = $("vm-audio");
    const msgEl = $("vm-player-msg");
    if (!banner || !audio) return;

    stopCaptionTts(false);
    state.voicePlayingId = vm.id;
    banner.dataset.speaker = speakerKey(vm.speaker);
    $("vm-player-speaker").textContent = `${vm.speaker} #${String(vm.num).padStart(3, "0")}`;
    $("vm-player-place").textContent = vm.place || vm.layer;
    $("voice-memory-title").textContent = vm.name;
    applyPortraitWithFallback($("vm-player-portrait"), vm.speaker);
    const cap = (state.voiceCaptions[vm.id] || "").trim();
    renderFollowAlongCaption(cap);

    const src = resolveVoiceUrl(vm);
    banner.classList.remove("hidden");
    syncVoiceBackdrop();

    if (!state.voicePreferTts && src) {
      vmTtsMode = false;
      if (msgEl) msgEl.classList.add("hidden");
      stopTtsNow();
      if (audio.dataset.vmId !== vm.id || audio.src !== new URL(src, location.href).href) {
        audio.src = src;
        audio.dataset.vmId = vm.id;
        $("vm-seek").value = "0";
        $("vm-time").textContent = "0:00 / 0:00";
      } else {
        audio.currentTime = 0;
      }
      const p = audio.play();
      if (p && typeof p.catch === "function") {
        p.catch(() => {
          state.voiceAudioPlaying = false;
          banner.classList.remove("playing");
          stopCaptionTimer();
          $("btn-vm-play-pause").textContent = "▶";
          if (isAuto && msgEl) {
            msgEl.textContent = "Tap ▶ to play this memory.";
            msgEl.classList.remove("hidden");
          }
        });
      }
      renderVoiceMemories();
      return;
    }

    if (cap && (state.voiceTtsFallback || state.voicePreferTts)) {
      startCaptionTts(vm, 0);
      return;
    }

    vmTtsMode = false;
    audio.pause();
    audio.removeAttribute("src");
    state.voiceAudioPlaying = false;
    banner.classList.remove("playing");
    stopCaptionTimer();
    $("btn-vm-play-pause").textContent = "▶";
    if (msgEl) {
      msgEl.textContent = "No audio clip or caption loaded — import a Voice Pack or captions.json in Voice Memories.";
      msgEl.classList.remove("hidden");
    }
    renderVoiceMemories();
  }

  function closeVoicePlayer() {
    const audio = $("vm-audio");
    if (audio) {
      audio.pause();
    }
    stopCaptionTimer();
    stopCaptionTts(false);
    vmTtsMode = false;
    state.voiceAudioPlaying = false;
    state.voicePlayingId = null;
    const banner = $("voice-memory-banner");
    if (banner) {
      banner.classList.remove("playing");
      banner.classList.add("hidden");
    }
    syncVoiceBackdrop();
    renderVoiceMemories();
  }

  function applyVoicesPayload(data) {
    if (!data || !Array.isArray(data.voices)) return;
    state.voices = data.voices;
    state.voiceById = new Map(data.voices.map((v) => [v.id, v]));
    state.voiceHeardSet = new Set(data.heard || []);
    state.voiceLocal = data.local || {};
    state.voiceRemoteSet = new Set(data.remote || []);
    state.voiceRemoteMode = data.remote_mode || "";
    state.voiceCaptions = data.captions || {};
    state.voicePortraits = new Set(data.portraits || []);
    state.voicePackVersion = (state.voicePackVersion || 0) + 1;
    state.voiceRev = Number(data.rev || 0);
    if (state.voicePlayingId) {
      const curVm = state.voiceById.get(state.voicePlayingId);
      if (curVm) {
        applyPortraitWithFallback($("vm-player-portrait"), curVm.speaker);
        renderFollowAlongCaption(state.voiceCaptions[curVm.id] || "");
        const audio = $("vm-audio");
        if (audio && audio.duration > 0) updateCaptionHighlight(audio.currentTime, audio.duration);
      }
    }
    if (data.pack) {
      state.voiceConfig = { ...state.voiceConfig, ...data.pack };
      if ($("vm-base-url") && document.activeElement !== $("vm-base-url")) {
        $("vm-base-url").value = state.voiceConfig.base_url || "";
      }
      if ($("vm-pattern") && document.activeElement !== $("vm-pattern")) {
        $("vm-pattern").value = state.voiceConfig.pattern || "{id}.mp3";
      }
      if ($("vm-toggle-autoplay")) $("vm-toggle-autoplay").checked = Boolean(state.voiceConfig.auto_play);
      if ($("vm-toggle-replay")) $("vm-toggle-replay").checked = Boolean(state.voiceConfig.replay_heard);
    }
    if (data.download?.running) startVoiceDlPolling();
    updateVoicePackStatus(data.download);
    rebuildItems();
    renderVoiceMemories();
    if (state.goal) updateGoal();
    renderMapMarkers();
  }

  async function loadVoices() {
    try {
      const data = await getJson("/api/voices");
      applyVoicesPayload(data);
    } catch (_) {}
  }

  async function setVoiceHeard(id, heard) {
    if (heard) state.voiceHeardSet.add(id);
    else state.voiceHeardSet.delete(id);
    renderVoiceMemories();
    renderMapMarkers();
    if (state.goal) updateGoal();
    try {
      const res = await fetch("/api/voices/heard", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ id, heard }),
      }).then((r) => (r.ok ? r.json() : null));
      if (res) {
        state.voiceRev = Number(res.rev || state.voiceRev);
        state.voiceHeardSet = new Set(res.heard || []);
        renderVoiceMemories();
      }
    } catch (_) {}
  }

  function checkVoiceProximity() {
    if (!state.player.active || state.player.source === "save_pos" || !state.voices.length) return;
    const layer = state.player.layer;
    for (const vm of state.voices) {
      if (vm.layer !== layer) {
        state.voiceInside.delete(vm.id);
        continue;
      }
      const d = distance2D(state.player, vm);
      const dy = Math.abs((state.player.y || 0) - (vm.y || 0));
      const inEnter = d <= 22 && dy <= 15;
      const inStay = d <= 32 && dy <= 22;
      if (state.voiceInside.has(vm.id)) {
        if (!inStay) state.voiceInside.delete(vm.id);
        continue;
      }
      if (!inEnter) continue;
      state.voiceInside.add(vm.id);
      const alreadyHeard = state.voiceHeardSet.has(vm.id);
      if (!alreadyHeard || state.voiceConfig.replay_heard) {
        if (!alreadyHeard) setVoiceHeard(vm.id, true);
        if (state.voiceConfig.auto_play) playVoiceMemory(vm, true);
      }
    }
  }

  function handleLiveMemory(live) {
    if (!live) return;
    const action = live.memory_action || null;
    const mid = live.active_memory_id !== undefined ? live.active_memory_id : null;
    const changed = action !== state.memoryAction || mid !== state.activeMemoryId;
    state.memoryAction = action;
    state.activeMemoryId = mid;
    if (changed && action === "play" && mid !== null) {
      const vm = state.voices.find((v) => v.index === mid);
      if (vm) {
        if (!state.voiceHeardSet.has(vm.id)) setVoiceHeard(vm.id, true);
        playVoiceMemory(vm, true);
      }
    }
  }

  function updateVoicePackStatus(dl) {
    const localCount = Object.keys(state.voiceLocal || {}).length;
    const remoteCount = state.voiceRemoteSet ? state.voiceRemoteSet.size : 0;
    const totalVoices = state.voices.length || 240;
    const stEl = $("vm-pack-status");
    if (stEl) {
      const bits = [];
      if (localCount) bits.push(`${localCount} / ${totalVoices} on device`);
      else if (remoteCount) bits.push(`${remoteCount} / ${totalVoices} streamable`);
      else bits.push("No clips on device");
      if (localCount && remoteCount > localCount) bits.push(`${remoteCount - localCount} streamable`);
      if (state.voiceConfig?.base_url && !remoteCount) bits.push("URL set");
      stEl.textContent = bits.join(" • ");
    }
    const dlBox = $("vm-dl-progress");
    const dlBar = $("vm-dl-bar");
    const dlMsg = $("vm-dl-msg");
    const cancelBtn = $("btn-vm-cancel-dl");
    if (!dl || !dlBox) return;
    if (dl.running) {
      dlBox.classList.remove("hidden");
      cancelBtn?.classList.remove("hidden");
      if (dl.phase === "downloading_zip") {
        const pct = dl.bytes_total ? Math.min(100, (dl.bytes_done / dl.bytes_total) * 100) : 0;
        dlBar.style.width = `${pct.toFixed(1)}%`;
        dlMsg.textContent = `Downloading archive: ${(dl.bytes_done / 1048576).toFixed(1)} MB` + (dl.bytes_total ? ` / ${(dl.bytes_total / 1048576).toFixed(1)} MB` : "");
      } else if (dl.phase === "extracting") {
        dlBar.style.width = "100%";
        dlMsg.textContent = "Extracting audio pack...";
      } else {
        const pct = dl.total ? Math.min(100, (dl.done / dl.total) * 100) : 0;
        dlBar.style.width = `${pct.toFixed(1)}%`;
        dlMsg.textContent = `Downloading ${dl.done}/${dl.total} (${dl.downloaded} saved, ${dl.skipped} skipped, ${dl.failed} missing)`;
      }
    } else {
      cancelBtn?.classList.add("hidden");
      if (dl.phase === "done") {
        dlBox.classList.remove("hidden");
        dlBar.style.width = "100%";
        dlMsg.textContent = `Done: ${dl.downloaded} saved, ${dl.skipped} skipped${dl.failed ? `, ${dl.failed} failed` : ""}.`;
      } else if (dl.phase === "error") {
        dlBox.classList.remove("hidden");
        dlMsg.textContent = `Error: ${dl.error || "Download failed"}`;
      } else if (dl.phase === "cancelled") {
        dlBox.classList.remove("hidden");
        dlMsg.textContent = "Download cancelled.";
      } else {
        dlBox.classList.add("hidden");
      }
    }
  }

  function startVoiceDlPolling() {
    if (state.voiceDlTimer) return;
    state.voiceDlTimer = setInterval(async () => {
      try {
        const st = await getJson("/api/voices/download-status");
        updateVoicePackStatus(st);
        if (!st.running) {
          clearInterval(state.voiceDlTimer);
          state.voiceDlTimer = null;
          await loadVoices();
        }
      } catch (_) {}
    }, 800);
  }

  function uploadOneVoiceFile(file, idx, total) {
    return new Promise((resolve, reject) => {
      const xhr = new XMLHttpRequest();
      xhr.open("POST", "/api/voices/import");
      xhr.setRequestHeader("X-Filename", encodeURIComponent(file.name));
      xhr.upload.onprogress = (ev) => {
        if (ev.lengthComputable && $("vm-upload-bar")) {
          const pct = ((idx + ev.loaded / ev.total) / total) * 100;
          $("vm-upload-bar").style.width = `${pct.toFixed(1)}%`;
          $("vm-upload-msg").textContent = `Uploading ${file.name} (${Math.round((ev.loaded / ev.total) * 100)}%)...`;
        }
      };
      xhr.onload = () => {
        try {
          const data = JSON.parse(xhr.responseText || "{}");
          if (xhr.status >= 200 && xhr.status < 300) resolve(data);
          else reject(new Error(data.error || `HTTP ${xhr.status}`));
        } catch (e) {
          reject(new Error(`HTTP ${xhr.status}`));
        }
      };
      xhr.onerror = () => reject(new Error("Upload failed"));
      xhr.send(file);
    });
  }

  async function importVoiceFiles(fileList) {
    const files = [...(fileList || [])];
    if (!files.length) return;
    const prog = $("vm-upload-progress");
    const msg = $("vm-pack-msg");
    prog?.classList.remove("hidden");
    msg.className = "status-msg";
    msg.textContent = "";
    let imported = 0, caps = 0, ports = 0;
    try {
      for (let i = 0; i < files.length; i++) {
        const res = await uploadOneVoiceFile(files[i], i, files.length);
        imported += Number(res.imported || 0);
        caps += Number(res.captions || 0);
        ports += Number(res.portraits || 0);
      }
      $("vm-upload-bar").style.width = "100%";
      const parts = [`${imported} clip${imported === 1 ? "" : "s"}`];
      if (caps) parts.push(`${caps} caption${caps === 1 ? "" : "s"}`);
      if (ports) parts.push(`${ports} portrait${ports === 1 ? "" : "s"}`);
      $("vm-upload-msg").textContent = `Imported ${parts.join(", ")}.`;
      await loadVoices();
    } catch (err) {
      msg.className = "status-msg err";
      msg.textContent = `Import error: ${err.message}`;
      prog?.classList.add("hidden");
    }
  }

  function renderVoiceMemories() {
    const total = state.voices.length || 240;
    const heardCount = state.voiceHeardSet.size;
    const pct = total ? (heardCount / total) * 100 : 0;
    if ($("vm-progress-text")) $("vm-progress-text").textContent = `${heardCount} / ${total} heard (${pct.toFixed(0)}%)`;
    if ($("vm-progress-bar")) $("vm-progress-bar").style.width = `${pct.toFixed(1)}%`;
    if ($("data-voice-summary")) $("data-voice-summary").textContent = `${heardCount} / ${total} heard`;

    const el = $("voice-memories-list");
    if (!el) return;
    el.innerHTML = "";
    const q = (state.voiceSearch || "").trim().toLowerCase();
    const list = state.voices.filter((vm) => {
      if (state.voiceFilterSpeaker !== "all" && vm.speaker !== state.voiceFilterSpeaker) return false;
      if (state.voiceFilterUnheard && state.voiceHeardSet.has(vm.id)) return false;
      if (q && !`${vm.name} ${vm.place} ${vm.speaker} ${vm.num}`.toLowerCase().includes(q)) return false;
      return true;
    });
    if (!list.length) {
      el.innerHTML = '<div class="muted" style="padding:12px 4px;">No Voice Memories match this filter.</div>';
      return;
    }
    const posReady = hasPosition();
    for (const vm of list) {
      const heard = state.voiceHeardSet.has(vm.id);
      const isActive = state.voicePlayingId === vm.id;
      const src = resolveVoiceUrl(vm);
      const hasLocal = Boolean(state.voiceLocal && state.voiceLocal[vm.id]);
      const hasRemote = Boolean(state.voiceRemoteSet && state.voiceRemoteSet.has(vm.id));
      const cap = (state.voiceCaptions[vm.id] || "").trim();
      const canTts = Boolean(cap && (state.voiceTtsFallback || state.voicePreferTts));
      const playable = Boolean((!state.voicePreferTts && src) || canTts);
      const modeTag = state.voicePreferTts && canTts ? " • TTS" : hasLocal ? " • Offline" : hasRemote ? " • Stream" : src ? " • URL" : canTts ? " • TTS" : "";
      const dist = posReady && vm.layer === state.player.layer ? `${Math.round(distance2D(state.player, vm))}m • ` : "";

      const row = document.createElement("div");
      row.className = "vm-row" + (heard ? " heard" : "") + (isActive ? " active" : "");

      const avatar = document.createElement("img");
      avatar.className = "vm-row-avatar";
      avatar.alt = "";
      applyPortraitWithFallback(avatar, vm.speaker);
      row.appendChild(avatar);

      const info = document.createElement("div");
      info.className = "vm-row-info";
      info.innerHTML = `<div class="vm-row-title">${escapeHtml(vm.name)}</div>
        <div class="vm-row-meta">${escapeHtml(vm.speaker)} #${String(vm.num).padStart(3, "0")} • ${escapeHtml(vm.place)} • ${dist}${vm.layer.toUpperCase()}${modeTag}</div>`;

      const actions = document.createElement("div");
      actions.className = "vm-row-actions";

      const playBtn = document.createElement("button");
      playBtn.className = "icon-btn";
      playBtn.style.cssText = "width:30px;height:30px;font-size:12px;";
      playBtn.title = playable ? "Play Voice Memory" : "No audio or caption loaded";
      playBtn.disabled = !playable;
      playBtn.style.opacity = playable ? "1" : "0.35";
      playBtn.textContent = isActive && state.voiceAudioPlaying ? "⏸" : "▶";
      playBtn.addEventListener("click", () => {
        if (isActive && state.voiceAudioPlaying) {
          if (vmTtsMode) stopCaptionTts(true);
          else {
            const audio = $("vm-audio");
            if (audio) audio.pause();
          }
        } else {
          playVoiceMemory(vm, false);
        }
      });

      const mapBtn = smallButton("Map", () => {
        const it = state.itemsById.get(vm.id);
        if (it) showSpot(it);
        else {
          switchTab("nav");
          setLayer(vm.layer);
          if (map) map.setView([vm.z, vm.x], 6);
        }
      });

      const checkBtn = document.createElement("button");
      checkBtn.className = "icon-btn";
      checkBtn.style.cssText = "width:28px;height:28px;font-size:12px;";
      checkBtn.title = heard ? "Mark unheard" : "Mark heard";
      checkBtn.textContent = heard ? "✓" : "○";
      checkBtn.addEventListener("click", () => setVoiceHeard(vm.id, !heard));

      actions.append(playBtn, mapBtn, checkBtn);
      row.append(info, actions);
      el.appendChild(row);
    }
  }

  function renderPlayData() {
    const s = state.serverState;
    if (!s) return;

    const catStats = {};
    let korokDone = 0, korokTotal = 0, mapDone = 0, mapTotal = 0;
    for (const item of state.items) {
      const b = (catStats[item.cat] ||= { done: 0, total: 0 });
      b.total += 1;
      const done = isDone(item);
      if (done) b.done += 1;
      const w = item.seeds || (item.cat === "hidden_korok" ? 1 : item.cat === "carry_korok" ? 2 : 0);
      if (w) {
        korokTotal += w;
        if (done) korokDone += w;
      }
      if (CORE_MAP_CATS.has(item.cat)) {
        mapTotal += 1;
        if (done) mapDone += 1;
      }
    }

    const pct = mapTotal ? (mapDone / mapTotal) * 100 : 0;
    const pctStr = `${pct.toFixed(2)}%`;
    $("topbar-pct").textContent = pctStr;
    $("data-map-pct").textContent = pctStr;
    const circ = 2 * Math.PI * 52;
    $("ring-fg").style.strokeDashoffset = String(circ * (1 - pct / 100));

    $("stat-koroks").textContent = `${korokDone} / ${korokTotal}`;
    $("stat-shrines").textContent = `${catStats.shrine?.done || 0} / ${catStats.shrine?.total || 152}`;
    $("stat-lightroots").textContent = `${catStats.lightroot?.done || 0} / ${catStats.lightroot?.total || 120}`;
    $("stat-playtime").textContent = formatPlaytime(s.stats.playtime_sec || 0);

    const mg = $("medals-grid");
    mg.innerHTML = "";
    for (const m of s.medals || []) {
      let cur = m.done, tot = m.total;
      if (m.id === "korok_seeds") {
        cur = korokDone; tot = korokTotal;
      } else if (m.id === "monster_medals") {
        const bk = ["hinox", "talus", "molduga", "flux_construct", "frox", "gleeok"];
        cur = bk.reduce((acc, k) => acc + (catStats[k]?.done || 0), 0);
        tot = bk.reduce((acc, k) => acc + (catStats[k]?.total || 0), 0);
      } else if (catStats[m.id]) {
        cur = catStats[m.id].done; tot = catStats[m.id].total;
      }
      const mpct = tot ? (cur / tot) * 100 : 0;
      const tier = mpct >= 100 ? "master" : mpct >= 75 ? "gold" : mpct >= 40 ? "silver" : mpct > 0 ? "bronze" : "none";
      const card = document.createElement("div");
      card.className = `medal-card tier-${tier}`;
      card.title = "Tap to show remaining items on Map";
      card.innerHTML = `
        <div class="medal-top">
          <span class="medal-tier">${tier === "none" ? "Locked" : tier}</span>
          <span style="font-size:12px;color:#4ce3c6">${cur}/${tot}</span>
        </div>
        <div class="medal-title">${m.title}</div>
        <div class="medal-desc">${m.description}</div>
      `;
      card.addEventListener("click", () => {
        const cats = m.id === "korok_seeds"
          ? ["hidden_korok", "carry_korok"]
          : m.id === "monster_medals"
            ? ["hinox", "talus", "molduga", "flux_construct", "frox", "gleeok"]
            : [m.id];
        focusRemainingCategoriesOnMap(cats);
      });
      mg.appendChild(card);
    }

    const cb = $("category-bars");
    cb.innerHTML = "";
    const barCats = { ...(s.categories || {}) };
    for (const cat of MOD_CATS) {
      if (catStats[cat]) barCats[cat] = { label: CAT_META[cat].label, ...catStats[cat] };
    }
    for (const [cat, info] of Object.entries(barCats)) {
      const cur = catStats[cat]?.done ?? info.done;
      const tot = catStats[cat]?.total ?? info.total;
      const cpct = tot ? (cur / tot) * 100 : 0;
      const row = document.createElement("div");
      row.className = "cat-row";
      row.title = "Tap to show remaining items on Map";
      row.addEventListener("click", () => focusRemainingCategoriesOnMap([cat]));
      row.innerHTML = `
        <div class="cat-row-head"><span>${info.label}</span><span>${cur} / ${tot} (${cpct.toFixed(1)}%)</span></div>
        <div class="progress-track"><div class="progress-fill" style="width:${cpct.toFixed(1)}%"></div></div>
      `;
      cb.appendChild(row);
    }
    renderVoiceMemories();
  }

  function renderNotesList() {
    const list = $("notes-list");
    if (playing && list.contains(playing.button)) stopVoicePlayback();
    thumbWatcher?.disconnect(); // forget the old small maps
    list.innerHTML = "";
    const notes = allNotes();
    if (!notes.length) {
      list.innerHTML = '<div class="muted">No notes yet. Add one with + Note Pin on the map, or put a stamp on the map in the game and save.</div>';
      return;
    }
    for (const n of notes) {
      const row = document.createElement("div");
      row.className = "check-row note-row";
      row.innerHTML = `
        <div class="check-info">
          <div class="check-name">${escapeHtml(n.title)} <span class="badge">${escapeHtml(n.tag || "Reminder")}</span></div>
          <div class="check-meta">${n.layer.toUpperCase()} • X:${n.x.toFixed(0)} Z:${n.z.toFixed(0)} ${n.body ? "• " + escapeHtml(n.body) : ""}</div>
        </div>
        <button class="btn-secondary" style="padding:6px 10px;font-size:12px">Map</button>
        ${n.bare
          ? '<button class="btn-secondary add-details" style="padding:6px 10px;font-size:12px">Add Details</button>'
          : '<button class="btn-danger" style="padding:6px 10px;font-size:12px">✕</button>'}
      `;
      const showOnMap = () => {
        switchTab("nav");
        setLayer(n.layer);
        if (map) map.setView([n.z, n.x], 6);
        openNoteDetail(n);
      };
      row.querySelector(".btn-secondary").addEventListener("click", showOnMap);
      const thumb = noteThumb(n);
      thumb.addEventListener("click", showOnMap);
      row.prepend(thumb);
      if (n.audio) row.querySelector(".btn-secondary").before(voicePlayButton(n));
      row.querySelector(".btn-danger")?.addEventListener("click", () => deleteNote(n.id));
      row.querySelector(".add-details")?.addEventListener("click", () => addStampDetails(n));
      list.appendChild(row);
    }
  }

  function renderSharingLists() {
    const ibList = $("itembox-list");
    ibList.innerHTML = state.itembox.length ? "" : '<div class="muted">Item Box is empty.</div>';
    for (const it of state.itembox) {
      const row = document.createElement("div");
      row.className = "check-row";

      const info = document.createElement("div");
      info.className = "check-info";

      const nameDiv = document.createElement("div");
      nameDiv.className = "check-name";
      const displayName = it.name || it.item_id || "Item";
      nameDiv.textContent = `${displayName} ×${it.qty || 1} `;

      const catBadge = document.createElement("span");
      catBadge.className = "badge";
      catBadge.textContent = it.category || "Material";
      nameDiv.appendChild(catBadge);

      if (it.source) {
        const srcBadge = document.createElement("span");
        srcBadge.className = "badge";
        srcBadge.style.marginLeft = "4px";
        srcBadge.textContent = it.source;
        nameDiv.appendChild(srcBadge);
      }

      const metaParts = [];
      if (it.attached_id) metaParts.push(`Fused: ${it.attached_name || it.attached_id}`);
      if (Number.isInteger(it.max_durability) && it.max_durability > 0) {
        metaParts.push(`Durability: ${it.cur_durability}/${it.max_durability}`);
      }
      if (it.ex_effect_type) {
        metaParts.push(`${it.ex_effect_type}${it.ex_effect_value ? ` +${it.ex_effect_value}` : ""}`);
      } else if (it.bonus) {
        metaParts.push(it.bonus);
      }
      if (it.has_record_extra_life && it.record_extra_life > 0) {
        metaParts.push(`Extra Life: +${it.record_extra_life}`);
      }

      const metaDiv = document.createElement("div");
      metaDiv.className = "check-meta";
      metaDiv.textContent = metaParts.length ? metaParts.join(" • ") : "Standard";

      info.appendChild(nameDiv);
      info.appendChild(metaDiv);

      const actions = document.createElement("div");
      actions.style.display = "flex";
      actions.style.gap = "6px";

      const queueBtn = document.createElement("button");
      queueBtn.className = it.will_withdraw ? "btn-primary" : "btn-secondary";
      queueBtn.style.padding = "6px 10px";
      queueBtn.style.fontSize = "12px";
      queueBtn.textContent = it.will_withdraw ? "Queued ✓" : "Send to Switch 2";
      queueBtn.addEventListener("click", async () => {
        await fetch(`/api/itembox/${encodeURIComponent(it.id)}/toggle-withdraw`, { method: "POST" });
        await loadSharingData();
      });

      const delBtn = document.createElement("button");
      delBtn.className = "btn-danger";
      delBtn.style.padding = "6px 10px";
      delBtn.style.fontSize = "12px";
      delBtn.textContent = "Remove";
      delBtn.addEventListener("click", async () => {
        await fetch(`/api/itembox/${encodeURIComponent(it.id)}`, { method: "DELETE" });
        await loadSharingData();
      });

      actions.appendChild(queueBtn);
      actions.appendChild(delBtn);
      row.appendChild(info);
      row.appendChild(actions);
      ibList.appendChild(row);
    }

    const abList = $("autobuild-list");
    abList.innerHTML = state.autobuilds.length ? "" : '<div class="muted">No saved Autobuild blueprints yet.</div>';
    for (const ab of state.autobuilds) {
      const row = document.createElement("div");
      row.className = "check-row";

      if (ab.has_thumb) {
        const img = document.createElement("img");
        img.src = `/api/autobuilds/${encodeURIComponent(ab.id)}/thumb`;
        img.alt = ab.name || "Autobuild";
        img.style.width = "56px";
        img.style.height = "56px";
        img.style.objectFit = "cover";
        img.style.borderRadius = "8px";
        img.style.marginRight = "10px";
        row.appendChild(img);
      }

      const info = document.createElement("div");
      info.className = "check-info";

      const nameDiv = document.createElement("div");
      nameDiv.className = "check-name";
      nameDiv.textContent = `${ab.name || "Autobuild"} `;

      if (ab.cost) {
        const costBadge = document.createElement("span");
        costBadge.className = "badge";
        costBadge.textContent = `${ab.cost} Zonaite`;
        nameDiv.appendChild(costBadge);
      }
      if (ab.source) {
        const srcBadge = document.createElement("span");
        srcBadge.className = "badge";
        srcBadge.style.marginLeft = "4px";
        srcBadge.textContent = ab.source;
        nameDiv.appendChild(srcBadge);
      }

      const metaDiv = document.createElement("div");
      metaDiv.className = "check-meta";
      metaDiv.textContent = ab.parts || (ab.body_size ? `Binary blueprint (${ab.body_size} B)` : "Custom Zonai Contraption");

      info.appendChild(nameDiv);
      info.appendChild(metaDiv);

      const actions = document.createElement("div");
      actions.style.display = "flex";
      actions.style.gap = "6px";

      if (ab.body_size > 0) {
        const qBtn = document.createElement("button");
        qBtn.className = ab.will_receive ? "btn-primary" : "btn-secondary";
        qBtn.style.padding = "6px 10px";
        qBtn.style.fontSize = "12px";
        qBtn.textContent = ab.will_receive ? "Queued ✓" : "Send to Switch 2";
        qBtn.addEventListener("click", async () => {
          await fetch(`/api/autobuilds/${encodeURIComponent(ab.id)}/toggle-receive`, { method: "POST" });
          await loadSharingData();
        });
        actions.appendChild(qBtn);
      }

      const delBtn = document.createElement("button");
      delBtn.className = "btn-danger";
      delBtn.style.padding = "6px 10px";
      delBtn.style.fontSize = "12px";
      delBtn.textContent = "✕";
      delBtn.addEventListener("click", async () => {
        await fetch(`/api/autobuilds/${encodeURIComponent(ab.id)}`, { method: "DELETE" });
        await loadSharingData();
      });
      actions.appendChild(delBtn);

      row.appendChild(info);
      row.appendChild(actions);
      abList.appendChild(row);
    }

    const photoGrid = $("photo-grid");
    if (photoGrid) {
      photoGrid.innerHTML = state.photos.length ? "" : '<div class="muted">No uploaded photos yet.</div>';
      for (const ph of state.photos) {
        const card = document.createElement("div");
        card.style.border = "1px solid rgba(255,255,255,0.12)";
        card.style.borderRadius = "10px";
        card.style.overflow = "hidden";
        card.style.background = "rgba(0,0,0,0.25)";

        const img = document.createElement("img");
        img.src = `/api/photos/${encodeURIComponent(ph.id)}/image`;
        img.alt = `TOTK Photo ${ph.width || 0}x${ph.height || 0}`;
        img.style.width = "100%";
        img.style.height = "100px";
        img.style.objectFit = "cover";
        img.style.display = "block";
        img.style.cursor = "pointer";
        img.addEventListener("click", () => openPhotoViewer(ph));

        const bar = document.createElement("div");
        bar.style.display = "flex";
        bar.style.justifyContent = "space-between";
        bar.style.alignItems = "center";
        bar.style.padding = "6px 8px";
        bar.style.fontSize = "12px";

        const res = document.createElement("span");
        res.className = "muted";
        res.textContent = ph.width && ph.height ? `${ph.width}×${ph.height}` : "Photo";

        const delBtn = document.createElement("button");
        delBtn.className = "btn-danger";
        delBtn.style.padding = "3px 8px";
        delBtn.style.fontSize = "11px";
        delBtn.textContent = "✕";
        delBtn.addEventListener("click", async () => {
          await fetch(`/api/photos/${encodeURIComponent(ph.id)}`, { method: "DELETE" });
          await loadSharingData();
        });

        bar.appendChild(res);
        bar.appendChild(delBtn);
        card.appendChild(img);
        card.appendChild(bar);
        photoGrid.appendChild(card);
      }
    }
  }

  async function getJson(url) {
    const r = await fetch(url, { signal: AbortSignal.timeout?.(10000) });
    if (!r.ok) throw new Error(`${url}: ${r.status}`);
    return r.json();
  }

  async function loadSharingData() {
    const [n, ib, ab, ph] = await Promise.all(["notes", "itembox", "autobuilds", "photos"].map((k) => getJson(`/api/${k}`)));
    state.notes = n;
    state.itembox = ib;
    state.autobuilds = ab;
    state.photos = ph;
    renderNoteMarkers();
    renderNotesList();
    renderSharingLists();
  }

  async function deleteNote(id) {
    await fetch(`/api/notes/${encodeURIComponent(id)}`, { method: "DELETE" });
    if (state.selectedNote && state.selectedNote.id === id) closeDetail();
    await loadSharingData();
  }

  function populateChecklistSelect() {
    const sel = $("checklist-cat");
    const current = sel.value;
    sel.innerHTML = '<option value="all">All Categories</option>';
    for (const cat of visibleCats()) {
      const opt = document.createElement("option");
      opt.value = cat;
      opt.textContent = CAT_META[cat].label;
      sel.appendChild(opt);
    }
    if (current && [...sel.options].some((o) => o.value === current)) sel.value = current;
  }

  function renderChecklist() {
    const q = $("checklist-search").value.trim().toLowerCase();
    const cat = $("checklist-cat").value;
    const layer = $("checklist-layer").value;
    const status = $("checklist-status").value;

    const filtered = state.items.filter((item) => {
      if (cat !== "all" && item.cat !== cat) return false;
      if (layer !== "all" && item.layer !== layer) return false;
      const done = isDone(item);
      if (status === "todo" && done) return false;
      if (status === "done" && !done) return false;
      if (q && !item.name.toLowerCase().includes(q) && !(item.region || "").toLowerCase().includes(q)) return false;
      return true;
    });

    $("checklist-summary").textContent = `${filtered.length} matching items (showing first ${Math.min(200, filtered.length)})`;
    const list = $("checklist-list");
    list.innerHTML = "";
    for (const item of filtered.slice(0, 200)) {
      const done = isDone(item);
      const meta = CAT_META[item.cat] || { label: item.cat };
      const row = document.createElement("div");
      row.className = "check-row" + (done ? " done" : "");
      row.innerHTML = `
        <input type="checkbox" ${done ? "checked" : ""} aria-label="Toggle ${itemDisplayName(item)}" />
        <div class="check-info">
          <div class="check-name">${itemDisplayName(item)}</div>
          <div class="check-meta">${meta.label} • ${item.layer.toUpperCase()} • X:${item.x.toFixed(0)} Z:${item.z.toFixed(0)}</div>
        </div>
        <button class="btn-secondary" style="padding:6px 10px;font-size:12px">Map</button>
      `;
      row.querySelector("input").addEventListener("change", (ev) => {
        state.overrides[item.id] = ev.target.checked;
        saveOverrides();
        renderPlayData();
        renderMapMarkers();
        renderChecklist();
      });
      row.querySelector("button").addEventListener("click", () => {
        switchTab("nav");
        setLayer(item.layer);
        if (map) map.setView([item.z, item.x], 6);
        openItemDetail(item);
      });
      list.appendChild(row);
    }
  }

  /** The line under the app name: when the last save arrived, or for a moment what a refresh found. */
  function showSaveStatus(note) {
    const line = $("save-status-line");
    const sync = state.serverState?.last_sync;
    clearTimeout(state.saveStatusTimer);
    if (note) {
      line.textContent = note;
      state.saveStatusTimer = setTimeout(showSaveStatus, 4000);
      return;
    }
    line.title = sync?.filename || "";
    if (!state.serverState?.loaded || !sync?.timestamp) {
      line.textContent = "No save yet";
      return;
    }
    const at = new Date(sync.timestamp);
    const today = at.toDateString() === new Date().toDateString();
    line.textContent = `Synced ${at.toLocaleString([], { ...(today ? {} : { month: "short", day: "numeric" }), hour: "numeric", minute: "2-digit" })}`;
  }

  /** Load everything again now. New saves come by themselves; this is for when you want to be sure. */
  async function refresh() {
    if (!state.serverState) {
      location.reload(); // the app never finished starting
      return;
    }
    const btn = $("btn-refresh");
    if (btn.disabled) return;
    btn.disabled = true;
    btn.classList.add("busy");
    const before = state.lastSaveTs;
    try {
      const [s] = await Promise.all([getJson("/api/state"), loadSharingData(), new Promise((r) => setTimeout(r, 500))]);
      applyServerState(s);
      const live = (s.live?.packet_count || 0) > 0 && Date.now() / 1000 - (s.live.epoch || 0) < 15;
      showSaveStatus(state.lastSaveTs !== before ? "New save loaded" : live ? "Up to date" : "Up to date • Game off");
    } catch (_) {
      showSaveStatus("Refresh failed");
    } finally {
      btn.disabled = false;
      btn.classList.remove("busy");
    }
  }

  function applyServerState(s) {
    const modKey = (s.mods || []).filter((m) => m.detected).map((m) => m.id).join();
    if (state.actorNamesLoaded && modKey !== state.actorNamesMods) {
      state.actorNamesLoaded = false; // item names follow the mods found in the save
      state.actorNameToId.clear();
      if (state.cheaterMode) ensureActorDatalist();
    }
    state.actorNamesMods = modKey;
    state.serverState = s;
    state.lastSaveTs = s.last_sync?.timestamp || null;
    state.doneSet = new Set(s.done_ids || []);
    state.discSet = new Set(s.discovered_ids || []);
    state.laterSet = new Set(s.later_ids || []);
    rebuildItems();
    refreshOpenQuest();
    showSaveStatus();

    if (s.ftp_defaults && !state.ftpShown) {
      state.ftpShown = true; // later syncs must not undo what was typed
      $("ftp-host").value = s.ftp_defaults.host;
      $("ftp-port").value = s.ftp_defaults.port;
    }
    if (s.lan_ip && s.udp_port) {
      const tokVal = s.bridge_token || "<from server/data/auth.json>";
      $("ini-snippet").textContent =
        `# SD:/kaihen/config/link-notes.ini\nhost=${s.lan_ip}\nport=${s.udp_port}\nhttp_port=8765\ntoken=${tokVal}\nbroadcast=0`;
    }
    if (s.live && s.live.active) {
      state.player = { ...state.player, ...s.live };
      $("live-status-text").textContent = `Active telemetry source: ${s.live.source}`;
    }
    handleLiveMemory(s.live);
    followShared();
    updateGoal();
    renderPlayData();
    renderMapMarkers();
    renderPlayerAndNav();
    renderChecklist();
    renderQuests();
    const stamps = JSON.stringify([s.stamps, s.quests]);
    if (stamps !== state.stampsShown) {
      state.stampsShown = stamps;
      renderNoteMarkers();
      renderNotesList();
    }
  }

  function focusRemainingCategoriesOnMap(cats) {
    state.hideDone = true;
    localStorage.setItem("zeldaNotesHideDone", "1");
    const btnHide = $("btn-hide-done");
    if (btnHide) btnHide.classList.add("active");
    setFilterPreset(cats);
    const catSet = new Set(cats);
    const counts = { sky: 0, surface: 0, depths: 0 };
    for (const it of state.items) {
      if (!catSet.has(it.cat) || isDone(it)) continue;
      if (counts[it.layer] !== undefined) counts[it.layer]++;
    }
    if ((counts[state.layer] || 0) === 0) {
      const bestLayer = Object.entries(counts).sort((a, b) => b[1] - a[1])[0];
      if (bestLayer && bestLayer[1] > 0) setLayer(bestLayer[0]);
    }
    switchTab("nav");
  }

  function openPhotoViewer(ph) {
    state.activePhoto = ph;
    const modal = $("photo-modal");
    const img = $("photo-modal-img");
    const meta = $("photo-modal-meta");
    if (img) img.src = `/api/photos/${encodeURIComponent(ph.id)}/image`;
    if (meta) meta.textContent = ph.width && ph.height ? `TOTK Photo • ${ph.width}×${ph.height}` : "TOTK Photo";
    if (modal) modal.classList.remove("hidden");
  }

  function closePhotoViewer() {
    state.activePhoto = null;
    const modal = $("photo-modal");
    if (modal) modal.classList.add("hidden");
  }

  function openSubtab(name) {
    document.querySelectorAll(".subtab-btn").forEach((b) => {
      b.classList.toggle("active", b.dataset.subtab === name);
      $(`subtab-${b.dataset.subtab}`).classList.toggle("hidden", b.dataset.subtab !== name);
    });
    if (name === "quests") renderQuests(); // distances from where Link is now
  }

  function switchTab(tab, scrollTargetId = null, isBack = false) {
    if (!isBack && tab !== state.activeTab) {
      state.tabHistory.push(tab);
      if (state.tabHistory.length > 30) state.tabHistory.shift();
    }
    state.activeTab = tab;
    const appEl = $("app");
    if (appEl) appEl.classList.toggle("on-home", tab === "home");
    document.querySelectorAll(".tab-btn").forEach((b) => b.classList.toggle("active", b.dataset.tab === tab));
    document.querySelectorAll(".view").forEach((v) => v.classList.toggle("active", v.id === `view-${tab}`));
    if (tab === "nav" && map) setTimeout(() => map.invalidateSize(), 50);
    if (scrollTargetId) {
      setTimeout(() => {
        const el = $(scrollTargetId);
        if (el) el.scrollIntoView({ behavior: "smooth", block: "start" });
      }, 60);
    }
  }

  window.__znHandleBack = function () {
    const vmBanner = $("voice-memory-banner");
    if (vmBanner && !vmBanner.classList.contains("hidden") && !vmBanner.classList.contains("compact")) {
      closeVoicePlayer();
      return true;
    }
    const onboard = $("onboarding-modal");
    if (onboard && !onboard.classList.contains("hidden")) {
      onboard.classList.add("hidden");
      localStorage.setItem("zeldaNotesPairedOnce", "1");
      return true;
    }
    const syncHelp = $("sync-help-modal");
    if (syncHelp && !syncHelp.classList.contains("hidden")) {
      syncHelp.classList.add("hidden");
      return true;
    }
    const photoModal = $("photo-modal");
    if (photoModal && !photoModal.classList.contains("hidden")) {
      closePhotoViewer();
      return true;
    }
    const noteModal = $("note-modal");
    if (noteModal && !noteModal.classList.contains("hidden")) {
      closeNoteModal();
      return true;
    }
    const filterDrawer = $("filter-drawer");
    if (filterDrawer && !filterDrawer.classList.contains("hidden")) {
      filterDrawer.classList.add("hidden");
      return true;
    }
    const detailSheet = $("detail-sheet");
    if (detailSheet && !detailSheet.classList.contains("hidden")) {
      closeDetail();
      return true;
    }
    if (state.activeTab === "notes" && state.openQuest && !$("subtab-quests").classList.contains("hidden")) {
      openQuestPage(null);
      return true;
    }
    if (state.tabHistory.length > 1) {
      state.tabHistory.pop();
      const prev = state.tabHistory[state.tabHistory.length - 1] || "home";
      switchTab(prev, null, true);
      return true;
    }
    return false;
  };

  async function uploadSaveFile(file) {
    const msg = $("upload-msg");
    msg.className = "status-msg";
    msg.textContent = `Uploading ${file.name}...`;
    try {
      const buf = await file.arrayBuffer();
      const resp = await fetch("/api/upload", {
        method: "POST",
        headers: { "Content-Type": "application/octet-stream", "X-Filename": file.name.replace(/[^ -~]/g, "_") },
        body: buf,
      });
      const data = await resp.json();
      if (!resp.ok) throw new Error(data.error || "Upload failed");
      applyServerState(data);
      msg.textContent = `Loaded ${file.name} (${data.stats.map_percent.toFixed(2)}% map)`;
    } catch (err) {
      msg.className = "status-msg err";
      msg.textContent = err.message;
    }
  }

  async function syncFtp() {
    const msg = $("ftp-msg");
    const btn = $("btn-ftp-sync");
    msg.className = "status-msg";
    msg.textContent = "Connecting to Switch 2 Sphaira FTP (read-only)...";
    btn.disabled = true;
    try {
      const resp = await fetch("/api/sync-ftp", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          host: $("ftp-host").value.trim(),
          port: Number($("ftp-port").value || 5000),
        }),
      });
      const data = await resp.json();
      if (!resp.ok) throw new Error(data.error || "FTP sync failed");
      applyServerState(data);
      msg.textContent = `Pulled ${data.last_sync.filename} (${data.stats.map_percent.toFixed(2)}% map)`;
    } catch (err) {
      msg.className = "status-msg err";
      msg.textContent = err.message;
    } finally {
      btn.disabled = false;
    }
  }

  async function ensureActorDatalist() {
    if (state.actorNamesLoaded) return;
    try {
      const map = await fetch("/api/actor-names").then((r) => r.json());
      const dl = $("actor-datalist");
      if (dl) dl.innerHTML = "";
      const seen = new Set();
      for (const [id, label] of Object.entries(map || {})) {
        if (!label || typeof label !== "string") continue;
        const low = label.toLowerCase();
        if (!state.actorNameToId.has(low)) state.actorNameToId.set(low, id);
        if (dl && !seen.has(label)) {
          seen.add(label);
          const opt = document.createElement("option");
          opt.value = label;
          opt.label = id;
          dl.appendChild(opt);
        }
      }
      state.actorNamesLoaded = true;
    } catch (_) {}
  }

  function applyCheaterMode() {
    const spawner = $("cheater-spawner");
    if (spawner) spawner.classList.toggle("hidden", !state.cheaterMode);
    const cb = $("toggle-cheater");
    if (cb) cb.checked = state.cheaterMode;
    if (state.cheaterMode) ensureActorDatalist();
  }

  function resolveActorInput(raw) {
    const s = (raw || "").trim();
    if (!s) return { id: "", name: "" };
    const found = state.actorNameToId.get(s.toLowerCase());
    if (found) return { id: found, name: s };
    return { id: s, name: s };
  }

  function wireEvents() {
    const btnHome = $("btn-home");
    if (btnHome) btnHome.addEventListener("click", () => switchTab("home"));
    $("btn-refresh").addEventListener("click", refresh);
    const btnSettings = $("btn-settings");
    if (btnSettings) btnSettings.addEventListener("click", () => switchTab("sync"));
    const toggleCheater = $("toggle-cheater");
    if (toggleCheater) {
      toggleCheater.addEventListener("change", () => {
        state.cheaterMode = toggleCheater.checked;
        localStorage.setItem("zeldaNotesCheater", state.cheaterMode ? "1" : "0");
        applyCheaterMode();
      });
    }
    applyCheaterMode();
    const btnPhotoClose = $("btn-photo-close");
    if (btnPhotoClose) btnPhotoClose.addEventListener("click", closePhotoViewer);
    const photoModal = $("photo-modal");
    if (photoModal) {
      photoModal.addEventListener("click", (e) => {
        if (e.target === photoModal) closePhotoViewer();
      });
    }
    const btnPhotoGallery = $("btn-photo-gallery");
    if (btnPhotoGallery) {
      btnPhotoGallery.addEventListener("click", () => {
        if (!state.activePhoto) return;
        if (window.AndroidBridge && typeof window.AndroidBridge.openPhotoInGallery === "function") {
          window.AndroidBridge.openPhotoInGallery(state.activePhoto.id);
        } else {
          window.open(`/api/photos/${encodeURIComponent(state.activePhoto.id)}/image`, "_blank", "noopener");
        }
      });
    }
    document.querySelectorAll(".launcher-tile").forEach((tile) => {
      tile.addEventListener("click", () => {
        if (tile.dataset.subtab) openSubtab(tile.dataset.subtab);
        switchTab(tile.dataset.goTab, tile.dataset.scroll || null);
      });
    });
    document.querySelectorAll(".title-chip").forEach((chip) => {
      chip.addEventListener("click", () => {
        const g = chip.dataset.game;
        const toast = $("home-title-toast");
        if (g === "totk") {
          if (toast) toast.classList.add("hidden");
        } else if (toast) {
          toast.textContent = `${g.toUpperCase()} Link Notes support is planned next!`;
          toast.classList.remove("hidden");
        }
      });
    });
    document.querySelectorAll(".tab-btn").forEach((b) => b.addEventListener("click", () => switchTab(b.dataset.tab)));
    document.querySelectorAll(".subtab-btn").forEach((b) => {
      b.addEventListener("click", () => openSubtab(b.dataset.subtab));
    });
    document.querySelectorAll(".layer-btn").forEach((b) => {
      b.classList.toggle("active", b.dataset.layer === state.layer);
      b.addEventListener("click", () => setLayer(b.dataset.layer));
    });

    $("btn-hide-done").classList.toggle("active", state.hideDone);
    $("btn-hide-done").addEventListener("click", () => {
      state.hideDone = !state.hideDone;
      localStorage.setItem("zeldaNotesHideDone", state.hideDone ? "1" : "0");
      $("btn-hide-done").classList.toggle("active", state.hideDone);
      renderMapMarkers();
    });

    $("btn-spoiler-free").classList.toggle("active", state.spoilerFree);
    $("btn-spoiler-free").addEventListener("click", () => {
      state.spoilerFree = !state.spoilerFree;
      localStorage.setItem("zeldaNotesSpoilerFree", state.spoilerFree ? "1" : "0");
      $("btn-spoiler-free").classList.toggle("active", state.spoilerFree);
      renderMapMarkers();
      renderChecklist();
      renderQuests();
    });

    $("quest-search").addEventListener("input", renderQuests);
    $("quest-kind").addEventListener("change", renderQuests);
    $("quest-status").addEventListener("change", renderQuests);

    $("map-search").addEventListener("input", (ev) => {
      state.search = ev.target.value;
      renderMapMarkers();
      renderNoteMarkers();
    });

    $("btn-filters").addEventListener("click", () => $("filter-drawer").classList.toggle("hidden"));
    $("btn-close-filters").addEventListener("click", () => $("filter-drawer").classList.add("hidden"));
    $("btn-filter-all").addEventListener("click", () => setFilterPreset(Object.keys(CAT_META)));
    $("btn-filter-core").addEventListener("click", () => setFilterPreset(CORE_MAP_CATS));
    $("btn-filter-bosses").addEventListener("click", () => setFilterPreset(BOSS_CATS));
    $("btn-filter-caves").addEventListener("click", () => setFilterPreset(CAVE_CATS));
    $("btn-filter-sky").addEventListener("click", () => { setLayer("sky"); setFilterPreset(SKY_CATS); });
    $("btn-filter-depths").addEventListener("click", () => { setLayer("depths"); setFilterPreset(DEPTHS_CATS); });
    $("btn-filter-none").addEventListener("click", () => setFilterPreset([]));

    $("btn-close-detail").addEventListener("click", closeDetail);
    $("btn-detail-navigate").addEventListener("click", () => {
      const target = state.selectedItem || state.selectedNote;
      if (target?.quest) {
        const goal = { type: "quest", id: target.quest, at: { x: target.x, z: target.z } };
        if (followsSpot(target)) stopFollowing();
        else follow(goal);
        openNoteDetail(target);
      } else if (target) {
        startNavigation(target);
      }
    });
    $("btn-detail-way").addEventListener("click", () => {
      const target = state.selectedItem && wayIn(state.selectedItem);
      if (target) startNavigation(target);
    });
    $("btn-detail-toggle").addEventListener("click", () => {
      if (!state.selectedItem) return;
      if (state.selectedItem.cat === "voice_memory") {
        setVoiceHeard(state.selectedItem.id, !state.voiceHeardSet.has(state.selectedItem.id));
        openItemDetail(state.selectedItem);
        return;
      }
      state.overrides[state.selectedItem.id] = !isDone(state.selectedItem);
      saveOverrides();
      openItemDetail(state.selectedItem);
      renderPlayData();
      renderChecklist();
    });
    $("btn-detail-note").addEventListener("click", () => {
      if (state.selectedNote?.bare) addStampDetails(state.selectedNote);
    });
    $("btn-detail-delete").addEventListener("click", () => {
      if (state.selectedNote) deleteNote(state.selectedNote.id);
    });

    $("btn-drop-note").addEventListener("click", () => {
      state.dropNoteMode = !state.dropNoteMode;
      $("btn-drop-note").classList.toggle("active", state.dropNoteMode);
      $("btn-drop-note").textContent = state.dropNoteMode ? "Tap Map for Note" : "+ Note Pin";
    });
    $("btn-close-note-modal").addEventListener("click", closeNoteModal);
    $("btn-cancel-note").addEventListener("click", closeNoteModal);
    $("btn-voice-note").addEventListener("click", () => (voice.rec ? stopVoiceRecording() : startVoiceRecording()));
    $("btn-voice-preview").addEventListener("click", (ev) => toggleVoicePlayback(ev.currentTarget, async () => voice.blob));
    $("btn-voice-discard").addEventListener("click", discardVoice);
    $("btn-save-note").addEventListener("click", async () => {
      if (!state.pendingNoteCoords) return;
      await stopVoiceRecording();
      const recording = voice.blob
        ? { audio: await blobToBase64(voice.blob), audio_type: voice.blob.type, audio_ms: voice.ms }
        : {};
      const stamp = stampIconOf(state.pendingNoteCoords);
      const title = $("note-title").value.trim()
        || (stamp ? `${STAMPS[stamp][0]} Stamp` : voice.blob ? "Voice Note" : "Map Note");
      const body = $("note-body").value.trim();
      const tag = $("note-tag").value;
      const saved = await fetch("/api/notes", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ title, body, tag, ...recording, ...state.pendingNoteCoords }),
      }).catch(() => null);
      if (!saved?.ok) {
        alert("The note could not be saved. Please try again.");
        return;
      }
      closeNoteModal();
      if (state.selectedNote?.bare) closeDetail();
      await loadSharingData();
    });

    $("btn-follow").addEventListener("click", () => {
      state.followLink = !state.followLink;
      $("btn-follow").classList.toggle("active", state.followLink);
      $("btn-follow").textContent = state.followLink ? "Follow: On" : "Follow: Off";
      if (state.followLink && map && state.player.active) {
        map.panTo([state.player.z, state.player.x], { animate: true });
      }
    });

    $("btn-stop-nav").addEventListener("click", () => {
      stopFollowing();
      state.navTarget = null;
      state.navArrived = false;
      state.lastNavBucket = null;
      state.lastNavLayerWarn = null;
      renderPlayerAndNav();
    });
    $("btn-dismiss-memory").addEventListener("click", closeVoicePlayer);
    $("btn-open-voices")?.addEventListener("click", () => switchTab("voices"));
    $("btn-vm-follow-closest")?.addEventListener("click", () => {
      follow({ type: "near", only: 9 });
      switchTab("nav");
    });
    const vmAudio = $("vm-audio");
    const vmBanner = $("voice-memory-banner");
    if (vmAudio) {
      vmAudio.addEventListener("play", () => {
        state.voiceAudioPlaying = true;
        stopTtsNow();
        $("btn-vm-play-pause").textContent = "⏸";
        vmBanner?.classList.add("playing");
        startCaptionTimer();
        renderVoiceMemories();
      });
      vmAudio.addEventListener("pause", () => {
        state.voiceAudioPlaying = false;
        $("btn-vm-play-pause").textContent = "▶";
        vmBanner?.classList.remove("playing");
        stopCaptionTimer();
        renderVoiceMemories();
      });
      vmAudio.addEventListener("ended", () => {
        state.voiceAudioPlaying = false;
        $("btn-vm-play-pause").textContent = "▶";
        vmBanner?.classList.remove("playing");
        stopCaptionTimer();
        if (vmAudio.duration > 0) updateCaptionHighlight(vmAudio.duration, vmAudio.duration);
        renderVoiceMemories();
      });
      vmAudio.addEventListener("loadeddata", () => {
        const vid = vmAudio.dataset.vmId;
        if (vid && !(state.voiceLocal && state.voiceLocal[vid])) {
          loadVoices();
        }
      });
      vmAudio.addEventListener("timeupdate", () => {
        const dur = vmAudio.duration || 0;
        if (dur > 0) $("vm-seek").value = String((vmAudio.currentTime / dur) * 100);
        $("vm-time").textContent = `${formatClock(vmAudio.currentTime)} / ${formatClock(dur)}`;
        updateCaptionHighlight(vmAudio.currentTime, dur);
      });
      vmAudio.addEventListener("error", () => {
        state.voiceAudioPlaying = false;
        $("btn-vm-play-pause").textContent = "▶";
        vmBanner?.classList.remove("playing");
        stopCaptionTimer();
        const msgEl = $("vm-player-msg");
        if (msgEl && state.voicePlayingId) {
          msgEl.textContent = "Audio failed to load. Check your imported pack or Pack URL.";
          msgEl.classList.remove("hidden");
        }
      });
    }
    $("btn-vm-expand")?.addEventListener("click", () => {
      if (!vmBanner) return;
      setVoiceCompact(!vmBanner.classList.contains("compact"));
    });
    $("voice-memory-backdrop")?.addEventListener("click", () => {
      if (vmBanner && !vmBanner.classList.contains("compact")) setVoiceCompact(true);
    });
    vmBanner?.querySelector(".vm-portrait-frame")?.addEventListener("click", () => {
      if (vmBanner.classList.contains("compact")) setVoiceCompact(false);
    });
    vmBanner?.querySelector(".voice-memory-info")?.addEventListener("click", () => {
      if (vmBanner.classList.contains("compact")) setVoiceCompact(false);
    });
    const vmCapScroll = $("vm-caption-text");
    if (vmCapScroll) {
      const pauseAutoScroll = () => { vmCaptionUserScrollUntil = Date.now() + 4500; };
      vmCapScroll.addEventListener("touchstart", pauseAutoScroll, { passive: true });
      vmCapScroll.addEventListener("wheel", pauseAutoScroll, { passive: true });
      vmCapScroll.addEventListener("pointerdown", pauseAutoScroll, { passive: true });
    }
    $("btn-vm-play-pause")?.addEventListener("click", () => {
      const curVm = state.voicePlayingId ? state.voiceById.get(state.voicePlayingId) : null;
      if (vmTtsMode) {
        if (vmTtsPlaying) stopCaptionTts(true);
        else if (curVm) startCaptionTts(curVm, vmTtsCurrentChar);
        return;
      }
      if (!vmAudio) return;
      if (vmAudio.paused) vmAudio.play().catch(() => {});
      else vmAudio.pause();
    });
    $("btn-vm-restart")?.addEventListener("click", () => {
      const curVm = state.voicePlayingId ? state.voiceById.get(state.voicePlayingId) : null;
      if (vmTtsMode) {
        if (curVm) startCaptionTts(curVm, 0);
        return;
      }
      if (!vmAudio) return;
      vmAudio.currentTime = 0;
      updateCaptionHighlight(0, vmAudio.duration || 0, true);
      vmAudio.play().catch(() => {});
    });
    $("vm-seek")?.addEventListener("input", (ev) => {
      const pct = Number(ev.target.value) / 100;
      if (vmTtsMode) {
        if (vmTtsText) updateCaptionHighlightByChar(Math.round(pct * vmTtsText.length), true);
        return;
      }
      if (vmAudio && vmAudio.duration > 0) {
        vmAudio.currentTime = pct * vmAudio.duration;
        updateCaptionHighlight(vmAudio.currentTime, vmAudio.duration, true);
      }
    });
    $("vm-seek")?.addEventListener("change", (ev) => {
      if (!vmTtsMode || !vmCaptionWords.length) return;
      const curVm = state.voicePlayingId ? state.voiceById.get(state.voicePlayingId) : null;
      if (!curVm) return;
      const targetChar = Math.round((Number(ev.target.value) / 100) * (vmTtsText.length || 1));
      let best = vmCaptionWords[0];
      for (const w of vmCaptionWords) {
        if (w.c0 <= targetChar) best = w;
        else break;
      }
      startCaptionTts(curVm, best.c0);
    });
    if ($("vm-toggle-tts-fallback")) {
      $("vm-toggle-tts-fallback").checked = Boolean(state.voiceTtsFallback);
      $("vm-toggle-tts-fallback").addEventListener("change", (ev) => {
        state.voiceTtsFallback = ev.target.checked;
        localStorage.setItem("vmTtsFallback", state.voiceTtsFallback ? "1" : "0");
        renderVoiceMemories();
      });
    }
    if ($("vm-toggle-prefer-tts")) {
      $("vm-toggle-prefer-tts").checked = Boolean(state.voicePreferTts);
      $("vm-toggle-prefer-tts").addEventListener("change", (ev) => {
        state.voicePreferTts = ev.target.checked;
        localStorage.setItem("vmPreferTts", state.voicePreferTts ? "1" : "0");
        renderVoiceMemories();
      });
    }
    if ($("vm-tts-lang")) {
      $("vm-tts-lang").value = state.voiceTtsLang || "";
      $("vm-tts-lang").addEventListener("change", (ev) => {
        state.voiceTtsLang = ev.target.value || "";
        localStorage.setItem("vmTtsLang", state.voiceTtsLang);
        const curVm = state.voicePlayingId ? state.voiceById.get(state.voicePlayingId) : null;
        if (vmTtsMode && vmTtsPlaying && curVm) startCaptionTts(curVm, vmTtsCurrentChar);
      });
    }
    $("vm-import-input")?.addEventListener("change", (ev) => {
      importVoiceFiles(ev.target.files);
      ev.target.value = "";
    });
    const saveVoiceCfg = async (patch, statusText = "") => {
      const msg = $("vm-pack-msg");
      try {
        const res = await fetch("/api/voices/config", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(patch),
        });
        const data = await res.json();
        if (!res.ok) throw new Error(data.error || "Save failed");
        state.voiceConfig = { ...state.voiceConfig, ...data };
        updateVoicePackStatus();
        renderVoiceMemories();
        if (statusText && msg) { msg.className = "status-msg"; msg.textContent = statusText; }
        return data;
      } catch (err) {
        if (msg) { msg.className = "status-msg err"; msg.textContent = err.message; }
        return null;
      }
    };
    $("btn-vm-save-url")?.addEventListener("click", async () => {
      const msg = $("vm-pack-msg");
      const url = $("vm-base-url").value.trim();
      const pattern = $("vm-pattern").value.trim() || "{id}.mp3";
      if (msg) { msg.className = "status-msg"; msg.textContent = url ? "Checking pack URL..." : "Clearing Pack URL..."; }
      const data = await saveVoiceCfg({ base_url: url, pattern, reindex: true });
      if (!data) return;
      await loadVoices();
      const localCount = Object.keys(state.voiceLocal || {}).length;
      if (!url) {
        if (msg) { msg.className = "status-msg"; msg.textContent = "Cleared Pack URL."; }
      } else if (data.remote_mode === "zip_range" || data.remote_mode === "folder") {
        if (msg) {
          msg.className = "status-msg";
          msg.textContent = `Ready to stream ${data.remote_count} clips on demand (cached locally as you play).`;
        }
      } else if (data.remote_mode === "zip_download_only" && localCount === 0) {
        if (msg) { msg.className = "status-msg"; msg.textContent = "Host does not support streaming ranges — downloading pack for offline..."; }
        try {
          const r = await fetch("/api/voices/download", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ url }),
          });
          const st = await r.json();
          if (r.ok) {
            updateVoicePackStatus(st);
            startVoiceDlPolling();
          }
        } catch (_) {}
      } else if (msg) {
        msg.className = "status-msg";
        msg.textContent = "Saved Pack URL.";
      }
    });
    $("vm-toggle-autoplay")?.addEventListener("change", (ev) => saveVoiceCfg({ auto_play: ev.target.checked }));
    $("vm-toggle-replay")?.addEventListener("change", (ev) => saveVoiceCfg({ replay_heard: ev.target.checked }));
    $("btn-vm-download")?.addEventListener("click", async () => {
      const msg = $("vm-pack-msg");
      const url = $("vm-base-url").value.trim();
      const pattern = $("vm-pattern").value.trim() || "{id}.mp3";
      if (!url) {
        msg.className = "status-msg err";
        msg.textContent = "Enter a Pack URL first.";
        return;
      }
      msg.textContent = "";
      try {
        await saveVoiceCfg({ base_url: url, pattern });
        const r = await fetch("/api/voices/download", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ url }),
        });
        const st = await r.json();
        if (!r.ok) throw new Error(st.error || "Download failed");
        updateVoicePackStatus(st);
        startVoiceDlPolling();
      } catch (err) {
        msg.className = "status-msg err";
        msg.textContent = err.message;
      }
    });
    $("btn-vm-cancel-dl")?.addEventListener("click", () => fetch("/api/voices/download", { method: "DELETE" }).catch(() => {}));
    $("btn-vm-remove-pack")?.addEventListener("click", async () => {
      if (!confirm("Remove all downloaded/imported Voice Memory audio files from this device?")) return;
      closeVoicePlayer();
      await fetch("/api/voices/pack", { method: "DELETE" }).catch(() => {});
      await loadVoices();
    });
    document.querySelectorAll("[data-vm-speaker]").forEach((btn) => {
      btn.addEventListener("click", () => {
        state.voiceFilterSpeaker = btn.dataset.vmSpeaker;
        document.querySelectorAll("[data-vm-speaker]").forEach((b) => b.classList.toggle("active", b === btn));
        renderVoiceMemories();
      });
    });
    $("vm-unheard-only")?.addEventListener("change", (ev) => {
      state.voiceFilterUnheard = ev.target.checked;
      renderVoiceMemories();
    });
    $("vm-search")?.addEventListener("input", (ev) => {
      state.voiceSearch = ev.target.value;
      renderVoiceMemories();
    });
    $("btn-voice").addEventListener("click", () => {
      state.voiceOn = !state.voiceOn;
      $("btn-voice").textContent = state.voiceOn ? "🔊" : "🔇";
      if (!state.voiceOn && window.AndroidBridge && typeof window.AndroidBridge.stopSpeaking === "function") {
        window.AndroidBridge.stopSpeaking();
      }
      if (state.voiceOn) {
        if (state.navTarget) {
          const label = state.navTarget.cat ? itemDisplayName(state.navTarget) : state.navTarget.title;
          const dist = Math.round(distance2D(state.player, state.navTarget));
          const dir = spokenDir(bearingDeg(state.player, state.navTarget));
          const elev = elevationPhrase(state.player, state.navTarget);
          speakGuidance(`Voice guidance enabled for ${label}, ${dist} meters ${dir}${elev ? `, ${elev}` : ""}`, true);
        } else {
          speakGuidance("Voice guidance enabled", true);
        }
      }
    });
    $("btn-nearest").addEventListener("click", findNearestUncollected);
    const setTestGps = (on) => {
      state.testGps = on;
      $("toggle-test-gps").checked = on;
      $("btn-test-gps").classList.toggle("hidden", !on);
      if (on) {
        state.player.active = true;
        renderPlayerAndNav();
      }
    };
    $("toggle-test-gps").addEventListener("change", (e) => setTestGps(e.target.checked));
    $("btn-test-gps").addEventListener("click", () => setTestGps(false));

    $("btn-ib-add").addEventListener("click", async () => {
      const mainItem = resolveActorInput($("ib-name").value);
      if (!mainItem.id) return;
      const attItem = resolveActorInput($("ib-attached").value);
      await fetch("/api/itembox", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          name: mainItem.name,
          item_id: mainItem.id,
          attached_id: attItem.id,
          category: $("ib-cat").value,
          qty: Number($("ib-qty").value || 1),
          bonus: $("ib-bonus").value.trim(),
        }),
      });
      $("ib-name").value = "";
      $("ib-attached").value = "";
      $("ib-bonus").value = "";
      await loadSharingData();
    });
    $("btn-ab-hw-import").addEventListener("click", async () => {
      const url = $("ab-hw-url").value.trim();
      if (!url) return;
      const st = $("ab-hw-status");
      st.textContent = "Downloading blueprint from HyruleWorks…";
      try {
        const res = await fetch("/api/autobuilds/import-hyruleworks", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ url }),
        });
        const data = await res.json();
        if (!res.ok) throw new Error(data.error || "Import failed");
        st.textContent = `Imported "${data.name}" — queued to Receive in TOTK!`;
        $("ab-hw-url").value = "";
        await loadSharingData();
      } catch (err) {
        st.textContent = `Error: ${err.message}`;
      }
    });
    $("btn-ab-add").addEventListener("click", async () => {
      const name = $("ab-name").value.trim();
      if (!name) return;
      await fetch("/api/autobuilds", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          name,
          cost: Number($("ab-cost").value || 0),
          parts: $("ab-parts").value.trim(),
        }),
      });
      $("ab-name").value = "";
      $("ab-parts").value = "";
      await loadSharingData();
    });

    ["checklist-search", "checklist-cat", "checklist-layer", "checklist-status"].forEach((id) => {
      // Not "change" too: it comes when a tap leaves the search box, and redrawing then loses the tap.
      $(id).addEventListener("input", renderChecklist);
    });

    const onboardModal = $("onboarding-modal");
    const btnOnboardPair = $("btn-onboard-pair");
    const btnOnboardSkip = $("btn-onboard-skip");
    if (btnOnboardPair) {
      btnOnboardPair.addEventListener("click", async () => {
        const stEl = $("onboarding-status");
        if (stEl) {
          stEl.className = "status-msg";
          stEl.textContent = "Opening 60s pairing window...";
        }
        try {
          const r = await fetch("/api/bridge/pair-window", { method: "POST" });
          const d = await r.json();
          if (stEl) {
            stEl.textContent = `Listening on ${d.lan_ip || "LAN"} (${d.expires_in || 60}s) — launch TOTK now!`;
          }
        } catch (_) {
          if (stEl) {
            stEl.className = "status-msg err";
            stEl.textContent = "Could not open pairing window";
          }
        }
      });
    }
    if (btnOnboardSkip && onboardModal) {
      btnOnboardSkip.addEventListener("click", () => {
        onboardModal.classList.add("hidden");
        localStorage.setItem("zeldaNotesPairedOnce", "1");
      });
    }

    const btnSyncHelp = $("btn-sync-help");
    const syncHelpModal = $("sync-help-modal");
    if (btnSyncHelp && syncHelpModal) {
      btnSyncHelp.addEventListener("click", () => syncHelpModal.classList.remove("hidden"));
      $("btn-sync-help-close").addEventListener("click", () => syncHelpModal.classList.add("hidden"));
      syncHelpModal.addEventListener("click", (e) => {
        if (e.target === syncHelpModal) syncHelpModal.classList.add("hidden");
      });
    }
    const btnPairSwitch = $("btn-pair-switch");
    if (btnPairSwitch) {
      btnPairSwitch.addEventListener("click", async () => {
        const stEl = $("switch-pair-status");
        if (stEl) stEl.textContent = "Opening 60s pairing window...";
        try {
          const r = await fetch("/api/bridge/pair-window", { method: "POST" });
          const d = await r.json();
          if (stEl) {
            stEl.className = "status-msg";
            stEl.textContent = `Listening for Switch 2 on ${d.lan_ip || "LAN"} (${d.expires_in || 60}s) — launch TOTK now`;
          }
        } catch (e) {
          if (stEl) {
            stEl.className = "status-msg err";
            stEl.textContent = "Could not open pairing window";
          }
        }
      });
    }

    $("btn-pair-code").addEventListener("click", async () => {
      const disp = $("pair-code-display");
      disp.textContent = "Generating code…";
      try {
        const resp = await fetch("/api/pair-code", { method: "POST" });
        const data = await resp.json();
        if (!resp.ok) throw new Error(data.error || "Failed to generate code");
        disp.textContent = `Code: ${data.formatted} (one-time, expires in ${data.expires_in}s)`;
      } catch (err) {
        disp.textContent = `Error: ${err.message}`;
      }
    });

    $("btn-ftp-sync").addEventListener("click", syncFtp);
    const dz = $("drop-zone");
    const fi = $("file-input");
    fi.addEventListener("change", (ev) => {
      if (ev.target.files[0]) uploadSaveFile(ev.target.files[0]);
      ev.target.value = ""; // so the same file can be chosen again
    });
    dz.addEventListener("dragover", (ev) => { ev.preventDefault(); dz.classList.add("dragover"); });
    dz.addEventListener("dragleave", () => dz.classList.remove("dragover"));
    dz.addEventListener("drop", (ev) => {
      ev.preventDefault();
      dz.classList.remove("dragover");
      if (ev.dataTransfer.files[0]) uploadSaveFile(ev.dataTransfer.files[0]);
    });
  }

  async function boot() {
    if ("serviceWorker" in navigator) navigator.serviceWorker.register("/sw.js").catch(() => {});
    initMap();
    populateChecklistSelect();
    wireEvents();

    const load = () => Promise.all([fetch("/api/items"), fetch("/api/state")]);
    let first = null;
    for (let i = 0; !first; i++) { // the page can be up before the server listens
      first = await load().catch((err) => {
        if (i >= 20) throw err;
        return new Promise((r) => setTimeout(r, 500));
      });
    }
    let [itemsResp, stateResp] = first;
    if (stateResp.status === 401 || itemsResp.status === 401) {
      const entered = window.prompt("Enter the 6-digit pairing code shown on your Mac (Sync tab -> Pair Phone / Android):");
      if (entered && entered.trim()) {
        const pr = await fetch("/api/pair", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ code: entered.trim() }),
        });
        if (pr.ok) {
          [itemsResp, stateResp] = await load();
        }
      }
    }
    if (!stateResp.ok || !itemsResp.ok) {
      $("save-status-line").textContent = "Device not paired — generate a 6-digit pairing code on your Mac";
      return;
    }
    state.stockItems = await itemsResp.json();
    const overlay = await fetch("/api/mods").then((r) => (r.ok ? r.json() : null)).catch(() => null);
    state.questGuide = await fetch("/quest_guide.json").then((r) => (r.ok ? r.json() : {})).catch(() => ({}));
    state.mods = overlay?.mods || [];
    state.moved = overlay?.moved || [];
    const modById = new Map(state.mods.map((m) => [m.id, m]));
    // The mod name takes the region slot, so it shows in details and is searchable.
    state.modItems = (overlay?.items || []).map((it) => ({ ...it, region: modById.get(it.mod).name, color: modById.get(it.mod).color }));
    applyServerState(await stateResp.json());
    await loadVoices().catch(console.error);
    await loadSharingData().catch(console.error); // live updates must start anyway
    const onboardEl = $("onboarding-modal");
    if (onboardEl && !localStorage.getItem("zeldaNotesPairedOnce") && !(state.player.packet_count > 0)) {
      onboardEl.classList.remove("hidden");
    }

    let polling = false;
    const poll = async () => {
      // One at a time, and none in the background unless voice guidance is on.
      if (polling || state.testGps || (document.hidden && !state.voiceOn)) return;
      polling = true;
      try {
        const live = await getJson("/api/live");
        if (live.save_ts && live.save_ts !== state.lastSaveTs) applyServerState(await getJson("/api/state"));
        if (live.sharing_rev && live.sharing_rev !== state.lastSharingRev) {
          if (state.lastSharingRev !== null) await loadSharingData();
          state.lastSharingRev = live.sharing_rev;
        }
        if (live.choice_rev !== undefined && live.choice_rev !== state.choice.rev) await fetchChoice();
        if (live.voice_rev !== undefined && live.voice_rev !== state.voiceRev) await loadVoices();
        if (live.active && live.source !== "save_pos") {
          setPlayerPos(live, false);
        } else {
          const was = state.player;
          state.player = { ...was, ...live };
          if (state.goal && ["x", "y", "z", "layer", "source"].some((k) => was[k] !== live[k])) updateGoal();
          renderPlayerAndNav();
        }
        const pwSec = Number(live.pair_window_sec || 0);
        const isLiveNow = (live.packet_count || 0) > 0 && (Date.now() / 1000 - (live.epoch || 0)) < 15;
        const stEl = $("switch-pair-status");
        if (stEl) {
          if (pwSec > 0) {
            stEl.className = "status-msg";
            stEl.textContent = `Listening for Switch 2 on LAN (${pwSec}s left) — launch TOTK`;
          } else if (stEl.textContent.startsWith("Listening for Switch 2")) {
            stEl.textContent = isLiveNow ? "Switch 2 paired & connected!" : "Pairing window closed.";
          }
        }
        const obModal = $("onboarding-modal");
        const obSt = $("onboarding-status");
        if (obModal && !obModal.classList.contains("hidden")) {
          if (isLiveNow) {
            localStorage.setItem("zeldaNotesPairedOnce", "1");
            if (obSt) {
              obSt.className = "status-msg";
              obSt.textContent = "Connected to Switch 2!";
            }
            setTimeout(() => obModal.classList.add("hidden"), 1400);
          } else if (pwSec > 0 && obSt) {
            obSt.className = "status-msg";
            obSt.textContent = `Listening for Switch 2 (${pwSec}s left) — launch TOTK now!`;
          } else if (pwSec === 0 && obSt && obSt.textContent.startsWith("Listening")) {
            obSt.className = "status-msg err";
            obSt.textContent = "Switch 2 not found — ensure TOTK is open on the same Wi-Fi and tap Start Pairing again.";
          }
        }
        handleLiveMemory(live);
      } catch (_) {
        // tried again a second later
      } finally {
        polling = false;
      }
    };
    setInterval(poll, 1000);
    document.addEventListener("visibilitychange", poll);
  }

  boot().catch(console.error);
})();
