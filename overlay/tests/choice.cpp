// The overlay's side of shared choices on a PC: ./choice port. Commands on stdin, see bridge/tests/test_choice.py.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <cassert>
#include <cstdio>
#include <iostream>
#include "choice.hpp"

int main(int argc, char **argv) {
    assert(argc == 2);
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in at{}, from{};
    at.sin_family = AF_INET;
    at.sin_port = htons(uint16_t(atoi(argv[1])));
    at.sin_addr.s_addr = htonl(0x7f000001);
    if (bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0) return 1;
    choice::Shared shared;
    choice::Choices mine;
    uint32_t cookie = 0;
    shared.start(mine, 0);
    const auto send = [&] {
        LnChoicePacket p;
        const size_t n = shared.pack(p, cookie);
        assert(ln_choice_ok(&p, (long long)n));
        if (cookie) sendto(fd, &p, n, 0, reinterpret_cast<sockaddr *>(&from), sizeof(from));
    };
    for (char cmd; std::cin >> cmd;) {
        if (cmd == 'c') { // chosen here: goal only kinds skip
            uint64_t skip;
            std::cin >> mine.goal >> mine.only >> mine.kinds >> skip;
            if (skip) mine.skips.push_back(skip);
            if (shared.note(mine)) send();
        } else { // look at what came in
            LnChoicePacket p;
            socklen_t size = sizeof(from);
            const ssize_t n = recvfrom(fd, &p, sizeof(p), MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &size);
            if (n > 0) {
                assert(ln_choice_ok(&p, n));
                cookie = p.cookie;
                if (shared.look(p, mine) == choice::Shared::Send) send();
            }
        }
        std::cout << shared.rev() << ' ' << mine.goal << ' ' << mine.only << ' ' << mine.kinds;
        for (uint64_t s : mine.skips) std::cout << ' ' << s;
        std::cout << std::endl;
    }
}
