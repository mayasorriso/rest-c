// ============================================================================
// Запуск настоящего rest_server для тестов эндпоинтов.
//
// Каждый объект ServerProcess:
//   1) проверяет, что порт 8080 свободен (иначе тест падает с понятным текстом —
//      httplib ставит SO_REUSEADDR, и второй сервер молча занял бы тот же порт);
//   2) создаёт пустую временную папку с подпапкой data/ (свежая БД
//      и стартовые пользователи; data/rest.db репозитория не трогается);
//   3) запускает сервер с этой папкой в качестве рабочей и ждёт /health;
//   4) в деструкторе завершает процесс и удаляет папку.
// Вывод сервера пишется в server.log временной папки и прикладывается
// к сообщению об ошибке, если сервер не стартовал.
// ============================================================================
#pragma once

#include "lib/httplib.h"   // до <windows.h>: httplib подключает winsock2.h

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <signal.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

#ifndef REST_SERVER_EXE
#  error "REST_SERVER_EXE must be defined by CMake (path to rest_server)"
#endif

namespace test_support {

namespace fs = std::filesystem;

inline constexpr const char* kHost = "127.0.0.1";
inline constexpr int kPort = 8080;   // зашит в main.cpp

// Отвечает ли кто-нибудь на /health
inline bool health_ok() {
    httplib::Client c(kHost, kPort);
    c.set_connection_timeout(0, 300 * 1000);
    c.set_read_timeout(1, 0);
    auto r = c.Get("/health");
    return r && r->status == 200;
}

class ServerProcess {
public:
    ServerProcess() { start(); }
    ~ServerProcess() { stop(); }
    ServerProcess(const ServerProcess&) = delete;
    ServerProcess& operator=(const ServerProcess&) = delete;

    const fs::path& work_dir() const { return dir_; }

    std::string log() const {
        std::ifstream f(dir_ / "server.log", std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }

private:
    fs::path dir_;
#ifdef _WIN32
    HANDLE process_ = nullptr;
    HANDLE job_ = nullptr;
#else
    pid_t pid_ = -1;
#endif

    static fs::path make_temp_dir() {
        static std::atomic<int> counter{0};
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
#ifdef _WIN32
        auto pid = (unsigned long)GetCurrentProcessId();
#else
        auto pid = (unsigned long)getpid();
#endif
        fs::path p = fs::temp_directory_path() /
                     ("rest-c-test-" + std::to_string(pid) + "-" +
                      std::to_string(counter++) + "-" + std::to_string(stamp));
        fs::create_directories(p / "data");
        return p;
    }

    void start() {
        if (health_ok())
            throw std::runtime_error(
                "port 8080 is already in use: stop the running rest_server "
                "before running API tests");

        dir_ = make_temp_dir();
        launch();

        // Ждём готовности до 15 секунд
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < deadline) {
            if (health_ok()) return;
            if (exited()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        std::string text = log();
        stop();
        throw std::runtime_error("rest_server did not start. server.log:\n" + text);
    }

    void stop() {
        terminate();
        // Ждём, пока порт освободится, чтобы следующий тест не застал старый сервер
        for (int i = 0; i < 100 && health_ok(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!dir_.empty()) {
            std::error_code ec;
            for (int i = 0; i < 20; ++i) {   // файл БД может освобождаться не сразу
                fs::remove_all(dir_, ec);
                if (!ec) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            dir_.clear();
        }
    }

#ifdef _WIN32
    void launch() {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        std::wstring log_path = (dir_ / "server.log").wstring();
        HANDLE log = CreateFileW(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (log == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create server.log");

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = nullptr;
        si.hStdOutput = log;
        si.hStdError = log;

        std::wstring exe = fs::u8path(REST_SERVER_EXE).wstring();
        std::wstring cmd = L"\"" + exe + L"\"";
        std::wstring cwd = dir_.wstring();
        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                 cwd.c_str(), &si, &pi);
        CloseHandle(log);
        if (!ok)
            throw std::runtime_error("cannot start " + std::string(REST_SERVER_EXE) +
                                     " (error " + std::to_string(GetLastError()) + ")");

        // Job object: если тестовая программа упадёт или будет снята по таймауту,
        // Windows сама завершит сервер — «осиротевший» процесс не займёт порт.
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (job_) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &info, sizeof(info));
            AssignProcessToJobObject(job_, pi.hProcess);
        }
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
    }

    bool exited() const {
        return process_ && WaitForSingleObject(process_, 0) == WAIT_OBJECT_0;
    }

    void terminate() {
        if (process_) {
            TerminateProcess(process_, 0);
            WaitForSingleObject(process_, 5000);
            CloseHandle(process_);
            process_ = nullptr;
        }
        if (job_) { CloseHandle(job_); job_ = nullptr; }
    }
#else
    void launch() {
        std::string log_path = (dir_ / "server.log").string();
        std::string cwd = dir_.string();
        pid_ = fork();
        if (pid_ < 0) throw std::runtime_error("fork failed");
        if (pid_ == 0) {
            if (chdir(cwd.c_str()) != 0) _exit(126);
            int fd = open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); }
            execl(REST_SERVER_EXE, REST_SERVER_EXE, (char*)nullptr);
            _exit(127);
        }
    }

    bool exited() {
        int status = 0;
        if (pid_ > 0 && waitpid(pid_, &status, WNOHANG) == pid_) { pid_ = -1; return true; }
        return pid_ <= 0;
    }

    void terminate() {
        if (pid_ > 0) {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
            pid_ = -1;
        }
    }
#endif
};

} // namespace test_support
