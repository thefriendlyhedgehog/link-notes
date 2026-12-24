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
  const SKY_CATS = new Set(["outfit_chest", "treasure_chest", "shrine", "hidden_korok", "sages_will", "old_map", "flux_construct", "gleeok", "location"]);
  const DEPTHS_CATS = new Set(["outfit_chest", "treasure_chest", "lightroot", "yiga_schematic", "schema_stone", "frox", "hinox", "talus", "flux_construct", "gleeok", "location"]);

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
    return cats;
  }

  const VOICE_MEMORY_SAMPLE = [
    { id: "vm_sky_01", name: "Room of Awakening", layer: "sky", x: 395, z: 1624 },
    { id: "vm_sky_02", name: "Temple of Time Roof", layer: "sky", x: 453, z: 800 },
    { id: "vm_surf_01", name: "Lookout Landing", layer: "surface", x: -299, z: -143 },
    { id: "vm_surf_02", name: "Hyrule Castle Sanctum", layer: "surface", x: -253, z: -1061 },
    { id: "vm_surf_03", name: "Kakariko Ring Ruins", layer: "surface", x: 1840, z: 990 },
    { id: "vm_surf_04", name: "Zora's Domain", layer: "surface", x: 3300, z: -497 },
    { id: "vm_surf_05", name: "Goron City", layer: "surface", x: 1657, z: -2440 },
    { id: "vm_surf_06", name: "Rito Village", layer: "surface", x: -3571, z: -1803 },
    { id: "vm_surf_07", name: "Gerudo Town", layer: "surface", x: -3859, z: 2941 },
    { id: "vm_dep_01", name: "Great Abandoned Central Mine", layer: "depths", x: -731, z: 1861 },
    { id: "vm_dep_02", name: "Spirit Temple", layer: "depths", x: 1368, z: 3330 },
    { id: "vm_dep_03", name: "Construct Factory", layer: "depths", x: 869, z: 2174 },
  ];

  const state = {
    items: [],
    stockItems: [],
    mods: [],
    modItems: [],
    modModes: JSON.parse(localStorage.getItem("zeldaNotesModModes") || "{}"),
    itemsById: new Map(),
    notes: [],
    itembox: [],
    autobuilds: [],
    photos: [],
    serverState: null,
    doneSet: new Set(),
    discSet: new Set(),
    overrides: JSON.parse(localStorage.getItem("zeldaNotesOverrides") || "{}"),
    heardVoices: new Set(JSON.parse(localStorage.getItem("zeldaNotesVoices") || "[]")),
    layer: localStorage.getItem("zeldaNotesLayer") || "surface",
    hideDone: localStorage.getItem("zeldaNotesHideDone") === "1",
    spoilerFree: localStorage.getItem("zeldaNotesSpoilerFree") === "1",
    followLink: false,
    dropNoteMode: false,
    pendingNoteCoords: null,
    search: "",
    activeCats: loadActiveCats(),
    selectedItem: null,
    selectedNote: null,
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
    if (Object.prototype.hasOwnProperty.call(state.overrides, item.id)) {
      return Boolean(state.overrides[item.id]);
    }
    return state.doneSet.has(item.id);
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
    state.items = [...state.stockItems, ...state.modItems.filter((it) => on.has(it.mod))];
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
    if (!state.voiceOn) return;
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
    const q = state.search.trim().toLowerCase();

    for (const item of state.items) {
      if (item.layer !== state.layer) continue;
      if (!state.activeCats.has(item.cat)) continue;
      const done = isDone(item);
      if (state.hideDone && done) continue;
      if (q && !item.name.toLowerCase().includes(q) && !(item.region || "").toLowerCase().includes(q)) {
        continue;
      }

      const catMeta = CAT_META[item.cat] || { color: "#d9b468", radius: 5 };
      const meta = item.color ? { ...catMeta, color: item.color } : catMeta;
      const isSelected = state.selectedItem && state.selectedItem.id === item.id;
      const masked = state.spoilerFree && !done;
      const m = L.circleMarker([item.z, item.x], {
        renderer: canvasRenderer,
        interactive: false, // taps are matched to the nearest marker in selectAtPoint
        radius: drawnGrowth + (isSelected ? meta.radius + 3 : masked ? 4 : meta.radius),
        color: isSelected ? "#ffffff" : done ? "#3b4c58" : masked ? "#8ea1b0" : meta.color,
        weight: isSelected ? 2.5 : 1.3,
        fillColor: done ? "#26333d" : masked ? "#354654" : meta.color,
        fillOpacity: done ? 0.32 : masked ? 0.55 : 0.85,
      });
      drawnItems.push(item);
      markerLayerGroup.addLayer(m);
    }
  }

  function renderNoteMarkers() {
    if (!map || !noteLayerGroup) return;
    noteLayerGroup.clearLayers();
    const q = state.search.trim().toLowerCase();
    for (const n of state.notes) {
      if (n.layer !== state.layer) continue;
      if (q && !n.title.toLowerCase().includes(q) && !n.body.toLowerCase().includes(q)) continue;
      const icon = L.divIcon({
        className: "note-pin",
        html: `<div style="width:14px;height:14px;margin:13px;transform:rotate(45deg);background:#f2d58b;border:2px solid #0b1116;box-shadow:0 0 8px rgba(242,213,139,0.7)"></div>`,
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

  // Story requirement and the rest of the outfit, for mod chests.
  function modChestText(item) {
    if (!item.mod) return "";
    const parts = [];
    if (item.note) parts.push(`${item.note}.`);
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
    state.selectedItem = item;
    state.selectedNote = null;
    const meta = CAT_META[item.cat] || { label: item.cat };
    $("detail-cat").textContent = meta.label;
    $("detail-name").textContent = itemDisplayName(item);
    $("detail-coords").textContent =
      `${item.layer.toUpperCase()} • X: ${item.x.toFixed(0)}, Y: ${item.y.toFixed(0)}, Z: ${item.z.toFixed(0)}` +
      (item.region ? ` • ${item.region}` : "");
    const extra = modChestText(item);
    $("detail-body").textContent = extra;
    $("detail-body").classList.toggle("hidden", !extra);
    $("btn-detail-toggle").classList.remove("hidden");
    $("btn-detail-delete").classList.add("hidden");
    $("btn-detail-toggle").textContent = isDone(item) ? "Mark Incomplete" : "Mark Complete";
    $("detail-sheet").classList.remove("hidden");
    renderMapMarkers();
  }

  function openNoteDetail(note) {
    state.selectedNote = note;
    state.selectedItem = null;
    $("detail-cat").textContent = `Map Note • ${note.tag}`;
    $("detail-name").textContent = note.title;
    $("detail-coords").textContent = `${note.layer.toUpperCase()} • X: ${note.x.toFixed(0)}, Z: ${note.z.toFixed(0)}`;
    if (note.body) {
      $("detail-body").textContent = note.body;
      $("detail-body").classList.remove("hidden");
    } else {
      $("detail-body").classList.add("hidden");
    }
    $("btn-detail-toggle").classList.add("hidden");
    $("btn-detail-delete").classList.remove("hidden");
    $("detail-sheet").classList.remove("hidden");
  }

  function closeDetail() {
    state.selectedItem = null;
    state.selectedNote = null;
    $("detail-sheet").classList.add("hidden");
    renderMapMarkers();
  }

  function openNoteModal(coords) {
    $("note-modal-coords").textContent = `${coords.layer.toUpperCase()} • X: ${coords.x.toFixed(0)}, Z: ${coords.z.toFixed(0)}`;
    $("note-title").value = "";
    $("note-body").value = "";
    $("note-modal").classList.remove("hidden");
    $("note-title").focus();
  }

  function startNavigation(target) {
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
      if (btnFollow) btnFollow.classList.remove("active");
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

  function renderPlayerAndNav() {
    if (map) {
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
      $("nav-hud-name").textContent = t.cat ? itemDisplayName(t) : t.title;
      $("nav-hud-meta").textContent = `${dist} m ${cardinalDir(deg)}${elevTag} • ${t.layer.toUpperCase()}`;
      $("nav-hud-arrow").style.transform = `rotate(${deg.toFixed(0)}deg)`;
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
    for (const item of state.items) {
      if (item.layer !== state.layer) continue;
      if (!state.activeCats.has(item.cat)) continue;
      if (isDone(item)) continue;
      const d = distance2D(state.player, item);
      if (d < bestDist) {
        bestDist = d;
        best = item;
      }
    }
    if (!best) {
      alert("No uncollected items match your current filters on this layer!");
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
        <span class="filter-dot" style="background:${meta.color}"></span>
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

  function handleLiveMemory(live) {
    if (!live) return;
    const action = live.memory_action || null;
    const mid = live.active_memory_id !== undefined ? live.active_memory_id : null;
    const changed = action !== state.memoryAction || mid !== state.activeMemoryId;
    state.memoryAction = action;
    state.activeMemoryId = mid;

    const banner = $("voice-memory-banner");
    const titleEl = $("voice-memory-title");
    const statusEl = $("voice-memory-status");

    if (action === "play" && mid !== null) {
      const key = `id_${mid}`;
      if (!state.heardVoices.has(key)) {
        state.heardVoices.add(key);
        localStorage.setItem("zeldaNotesVoices", JSON.stringify([...state.heardVoices]));
      }
      if (changed) {
        state.dismissedMemoryId = null;
        speakGuidance(`Voice memory ${mid} triggered`, true);
      }
      if (titleEl) titleEl.textContent = `Voice Memory #${mid}`;
      if (banner) banner.classList.toggle("hidden", state.dismissedMemoryId === mid);
      if (statusEl) statusEl.textContent = `Live trigger active: Voice Memory #${mid} (from Switch 2 bridge).`;
      if (changed) renderVoiceMemories();
    } else {
      if (banner) banner.classList.add("hidden");
      if (changed) {
        if (statusEl) {
          statusEl.textContent =
            "Quick tracker for Switch 2 Edition Voice Memories across Sky, Surface, and Depths. Live triggers from the in-game bridge highlight here when activated.";
        }
        renderVoiceMemories();
      }
    }
  }

  function renderVoiceMemories() {
    const el = $("voice-memories-list");
    if (!el) return;
    el.innerHTML = "";
    const dynamicIds = [...state.heardVoices]
      .filter((k) => typeof k === "string" && k.startsWith("id_"))
      .map((k) => ({ id: k, num: Number(k.slice(3)), name: `Memory #${k.slice(3)}`, layer: "live" }))
      .sort((a, b) => a.num - b.num);
    const list = [...dynamicIds, ...VOICE_MEMORY_SAMPLE];
    for (const vm of list) {
      const heard = state.heardVoices.has(vm.id);
      const isActive = state.memoryAction === "play" && state.activeMemoryId !== null && vm.id === `id_${state.activeMemoryId}`;
      const chip = document.createElement("div");
      chip.className = "voice-chip" + (heard ? " heard" : "") + (isActive ? " active" : "");

      const mainBtn = document.createElement("button");
      mainBtn.style.cssText = "background:none;border:0;color:inherit;text-align:left;flex:1;padding:0;cursor:pointer;display:flex;flex-direction:column;gap:2px;";
      mainBtn.innerHTML = `<span style="font-weight:600;">${vm.name}</span><span style="font-size:10px;opacity:0.75;">${isActive ? "▶ LIVE" : vm.layer.toUpperCase()}${vm.x !== undefined ? " • Tap to Navigate" : ""}</span>`;
      mainBtn.addEventListener("click", () => {
        if (vm.x !== undefined && vm.z !== undefined) {
          switchTab("nav");
          startNavigation({ title: vm.name, x: vm.x, z: vm.z, layer: vm.layer });
        }
      });

      const checkBtn = document.createElement("button");
      checkBtn.className = "icon-btn";
      checkBtn.style.cssText = "width:26px;height:26px;font-size:12px;flex-shrink:0;";
      checkBtn.title = heard ? "Mark unheard" : "Mark heard";
      checkBtn.textContent = heard ? "✓" : "○";
      checkBtn.addEventListener("click", (e) => {
        e.stopPropagation();
        if (state.heardVoices.has(vm.id)) state.heardVoices.delete(vm.id);
        else state.heardVoices.add(vm.id);
        localStorage.setItem("zeldaNotesVoices", JSON.stringify([...state.heardVoices]));
        renderVoiceMemories();
      });

      chip.appendChild(mainBtn);
      chip.appendChild(checkBtn);
      el.appendChild(chip);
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
    list.innerHTML = "";
    if (!state.notes.length) {
      list.innerHTML = '<div class="muted">No custom map notes yet.</div>';
      return;
    }
    for (const n of state.notes) {
      const row = document.createElement("div");
      row.className = "check-row";
      row.innerHTML = `
        <div class="check-info">
          <div class="check-name">${n.title} <span class="badge">${n.tag}</span></div>
          <div class="check-meta">${n.layer.toUpperCase()} • X:${n.x.toFixed(0)} Z:${n.z.toFixed(0)} ${n.body ? "• " + n.body : ""}</div>
        </div>
        <button class="btn-secondary" style="padding:6px 10px;font-size:12px">Map</button>
        <button class="btn-danger" style="padding:6px 10px;font-size:12px">✕</button>
      `;
      row.querySelector(".btn-secondary").addEventListener("click", () => {
        switchTab("nav");
        setLayer(n.layer);
        if (map) map.setView([n.z, n.x], 6);
        openNoteDetail(n);
      });
      row.querySelector(".btn-danger").addEventListener("click", () => deleteNote(n.id));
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

  async function loadSharingData() {
    const [n, ib, ab, ph] = await Promise.all([
      fetch("/api/notes").then((r) => r.json()),
      fetch("/api/itembox").then((r) => r.json()),
      fetch("/api/autobuilds").then((r) => r.json()),
      fetch("/api/photos").then((r) => r.json()),
    ]);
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
        <input type="checkbox" ${done ? "checked" : ""} aria-label="Toggle ${item.name}" />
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
    rebuildItems();
    $("save-status-line").textContent = s.loaded && s.last_sync?.filename
      ? `Synced: ${s.last_sync.filename}`
      : "No save loaded • Tap Sync to pull from Switch 2";

    if (s.ftp_defaults) {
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
    renderPlayData();
    renderMapMarkers();
    renderPlayerAndNav();
    renderChecklist();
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
      noteModal.classList.add("hidden");
      return true;
    }
    const filterDrawer = $("filter-drawer");
    if (filterDrawer && !filterDrawer.classList.contains("hidden")) {
      filterDrawer.classList.add("hidden");
      return true;
    }
    const detailSheet = $("detail-sheet");
    if (detailSheet && !detailSheet.classList.contains("hidden")) {
      detailSheet.classList.add("hidden");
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
        headers: { "Content-Type": "application/octet-stream", "X-Filename": file.name },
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
      tile.addEventListener("click", () => switchTab(tile.dataset.goTab, tile.dataset.scroll || null));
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
      b.addEventListener("click", () => {
        document.querySelectorAll(".subtab-btn").forEach((x) => x.classList.toggle("active", x === b));
        $("subtab-my-notes").classList.toggle("hidden", b.dataset.subtab !== "my-notes");
        $("subtab-checklist").classList.toggle("hidden", b.dataset.subtab !== "checklist");
      });
    });
    document.querySelectorAll(".layer-btn").forEach((b) => b.addEventListener("click", () => setLayer(b.dataset.layer)));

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
    });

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
      if (target) startNavigation(target);
    });
    $("btn-detail-toggle").addEventListener("click", () => {
      if (!state.selectedItem) return;
      state.overrides[state.selectedItem.id] = !isDone(state.selectedItem);
      saveOverrides();
      openItemDetail(state.selectedItem);
      renderPlayData();
      renderChecklist();
    });
    $("btn-detail-delete").addEventListener("click", () => {
      if (state.selectedNote) deleteNote(state.selectedNote.id);
    });

    $("btn-drop-note").addEventListener("click", () => {
      state.dropNoteMode = !state.dropNoteMode;
      $("btn-drop-note").classList.toggle("active", state.dropNoteMode);
      $("btn-drop-note").textContent = state.dropNoteMode ? "Tap Map for Note" : "+ Note Pin";
    });
    $("btn-close-note-modal").addEventListener("click", () => $("note-modal").classList.add("hidden"));
    $("btn-cancel-note").addEventListener("click", () => $("note-modal").classList.add("hidden"));
    $("btn-save-note").addEventListener("click", async () => {
      if (!state.pendingNoteCoords) return;
      const title = $("note-title").value.trim() || "Map Note";
      const body = $("note-body").value.trim();
      const tag = $("note-tag").value;
      await fetch("/api/notes", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ title, body, tag, ...state.pendingNoteCoords }),
      });
      $("note-modal").classList.add("hidden");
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
      state.navTarget = null;
      state.navArrived = false;
      state.lastNavBucket = null;
      state.lastNavLayerWarn = null;
      renderPlayerAndNav();
    });
    $("btn-dismiss-memory").addEventListener("click", () => {
      state.dismissedMemoryId = state.activeMemoryId;
      $("voice-memory-banner").classList.add("hidden");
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
    $("btn-test-gps").addEventListener("click", () => {
      state.testGps = !state.testGps;
      $("btn-test-gps").classList.toggle("active", state.testGps);
      $("btn-test-gps").textContent = state.testGps ? "Test GPS: Tap Map" : "Test GPS: Off";
      if (state.testGps) {
        state.player.active = true;
        renderPlayerAndNav();
      }
    });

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
      $(id).addEventListener("input", renderChecklist);
      $(id).addEventListener("change", renderChecklist);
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

    let [itemsResp, stateResp] = await Promise.all([fetch("/api/items"), fetch("/api/state")]);
    if (stateResp.status === 401 || itemsResp.status === 401) {
      const entered = window.prompt("Enter the 6-digit pairing code shown on your Mac (Sync tab -> Pair Phone / Android):");
      if (entered && entered.trim()) {
        const pr = await fetch("/api/pair", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ code: entered.trim() }),
        });
        if (pr.ok) {
          [itemsResp, stateResp] = await Promise.all([fetch("/api/items"), fetch("/api/state")]);
        }
      }
    }
    if (!stateResp.ok || !itemsResp.ok) {
      $("save-status-line").textContent = "Device not paired — generate a 6-digit pairing code on your Mac";
      return;
    }
    state.stockItems = await itemsResp.json();
    const overlay = await fetch("/api/mods").then((r) => (r.ok ? r.json() : null)).catch(() => null);
    state.mods = overlay?.mods || [];
    const modById = new Map(state.mods.map((m) => [m.id, m]));
    // The mod name takes the region slot, so it shows in details and is searchable.
    state.modItems = (overlay?.items || []).map((it) => ({ ...it, region: modById.get(it.mod).name, color: modById.get(it.mod).color }));
    applyServerState(await stateResp.json());
    await loadSharingData();
    const onboardEl = $("onboarding-modal");
    if (onboardEl && !localStorage.getItem("zeldaNotesPairedOnce") && !(state.player.packet_count > 0)) {
      onboardEl.classList.remove("hidden");
    }

    setInterval(async () => {
      if (state.testGps) return;
      try {
        const live = await fetch("/api/live").then((r) => r.json());
        if (live.save_ts && live.save_ts !== state.lastSaveTs) {
          state.lastSaveTs = live.save_ts;
          const st = await fetch("/api/state").then((r) => r.json());
          applyServerState(st);
        }
        if (live.sharing_rev && live.sharing_rev !== state.lastSharingRev) {
          const prev = state.lastSharingRev;
          state.lastSharingRev = live.sharing_rev;
          if (prev !== null) {
            await loadSharingData();
          }
        }
        if (live.active && live.source !== "save_pos") {
          setPlayerPos(live, false);
        } else {
          state.player = { ...state.player, ...live };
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
      } catch (_) {}
    }, 1000);
  }

  boot().catch(console.error);
})();
