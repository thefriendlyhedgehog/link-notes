// Live data for the GUIs: position over local UDP, opened chests and quests from the bridge's state file.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <switch.h>
#include <unistd.h>

#include <cstdio>
#include <string>

#include "chests.hpp"
#include "chests_bin.h"
#include "choice.hpp"
#include "koroks.hpp"
#include "koroks_bin.h"
#include "lists.hpp"
#include "quests.hpp"
#include "quests_bin.h"
#include "voices.hpp"
#include "voices_bin.h"

class Model {
public:
    chests::Table table;
    chests::State state;
    std::vector<uint16_t> open;        // unopened chests from installed mods
    std::vector<uint16_t> openOf[chests::KindCount]; // the same by section; the first has them all
    chests::Vec3 pos, front;
    chests::Guide guide;
    int layer = LnLayer_Surface;
    struct { uint64_t key = 0; std::string name; } target; // what the GPS led to last, see quests::Skips
    bool haveTable = false, haveState = false, live = false;
    std::vector<uint16_t> later;       // the ones a quest has yet to make appear
    int justOpened = -1;
    u64 justOpenedAt = 0; // ms
    quests::Table questTable;
    quests::State questState;
    std::vector<bool> modOn;           // by index into Table::mods
    bool haveQuests = false;           // the bridge has told how far they are
    unsigned questChanges = 0;         // goes up when a quest moved, or another one is followed or skipped
    koroks::Table korokTable;
    koroks::State korokState;
    koroks::Guide korokGuide;
    std::vector<uint16_t> koroksLeft;  // not found yet
    u64 korokFoundAt = 0;              // ms, 0 = none since the start
    bool haveKoroks = false;           // the bridge has told which were found
    voices::Table voiceTable;
    voices::State voiceState;
    voices::Guide voiceGuide;
    std::vector<uint16_t> voicesLeft;  // unheard voice memories
    int voiceHeard = -1;
    u64 voiceHeardAt = 0;              // ms
    bool haveVoices = false;
    lists::Match lists;                // whether the bridge has the same lists
    void (*onChoice)(const LnChoicePacket &) = nullptr; // the bridge told which choices it has
    void (*onVoices)(const LnVoicePacket &, int) = nullptr; // bridge sent voices packet (fresh index or -1)

