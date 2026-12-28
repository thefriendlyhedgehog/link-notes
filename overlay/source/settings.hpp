// Choices kept in SD:/config/nearest-chests/config.ini.
#pragma once
#include <tesla.hpp>

#include <cstdio>
#include <cstdlib>

#include "arrow.hpp"
#include "choice.hpp"
#include "quests.hpp"
#include "voices.hpp"

struct Settings {
    enum Corner { TopRight, BottomRight, TopLeft, BottomLeft, CornerCount };
    static constexpr const char *CornerName[CornerCount] = {"Top right", "Bottom right", "Top left", "Bottom left"};

    // The first color is the one that goes with the arrow's style.
    struct Color { const char *name; u8 r, g, b; };
    static constexpr Color Colors[] = {
        {"Match style", 0, 0, 0}, {"Gold", 0xF, 0xD, 0x4}, {"Zonai green", 0x9, 0xF, 0xA}, {"Sheikah blue", 0x4, 0xD, 0xF},
        {"Orange", 0xF, 0x9, 0x3}, {"Red", 0xF, 0x5, 0x5}, {"Pink", 0xF, 0x8, 0xC}, {"Purple", 0xB, 0x8, 0xF}, {"White", 0xF, 0xF, 0xF},
    };
    static constexpr int ColorCount = sizeof(Colors) / sizeof(Colors[0]);

    bool onlyLayer = true;  // leave out chests on other layers
    // What counts when the GPS leads to whatever is closest.
    bool nearQuests = true, nearKoroks = true, nearVoices = true;
    bool nearChests[chests::KindCount] = {true, true, true, true, true, true, true}; // by chests::Kind, the first is not used
    static constexpr int NearCount = chests::KindCount + 2;
    int nearOn() const { return nearQuests + nearKoroks + nearVoices + int(std::count(nearChests + 1, nearChests + chests::KindCount, true)); }
    bool turnArrow = true;  // arrow is relative to where Link looks, else north is up
    int corner = TopRight;
    int style = arrow::Link;
    int color = 0;
    uint32_t goal = 0;      // flag of the quest the GPS follows, 0 = none
    enum Follow { Anything = 0, AllChests = chests::Other + 1, Koroks, Addison, Voices, FollowCount }; // in between: one section of chests, see chests::Kind
    int only = Anything;    // what the GPS leads to when it follows no quest

    int chestKind() const { return only == Addison ? int(chests::Addison) : only >= AllChests ? int(chests::All) : only; }

    tsl::Color arrowColor() const {
        const Color &c = Colors[color ? color : 1 + style]; // gold, green and blue are in the order of the styles
        return {c.r, c.g, c.b, 0xF};
    }

    void load() {
        onlyLayer = get("only_layer") != "0";
        nearKoroks = get("koroks") != "0";
        nearQuests = get("near_quests") != "0";
        nearVoices = get("near_voices") != "0";
        for (int k = 1; k < chests::KindCount; k++) nearChests[k] = get(NearKey[k]) != "0";
        turnArrow = get("turn_arrow") != "0";
        corner = number("corner", CornerCount);
        style = number("arrow_style", arrow::StyleCount);
        color = number("arrow_color", ColorCount);
        only = number("only", FollowCount);
        goal = uint32_t(std::strtoul(get("goal").c_str(), nullptr, 10));
        loadSkips();
        shared.start(choices(), uint32_t(std::strtoul(get("choice").c_str(), nullptr, 10)));
    }
    void save() {
        write();
        share();
    }

    // What the phone app has too.
    choice::Shared shared;
    void (*onShared)() = nullptr; // a shared choice was changed here
    static_assert(FollowCount == LN_CHOICE_ONLYS && (1 << NearCount) - 1 == LN_CHOICE_KINDS && quests::Skips::Max == LN_MAX_SKIPS);

