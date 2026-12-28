// Link Notes on the Switch: leads to the next step of a TOTK quest or to the closest unopened chest.
// Fed by the Link Notes bridge.
#define TESLA_INIT_IMPL
#include <tesla.hpp>

#include "model.hpp"
#include "repaint.hpp"
#include "settings.hpp"

// Exceptions are off; drop the unwinder to save space (as Ultrahand and sys-clk do).
extern "C" {
void __wrap___cxa_throw(void *, void *, void (*)(void *)) { abort(); }
void __wrap__Unwind_Resume() {}
void __wrap___gxx_personality_v0() {}
}

namespace {

constexpr size_t Rows = 15, NearRowCount = 6, StartRows = 15;
// Sections of the chest list, in the order of chests::Kind: title, one of them, several.
constexpr struct { const char *title, *one, *many; } Sections[] = {
    {"All Chests", "chest", "chests"},
    {"Outfits", "outfit", "outfits"},
    {"Weapons & Shields", "weapon", "weapons"},
    {"Old Maps", "Old Map", "Old Maps"},
    {"Sage's Wills", "Sage's Will", "Sage's Wills"},
    {"Other Chests", "other chest", "other chests"},
    {"Addison Signs", "Addison sign", "Addison signs"},
};
static_assert(std::size(Sections) == chests::KindCount);
constexpr const char *LayerName[] = {"Surface", "Sky", "Depths"};
constexpr const char *LayerPhrase[] = {"on the Surface", "in the Sky", "in the Depths"};

std::string meters(float d) { return std::to_string(std::lround(d)) + "m"; }

// How far to climb or go down: "\u2193 57m".
template <typename P> // a Chest or a Vec3
std::string heightText(const P &to) {
    const float up = to.y - g_model.pos.y;
    return std::fabs(up) < 2.f ? "level" : (up > 0 ? "\u2191 " : "\u2193 ") + meters(std::fabs(up));
}

// Distance and direction on the map: "183m SW".
template <typename P>
std::string acrossText(const P &to) { return meters(chests::across(g_model.pos, to)) + " " + chests::compass(g_model.pos, to); }

chests::Vec3 at(const quests::Place &p) { return {p.x, p.y, p.z}; }

std::string questHeight(const quests::Place &p) { return p.y == 0 ? "" : heightText(p); }

int followedQuest() { return g_model.questByFlag(g_settings.goal); }

void follow(uint32_t flag, int only = Settings::Anything) { // flag 0: the closest thing, of one section or any
    if (g_settings.goal == flag && g_settings.only == only) return;
    g_settings.goal = flag;
    g_settings.only = only;
    g_settings.save();
}

// "Step 3 of 8", counted like the app: steps that only count something up are one.
std::string stepText(const quests::Quest &q) {
    switch (g_model.questState.status(q)) {
    case quests::Absent: return "Not in this game";
    case quests::Waiting: return "Can't be started yet";
    case quests::CanStart: return "Can be started";
    case quests::Done: return "Complete";
    default: break;
    }
    const quests::Step *s = g_model.questState.step(g_model.questTable, q);
    return s ? "Step " + std::to_string(s->shown) + " of " + std::to_string(s->of) : "Under way";
}

// What to do there: the person or place to visit and when, or who starts the quest.
std::string spotText(const quests::Quest &q, const quests::Spot &spot) {
    const quests::Table &t = g_model.questTable;
    const std::string when = spot.at->when ? std::string(", ") + t.text(spot.at->when) : ""; // someone who is only there at times
    if (g_model.questState.status(q) == quests::CanStart) return (q.who ? std::string("Starts with ") + t.text(q.who) : "Starts here") + when;
    if (!spot.part) return spot.at->name ? t.text(spot.at->name) + when : stepText(q);
    std::string s = t.text(spot.part->name);
    if (spot.own >= 0) return s + ": " + g_model.questName(spot.own);
    if (spot.part->when) s += std::string(", ") + t.text(spot.part->when);
    return s;
}

chests::Vec3 at(const koroks::Korok &k) { return {k.x, k.y, k.z}; }
chests::Vec3 at(const voices::Voice &v) { return {v.x, v.y, v.z}; }

int layerFilter() { return g_settings.onlyLayer ? g_model.layer : -1; }

// The bridge's copy of the choices: use it when the phone app changed them since, or give it ours.
void lookAtChoice(const LnChoicePacket &p) {
    choice::Choices c;
    switch (g_settings.shared.look(p, c)) {
    case choice::Shared::Take:
        if (c.goal != g_settings.goal || c.only != uint32_t(g_settings.only)) g_model.unpin();
        g_settings.take(c);
        g_model.questChanges++; // an open GPS or list has to look for its places again
        break;
    case choice::Shared::Send: g_model.send(g_settings.shared); break;
    default: break;
    }
}

// Runs its callback about three times a second, and at once on the first call.
class Every {
public:
    bool due() {
        const u64 now = armTicksToNs(armGetSystemTick());
        if (m_last && now - m_last < 300000000ULL) return false;
        m_last = now;
        return true;
    }

private:
    u64 m_last = 0;
};

tsl::elm::Element *paragraph(std::vector<std::string> lines) {
    return new tsl::elm::CustomDrawer([lines = std::move(lines)](tsl::gfx::Renderer *r, s32 x, s32 y, s32, s32) {
        for (size_t i = 0; i < lines.size(); i++)
            r->drawString(lines[i], false, x + 5, y + 22 + 21 * s32(i), 15, r->a(tsl::Color(0xB, 0xB, 0xB, 0xF)));
    });
}

    // Drawn in screen pixels: with the high-resolution setting on, those are finer than the layout's.
    void drawArrow(tsl::gfx::Renderer *r, float x, float y, float size, float turn, tsl::Color color) {
        const float scale = tsl::gfx::Renderer::hidpi() ? 1.5f : 1.f;
#if TSL_HIDPI
        tsl::gfx::Renderer::PhysGuard physical;
#endif
        arrow::draw(arrow::shape(arrow::Style(g_settings.style)), x * scale, y * scale, size * scale, turn, [&](s32 ax, s32 ay, s32 w, float cover) {
            const u8 alpha = u8(std::lround(color.a * cover));
            if (alpha) r->drawRect(ax, ay, w, 1, tsl::Color(color.r, color.g, color.b, alpha));
        });
    }

// The GPS panel. The game keeps the buttons; the Ultrahand combo comes back to the list.
class GpsGui;
void startGps();

// Menu row that skips what the GPS led to last and goes on to the next.
class SkipRow {
public:
    explicit SkipRow(tsl::elm::List *list) : m_item(new tsl::elm::ListItem("-")) {
        m_item->setClickListener([](u64 keys) {
            if (!(keys & HidNpadButton_A) || !ready()) return false;
            g_settings.skips.add(g_model.target.key);
            g_settings.saveSkips();
            g_model.unpin();
            startGps();
            return true;
        });
        list->addItem(m_item);
        refresh();
    }
    void refresh() { m_item->setText(ready() ? "Skip: " + g_model.target.name : "Nothing to skip yet"); }

private:
    static bool ready() { return g_model.target.key && !g_settings.skips.has(g_model.target.key); }
    tsl::elm::ListItem *m_item;
};

class GpsGui : public tsl::Gui {
public:
    GpsGui() {
        s_oldX = tsl::cfg::LayerPosX;
        s_oldEdge = ult::layerEdge;
        tsl::disableHiding = true;
        tsl::overrideBackButton = true;
        if (right()) {
            tsl::gfx::Renderer::get().setLayerPos(tsl::cfg::ScreenWidth - tsl::cfg::LayerWidth, 0);
            ult::layerEdge = 1280 - tsl::cfg::FramebufferWidth;
        } else {
            tsl::gfx::Renderer::get().setLayerPos(0, 0);
            ult::layerEdge = 0;
        }
        m_start = armTicksToNs(armGetSystemTick());
        m_game = runningGame();
    }