    void init() {
        haveVoices = voiceTable.load(voices_bin, voices_bin_size);
        voicesLeft = voiceState.left(voiceTable);
        haveTable = table.load(chests_bin, chests_bin_size) && questTable.load(quests_bin, quests_bin_size) &&
                    korokTable.load(koroks_bin, koroks_bin_size);
        lists.init(table.id, questTable.id, korokTable.id);
        static constexpr SocketInitConfig config = {
            .tcp_tx_buf_size = 0x800,
            .tcp_rx_buf_size = 0x800,
            .tcp_tx_buf_max_size = 0,
            .tcp_rx_buf_max_size = 0,
            .udp_tx_buf_size = 0x400,
            .udp_rx_buf_size = 0x2000,
            .sb_efficiency = 1,
            .num_bsd_sessions = 1,
            .bsd_service_type = BsdServiceType_Auto,
        };
        m_socketRc = socketInitialize(&config);
        if (R_FAILED(m_socketRc)) return;
        m_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (m_fd < 0) return;
        const int one = 1;
        setsockopt(m_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_port = htons(LN_POS_PORT);
        at.sin_addr.s_addr = htonl(0x7f000001); // 127.0.0.1
        // Never read a socket that could block the overlay's drawing.
        if (fcntl(m_fd, F_SETFL, O_NONBLOCK) != 0 || bind(m_fd, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0) {
            close(m_fd);
            m_fd = -1;
        }
    }

    void exit() {
        if (m_fd >= 0) close(m_fd);
        m_fd = -1;
        if (R_SUCCEEDED(m_socketRc)) socketExit();
        m_socketRc = -1;
    }

    // Called every frame; the state file is only looked at every 2 seconds.
    void poll() {
        const u64 now = armTicksToNs(armGetSystemTick()) / 1000000ULL;
        static union { LnPosPacket p; LnLivePacket l; LnQuestPacket q; LnKorokPacket k; LnChoicePacket c; LnVoicePacket v; } in;
        const LnPosPacket &p = in.p;
        for (int i = 0; m_fd >= 0 && i < 64; i++) {
            sockaddr_in from{};
            socklen_t size = sizeof(from);
            const ssize_t n = recvfrom(m_fd, &in, sizeof(in), 0, reinterpret_cast<sockaddr *>(&from), &size);
            if (n < 0) break;
            lists.packet(&in, size_t(n));
            if (ln_choice_ok(&in.c, n)) {
                m_bridge = from;
                m_cookie = in.c.cookie;
                if (onChoice) onChoice(in.c);
                continue;
            }
            if (ln_voice_ok(&in.v, n)) {
                m_bridge = from;
                m_cookie = in.v.cookie;
                int fresh = -1;
                if (voiceState.take(in.v, fresh)) {
                    voicesLeft = voiceState.left(voiceTable);
                    if (fresh >= 0) {
                        voiceHeard = fresh;
                        voiceHeardAt = now;
                    }
                    if (onVoices) onVoices(in.v, fresh);
                } else if (in.v.rev < voiceState.rev) {
                    sendVoices();
                }
                continue;
            }
            if (n == sizeof(in.l) && haveState && in.l.magic == LN_LIVE_MAGIC) takeLive(in.l, now);
            if (n == sizeof(in.k) && haveState) takeKoroks(in.k, now);
            if (haveQuests && questState.apply(questTable, in.q, size_t(n))) questChanges++;
            if (n != sizeof(p) || p.magic != LN_POS_MAGIC) continue;
            const chests::Vec3 v{chests::asFloat(p.pos[0]), chests::asFloat(p.pos[1]), chests::asFloat(p.pos[2])};
            if (!(std::fabs(v.x) < 20000.f && std::fabs(v.y) < 20000.f && std::fabs(v.z) < 20000.f)) continue;
            pos = v;
            front = {chests::asFloat(p.front[0]), chests::asFloat(p.front[1]), chests::asFloat(p.front[2])};
            layer = p.layer <= LnLayer_Depths ? int(p.layer) : int(chests::layerAt(v.y));
            m_lastPos = now;
            live = true;
        }
        if (live && now - m_lastPos > 5000) live = false;
        if (!m_lastState || now - m_lastState > 2000) {
            m_lastState = now;
            readState();
        }
    }

    // Gives the bridge the newest choices, once it was heard.
    void send(const choice::Shared &shared) {
        if (m_fd < 0 || !m_cookie) return;
        LnChoicePacket p;
        const size_t size = shared.pack(p, m_cookie);
        sendto(m_fd, &p, size, 0, reinterpret_cast<const sockaddr *>(&m_bridge), sizeof(m_bridge));
    }

    // Gives the bridge the newest voice heard bits, once it was heard.
    void sendVoices() {
        if (m_fd < 0 || !m_cookie) return;
        LnVoicePacket p;
        voiceState.pack(p, m_cookie);
        sendto(m_fd, &p, sizeof(p), 0, reinterpret_cast<const sockaddr *>(&m_bridge), sizeof(m_bridge));
    }

    // Nothing was picked by hand any more.
    void unpin() {
        guide.unpin();
        korokGuide.unpin();
        voiceGuide.unpin();
    }

    bool havePos() const { return m_lastPos || (haveState && state.head.has_pos); }

    // The quest with this flag, or -1.
    int questByFlag(uint32_t flag) const {
        for (size_t i = 0; flag && i < questTable.all.size(); i++)
            if (questTable.flags[questTable.all[i].flag] == flag) return int(i);
        return -1;
    }
    const char *questName(int index) const { return quests::name(questTable, questTable.all[index], modOn); }

    std::string status() const {
        if (!haveTable) return "Chest data is damaged";
        if (!haveState || lists.differs()) return lists.advice();
        if (live) return "Following Link live";
        if (m_lastPos) return "Paused: where Link last was";
        return havePos() ? "Not live: using your last save" : "Waiting for Link's position";
    }

private:
    void refresh() {
        open = chests::unopened(table, state);
        later = chests::unopened(table, state, true);
        for (int k = 0; k < chests::KindCount; k++) openOf[k] = chests::ofKind(table, open, k);
        modOn = chests::detectMods(table, state);
    }

    void takeLive(const LnLivePacket &l, u64 now) {
        std::vector<uint16_t> fresh;
        if (!state.apply(table, l, fresh)) return;
        // One at a time is Link opening a chest; the first report after a save can bring several.
        // `open` is still the list from before, so it has the name this save's mods give the chest.
        if (m_haveLive && fresh.size() == 1) {
            justOpened = chests::rowFor(table, open, table.all[fresh[0]].guid);
            justOpenedAt = now;
        }
        if (state.changed || !m_haveLive) refresh();
        m_haveLive = true;
    }

    void takeKoroks(const LnKorokPacket &p, u64 now) {
        bool changed;
        const size_t fresh = korokState.apply(korokTable, p, changed);
        if (changed) koroksLeft = korokState.left(korokTable);
        if (m_haveKoroks && fresh == 1) korokFoundAt = now; // several at once: another save was loaded
        m_haveKoroks = true;
    }

    void readState() {
        FILE *f = std::fopen("sdmc:" LN_STATE_PATH, "rb");
        if (!f) return;
        // Only the header, unless the game was saved since.
        LnStateHeader h;
        const bool whole = std::fread(&h, 1, sizeof(h), f) == sizeof(h);
        if (whole) lists.file(h);
        const bool fresh = whole && h.guid_count <= LN_MAX_GUIDS && h.quest_count <= LN_MAX_WATCH && h.korok_count <= LN_MAX_KOROKS &&
                           !(haveState && h.checksum == state.head.checksum);
        std::vector<uint8_t> buf;
        size_t n = 0;
        if (fresh) {
            buf.resize(chests::State::fileSize(h));
            std::memcpy(buf.data(), &h, sizeof(h));
            n = sizeof(h) + std::fread(buf.data() + sizeof(h), 1, buf.size() - sizeof(h), f);
        }
        std::fclose(f);
        if (!fresh) return;
        if (!state.load(buf.data(), n)) return; // half written: keep the old one, try again later
        m_haveLive = false;
        haveState = true;
        haveQuests = questState.load(questTable, state);
        questChanges++;
        haveKoroks = korokState.load(korokTable, state);
        koroksLeft = korokState.left(korokTable);
        m_haveKoroks = false;
        refresh();
        if (!m_lastPos && h.has_pos) {
            pos = {chests::asFloat(h.pos[0]), chests::asFloat(h.pos[1]), chests::asFloat(h.pos[2])};
            layer = chests::layerAt(pos.y);
        }
    }

    Result m_socketRc = -1;
    int m_fd = -1;
    sockaddr_in m_bridge{};
    uint32_t m_cookie = 0;
    bool m_haveLive = false, m_haveKoroks = false;
    u64 m_lastPos = 0, m_lastState = 0;
};

inline Model g_model;
