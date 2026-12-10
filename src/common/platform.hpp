#pragma once
#include <cstdint>
#include <string>

struct ChildProcess {
    // на винде – хэндл, на посикс – pid
    std::intptr_t process;
    std::intptr_t din;
    std::intptr_t dout;
};

bool start_child(const std::string& filename, ChildProcess& child);
bool send_line(const ChildProcess& child, const std::string& line);
bool read_reply(const ChildProcess& child, std::string& reply);
int finish_child(const ChildProcess& child);

bool prepare_child();
bool send_reply(const std::string& reply);