    bool logoActive() const override { return false; }

    tsl::elm::Element *createUI() override {
        return new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32, s32, s32, s32) { drawPanel(r); });
    }

    void update() override {
        // About 30 looks a second while Link moves or turns, and far fewer while he stands still,
        // to leave the CPU to the game. The panel is only drawn when it changes (see Repaint).
        svcSleepThread(armTicksToNs(armGetSystemTick()) - m_lastMove < 1'000'000'000ULL ? 12'000'000LL : 60'000'000LL);
        const chests::Vec3 pos = g_model.pos, front = g_model.front;
        g_model.poll();
        const u64 now = armTicksToNs(armGetSystemTick());
        if (chests::distance(pos, g_model.pos) > 0.02f || chests::distance(front, g_model.front) > 0.002f) m_lastMove = now;
        if (gameEnded(now)) {
            tsl::Overlay::get()->close();
            return;
        }
        m_glide.to(g_model.pos, g_model.front, m_frame ? float(now - m_frame) / 1e9f : 0.f);
        m_frame = now;
        m_quest = followedQuest();
        if (m_quest >= 0) {
            m_target = m_door = -1;
            questStop(now);
            remember();
            return;
        }
        noteStep(now);
        m_korok = -1;
        m_voice = -1;
        if (g_settings.only == Settings::Koroks || g_model.korokGuide.pinned()) {
            m_target = m_door = -1;
            m_korok = closestKorok();
            remember();
            return;
        }
        if (g_settings.only == Settings::Voices || g_model.voiceGuide.pinned()) {
            m_target = m_door = -1;
            m_voice = closestVoice();
            remember();
            return;
        }
        const std::vector<uint16_t> &open = g_model.openOf[g_settings.chestKind()];
        const bool any = g_settings.only == Settings::Anything && !g_model.guide.pinned();
        if (g_settings.skips.keys().empty() && !any) {
            m_target = g_model.havePos() ? g_model.guide.pick(g_model.table, open, g_model.pos, layerFilter()) : -1;
        } else {
            m_wanted.clear();
            for (uint16_t i : open)
                if (!g_settings.skips.has(g_model.table.all[i].guid) && (!any || g_settings.nearChests[g_model.table.kinds[i]])) m_wanted.push_back(i);
            m_target = g_model.havePos() ? g_model.guide.pick(g_model.table, m_wanted, g_model.pos, layerFilter()) : -1;
        }
        if (g_settings.only == Settings::Anything && g_model.havePos() && !(m_target >= 0 && g_model.guide.pinned())) closest();
        m_door = m_target >= 0 ? m_way.step(g_model.table, m_target, g_model.pos) : -1;
        remember();
    }

    bool handleInput(u64 keysDown, u64 keysHeld, const HidTouchState &, HidAnalogStickState, HidAnalogStickState) override {
        // Give the game its buttons only once the A press that started the GPS is over.
        if (!m_released && !((keysDown | keysHeld) & ALL_KEYS_MASK)) {
            m_released = true;
            tsl::hlp::requestForeground(false);
        }
        const u64 combo = tsl::cfg::launchCombo;
        if ((keysDown & combo) && ((keysDown | keysHeld) & combo) == combo) {
            const u32 x = s_oldX, edge = s_oldEdge;
            tsl::goBack(); // deletes this
            tsl::disableHiding = false;
            tsl::overrideBackButton = false;
            tsl::gfx::Renderer::get().setLayerPos(x, 0);
            ult::layerEdge = edge;
            tsl::hlp::requestForeground(true);
        }
        return true;
    }

private:
    static constexpr s32 W = 356, H = 88, Margin = 18;

    // Process id of the running game, 0 for none. Behind the HOME menu a game still counts as running.
    static u64 runningGame() {
        u64 pid = 0;
        return R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid)) ? pid : 0;
    }

    // The game this GPS was started in was closed. Looked at once a second, and twice to be sure.
    bool gameEnded(u64 now) {
        if (!m_game || now - m_lastLook < 1'000'000'000ULL) return false;
        m_lastLook = now;
        m_gone = runningGame() == m_game ? 0 : m_gone + 1;
        return m_gone >= 2;
    }

    static bool right() { return g_settings.corner == Settings::TopRight || g_settings.corner == Settings::BottomRight; }
    static bool top() { return g_settings.corner == Settings::TopRight || g_settings.corner == Settings::TopLeft; }

    // The place the followed quest leads to.
    void questStop(u64 now) {
        noteStep(now);
        if (m_changes != g_model.questChanges) {
            m_changes = g_model.questChanges;
            const quests::Quest &q = g_model.questTable.all[m_quest];
            m_spots = g_model.questState.spots(g_model.questTable, q);
            m_skipped = std::erase_if(m_spots, [&](const quests::Spot &s) {
                return g_settings.skips.has(quests::placeKey(g_model.questTable, g_model.questState, q, *s.at));
            }) > 0;
        }
        watch(m_quest);
        const quests::Spot *s = g_model.havePos() ? m_questGuide.pick(m_spots, g_model.pos) : nullptr;
        m_haveSpot = s != nullptr;
        if (s) m_spot = *s;
    }

    // Tells the menu what the panel leads to, so that it can be skipped there.
    void remember() const {
        const quests::Table &t = g_model.questTable;
        const uint64_t key = m_quest >= 0 ? (m_haveSpot ? quests::placeKey(t, g_model.questState, t.all[m_quest], *m_spot.at) : 0)
                             : m_korok >= 0 ? koroks::key(g_model.korokTable.all[m_korok])
                             : m_voice >= 0 ? voices::key(size_t(m_voice))
                             : m_target >= 0 ? g_model.table.all[m_target].guid : 0;
        if (key == g_model.target.key) return;
        g_model.target.key = key;
        if (!key) return;
        if (m_voice >= 0 && m_quest < 0) g_model.target.name = g_model.voiceTable.text(g_model.voiceTable.all[m_voice].nameOff);
        else if (m_korok >= 0 && m_quest < 0) g_model.target.name = "this korok";
        else if (m_quest < 0) g_model.target.name = g_model.table.text(g_model.table.all[m_target].name);
        else g_model.target.name = m_spot.part ? t.text(m_spot.part->name) : g_model.questName(m_quest);
    }

    // Remembers the quest on the panel and its step, to tell when it moves on.
    void watch(int quest) {
        m_watched = quest;
        m_step = g_model.questState.now(g_model.questTable.all[quest]);
    }
    void noteStep(u64 now) {
        if (m_watched < 0) return;
        const quests::Quest &q = g_model.questTable.all[m_watched];
        const uint32_t step = g_model.questState.now(q);
        if (step == m_step) return;
        m_step = step;
        m_steppedAt = now;
        m_stepHint = g_model.questState.status(q) == quests::Done ? std::string("Complete: ") + g_model.questName(m_watched) : "Next step: see Quests for what to do";
    }

    int closestKorok() {
        if (!g_model.havePos()) return -1;
        const std::vector<uint16_t> *left = &g_model.koroksLeft;
        if (!g_settings.skips.keys().empty()) {
            m_wanted.clear();
            for (uint16_t i : *left)
                if (!g_settings.skips.has(koroks::key(g_model.korokTable.all[i]))) m_wanted.push_back(i);
            left = &m_wanted;
        }
        return g_model.korokGuide.pick(g_model.korokTable, *left, g_model.pos, layerFilter());
    }

    int closestVoice() {
        if (!g_model.havePos()) return -1;
        const std::vector<uint16_t> *left = &g_model.voicesLeft;
        if (!g_settings.skips.keys().empty()) {
            m_wanted.clear();
            for (uint16_t i : *left)
                if (!g_settings.skips.has(voices::key(i))) m_wanted.push_back(i);
            left = &m_wanted;
        }
        return g_model.voiceGuide.pick(g_model.voiceTable, *left, g_model.pos, layerFilter());
    }

    // With nothing picked: the closest quest step, chest, korok or voice memory. m_target is the closest chest already.
    void closest() {
        const int layer = layerFilter();
        if (m_changes != g_model.questChanges || m_leadsLayer != layer) {
            m_changes = g_model.questChanges;
            m_leadsLayer = layer;
            m_leads.find(g_model.questTable, g_model.questState, layer, g_settings.skips);
        }
        const quests::Spot *s = g_settings.nearQuests ? m_questGuide.pick(m_leads.spots, g_model.pos) : nullptr;
        const int korok = g_settings.nearKoroks ? closestKorok() : -1;
        const int voice = g_settings.nearVoices ? closestVoice() : -1;
        const float none = quests::Closest::Nowhere;
        const float dist[] = {m_target >= 0 ? chests::distance(g_model.pos, g_model.table.all[m_target]) : none,
                              s ? quests::distance(g_model.pos, *s->at) : none,
                              korok >= 0 ? koroks::distance(g_model.pos, g_model.korokTable.all[korok]) : none,
                              voice >= 0 ? voices::distance(g_model.pos, g_model.voiceTable.all[voice]) : none};
        const int kind = m_closest.pick(dist);
        if (kind > 0) m_target = -1;
        if (kind == 2) m_korok = korok;
        if (kind == 3) m_voice = voice;
        if (kind != 1) return;
        m_quest = m_leads.quest[s - m_leads.spots.data()];
        m_spot = *s;
        m_haveSpot = true;
        watch(m_quest);
    }

    // The arrow, distance and height to a place.
    void lead(Panel &p, const chests::Vec3 &to) const {
        p.arrow = true;
        p.turn = chests::bearing(m_glide.pos(), to) - (g_settings.turnArrow ? m_glide.way() : 0.f);
        p.across = acrossText(to);
    }

    void questPanel(Panel &p) const {
        const quests::Quest &q = g_model.questTable.all[m_quest];
        const quests::Status status = g_model.questState.status(q);
        p.name = g_model.questName(m_quest);
        if (!g_model.haveQuests || !g_model.havePos()) {
            p.extra = g_model.haveState && !g_model.haveQuests ? g_model.lists.advice() : g_model.status();
        } else if (!m_haveSpot) {
            p.extra = m_skipped ? "Skipped for now" : status == quests::UnderWay ? "No fixed place for this step" : status == quests::CanStart ? "Where it starts isn't known" : stepText(q);
        } else {
            const chests::Vec3 to = at(*m_spot.at);
            const bool height = to.y != 0;
            lead(p, to);
            p.height = questHeight(*m_spot.at);
            p.extra = spotText(q, m_spot);
            p.extra = p.extra.substr(0, p.extra.find(';')); // the hours; the quest's page says where else
            if (!g_model.live) p.extra = "Position not live";
            else if (m_spot.at->layer != g_model.layer) p.extra = std::string("It's ") + LayerPhrase[m_spot.at->layer];
            else if (height && chests::across(g_model.pos, to) < 10.f && std::fabs(to.y - g_model.pos.y) >= 10.f)
                p.extra = to.y > g_model.pos.y ? "Right above you" : "Right below you";
        }
    }

    void korokPanel(Panel &p) const {
        const koroks::Korok &k = g_model.korokTable.all[m_korok];
        const chests::Vec3 to = at(k);
        lead(p, to);
        p.name = g_model.korokTable.name(m_korok);
        p.height = heightText(to);
        const bool friends = size_t(m_korok) >= g_model.korokTable.hidden;
        if (!g_model.live) p.extra = "Position not live";
        else if (int(k.layer) != g_model.layer) p.extra = std::string("It's ") + LayerPhrase[k.layer];
        else if (chests::distance(g_model.pos, to) < 10.f) p.extra = friends ? "Take it to its friend" : "You're here, look around";
        else if (chests::across(g_model.pos, to) < 10.f) p.extra = to.y > g_model.pos.y ? "Right above you" : "Right below you";
        else p.extra = friends ? "Wants to reach its friend" : "Hidden korok";
    }

    void voicePanel(Panel &p) const {
        const voices::Voice &v = g_model.voiceTable.all[m_voice];
        const chests::Vec3 to = at(v);
        lead(p, to);
        p.name = g_model.voiceTable.text(v.nameOff);
        p.height = heightText(to);
        char label[48];
        std::snprintf(label, sizeof(label), "%s #%03u", voices::Table::speakerName(v.speaker), unsigned(v.num));
        if (!g_model.live) p.extra = "Position not live";
        else if (int(v.layer) != g_model.layer) p.extra = std::string("It's ") + LayerPhrase[v.layer];
        else if (chests::distance(g_model.pos, to) < 18.f) p.extra = "You're here — listen on phone";
        else if (chests::across(g_model.pos, to) < 10.f) p.extra = to.y > g_model.pos.y ? "Right above you" : "Right below you";
        else p.extra = label;
    }

    // What the panel shows right now.
    Panel panel(u64 now) const {
        Panel p;
        p.back = tsl::gfx::Renderer::a(tsl::Color(0x0, 0x0, 0x0, 0xB)).rgba;
        p.text = tsl::gfx::Renderer::a(tsl::Color(0xF, 0xF, 0xF, 0xF)).rgba;
        p.small = tsl::gfx::Renderer::a(tsl::Color(0xB, 0xB, 0xB, 0xF)).rgba;
        p.accent = tsl::gfx::Renderer::a(g_model.live ? g_settings.arrowColor() : tsl::Color(0x9, 0x9, 0x9, 0xF)).rgba;
        const bool opened = g_model.justOpened >= 0 && now / 1000000ULL - g_model.justOpenedAt < 6000;
        const bool heardVoice = g_model.voiceHeard >= 0 && size_t(g_model.voiceHeard) < g_model.voiceTable.all.size() && now / 1000000ULL - g_model.voiceHeardAt < 6000;
        if (opened) p.hint = std::string(g_model.table.kinds[g_model.justOpened] == chests::Addison ? "Done: " : "Opened: ") + g_model.table.text(g_model.table.all[g_model.justOpened].name);
        else if (heardVoice) p.hint = std::string("Heard: ") + g_model.voiceTable.text(g_model.voiceTable.all[g_model.voiceHeard].nameOff);
        else if (g_model.korokFoundAt && now / 1000000ULL - g_model.korokFoundAt < 6000) p.hint = "Korok found";
        else if (m_steppedAt && now - m_steppedAt < 6'000'000'000ULL) p.hint = m_stepHint;
        else if (g_model.lists.differs()) p.hint = g_model.lists.advice();
        else if (now - m_start < 8'000'000'000ULL) p.hint = "Ultrahand combo: back to the list";
        if (m_quest >= 0) {
            questPanel(p);
            return p;
        }
        if (m_korok >= 0) {
            korokPanel(p);
            return p;
        }
        if (m_voice >= 0) {
            voicePanel(p);
            return p;
        }
        if (m_target < 0 && g_model.haveState && g_settings.only == Settings::Koroks && !g_model.haveKoroks) {
            p.name = g_model.lists.advice();
            return p;
        }
        if (m_target < 0) {
            p.name = g_settings.only == Settings::Voices && g_model.havePos() ? std::string("No voice memories left here")
                     : g_model.haveState && g_model.havePos() ? g_settings.only == Settings::Anything ? std::string(g_settings.nearOn() ? "Nothing left to find here" : "Everything is turned off")
                     : g_settings.only == Settings::Koroks ? std::string("No koroks left here") : std::string("No ") + Sections[g_settings.chestKind()].many + " left here" : g_model.status();
            if (g_model.haveState && g_model.havePos() && !g_settings.skips.keys().empty()) p.extra = "Skipped ones can be brought back";
            return p;
        }
        const chests::Chest &c = g_model.table.all[m_target];
        const chests::Vec3 to = m_door >= 0 ? c.door[m_door] : chests::Vec3{c.x, c.y, c.z};
        const float dist = chests::distance(g_model.pos, to);
        lead(p, to);
        p.name = g_model.table.text(c.name);
        p.height = heightText(to);
        p.extra = std::string("From ") + g_model.table.text(g_model.table.mods[c.mod].name);
        if (m_door >= 0) p.extra = std::string("Way in: ") + g_model.table.text(c.inside);
        else if (dist < 10.f) p.extra = "You're here, look around";
        else if (c.layer != g_model.layer) p.extra = std::string("It's ") + LayerPhrase[c.layer];
        else if (chests::across(g_model.pos, to) < 10.f) p.extra = to.y > g_model.pos.y ? "Right above you" : "Right below you";
        else if (c.inside) p.extra = std::string("Inside: ") + g_model.table.text(c.inside);
        if (!g_model.live) p.extra = "Position not live";
        return p;
    }

    void drawPanel(tsl::gfx::Renderer *r) {
        const u64 now = armTicksToNs(armGetSystemTick());
        const Panel p = panel(now);
        if (!m_repaint.due(p, now, tsl::notification && tsl::notification->isActive())) return;
        r->clearScreen();
        const s32 x = right() ? tsl::cfg::FramebufferWidth - W - Margin : Margin;
        const s32 y = top() ? Margin : tsl::cfg::FramebufferHeight - H - Margin;
        const tsl::Color back(p.back), text(p.text), small(p.small), accent(p.accent);
        r->drawRoundedRect(x, y, W, H, 12, back);
        if (!p.arrow) {
            r->drawString(r->limitStringLength(p.name, false, 17, W - 32), false, x + 16, y + (p.extra.empty() ? 50 : 38), 17, text);
            if (!p.extra.empty()) r->drawString(r->limitStringLength(p.extra, false, 15, W - 32), false, x + 16, y + 64, 15, small);
        } else {
            drawArrow(r, x + 42.f, y + H / 2.f, g_settings.style == arrow::Link ? 30.f : 32.f, p.turn, accent);
            const s32 tx = x + 84, room = W - 84 - 12;
            r->drawString(r->limitStringLength(p.name, false, 17, room), false, tx, y + 25, 17, text);
            const s32 used = r->drawString(p.across, false, tx, y + 53, 24, accent).first;
            r->drawString(p.height, false, tx + used + 18, y + 53, 24, text);
            r->drawString(r->limitStringLength(p.extra, false, 15, room), false, tx, y + 76, 15, small);
        }
        if (!p.hint.empty()) {
            const s32 hy = top() ? y + H + 8 : y - 38;
            r->drawRoundedRect(x, hy, W, 30, 8, back);
            r->drawString(r->limitStringLength(p.hint, false, 15, W - 28), false, x + 14, hy + 21, 15, text);
        }
    }

    static inline u32 s_oldX = 0, s_oldEdge = 0;
    int m_target = -1, m_door = -1, m_quest = -1, m_korok = -1, m_voice = -1;
    std::vector<quests::Spot> m_spots;
    quests::Guide m_questGuide;
    quests::Spot m_spot{};
    bool m_haveSpot = false, m_skipped = false;
    std::vector<uint16_t> m_wanted; // chests that are not skipped
    unsigned m_changes = ~0u;
    quests::Leads m_leads;
    quests::Closest m_closest;
    int m_leadsLayer = -2, m_watched = -1;
    std::string m_stepHint;
    uint32_t m_step = 0;
    u64 m_steppedAt = 0;
    chests::WayIn m_way;
    bool m_released = false;
    u64 m_start = 0, m_frame = 0, m_game = 0, m_lastLook = 0, m_lastMove = 0;
    int m_gone = 0;
    chests::Glide m_glide;
    Repaint m_repaint;
};

void startGps() { tsl::changeTo<GpsGui>(); }

// A setting to turn on or off.
void toggle(tsl::elm::List *list, const char *text, bool &value) {
    auto *item = new tsl::elm::ToggleListItem(text, value);
    item->setStateChangedListener([&value](bool on) {
        value = on;
        g_settings.save();
    });
    list->addItem(item);
}

// What counts when the GPS leads to whatever is closest.
class NearGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "What to lead to");
        auto *list = new tsl::elm::List();
        list->addItem(new tsl::elm::CategoryHeader("Start GPS leads to the closest"));
        toggle(list, "Quests", g_settings.nearQuests);
        toggle(list, "Koroks", g_settings.nearKoroks);
        toggle(list, "Voice Memories", g_settings.nearVoices);
        for (int k = 1; k < chests::KindCount; k++) toggle(list, Sections[k].title, g_settings.nearChests[k]);
        list->addItem(paragraph({"It goes from one to the next, whatever is closest.", "What is off still has its own section."}), 60);
        frame->setContent(list);
        return frame;
    }

    void update() override { g_model.poll(); }
};

class SettingsGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "Settings");
        auto *list = new tsl::elm::List();

        list->addItem(new tsl::elm::CategoryHeader("What to find"));
        toggle(list, "Only the layer I'm on", g_settings.onlyLayer);
        list->addItem(paragraph({"Layers are the Sky, the Surface and the Depths.", "Off: things on every layer are listed."}), 60);

        list->addItem(new tsl::elm::CategoryHeader("GPS"));
        toggle(list, "Arrow turns with Link", g_settings.turnArrow);
        list->addItem(paragraph({"On: up means the way Link is facing.", "Off: up is always north."}), 60);
        choice(list, "Screen corner", g_settings.corner, Settings::CornerCount, [](int i) { return Settings::CornerName[i]; });
        choice(list, "Arrow style", g_settings.style, arrow::StyleCount, [](int i) { return arrow::StyleName[i]; });
        choice(list, "Arrow color", g_settings.color, Settings::ColorCount, [](int i) { return Settings::Colors[i].name; });
        list->addItem(new tsl::elm::CustomDrawer([](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32) {
            drawArrow(r, x + w / 2.f, y + 50.f, 36.f, 0.6f, r->a(g_settings.arrowColor()));
        }), 100);
        frame->setContent(list);
        return frame;
    }

    void update() override { g_model.poll(); }

