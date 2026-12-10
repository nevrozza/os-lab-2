#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include "platform.hpp"

namespace {
    bool get_child_path(std::string &executable);

    HANDLE open_output_file(const std::string &filename, SECURITY_ATTRIBUTES &security);

    bool write_bytes(HANDLE handle, const std::string &data);

    void close_handles(std::initializer_list<HANDLE> handles);

    HANDLE cast_handle(std::intptr_t value);

    std::intptr_t cast_intptr(HANDLE value);

    void report(const char *operation, DWORD error = GetLastError());
}

bool start_child(const std::string &filename, ChildProcess &child) {
    std::string child_executable;
    if (!get_child_path(child_executable)) return false;

    // здесь TRUE – разрешение детям наследовать хэндлы
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE request[2]{};
    HANDLE response[2]{};

    // 0 - размер буфера канала выбирает ОС
    if (!CreatePipe(&request[0], &request[1], &security, 0) ||
        !CreatePipe(&response[0], &response[1], &security, 0)
    ) {
        report("CreatePipe");
        close_handles({request[0], request[1], response[0], response[1]});
        return false;
    }

    // Запрещаем наследование детям (не нужно будет делать close у них)
    if (!SetHandleInformation(request[1], HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(response[0], HANDLE_FLAG_INHERIT, 0)) {
        report("SetHandleInformation");
        close_handles({request[0], request[1], response[0], response[1]});
        return false;
    }

    const HANDLE output = open_output_file(filename, security);
    const std::initializer_list<HANDLE> pipe_handles = {
        request[0], request[1], response[0], response[1], output
    };

    if (output == INVALID_HANDLE_VALUE) {
        close_handles(pipe_handles);
        return false;
    }

    // Передаём ребёнку его stdin, stdout и stderr через STARTUPINFO
    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = request[0];
    startup.hStdOutput = output;
    startup.hStdError = response[1];

    std::string command_first_arg = "\"" + child_executable + "\"";
    PROCESS_INFORMATION process_info{};


    // На винде дочерний процесс создаётся сразу с "exec'ом"

    // TRUE - наследуем HANDLE, 0 - без дополнительных флагов запуска
    // nullptr - стандартные настройки безопасности, окружение и рабочий каталог родителя
    if (!CreateProcessA(child_executable.c_str(), command_first_arg.data(),
                        nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process_info)) {
        report("CreateProcessA");
        close_handles(pipe_handles);
        return false;
    }

    child = {
        cast_intptr(process_info.hProcess),
        cast_intptr(request[1]),
        cast_intptr(response[0])
    };

    close_handles({request[0], response[1], output, process_info.hThread});
    std::cerr << "parent PID=" << GetCurrentProcessId() << ", child PID=" << process_info.dwProcessId << '\n';
    return true;
}

bool send_line(const ChildProcess &child, const std::string &line) {
    return write_bytes(cast_handle(child.din), line + '\n');
}

bool read_reply(const ChildProcess &child, std::string &reply) {
    reply.clear();
    while (true) {
        char c;
        DWORD count = 0;
        if (!ReadFile(cast_handle(child.dout), &c, 1, &count, nullptr)) {
            report("ReadFile");
            return false;
        }
        if (!count) return false;
        if (c == '\n') return true;
        reply += c;
    }
}

int finish_child(const ChildProcess &child) {
    close_handles({cast_handle(child.din), cast_handle(child.dout)});

    HANDLE process_handle = cast_handle(child.process);
    if (WaitForSingleObject(process_handle, INFINITE) != WAIT_OBJECT_0) {
        report("WaitForSingleObject");
        close_handles({process_handle});
        return 1;
    }

    DWORD code;
    if (!GetExitCodeProcess(process_handle, &code)) {
        report("GetExitCodeProcess");
        close_handles({process_handle});
        return 1;
    }
    close_handles({process_handle});
    if (code != 0) std::cerr << "Child exit code: " << code << '\n';
    if (code != 0) return 1;
    return 0;
}

bool prepare_child() {
    // Переводим stdin и stdout ребёнка в бинарный режим,
    // чтобы читать из канала и писать в файл без преобразования переводов строк
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
        _setmode(_fileno(stdout), _O_BINARY) == -1) {
        send_reply("FATAL: _setmode failed");
        return false;
    }
    return true;
}

bool send_reply(const std::string &reply) {
    // Получаем HANDLE стандартного потока ошибок, перенаправленного в pipe
    HANDLE response = GetStdHandle(STD_ERROR_HANDLE);
    return write_bytes(response, reply + '\n');
}

namespace {
    bool get_child_path(std::string &executable) {
        char path[MAX_PATH];
        const DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
        if (!length) {
            report("GetModuleFileNameA");
            return false;
        }
        if (length >= MAX_PATH) {
            std::cerr << "Executable path too long.\n";
            return false;
        }
        const std::filesystem::path parent{std::string(path, length)};
        executable = (parent.parent_path() / "child.exe").string();
        return true;
    }

    HANDLE open_output_file(const std::string &filename, SECURITY_ATTRIBUTES &security) {
        const HANDLE output = CreateFileA(filename.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                          &security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (output == INVALID_HANDLE_VALUE) {
            report("CreateFileA");
        }
        return output;
    }

    bool write_bytes(HANDLE handle, const std::string &data) {
        std::size_t offset = 0;
        while (offset < data.size()) {
            const DWORD size = static_cast<DWORD>(
                std::min<std::size_t>(data.size() - offset, MAXDWORD));
            DWORD count = 0;
            if (!WriteFile(handle, data.data() + offset, size, &count, nullptr) || count == 0) {
                return false;
            }
            offset += count;
        }
        return true;
    }

    void close_handles(std::initializer_list<HANDLE> handles) {
        for (HANDLE handle: handles) {
            if (handle && handle != INVALID_HANDLE_VALUE && !CloseHandle(handle)) {
                report("CloseHandle");
            }
        }
    }

    HANDLE cast_handle(std::intptr_t value) {
        return reinterpret_cast<HANDLE>(value);
    }

    intptr_t cast_intptr(HANDLE value) {
        return reinterpret_cast<intptr_t>(value);
    }

    void report(const char *operation, DWORD error) {
        std::cerr << operation << " failed, Win error " << error << '\n';
    }
}
