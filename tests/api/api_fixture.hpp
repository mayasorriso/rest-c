// ============================================================================
// Общая обвязка тестов эндпоинтов: свежий сервер на каждый TEST_CASE,
// короткие HTTP-хелперы поверх httplib::Client и чтение файлов-фикстур.
//
// Использование:
//   TEST_CASE_FIXTURE(ApiFixture, "...") {
//       auto r = post(CALC, R"(["01.01.2023", 10])", bearer(login("user1")));
//       CHECK(r.status == 200);
//   }
// ============================================================================
#pragma once

#include "server_process.hpp"
#include "doctest.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#ifndef FIXTURES_DIR
#  error "FIXTURES_DIR must be defined by CMake (path to tests/api/fixtures)"
#endif

namespace test_support {

// Пути API
inline const std::string API     = "/api/v1.1";
inline const std::string CALC    = API + "/works/calc-individual";
inline const std::string HIST    = API + "/works/history-individual";
inline const std::string LOGIN   = API + "/auth/login";
inline const std::string REG     = API + "/auth/register";
inline const std::string PROFILE = API + "/auth/profile";
inline const std::string USERS   = API + "/auth/users";
inline const std::string PASSWD  = API + "/auth/users/password";

// ---- Фикстуры ----------------------------------------------------------------

inline fs::path fixtures_dir() { return fs::u8path(FIXTURES_DIR); }

// Содержимое файла фикстуры без BOM и без пробелов/переводов строк в конце.
inline std::string read_fixture(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    REQUIRE_MESSAGE(f.good(), "cannot open fixture ", path.u8string());
    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    if (s.rfind("\xEF\xBB\xBF", 0) == 0) s.erase(0, 3);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    return s;
}
// Фикстура по пути относительно tests/api/fixtures/
inline std::string fixture(const std::string& relative) {
    return read_fixture(fixtures_dir() / fs::u8path(relative));
}

// Заменяет корректные метки времени "ГГГГ-ММ-ДД чч:мм:сс" на "<datetime>".
// Пустое или искажённое время не заменяется — сравнение с эталоном упадёт.
inline std::string mask_datetime(const std::string& body) {
    static const std::regex re(R"re("datetime":"\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}")re");
    return std::regex_replace(body, re, R"("datetime":"<datetime>")");
}

// ---- Текстовые хелперы для ответов ------------------------------------------

// Значение строкового поля "key":"..." (без экранирования) или ""
inline std::string string_field(const std::string& body, const std::string& key) {
    std::string pat = "\"" + key + "\":\"";
    auto p = body.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    auto e = body.find('"', p);
    return e == std::string::npos ? "" : body.substr(p, e - p);
}

// Значение числового поля "key":123; если поля нет — тест прерывается
inline long long number_field(const std::string& body, const std::string& key) {
    std::string pat = "\"" + key + "\":";
    auto p = body.find(pat);
    REQUIRE_MESSAGE(p != std::string::npos, "no numeric field '", key, "' in: ", body);
    return std::stoll(body.substr(p + pat.size()));
}

// Число записей в ответах-списках (/history, /admin/stats, ...): каждая
// запись — объект, начинающийся с {"id":
inline size_t count_entries(const std::string& body) {
    size_t n = 0;
    for (auto p = body.find("{\"id\":"); p != std::string::npos; p = body.find("{\"id\":", p + 1))
        ++n;
    return n;
}

// ---- HTTP ---------------------------------------------------------------------

// Ответ сервера; status = -1, если соединение не удалось
struct Resp {
    int status = -1;
    std::string body;
};

inline httplib::Headers bearer(const std::string& token) {
    return {{"Authorization", "Bearer " + token}};
}

struct ApiFixture {
    ServerProcess server;            // поднимается первым, гасится последним
    httplib::Client client{kHost, kPort};

    ApiFixture() {
        client.set_connection_timeout(2, 0);
        client.set_read_timeout(15, 0);
    }

    static Resp wrap(const httplib::Result& r) {
        Resp out;
        if (r) { out.status = r->status; out.body = r->body; }
        return out;
    }

    Resp get(const std::string& path, const httplib::Headers& h = {}) {
        return wrap(client.Get(path, h));
    }
    Resp post(const std::string& path, const std::string& body, const httplib::Headers& h = {}) {
        return wrap(client.Post(path, h, body, "application/json"));
    }
    Resp put(const std::string& path, const std::string& body, const httplib::Headers& h = {}) {
        return wrap(client.Put(path, h, body, "application/json"));
    }
    Resp del(const std::string& path, const std::string& body, const httplib::Headers& h = {}) {
        return wrap(client.Delete(path, h, body, "application/json"));
    }

    // Значения подставляются как есть: кавычки внутри передаются уже
    // экранированными (R"(a\"b)").
    static std::string creds(const std::string& user, const std::string& pass) {
        return "{\"username\":\"" + user + "\",\"password\":\"" + pass + "\"}";
    }

    // Токен или пустая строка, если вход не удался
    std::string login(const std::string& user, const std::string& pass) {
        auto r = post(LOGIN, creds(user, pass));
        return r.status == 200 ? string_field(r.body, "token") : "";
    }
    // Стартовые пользователи: пароль совпадает с именем
    std::string login(const std::string& user) {
        std::string t = login(user, user);
        REQUIRE_MESSAGE(!t.empty(), "cannot log in as ", user);
        return t;
    }

    int change_password(const std::string& token, const std::string& user,
                        const std::string& new_password) {
        return put(PASSWD,
                   "{\"username\":\"" + user + "\",\"new_password\":\"" + new_password + "\"}",
                   bearer(token)).status;
    }

    int calc(const std::string& token, const std::string& body) {
        return post(CALC, body, bearer(token)).status;
    }
};

} // namespace test_support
