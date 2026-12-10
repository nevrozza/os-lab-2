#include "platform.hpp"
#include "utils.hpp"
#include <iostream>
#include <new>
#include <exception>

namespace {
    bool process_lines();
}

int main() {
    try {
        if (!prepare_child()) return 1;

        std::cin.exceptions(std::ios::badbit);
        return process_lines() ? 0 : 1;
    } catch (const std::bad_alloc &) {
        send_reply("FATAL: out of memory");
    } catch (const std::exception &) {
        send_reply("FATAL: input or output failed");
    }
    return 1;
}

namespace {
    bool process_lines() {
        std::string line;

        // cin уже переназначен на pipe!
        while (std::getline(std::cin, line)) {
            const char *reply = REPLY_ERROR;
            if (starts_with_uppercase(line)) {
                std::cout << line << '\n' << std::flush;
                if (!std::cout) {
                    send_reply("FATAL: output write failed");
                    return false;
                }
                reply = REPLY_OK;
            }
            if (!send_reply(reply)) return false;
        }

        if (std::cin.eof() && !std::cin.bad()) return true;
        send_reply("FATAL: input read failed");
        return false;
    }
}
