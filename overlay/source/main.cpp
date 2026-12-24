// Nearest Chests: the closest unopened TOTK chests, fed by the Link Notes bridge.
#define TESLA_INIT_IMPL
#include <tesla.hpp>

#include "model.hpp"
#include "settings.hpp"

// Exceptions are off; drop the unwinder to save space (as Ultrahand and sys-clk do).
extern "C" {
void __wrap___cxa_throw(void *, void *, void (*)(void *)) { abort(); }
void __wrap__Unwind_Resume() {}
void __wrap___gxx_personality_v0() {}
}

namespace {

constexpr size_t Rows = 15;
constexpr const char *LayerName[] = {"Surface", "Sky", "Depths"};
constexpr const char *LayerPhrase[] = {"on the Surface", "in the Sky", "in the Depths"};

std::string meters(float d) { return std::to_string(std::lround(d)) + "m"; }

std::string heightText(const chests::Chest &c) {
    const float up = c.y - g_model.pos.y;
    return std::fabs(up) < 3.f ? "level with you" : meters(std::fabs(up)) + (up > 0 ? " above" : " below");
}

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
    }

    bool logoActive() const override { return false; }

    tsl::elm::Element *createUI() override {
        return new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32, s32, s32, s32) { drawPanel(r); });
    }

    void update() override {
        svcSleepThread(50'000'000ULL); // about 15 frames a second is plenty and leaves the CPU to the game
        g_model.poll();
        m_target = g_model.havePos() ? g_model.guide.pick(g_model.table, g_model.open, g_model.pos, layerFilter()) : -1;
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
    static constexpr s32 W = 330, H = 88, Margin = 18;

    static bool right() { return g_settings.corner == Settings::TopRight || g_settings.corner == Settings::BottomRight; }
    static bool top() { return g_settings.corner == Settings::TopRight || g_settings.corner == Settings::TopLeft; }

    void drawPanel(tsl::gfx::Renderer *r) {
        r->clearScreen();
        const s32 x = right() ? tsl::cfg::FramebufferWidth - W - Margin : Margin;
        const s32 y = top() ? Margin : tsl::cfg::FramebufferHeight - H - Margin;
        const auto white = r->a(tsl::Color(0xF, 0xF, 0xF, 0xF));
        const auto grey = r->a(tsl::Color(0xB, 0xB, 0xB, 0xF));
        const auto gold = r->a(g_model.live ? tsl::Color(0xF, 0xD, 0x4, 0xF) : tsl::Color(0x9, 0x9, 0x9, 0xF));
        r->drawRoundedRect(x, y, W, H, 12, r->a(tsl::Color(0x0, 0x0, 0x0, 0xB)));

        if (m_target < 0) {
            r->drawString(g_model.haveState && g_model.havePos() ? "No chests left here" : g_model.status(), false, x + 16, y + 50, 17, white);
        } else {
            const chests::Chest &c = g_model.table.all[m_target];
            const float dist = chests::distance(g_model.pos, c);
            const float turn = chests::bearing(g_model.pos, c) - (g_settings.turnArrow ? chests::heading(g_model.front) : 0.f);
            chests::arrow(x + 42.f, y + H / 2.f, 27.f, turn, [&](s32 ax, s32 ay, s32 w) { r->drawRect(ax, ay, w, 1, gold); });
            const s32 tx = x + 84, room = W - 84 - 12;
            r->drawString(r->limitStringLength(g_model.table.text(c.name), false, 17, room), false, tx, y + 25, 17, white);
            r->drawString(meters(dist) + " " + chests::compass(g_model.pos, c), false, tx, y + 53, 24, gold);
            std::string extra = dist < 10.f ? "You're here, look around" : heightText(c);
            if (dist >= 10.f && c.layer != g_model.layer) extra += std::string(", ") + LayerPhrase[c.layer];
            if (!g_model.live) extra = "Position not live";
            r->drawString(extra, false, tx, y + 76, 15, grey);
        }
        if (armTicksToNs(armGetSystemTick()) - m_start < 8'000'000'000ULL) {
            const s32 hy = top() ? y + H + 8 : y - 38;
            r->drawRoundedRect(x, hy, W, 30, 8, r->a(tsl::Color(0x0, 0x0, 0x0, 0xB)));
            r->drawString("Ultrahand combo: back to the list", false, x + 14, hy + 21, 15, white);
        }
    }

    static inline u32 s_oldX = 0, s_oldEdge = 0;
    int m_target = -1;
    bool m_released = false;
    u64 m_start = 0;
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
        auto *corner = new tsl::elm::ListItem("Screen corner", Settings::CornerName[g_settings.corner]);
        corner->setClickListener([corner](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            g_settings.corner = (g_settings.corner + 1) % Settings::CornerCount;
            g_settings.save();
            corner->setValue(Settings::CornerName[g_settings.corner]);
            return true;
        });
        list->addItem(corner);
        frame->setContent(list);
        return frame;
    }

    void update() override { g_model.poll(); }

private:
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
            if (!(keys & HidNpadButton_A)) return false;
            g_model.guide.pin(index);
            tsl::changeTo<GpsGui>();
            return true;
        });
        list->addItem(go);
        list->addItem(m_dist = new tsl::elm::ListItem("Distance"));
        list->addItem(m_dir = new tsl::elm::ListItem("Direction"));
        list->addItem(m_height = new tsl::elm::ListItem("Height"));
        list->addItem(new tsl::elm::ListItem("Layer", LayerName[c.layer]));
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
        m_dist->setValue(opened ? "Opened" : meters(chests::distance(g_model.pos, c)));
        m_dir->setValue(chests::compass(g_model.pos, c));
        m_height->setValue(heightText(c));
    }

private:
    uint16_t m_index;
    tsl::elm::ListItem *m_dist = nullptr, *m_dir = nullptr, *m_height = nullptr;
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
        frame->setContent(list);
        return frame;
    }

    void update() override {
        g_model.poll();
        if (!m_every.due()) return;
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
            std::string where = meters(m_hits[i].dist) + " " + chests::compass(g_model.pos, c);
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
    tsl::elm::ListItem *m_rows[Rows] = {};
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