private:
    // A setting that goes to its next value with A.
    static void choice(tsl::elm::List *list, const char *text, int &value, int count, const char *(*name)(int)) {
        auto *item = new tsl::elm::ListItem(text, name(value));
        item->setClickListener([item, &value, count, name](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            value = (value + 1) % count;
            g_settings.save();
            item->setValue(name(value));
            return true;
        });
        list->addItem(item);
    }
};

class ChestGui : public tsl::Gui {
public:
    // only: what the GPS goes on with after this chest, see Settings::only.
    ChestGui(uint16_t index, int only) : m_index(index), m_only(only) {}

    tsl::elm::Element *createUI() override {
        const chests::Chest &c = g_model.table.all[m_index];
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", APP_VERSION);
        auto *list = new tsl::elm::List();
        list->addItem(new tsl::elm::CategoryHeader(g_model.table.text(c.name)));
        auto *go = new tsl::elm::ListItem("Guide me here");
        go->setClickListener([index = m_index, only = m_only](u64 keys) {
            if (!(keys & HidNpadButton_A) || !isThere(index)) return false;
            follow(0, only); // one goal, one arrow
            g_model.unpin();
            g_model.guide.pin(index);
            if (const uint64_t guid = g_model.table.all[index].guid; g_settings.skips.has(guid)) {
                g_settings.skips.drop(guid);
                g_settings.saveSkips();
            }
            tsl::changeTo<GpsGui>();
            return true;
        });
        list->addItem(go);
        m_skip = std::make_unique<SkipRow>(list);
        list->addItem(m_dist = new tsl::elm::ListItem("Distance"));
        list->addItem(m_dir = new tsl::elm::ListItem("Direction"));
        list->addItem(m_height = new tsl::elm::ListItem("Height"));
        list->addItem(new tsl::elm::ListItem("Layer", LayerName[c.layer]));
        if (c.inside) {
            list->addItem(new tsl::elm::ListItem("Inside", g_model.table.text(c.inside)));
            if (chests::known(c.door[0])) list->addItem(m_in = new tsl::elm::ListItem("Way in"));
        }
        list->addItem(new tsl::elm::ListItem("From", g_model.table.text(g_model.table.mods[c.mod].name)));
        if (c.note) list->addItem(paragraph({g_model.table.text(c.note)}), 40);
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
        const chests::Chest &c = g_model.table.all[m_index];
        m_skip->refresh();
        const bool opened = g_model.haveState && g_model.state.isOpen(c.guid);
        m_dist->setValue(opened ? (g_model.table.kinds[m_index] == chests::Addison ? "Done" : "Opened") : !isThere(m_index) ? "Not there yet" : meters(chests::across(g_model.pos, c)));
        m_dir->setValue(chests::compass(g_model.pos, c));
        m_height->setValue(heightText(c));
        if (m_in) {
            const chests::Vec3 &a = c.door[0], &b = c.door[1];
            const chests::Vec3 &in = chests::known(b) && chests::distance(g_model.pos, b) < chests::distance(g_model.pos, a) ? b : a;
            m_in->setValue(acrossText(in) + "  " + heightText(in));
        }
    }

private:
    static bool isThere(uint16_t index) { return g_model.state.isThere(g_model.table, g_model.table.all[index]); }

