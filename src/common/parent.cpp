#include "platform.hpp"
#include "utils.hpp"
#include <exception>
#include <iostream>
#include <new>

namespace {
    enum class LineResult { ok, eof, error };

    bool process_lines(const ChildProcess &child);

    LineResult read_user_line(std::string &line);
}

int main() {
    ChildProcess child{};
    bool started = false;
    bool ok = false;

    try {
        std::cin.exceptions(std::ios::badbit);
        std::string filename;
        if (read_user_line(filename) != LineResult::ok || filename.empty()) {
            std::cerr << "Expected an output filename.\n";
            return 1;
        }
        if (!start_child(filename, child)) return 1;
        started = true;

        ok = process_lines(child);
    } catch (const std::bad_alloc &) {
        std::cerr << "Out of memory.\n";
    } catch (const std::exception &error) {
        std::cerr << "Unexpected error: " << error.what() << '\n';
    }

    if (!started) return 1;
    const int child_status = finish_child(child);
    if (!ok || child_status != 0) return 1;
    return 0;
}

namespace {
    bool process_lines(const ChildProcess &child) {
        std::string line, reply;
        while (true) {
            const auto result = read_user_line(line);
            if (result == LineResult::eof) return true;

            // Сначала отправляем строку, потом читаем ответ, чтобы не словить дедлок
            if (result == LineResult::error ||
                !send_line(child, line) || !read_reply(child, reply)) {
                std::cerr << "Input or IPC failed.\n";
                return false;
            }

            if (reply == REPLY_OK) continue;
            if (reply != REPLY_ERROR) {
                std::cerr << "Child failure: " << reply << '\n';
                return false;
            }
            std::cout << reply << '\n' << std::flush;
        }
    }

    LineResult read_user_line(std::string &line) {
        if (std::getline(std::cin, line)) return LineResult::ok;
        if (std::cin.eof() && !std::cin.bad()) return LineResult::eof;
        return LineResult::error;
    }
}
