// Choices kept in SD:/config/nearest-chests/config.ini.
#pragma once
#include <tesla.hpp>

struct Settings {
    enum Corner { TopRight, BottomRight, TopLeft, BottomLeft, CornerCount };
    static constexpr const char *CornerName[CornerCount] = {"Top right", "Bottom right", "Top left", "Bottom left"};

    bool onlyLayer = true;  // leave out chests on other layers
    bool turnArrow = true;  // arrow is relative to where Link looks, else north is up
    int corner = TopRight;

    void load() {
        onlyLayer = get("only_layer") != "0";
        turnArrow = get("turn_arrow") != "0";
        const std::string c = get("corner");
        corner = c.size() == 1 && c[0] >= '0' && c[0] < '0' + CornerCount ? c[0] - '0' : int(TopRight);
    }
    void save() const {
        set("only_layer", onlyLayer ? "1" : "0");
        set("turn_arrow", turnArrow ? "1" : "0");
        set("corner", std::to_string(corner));
    }

private:
    static constexpr const char *File = "sdmc:/config/nearest-chests/config.ini";
    static constexpr const char *Section = "nearest-chests";
    static std::string get(const char *key) { return ult::parseValueFromIniSection(File, Section, key); }
    static void set(const char *key, const std::string &value) { ult::setIniFileValue(File, Section, key, value); }
};

inline Settings g_settings;