    uint16_t m_index;
    int m_only;
    std::unique_ptr<SkipRow> m_skip;
    tsl::elm::ListItem *m_dist = nullptr, *m_dir = nullptr, *m_height = nullptr, *m_in = nullptr;
    Every m_every;
};

// One quest: where to go now, what to do there, and what is left of the things to do one by one.
class QuestGui : public tsl::Gui {
public:
    explicit QuestGui(int index) : m_index(index) {}

    tsl::elm::Element *createUI() override {
        const quests::Table &t = g_model.questTable;
        const quests::Quest &q = t.all[m_index];
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "Quest");
        auto *list = new tsl::elm::List();
        list->addItem(new tsl::elm::CategoryHeader(g_model.questName(m_index)));
        auto *go = new tsl::elm::ListItem("Follow with the GPS");
        go->setClickListener([flag = t.flags[q.flag]](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            if (g_settings.goal != flag) {
                g_settings.skips.dropQuest(flag);
                g_settings.saveSkips();
            }
            follow(flag);
            tsl::changeTo<GpsGui>();
            return true;
        });
        list->addItem(go);
        list->addItem(m_stop = new tsl::elm::ListItem("-"));
        m_stop->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A) || followedQuest() != m_index) return false;
            follow(0);
            refresh();
            return true;
        });
        m_skip = std::make_unique<SkipRow>(list);
        list->addItem(m_step = new tsl::elm::ListItem("Now"));
        size_t lines = 3;
        for (int i = 0; i < q.steps; i++) lines = std::max(lines, quests::wrap(t.text(t.steps[q.firstStep + i].help), Letters).size());
        list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32, s32) {
            for (size_t i = 0; i < m_help.size(); i++)
                r->drawString(m_help[i], false, x + 5, y + 22 + 21 * s32(i), 15, r->a(tsl::Color(0xD, 0xD, 0xD, 0xF)));
        }), 21 * s32(lines) + 14);
        list->addItem(m_where = new tsl::elm::ListItem("Next place"));
        list->addItem(m_far = new tsl::elm::ListItem("Distance"));
        list->addItem(m_layer = new tsl::elm::ListItem("Layer"));
        if (q.mod) list->addItem(new tsl::elm::ListItem("From", t.text(q.mod)));
        if (g_model.questState.doingParts(t, q)) {
            list->addItem(new tsl::elm::CategoryHeader("To do, in any order"));
            for (int i = 0; i < q.parts; i++) {
                list->addItem(m_parts.emplace_back(new tsl::elm::ListItem(t.text(t.places[q.firstPart + i].name))));
            }
        }
        refresh();
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (m_every.due()) refresh();
    }

private:
    static constexpr size_t Letters = 44; // in a line of help

    void refresh() {
        const quests::Table &t = g_model.questTable;
        const quests::State &s = g_model.questState;
        const quests::Quest &q = t.all[m_index];
        const quests::Status status = s.status(q);
        m_skip->refresh();
        m_stop->setText(followedQuest() == m_index ? "Stop following" : "Not followed");
        m_step->setValue(stepText(q));
        if (m_changes != g_model.questChanges) {
            m_changes = g_model.questChanges;
            const quests::Step *step = s.step(t, q);
            std::string help = step ? t.text(step->help) : "";
            if (status == quests::CanStart) help = q.who ? std::string("Talk to ") + t.text(q.who) + " to start it." : "";
            else if (status == quests::UnderWay && help.empty()) help = "No written help for this step yet. Your adventure log in the game says what to do.";
            else if (status != quests::UnderWay) help.clear();
            m_help = quests::wrap(help, Letters);
            m_spots = s.spots(t, q);
        }
        for (size_t i = 0; i < m_parts.size(); i++) m_parts[i]->setValue(s.partDone(t, t.places[q.firstPart + i]) ? "Done" : "Left");
        const quests::Spot *spot = g_model.havePos() ? m_guide.pick(m_spots, g_model.pos) : nullptr;
        m_where->setValue(!spot ? "Not known" : spot->part ? t.text(spot->part->name) : m_spots.size() > 1 ? "Closest of " + std::to_string(m_spots.size()) : "");
        m_far->setValue(spot ? acrossText(*spot->at) + "  " + questHeight(*spot->at) : "-");
        m_layer->setValue(spot ? LayerName[spot->at->layer] : "-");
    }

    int m_index;
    tsl::elm::ListItem *m_stop = nullptr, *m_step = nullptr, *m_where = nullptr, *m_far = nullptr, *m_layer = nullptr;
    std::unique_ptr<SkipRow> m_skip;
    std::vector<tsl::elm::ListItem *> m_parts;
    std::vector<std::string> m_help;
    std::vector<quests::Spot> m_spots;
    quests::Guide m_guide;
    unsigned m_changes = ~0u;
    Every m_every;
};

