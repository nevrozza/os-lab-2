#include "platform.hpp"
#include <cstdio>
#include <climits>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
    bool get_child_path(std::string &executable);

    int open_output_file(const std::string &filename);

    bool write_bytes(int fd, const std::string &data);

    bool close_fds(std::initializer_list<int> fds);
}

bool start_child(const std::string &filename, ChildProcess &child) {
    std::string child_executable;
    if (!get_child_path(child_executable)) return false;

    int request[2] = {-1, -1};
    int response[2] = {-1, -1};


    if (pipe(request) == -1 || pipe(response) == -1) {
        perror("pipe");
        close_fds({request[0], request[1], response[0], response[1]});
        return false;
    }

    const int output = open_output_file(filename);
    const std::initializer_list<int> fds = {request[0], request[1], response[0], response[1], output};

    if (output == -1) {
        close_fds(fds);
        return false;
    }

    const pid_t pid = fork();

    if (pid == -1) {
        perror("fork");
        close_fds(fds);
        return false;
    } else if (pid == 0) {
        // pipe1 -> stdin, file -> stdout, pipe2 <- stderr.
        if (dup2(request[0], STDIN_FILENO) == -1 ||
            dup2(output, STDOUT_FILENO) == -1 ||
            dup2(response[1], STDERR_FILENO) == -1) {
            perror("dup2");
            _exit(1);
        }

        // close after dup2!!
        if (!close_fds(fds)) {
            _exit(1);
        }
        const char* command_first_arg = "child";
        execl(child_executable.c_str(), command_first_arg, nullptr);
        perror("exec");
        _exit(1);
    }

    child = {pid, request[1], response[0]};
    if (!close_fds({request[0], response[1], output})) {
        finish_child(child);
        return false;
    }
    std::cerr << "parent PID=" << getpid() << ", child PID=" << pid << '\n';
    return true;
}

bool send_line(const ChildProcess &child, const std::string &line) {
    return write_bytes(static_cast<int>(child.din), line + '\n');
}

bool read_reply(const ChildProcess &child, std::string &reply) {
    reply.clear();
    while (true) {
        char c;
        const auto count = read(static_cast<int>(child.dout), &c, 1);
        if (count < 0) perror("read");
        if (count <= 0) return false;
        if (c == '\n') return true;
        reply += c;
    }
}

int finish_child(const ChildProcess &child) {
    const bool fds_closed = close_fds({static_cast<int>(child.din), static_cast<int>(child.dout)});

    const auto pid = static_cast<pid_t>(child.process);
    int status;

    if (waitpid(pid, &status, 0) == -1) {
        perror("waitpid");
        return 1;
    }

    if (!WIFEXITED(status)) {
        std::cerr << "Child terminated abnormally.\n";
        return 1;
    }

    const int code = WEXITSTATUS(status);
    if (code != 0) std::cerr << "Child exit code: " << code << '\n';
    if (!fds_closed) return 1;
    return code;
}

bool prepare_child() { return true; }

bool send_reply(const std::string &reply) {
    return write_bytes(STDERR_FILENO, reply + '\n');
}

namespace {
    bool get_child_path(std::string &executable) {
        char path[PATH_MAX];
        const auto length = readlink("/proc/self/exe", path, sizeof(path) - 1);
        if (length == -1) {
            perror("readlink");
            return false;
        }
        if (length == static_cast<ssize_t>(sizeof(path) - 1)) {
            std::cerr << "Executable path too long.\n";
            return false;
        }
        const std::filesystem::path parent{std::string(path, length)};
        executable = (parent.parent_path() / "child").string();
        return true;
    }

    int open_output_file(const std::string &filename) {
        constexpr mode_t OUTPUT_FILE_MODE = 0666; // Чтение и запись для всех
        const int output = open(filename.c_str(), O_WRONLY | O_CREAT | O_TRUNC, OUTPUT_FILE_MODE);
        if (output == -1) {
            perror("open");
        }
        return output;
    }

    bool write_bytes(int fd, const std::string &data) {
        std::size_t offset = 0;
        while (offset < data.size()) {
            const auto count = write(fd, data.data() + offset, data.size() - offset);
            if (count <= 0) {
                if (count < 0) perror("write");
                return false;
            }
            offset += count;
        }
        return true;
    }

    bool close_fds(std::initializer_list<int> fds) {
        bool ok = true;
        for (int fd: fds) {
            if (fd >= 0 && close(fd) == -1) {
                perror("close");
                ok = false;
            }
        }
        return ok;
    }
}
