// Nearest Chests: the closest unopened TOTK chests, fed by the Link Notes bridge.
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

constexpr size_t Rows = 15, LaterRows = 4;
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

int layerFilter() { return g_settings.onlyLayer ? g_model.layer : -1; }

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
        m_target = g_model.havePos() ? g_model.guide.pick(g_model.table, g_model.open, g_model.pos, layerFilter()) : -1;
        m_door = m_target >= 0 ? m_way.step(g_model.table, m_target, g_model.pos) : -1;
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

    // What the panel shows right now.
    Panel panel(u64 now) const {
        Panel p;
        p.back = tsl::gfx::Renderer::a(tsl::Color(0x0, 0x0, 0x0, 0xB)).rgba;
        p.text = tsl::gfx::Renderer::a(tsl::Color(0xF, 0xF, 0xF, 0xF)).rgba;
        p.small = tsl::gfx::Renderer::a(tsl::Color(0xB, 0xB, 0xB, 0xF)).rgba;
        p.accent = tsl::gfx::Renderer::a(g_model.live ? g_settings.arrowColor() : tsl::Color(0x9, 0x9, 0x9, 0xF)).rgba;
        const bool opened = g_model.justOpened >= 0 && now / 1000000ULL - g_model.justOpenedAt < 6000;
        if (opened) p.hint = std::string("Opened: ") + g_model.table.text(g_model.table.all[g_model.justOpened].name);
        else if (now - m_start < 8'000'000'000ULL) p.hint = "Ultrahand combo: back to the list";
        if (m_target < 0) {
            p.name = g_model.haveState && g_model.havePos() ? "No chests left here" : g_model.status();
            return p;
        }
        const chests::Chest &c = g_model.table.all[m_target];
        const chests::Vec3 to = m_door >= 0 ? c.door[m_door] : chests::Vec3{c.x, c.y, c.z};
        const float dist = chests::distance(g_model.pos, to);
        p.arrow = true;
        p.turn = chests::bearing(m_glide.pos(), to) - (g_settings.turnArrow ? m_glide.way() : 0.f);
        p.name = g_model.table.text(c.name);
        p.across = acrossText(to);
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
            r->drawString(p.name, false, x + 16, y + 50, 17, text);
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
    int m_target = -1, m_door = -1;
    chests::WayIn m_way;
    bool m_released = false;
    u64 m_start = 0, m_frame = 0, m_game = 0, m_lastLook = 0, m_lastMove = 0;
    int m_gone = 0;
    chests::Glide m_glide;
    Repaint m_repaint;
};

class SettingsGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Nearest Chests", "Settings");
        auto *list = new tsl::elm::List();

        list->addItem(new tsl::elm::CategoryHeader("Which chests"));
        toggle(list, "Only the layer I'm on", g_settings.onlyLayer);
        list->addItem(paragraph({"Layers are the Sky, the Surface and the Depths.", "Off: chests on every layer are listed."}), 60);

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

    static void toggle(tsl::elm::List *list, const char *text, bool &value) {
        auto *item = new tsl::elm::ToggleListItem(text, value);
        item->setStateChangedListener([&value](bool on) {
            value = on;
            g_settings.save();
        });
        list->addItem(item);
    }
};

class ChestGui : public tsl::Gui {
public:
    explicit ChestGui(uint16_t index) : m_index(index) {}

    tsl::elm::Element *createUI() override {
        const chests::Chest &c = g_model.table.all[m_index];
        auto *frame = new tsl::elm::OverlayFrame("Nearest Chests", APP_VERSION);
        auto *list = new tsl::elm::List();
        list->addItem(new tsl::elm::CategoryHeader(g_model.table.text(c.name)));
        auto *go = new tsl::elm::ListItem("Guide me here");
        go->setClickListener([index = m_index](u64 keys) {
            if (!(keys & HidNpadButton_A) || !isThere(index)) return false;
            g_model.guide.pin(index);
            tsl::changeTo<GpsGui>();
            return true;
        });
        list->addItem(go);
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
        const bool opened = g_model.haveState && g_model.state.isOpen(c.guid);
        m_dist->setValue(opened ? "Opened" : !isThere(m_index) ? "Not there yet" : meters(chests::across(g_model.pos, c)));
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
    tsl::elm::ListItem *m_dist = nullptr, *m_dir = nullptr, *m_height = nullptr, *m_in = nullptr;
    Every m_every;
};

class MainGui : public tsl::Gui {
public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Nearest Chests", APP_VERSION);
        auto *list = new tsl::elm::List();
        list->addItem(m_status = new tsl::elm::CategoryHeader(g_model.status()));
        list->addItem(paragraph({"Mod, Old Map and Sage's Will chests you", "haven't opened yet, closest first."}), 56);
        list->addItem(link<GpsGui>("Start GPS", "to the closest"));
        list->addItem(link<SettingsGui>("Settings", ""));
        list->addItem(m_count = new tsl::elm::CategoryHeader("Chests"));
        for (size_t i = 0; i < Rows; i++) {
            auto *row = m_rows[i] = new tsl::elm::ListItem("-");
            row->setClickListener([this, i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= m_hits.size()) return false;
                tsl::changeTo<ChestGui>(m_hits[i].index);
                return true;
            });
            list->addItem(row);
        }
        list->addItem(new tsl::elm::CategoryHeader("Not there yet"));
        list->addItem(paragraph({"These appear later in the story.", "Pick one to see when."}), 56);
        for (size_t i = 0; i < LaterRows; i++) {
            auto *row = m_later[i] = new tsl::elm::ListItem("-");
            row->setClickListener([i](u64 keys) {
                if (!(keys & HidNpadButton_A) || i >= g_model.later.size()) return false;
                tsl::changeTo<ChestGui>(g_model.later[i]);
                return true;
            });
            list->addItem(row);
        }
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
        for (size_t i = 0; i < LaterRows; i++)
            m_later[i]->setText(i < g_model.later.size() ? g_model.table.text(g_model.table.all[g_model.later[i]].name) : "-");
        m_status->setText(g_model.status());
        const int layer = layerFilter();
        size_t left = 0;
        for (uint16_t i : g_model.open) left += layer < 0 || g_model.table.all[i].layer == layer;
        m_count->setText(!g_model.haveState ? std::string("Chests")
                         : std::to_string(left) + " left " + (layer < 0 ? "on all layers" : LayerPhrase[layer]));
        m_hits.clear();
        if (g_model.havePos()) m_hits = chests::nearest(g_model.table, g_model.open, g_model.pos, Rows, layer);
        for (size_t i = 0; i < Rows; i++) {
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
    template <typename G>
    static tsl::elm::ListItem *link(const char *text, const char *value) {
        auto *item = new tsl::elm::ListItem(text, value);
        item->setClickListener([](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_model.guide.unpin();
            tsl::changeTo<G>();
            return true;
        });
        return item;
    }

    tsl::elm::CategoryHeader *m_status = nullptr, *m_count = nullptr;
    tsl::elm::ListItem *m_rows[Rows] = {}, *m_later[LaterRows] = {};
    std::vector<chests::Hit> m_hits;
    Every m_every;
};

class ChestOverlay : public tsl::Overlay {
public:
    void initServices() override {
        g_settings.load();
        g_model.init();
    }
    void exitServices() override { g_model.exit(); }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<MainGui>(); }
};

} // namespace

int main(int argc, char **argv) {
    return tsl::loop<ChestOverlay>(argc, argv);
}