// The quests under way, and the closest ones that can be started. In order of distance when it opens.
class QuestsGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "Quests");
        auto *list = new tsl::elm::List();
        std::vector<Row> started = rows(quests::UnderWay), ready = rows(quests::CanStart);
        list->addItem(new tsl::elm::CategoryHeader("Under way: " + std::to_string(started.size())));
        if (!g_model.haveQuests) list->addItem(g_model.lists.differs() ? paragraph({"Needs the matching bridge: the subsdk2", "from the same download as this overlay."})
                                                                      : paragraph({"Save your game once, so that Link Notes", "knows how far your quests are."}), 56);
        for (const Row &r : started) add(list, r);
        list->addItem(new tsl::elm::CategoryHeader("Can start now, closest first: " + std::to_string(ready.size())));
        if (ready.size() > StartRows) ready.resize(StartRows);
        for (const Row &r : ready) add(list, r);
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
        for (auto &[item, quest] : m_items) item->setValue(where(quest));
    }

private:
    struct Row { int quest; float dist; };

    static std::vector<Row> rows(quests::Status status) {
        std::vector<Row> out;
        for (size_t i = 0; g_model.haveQuests && i < g_model.questTable.all.size(); i++)
            if (g_model.questState.status(g_model.questTable.all[i]) == status) out.push_back({int(i), closest(int(i)).second});
        std::stable_sort(out.begin(), out.end(), [](const Row &a, const Row &b) { return a.dist < b.dist; });
        return out;
    }

    // The nearest place of a quest and how far it is; none and very far when no place is known.
    static std::pair<const quests::Place *, float> closest(int quest) {
        std::pair<const quests::Place *, float> best{nullptr, 1e9f};
        if (!g_model.havePos()) return best;
        for (const quests::Spot &s : g_model.questState.spots(g_model.questTable, g_model.questTable.all[quest]))
            if (const float d = quests::distance(g_model.pos, *s.at); d < best.second) best = {s.at, d};
        return best;
    }

    static std::string where(int quest) {
        const quests::Status status = g_model.questState.status(g_model.questTable.all[quest]);
        if (status == quests::Done) return "Complete";
        const quests::Place *p = closest(quest).first;
        if (!p) return "No fixed place";
        return acrossText(*p) + (p->layer == g_model.layer ? "" : std::string(" ") + LayerName[p->layer]);
    }

    void add(tsl::elm::List *list, const Row &r) {
        auto *item = new tsl::elm::ListItem(g_model.questName(r.quest), where(r.quest));
        item->setClickListener([quest = r.quest](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            tsl::changeTo<QuestGui>(quest);
            return true;
        });
        list->addItem(item);
        m_items.push_back({item, r.quest});
    }

    std::vector<std::pair<tsl::elm::ListItem *, int>> m_items;
    Every m_every;
};

// The setting that leads to one section, or to every chest.
int onlyKind(int kind) { return kind == chests::All ? int(Settings::AllChests) : kind == chests::Addison ? int(Settings::Addison) : kind; }

// The GPS to one korok, also when it was skipped before.
void guideToKorok(int index) {
    const uint64_t key = koroks::key(g_model.korokTable.all[index]);
    if (g_settings.skips.has(key)) {
        g_settings.skips.drop(key);
        g_settings.saveSkips();
    }
    g_model.unpin();
    g_model.korokGuide.pin(index);
    startGps();
}

// The GPS to one voice memory, also when it was skipped before.
void guideToVoice(int index) {
    const uint64_t key = voices::key(size_t(index));
    if (g_settings.skips.has(key)) {
        g_settings.skips.drop(key);
        g_settings.saveSkips();
    }
    g_model.unpin();
    g_model.voiceGuide.pin(index);
    startGps();
}

class VoiceGui : public tsl::Gui {
public:
    explicit VoiceGui(int index) : m_index(index) {}

    tsl::elm::Element *createUI() override {
        const voices::Voice &v = g_model.voiceTable.all[m_index];
        auto *frame = new tsl::elm::OverlayFrame("Voice Memory", g_model.voiceTable.text(v.nameOff));
        auto *list = new tsl::elm::List();
        char meta[64];
        std::snprintf(meta, sizeof(meta), "%s #%03u  (%s)", voices::Table::speakerName(v.speaker), unsigned(v.num), LayerName[v.layer]);
        list->addItem(new tsl::elm::CategoryHeader(meta));
        const char *place = g_model.voiceTable.text(v.placeOff);
        if (place[0]) list->addItem(paragraph({place}), 40);
        auto *go = new tsl::elm::ListItem("Start GPS to this memory");
        go->setClickListener([index = m_index](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            follow(0, Settings::Voices);
            guideToVoice(index);
            return true;
        });
        list->addItem(go);
        m_heard = new tsl::elm::ListItem(g_model.voiceState.isHeard(size_t(m_index)) ? "Mark unheard" : "Mark heard");
        m_heard->setClickListener([this](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_model.voiceState.toggle(size_t(m_index));
            g_model.voicesLeft = g_model.voiceState.left(g_model.voiceTable);
            g_settings.saveVoices(g_model.voiceState);
            g_model.sendVoices();
            m_heard->setText(g_model.voiceState.isHeard(size_t(m_index)) ? "Mark unheard" : "Mark heard");
            return true;
        });
        list->addItem(m_heard);
        frame->setContent(list);
        return frame;
    }

    void update() override { g_model.poll(); }

private:
    int m_index;
    tsl::elm::ListItem *m_heard = nullptr;
};

// Rows with the closest quests, chests, koroks and voice memories together.
class NearRows {
public:
    NearRows(tsl::elm::List *list, size_t count) {
        for (size_t i = 0; i < count; i++) {
            auto *row = m_rows.emplace_back(new tsl::elm::ListItem("-"));
            row->setClickListener([this, i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= m_near.size()) return false;
                if (m_near[i].kind == Korok) {
                    follow(0);
                    guideToKorok(m_near[i].index);
                } else if (m_near[i].kind == Voice) tsl::changeTo<VoiceGui>(m_near[i].index);
                else if (m_near[i].kind == Quest) tsl::changeTo<QuestGui>(m_near[i].index);
                else tsl::changeTo<ChestGui>(uint16_t(m_near[i].index), int(Settings::Anything));
                return true;
            });
            list->addItem(row);
        }
    }

    void refresh() {
        const int layer = layerFilter();
        m_near.clear();
        if (g_model.havePos()) {
            for (const chests::Hit &h : chests::nearest(g_model.table, chests::ofKinds(g_model.table, g_model.open, g_settings.nearChests), g_model.pos, m_rows.size() + g_settings.skips.keys().size(), layer)) {
                const chests::Chest &c = g_model.table.all[h.index];
                if (g_settings.skips.has(c.guid)) continue;
                m_near.push_back({Chest, h.index, h.dist, {c.x, c.y, c.z}, c.layer});
            }
            if (g_settings.nearKoroks)
                for (const koroks::Hit &h : koroks::nearest(g_model.korokTable, g_model.koroksLeft, g_model.pos, m_rows.size() + g_settings.skips.keys().size(), layer)) {
                    const koroks::Korok &k = g_model.korokTable.all[h.index];
                    if (!g_settings.skips.has(koroks::key(k))) m_near.push_back({Korok, h.index, h.dist, at(k), int(k.layer)});
                }
            if (g_settings.nearVoices)
                for (const voices::Hit &h : voices::nearest(g_model.voiceTable, g_model.voicesLeft, g_model.pos, m_rows.size() + g_settings.skips.keys().size(), layer)) {
                    const voices::Voice &v = g_model.voiceTable.all[h.index];
                    if (!g_settings.skips.has(voices::key(h.index))) m_near.push_back({Voice, h.index, h.dist, at(v), int(v.layer)});
                }
            m_leads.find(g_model.questTable, g_model.questState, layer, g_settings.skips);
            for (size_t i = 0; g_settings.nearQuests && i < m_leads.spots.size(); i++) { // each quest once, at its closest place
                const quests::Place &p = *m_leads.spots[i].at;
                const Near n{Quest, m_leads.quest[i], quests::distance(g_model.pos, p), at(p), p.layer};
                if (m_near.empty() || m_near.back().kind != Quest || m_near.back().index != n.index) m_near.push_back(n);
                else if (n.dist < m_near.back().dist) m_near.back() = n;
            }
            std::stable_sort(m_near.begin(), m_near.end(), [](const Near &a, const Near &b) { return a.dist < b.dist; });
            if (m_near.size() > m_rows.size()) m_near.resize(m_rows.size());
        }
        for (size_t i = 0; i < m_rows.size(); i++) {
            if (i >= m_near.size()) {
                m_rows[i]->setText("-");
                m_rows[i]->setValue("");
                continue;
            }
            const Near &n = m_near[i];
            m_rows[i]->setText(n.kind == Korok ? std::string(g_model.korokTable.name(n.index))
                             : n.kind == Voice ? std::string("Voice: ") + g_model.voiceTable.text(g_model.voiceTable.all[n.index].nameOff)
                             : n.kind == Quest ? std::string("Quest: ") + g_model.questName(n.index)
                             : g_model.table.text(g_model.table.all[n.index].name));
            m_rows[i]->setValue(acrossText(n.at) + (layer < 0 ? std::string(" ") + LayerName[n.layer] : ""));
        }
    }