    choice::Choices choices() const {
        uint32_t kinds = nearQuests | nearKoroks << 1 | uint32_t(nearVoices) << 8;
        for (int k = 1; k < chests::KindCount; k++) kinds |= uint32_t(nearChests[k]) << (k + 1);
        return {goal, uint32_t(only), kinds, skips.keys()};
    }
    void take(const choice::Choices &c) {
        goal = c.goal;
        only = int(c.only);
        nearQuests = c.kinds & 1;
        nearKoroks = c.kinds >> 1 & 1;
        nearVoices = c.kinds >> 8 & 1;
        for (int k = 1; k < chests::KindCount; k++) nearChests[k] = c.kinds >> (k + 1) & 1;
        skips.clear();
        for (uint64_t key : c.skips) skips.add(key);
        write();
        writeSkips();
        set("choice", std::to_string(shared.rev()));
    }

    // Skipped targets, in a file of their own.
    quests::Skips skips;
    void saveSkips() {
        writeSkips();
        share();
    }

    void loadVoices(voices::State &vs) const {
        FILE *f = std::fopen(VoicesFile, "rb");
        if (!f) return;
        uint32_t buf[1 + LN_VOICE_WORDS];
        if (std::fread(buf, sizeof(uint32_t), 1 + LN_VOICE_WORDS, f) == 1 + LN_VOICE_WORDS) {
            vs.rev = buf[0];
            std::memcpy(vs.heard, buf + 1, sizeof(vs.heard));
        }
        std::fclose(f);
    }
    void saveVoices(const voices::State &vs) const {
        ult::createDirectory("sdmc:/config/nearest-chests/");
        FILE *f = std::fopen(VoicesFile, "wb");
        if (!f) return;
        uint32_t buf[1 + LN_VOICE_WORDS];
        buf[0] = vs.rev;
        std::memcpy(buf + 1, vs.heard, sizeof(vs.heard));
        std::fwrite(buf, sizeof(uint32_t), 1 + LN_VOICE_WORDS, f);
        std::fclose(f);
    }

private:
    void share() {
        if (!shared.note(choices())) return;
        set("choice", std::to_string(shared.rev()));
        if (onShared) onShared();
    }
    void write() const {
        set("only_layer", onlyLayer ? "1" : "0");
        set("koroks", nearKoroks ? "1" : "0");
        set("near_quests", nearQuests ? "1" : "0");
        set("near_voices", nearVoices ? "1" : "0");
        for (int k = 1; k < chests::KindCount; k++) set(NearKey[k], nearChests[k] ? "1" : "0");
        set("turn_arrow", turnArrow ? "1" : "0");
        set("corner", std::to_string(corner));
        set("arrow_style", std::to_string(style));
        set("arrow_color", std::to_string(color));
        set("only", std::to_string(only));
        set("goal", std::to_string(goal));
    }

    void loadSkips() {
        FILE *f = std::fopen(SkipFile, "rb");
        if (!f) return;
        uint64_t keys[quests::Skips::Max];
        const size_t n = std::fread(keys, sizeof(keys[0]), quests::Skips::Max, f);
        std::fclose(f);
        for (size_t i = 0; i < n; i++) skips.add(keys[i]);
    }
    void writeSkips() const {
        ult::createDirectory("sdmc:/config/nearest-chests/");
        FILE *f = std::fopen(SkipFile, "wb");
        if (!f) return;
        std::fwrite(skips.keys().data(), sizeof(uint64_t), skips.keys().size(), f);
        std::fclose(f);
    }

    static constexpr const char *NearKey[chests::KindCount] = {"", "near_outfits", "near_weapons", "near_old_maps", "near_wills", "near_other", "near_addison"};
    static constexpr const char *SkipFile = "sdmc:/config/nearest-chests/skipped.bin";
    static constexpr const char *VoicesFile = "sdmc:/config/nearest-chests/voices.bin";
    static constexpr const char *File = "sdmc:/config/nearest-chests/config.ini";
    static constexpr const char *Section = "nearest-chests";
    static int number(const char *key, int count) { // 0 when missing or out of range
        const std::string c = get(key);
        return c.size() == 1 && c[0] >= '0' && c[0] < '0' + count ? c[0] - '0' : 0;
    }
    static std::string get(const char *key) { return ult::parseValueFromIniSection(File, Section, key); }
    static void set(const char *key, const std::string &value) { ult::setIniFileValue(File, Section, key, value); }
};

inline Settings g_settings;
