#pragma once
#include <string>

inline constexpr char REPLY_OK[] = "OK";
inline constexpr char REPLY_ERROR[] = "ERROR: expected an uppercase first letter";

inline bool starts_with_uppercase(const std::string& line) {
    return !line.empty() && line[0] >= 'A' && line[0] <= 'Z';
}