private:
    enum Kind { Chest, Quest, Korok, Voice };
    struct Near { Kind kind; int index; float dist; chests::Vec3 at; int layer; };
    std::vector<tsl::elm::ListItem *> m_rows;
    std::vector<Near> m_near;
    quests::Leads m_leads;
};

// Rows with the closest chests of one section, kept up to date.
class ChestRows {
public:
    ChestRows(tsl::elm::List *list, int kind, size_t count) : m_kind(kind) {
        for (size_t i = 0; i < count; i++) {
            auto *row = m_rows.emplace_back(new tsl::elm::ListItem("-"));
            row->setClickListener([this, i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= m_hits.size()) return false;
                tsl::changeTo<ChestGui>(m_hits[i].index, onlyKind(m_kind));
                return true;
            });
            list->addItem(row);
        }
    }

    void refresh() {
        const int layer = layerFilter();
        m_hits.clear();
        if (g_model.havePos()) m_hits = chests::nearest(g_model.table, g_model.openOf[m_kind], g_model.pos, m_rows.size(), layer);
        for (size_t i = 0; i < m_rows.size(); i++) {
            if (i >= m_hits.size()) {
                m_rows[i]->setText("-");
                m_rows[i]->setValue("");
                continue;
            }
            const chests::Chest &c = g_model.table.all[m_hits[i].index];
            std::string where = acrossText(c) + "  " + heightText(c);
            if (layer < 0) where += std::string(" ") + LayerName[c.layer];
            m_rows[i]->setText(g_model.table.text(c.name));
            m_rows[i]->setValue(where);
        }
    }

private:
    int m_kind;
    std::vector<tsl::elm::ListItem *> m_rows;
    std::vector<chests::Hit> m_hits;
};

// "12 left on the Surface, 163 in all".
std::string leftText(int kind) {
    if (!g_model.haveState) return Sections[kind].title;
    const auto &open = g_model.openOf[kind];
    const int layer = layerFilter();
    const size_t here = std::count_if(open.begin(), open.end(), [&](uint16_t i) { return layer < 0 || g_model.table.all[i].layer == layer; });
    if (here == open.size()) return std::to_string(here) + " left";
    return std::to_string(here) + " left " + LayerPhrase[layer] + ", " + std::to_string(open.size()) + " in all";
}

// One section of the chests: follow the closest, or pick one.
class SectionGui : public tsl::Gui {
public:
    explicit SectionGui(int kind) : m_kind(kind) {}

    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", Sections[m_kind].title);
        auto *list = new tsl::elm::List();
        list->addItem(m_count = new tsl::elm::CategoryHeader(leftText(m_kind)));
        auto *go = new tsl::elm::ListItem(std::string("Follow the closest ") + Sections[m_kind].one);
        go->setClickListener([kind = m_kind](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_model.unpin();
            follow(0, onlyKind(kind));
            tsl::changeTo<GpsGui>();
            return true;
        });
        list->addItem(go);
        m_skip = std::make_unique<SkipRow>(list);
        m_rows = std::make_unique<ChestRows>(list, m_kind, Rows);
        const std::vector<uint16_t> later = chests::ofKind(g_model.table, g_model.later, m_kind);
        if (!later.empty()) {
            list->addItem(new tsl::elm::CategoryHeader("Not there yet"));
            list->addItem(paragraph({"These appear later in the story.", "Pick one to see when."}), 56);
        }
        for (uint16_t index : later) {
            auto *row = new tsl::elm::ListItem(g_model.table.text(g_model.table.all[index].name));
            row->setClickListener([index, kind = m_kind](u64 keys) {
                if (!(keys & HidNpadButton_A)) return false;
                tsl::changeTo<ChestGui>(index, onlyKind(kind));
                return true;
            });
            list->addItem(row);
        }
        m_rows->refresh();
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
        m_count->setText(leftText(m_kind));
        m_skip->refresh();
        m_rows->refresh();
    }

private:
    int m_kind;
    tsl::elm::CategoryHeader *m_count = nullptr;
    std::unique_ptr<ChestRows> m_rows;
    std::unique_ptr<SkipRow> m_skip;
    Every m_every;
};

class KoroksGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "Koroks");
        auto *list = new tsl::elm::List();
        list->addItem(m_count = new tsl::elm::CategoryHeader("Koroks"));
        auto *go = new tsl::elm::ListItem("Follow the closest korok");
        go->setClickListener([](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_model.unpin();
            follow(0, Settings::Koroks);
            startGps();
            return true;
        });
        list->addItem(go);
        m_skip = std::make_unique<SkipRow>(list);
        for (size_t i = 0; i < Rows; i++) {
            m_rows[i] = new tsl::elm::ListItem("-");
            m_rows[i]->setClickListener([this, i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= m_hits.size()) return false;
                follow(0, Settings::Koroks);
                guideToKorok(m_hits[i].index);
                return true;
            });
            list->addItem(m_rows[i]);
        }
        refresh();
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (m_every.due()) refresh();
    }

private:
    void refresh() {
        const koroks::Table &t = g_model.korokTable;
        const int layer = layerFilter();
        m_skip->refresh();
        m_hits.clear();
        if (g_model.havePos()) m_hits = koroks::nearest(t, g_model.koroksLeft, g_model.pos, Rows, layer);
        for (size_t i = 0; i < Rows; i++) {
            const koroks::Korok *k = i < m_hits.size() ? &t.all[m_hits[i].index] : nullptr;
            m_rows[i]->setText(k ? t.name(m_hits[i].index) : "-");
            m_rows[i]->setValue(k ? acrossText(at(*k)) + "  " + heightText(at(*k)) + (layer < 0 ? std::string(" ") + LayerName[k->layer] : "") : "");
        }
        if (!g_model.haveKoroks) return m_count->setText(std::string("Koroks: ") + g_model.lists.advice());
        const size_t all = g_model.koroksLeft.size();
        const size_t here = std::count_if(g_model.koroksLeft.begin(), g_model.koroksLeft.end(), [&](uint16_t i) { return layer < 0 || int(t.all[i].layer) == layer; });
        m_count->setText(std::to_string(here) + " left" + (here == all ? "" : std::string(" ") + LayerPhrase[layer] + ", " + std::to_string(all) + " in all"));
    }

    tsl::elm::CategoryHeader *m_count = nullptr;
    tsl::elm::ListItem *m_rows[Rows] = {};
    std::vector<koroks::Hit> m_hits;
    std::unique_ptr<SkipRow> m_skip;
    Every m_every;
};

class VoicesGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", "Voice Memories");
        auto *list = new tsl::elm::List();
        list->addItem(m_count = new tsl::elm::CategoryHeader("Voice Memories"));
        auto *go = new tsl::elm::ListItem("Follow the closest voice memory");
        go->setClickListener([](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_model.unpin();
            follow(0, Settings::Voices);
            startGps();
            return true;
        });
        list->addItem(go);
        m_skip = std::make_unique<SkipRow>(list);
        for (size_t i = 0; i < Rows; i++) {
            m_rows[i] = new tsl::elm::ListItem("-");
            m_rows[i]->setClickListener([this, i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= m_hits.size()) return false;
                tsl::changeTo<VoiceGui>(m_hits[i].index);
                return true;
            });
            list->addItem(m_rows[i]);
        }
        refresh();
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (m_every.due()) refresh();
    }

private:
    void refresh() {
        const voices::Table &t = g_model.voiceTable;
        const int layer = layerFilter();
        m_skip->refresh();
        m_hits.clear();
        if (g_model.havePos()) m_hits = voices::nearest(t, g_model.voicesLeft, g_model.pos, Rows, layer);
        for (size_t i = 0; i < Rows; i++) {
            const voices::Voice *v = i < m_hits.size() ? &t.all[m_hits[i].index] : nullptr;
            m_rows[i]->setText(v ? t.text(v->nameOff) : "-");
            m_rows[i]->setValue(v ? acrossText(at(*v)) + "  " + heightText(at(*v)) + (layer < 0 ? std::string(" ") + LayerName[v->layer] : "") : "");
        }
        if (!g_model.haveVoices) return m_count->setText("Voice data missing");
        const size_t all = g_model.voicesLeft.size();
        const size_t here = std::count_if(g_model.voicesLeft.begin(), g_model.voicesLeft.end(), [&](uint16_t i) { return layer < 0 || int(t.all[i].layer) == layer; });
        m_count->setText(std::to_string(here) + " left" + (here == all ? "" : std::string(" ") + LayerPhrase[layer] + ", " + std::to_string(all) + " in all"));
    }

    tsl::elm::CategoryHeader *m_count = nullptr;
    tsl::elm::ListItem *m_rows[Rows] = {};
    std::vector<voices::Hit> m_hits;
    std::unique_ptr<SkipRow> m_skip;
    Every m_every;
};

class MainGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Link Notes", APP_VERSION);
        auto *list = new tsl::elm::List();
        list->addItem(m_status = new tsl::elm::CategoryHeader(g_model.status()));
        list->addItem(m_gps = link("Start GPS", [] { g_model.unpin(); tsl::changeTo<GpsGui>(); }));
        list->addItem(m_near = link("What to lead to", [] { tsl::changeTo<NearGui>(); }));
        m_skip = std::make_unique<SkipRow>(list);
        list->addItem(m_back = link("Bring back skipped", [this] {
            g_settings.skips.clear();
            g_settings.saveSkips();
            showGoal();
        }));
        list->addItem(m_stop = link("-", [this] { follow(0); showGoal(); }));
        list->addItem(new tsl::elm::CategoryHeader("Find"));
        list->addItem(m_quests = link("Quests", [] { tsl::changeTo<QuestsGui>(); }));
        list->addItem(m_voices = link("Voice Memories", [] { tsl::changeTo<VoicesGui>(); }));
        list->addItem(m_koroks = link("Koroks", [] { tsl::changeTo<KoroksGui>(); }));
        for (int k : {6, 1, 2, 3, 4, 5, 0}) // all chests last
            list->addItem(m_sections[k] = link(Sections[k].title, [k] { tsl::changeTo<SectionGui>(k); }));
        list->addItem(new tsl::elm::CategoryHeader("Closest to you"));
        m_rows = std::make_unique<NearRows>(list, NearRowCount);
        list->addItem(new tsl::elm::CategoryHeader("More"));
        list->addItem(link("Settings", [] { tsl::changeTo<SettingsGui>(); }));
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
        m_status->setText(g_model.status());
        showGoal();
        if (g_model.haveQuests) {
            const auto &all = g_model.questTable.all;
            m_quests->setValue(std::to_string(std::count_if(all.begin(), all.end(), [](const quests::Quest &q) {
                return g_model.questState.status(q) == quests::UnderWay;
            })) + " under way");
        } else if (g_model.haveState) {
            m_quests->setValue(missing());
        }
        for (int k = 0; g_model.haveState && k < chests::KindCount; k++) m_sections[k]->setValue(std::to_string(g_model.openOf[k].size()) + " left");
        if (g_model.haveState) m_koroks->setValue(g_model.haveKoroks ? std::to_string(g_model.koroksLeft.size()) + " left" : missing());
        if (g_model.haveVoices) m_voices->setValue(std::to_string(g_model.voicesLeft.size()) + " left");
        m_rows->refresh();
    }

private:
    static const char *missing() { return g_model.lists.differs() ? "needs matching bridge" : "save once"; }

    void showGoal() {
        m_skip->refresh();
        const int on = g_settings.nearOn();
        m_near->setValue(on == Settings::NearCount ? "everything" : std::to_string(on) + " of " + std::to_string(Settings::NearCount));
        m_back->setValue(std::to_string(g_settings.skips.keys().size()));
        const int quest = followedQuest();
        const bool any = g_settings.only == Settings::Anything;
        const bool koroks = g_settings.only == Settings::Koroks;
        const bool voicesOnly = g_settings.only == Settings::Voices;
        const auto &section = Sections[g_settings.chestKind()];
        m_gps->setValue(quest >= 0 ? "to the quest" : any ? (on == Settings::NearCount ? "to whatever is closest" : "to the closest you chose") : std::string("to the closest ") + (voicesOnly ? "voice memory" : koroks ? "korok" : section.one));
        m_stop->setText(quest >= 0 ? std::string("Stop: ") + g_model.questName(quest)
                        : any ? "Nothing special followed" : std::string("Stop: only ") + (voicesOnly ? "voice memories" : koroks ? "koroks" : section.many));
    }

    template <typename F>
    static tsl::elm::ListItem *link(const char *text, F go) {
        auto *item = new tsl::elm::ListItem(text);
        item->setClickListener([go](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            go();
            return true;
        });
        return item;
    }

    tsl::elm::CategoryHeader *m_status = nullptr;
    tsl::elm::ListItem *m_gps = nullptr, *m_stop = nullptr, *m_back = nullptr, *m_near = nullptr, *m_quests = nullptr, *m_voices = nullptr, *m_koroks = nullptr, *m_sections[chests::KindCount] = {};
    std::unique_ptr<NearRows> m_rows;
    std::unique_ptr<SkipRow> m_skip;
    Every m_every;
};

class ChestOverlay : public tsl::Overlay {
public:
    void initServices() override {
        g_settings.load();
        g_settings.loadVoices(g_model.voiceState);
        g_settings.onShared = [] { g_model.send(g_settings.shared); };
        g_model.onChoice = lookAtChoice;
        g_model.onVoices = [](const LnVoicePacket &, int) { g_settings.saveVoices(g_model.voiceState); };
        g_model.init();
    }
    void exitServices() override { g_model.exit(); }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<MainGui>(); }
};

} // namespace

int main(int argc, char **argv) {
    return tsl::loop<ChestOverlay>(argc, argv);
}
