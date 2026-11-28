#include "ytmp/common/subprocess.hpp"
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#include <vector>
#include <iostream>
#include <thread>
#include <cstring>

namespace ytmp {

Subprocess::~Subprocess() {
    if (is_running_) {
        kill(SIGTERM);
        wait();
    }
    if (thread_ && thread_->joinable()) {
        thread_->join();
    }
}

ProcessResult Subprocess::execute(const std::vector<std::string>& args, const std::string& input) {
    ProcessResult result;
    if (args.empty()) return result;

    int stdin_pipe[2];
    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdin_pipe) < 0 || pipe(stdout_pipe) < 0 || pipe(stderr_pipe) < 0) {
        result.exit_code = -1;
        result.stderr_data = "Failed to create pipes";
        return result;
    }

    pid_t pid = fork();
    if (pid < 0) {
        result.exit_code = -1;
        result.stderr_data = "Failed to fork process";
        close(stdin_pipe[0]); close(stdin_pipe[1]);
        close(stdout_pipe[0]); close(stdout_pipe[1]);
        close(stderr_pipe[0]); close(stderr_pipe[1]);
        return result;
    }

    if (pid == 0) {
        // Child
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdin_pipe[0], STDIN_FILENO);
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);

        close(stdin_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        std::vector<char*> c_args;
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);

        execvp(c_args[0], c_args.data());
        _exit(127);
    }

    // Parent
    close(stdin_pipe[0]);
    close(stdout_pipe[1]);
    close(stderr_pipe[1]);

    if (!input.empty()) {
        ssize_t written = write(stdin_pipe[1], input.data(), input.size());
        (void)written;
    }
    close(stdin_pipe[1]);

    // Set non-blocking on stdout & stderr
    fcntl(stdout_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(stderr_pipe[0], F_SETFL, O_NONBLOCK);

    struct pollfd pfd[2];
    pfd[0].fd = stdout_pipe[0];
    pfd[0].events = POLLIN | POLLHUP;
    pfd[1].fd = stderr_pipe[0];
    pfd[1].events = POLLIN | POLLHUP;

    bool out_open = true, err_open = true;
    char buf[4096];

    while (out_open || err_open) {
        int r = poll(pfd, 2, 100);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (out_open && (pfd[0].revents & (POLLIN | POLLHUP))) {
            ssize_t n = read(pfd[0].fd, buf, sizeof(buf));
            if (n > 0) {
                result.stdout_data.append(buf, n);
            } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                close(pfd[0].fd);
                pfd[0].fd = -1;
                out_open = false;
            }
        }

        if (err_open && (pfd[1].revents & (POLLIN | POLLHUP))) {
            ssize_t n = read(pfd[1].fd, buf, sizeof(buf));
            if (n > 0) {
                result.stderr_data.append(buf, n);
            } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                close(pfd[1].fd);
                pfd[1].fd = -1;
                err_open = false;
            }
        }
    }

    if (pfd[0].fd >= 0) close(pfd[0].fd);
    if (pfd[1].fd >= 0) close(pfd[1].fd);

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.exit_code = 128 + WTERMSIG(status);
    }

    return result;
}

bool Subprocess::start_async(
    const std::vector<std::string>& args,
    std::function<void(const std::string&)> on_stdout_line,
    std::function<void(const std::string&)> on_stderr_line,
    std::function<void(int exit_code)> on_exit
) {
    if (args.empty()) return false;

    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdout_pipe) < 0 || pipe(stderr_pipe) < 0) {
        return false;
    }

    pid_ = fork();
    if (pid_ < 0) {
        close(stdout_pipe[0]); close(stdout_pipe[1]);
        close(stderr_pipe[0]); close(stderr_pipe[1]);
        return false;
    }

    if (pid_ == 0) {
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);

        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        std::vector<char*> c_args;
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);

        execvp(c_args[0], c_args.data());
        _exit(127);
    }

    close(stdout_pipe[1]);
    close(stderr_pipe[1]);

    is_running_ = true;

    thread_ = std::make_unique<std::thread>([this, out_fd = stdout_pipe[0], err_fd = stderr_pipe[0],
                                            on_stdout_line, on_stderr_line, on_exit]() {
        fcntl(out_fd, F_SETFL, O_NONBLOCK);
        fcntl(err_fd, F_SETFL, O_NONBLOCK);

        struct pollfd pfd[2];
        pfd[0].fd = out_fd;
        pfd[0].events = POLLIN | POLLHUP;
        pfd[1].fd = err_fd;
        pfd[1].events = POLLIN | POLLHUP;

        std::string stdout_acc, stderr_acc;
        char buf[2048];
        bool out_open = true, err_open = true;

        while (out_open || err_open) {
            int r = poll(pfd, 2, 50);
            if (r < 0) {
                if (errno == EINTR) continue;
                break;
            }

            if (out_open && (pfd[0].revents & (POLLIN | POLLHUP))) {
                ssize_t n = read(pfd[0].fd, buf, sizeof(buf));
                if (n > 0) {
                    stdout_acc.append(buf, n);
                    size_t pos;
                    while ((pos = stdout_acc.find('\n')) != std::string::npos) {
                        std::string line = stdout_acc.substr(0, pos);
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        stdout_acc.erase(0, pos + 1);
                        if (on_stdout_line) on_stdout_line(line);
                    }
                } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close(pfd[0].fd);
                    pfd[0].fd = -1;
                    out_open = false;
                }
            }

            if (err_open && (pfd[1].revents & (POLLIN | POLLHUP))) {
                ssize_t n = read(pfd[1].fd, buf, sizeof(buf));
                if (n > 0) {
                    stderr_acc.append(buf, n);
                    size_t pos;
                    while ((pos = stderr_acc.find('\n')) != std::string::npos) {
                        std::string line = stderr_acc.substr(0, pos);
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        stderr_acc.erase(0, pos + 1);
                        if (on_stderr_line) on_stderr_line(line);
                    }
                } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close(pfd[1].fd);
                    pfd[1].fd = -1;
                    err_open = false;
                }
            }
        }

        if (!stdout_acc.empty() && on_stdout_line) {
            on_stdout_line(stdout_acc);
        }
        if (!stderr_acc.empty() && on_stderr_line) {
            on_stderr_line(stderr_acc);
        }

        if (pfd[0].fd >= 0) close(pfd[0].fd);
        if (pfd[1].fd >= 0) close(pfd[1].fd);

        int status = 0;
        waitpid(pid_, &status, 0);
        if (WIFEXITED(status)) {
            exit_code_ = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            exit_code_ = 128 + WTERMSIG(status);
        }
        is_running_ = false;

        if (on_exit) {
            on_exit(exit_code_);
        }
    });

    return true;
}

int Subprocess::wait() {
    if (thread_ && thread_->joinable()) {
        thread_->join();
    }
    return exit_code_;
}

void Subprocess::kill(int sig) {
    if (pid_ > 0 && is_running_) {
        ::kill(pid_, sig);
    }
}

bool Subprocess::is_running() const {
    return is_running_;
}

} // namespace ytmp
