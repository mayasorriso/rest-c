// ============================================================================
// Публичные и служебные эндпоинты: /history, /counters, /admin/stats,
// /admin/run-tests, обработка неизвестного пути.
// ============================================================================
#include "api_fixture.hpp"

using namespace test_support;

namespace {
long long failed_validations(ApiFixture& f) {
    return number_field(f.get(API + "/counters").body, "failed_validations");
}
} // namespace

// №3: неизвестный путь отвечает прежним общим форматом ошибки
TEST_CASE_FIXTURE(ApiFixture, "unknown path - generic error body") {
    auto r = get(API + "/no-such-path");
    CHECK(r.status == 404);
    CHECK(r.body == R"({"status":404,"error":"Request failed","path":"/api/v1.1/no-such-path"})");
}

// №9: публичная история — расчёты всех пользователей, без имён;
// время заменяется на <datetime>
TEST_CASE_FIXTURE(ApiFixture, "history - matches fixture without usernames") {
    REQUIRE(calc(login("user1"),
                 fixture("calc-individual/200-control-example-1.request.json")) == 200);
    REQUIRE(calc(login("admin1"),
                 fixture("calc-individual/200-control-example-2.request.json")) == 200);

    auto r = get(API + "/history");
    CHECK(r.status == 200);
    CHECK(mask_datetime(r.body) == fixture("history/history-public.response.json"));
    CHECK(r.body.find("\"username\"") == std::string::npos);
}

// №4: limit приводится к диапазону [1, MAX_HISTORY_LIMIT = 20]
TEST_CASE_FIXTURE(ApiFixture, "history - limit is clamped") {
    auto token = login("user1");
    auto count = [&](const std::string& query) {
        return count_entries(get(API + "/history" + query).body);
    };
    for (int i = 0; i < 3; ++i) REQUIRE(calc(token, R"(["01.01.2023", 1])") == 200);
    CHECK(count("?limit=-1") == 1);
    CHECK(count("?limit=0") == 1);
    CHECK(count("?limit=2") == 2);

    for (int i = 0; i < 25; ++i) REQUIRE(calc(token, R"(["01.01.2023", 1])") == 200);
    CHECK(count("?limit=1000") == 20);
}

// №6: у записей журнала заполнено время
TEST_CASE_FIXTURE(ApiFixture, "admin stats - log entries have datetime") {
    auto token = login("admin1");                     // вход сам пишет запись в журнал
    calc(token, R"(["31.04.2023", 0])");              // и ошибка валидации тоже
    auto r = get(API + "/admin/stats", bearer(token));
    CHECK(r.status == 200);
    INFO("ответ: ", r.body);
    // у каждой записи время вида "ГГГГ-ММ-ДД чч:мм:сс": маскируются все
    const std::string masked = mask_datetime(r.body);
    const std::string mark = R"("datetime":"<datetime>")";
    size_t well_formed = 0;
    for (auto p = masked.find(mark); p != std::string::npos; p = masked.find(mark, p + 1))
        ++well_formed;
    CHECK(count_entries(r.body) >= 2);
    CHECK(well_formed == count_entries(r.body));
}

// №7: счётчик ошибок валидации
TEST_CASE_FIXTURE(ApiFixture, "counters - failed_validations counts only errors") {
    auto token = login("user1");
    auto before = failed_validations(*this);
    calc(token, R"(["31.04.2023", 0])");
    calc(token, R"(["01.01.2023", 99999])");
    calc(token, R"(["01.01.2023", 1])");
    CHECK(failed_validations(*this) - before == 2);
}

// Встроенное самотестирование сервера (20 проверок внутри сервера)
TEST_CASE_FIXTURE(ApiFixture, "admin run-tests - built-in self-test passes") {
    auto r = get(API + "/admin/run-tests", bearer(login("owner1")));
    REQUIRE(r.status == 200);
    INFO("ответ: ", r.body);
    CHECK(string_field(r.body, "status") == "success");
    CHECK(number_field(r.body, "total_tests") == 20);
    CHECK(number_field(r.body, "passed") == 20);
    CHECK(number_field(r.body, "failed") == 0);
}
