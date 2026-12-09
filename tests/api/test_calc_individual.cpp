// ============================================================================
// Эндпоинты индивидуального модуля:
//   POST /api/v1.1/works/calc-individual
//   GET  /api/v1.1/works/history-individual
// ============================================================================
#include "api_fixture.hpp"

#include <algorithm>
#include <vector>

using namespace test_support;

// Пары файлов в fixtures/calc-individual/:
//   <код>-<имя>.request.json  — тело запроса (отправляется как есть);
//   <код>-<имя>.response.json — ожидаемое тело ответа (сравнивается точно).
// <код> — ожидаемый HTTP-статус. Запросы отправляются от имени user1.
TEST_CASE_FIXTURE(ApiFixture, "calc-individual - request and response fixtures") {
    const fs::path dir = fixtures_dir() / "calc-individual";
    const std::string suffix = ".request.json";

    std::vector<fs::path> requests;
    for (auto& e : fs::directory_iterator(dir)) {
        std::string name = e.path().filename().u8string();
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
            requests.push_back(e.path());
    }
    std::sort(requests.begin(), requests.end());
    REQUIRE_MESSAGE(!requests.empty(), "no fixtures in ", dir.u8string());

    auto token = login("user1");
    for (auto& req : requests) {
        std::string file = req.filename().u8string();
        std::string name = file.substr(0, file.size() - suffix.size());
        INFO("фикстура: ", name);

        fs::path resp = dir / fs::u8path(name + ".response.json");
        CHECK_MESSAGE(fs::exists(resp), "missing ", resp.filename().u8string());
        if (!fs::exists(resp)) continue;

        auto r = post(CALC, read_fixture(req), bearer(token));
        CHECK(r.status == std::stoi(name));           // "400-..." -> 400
        CHECK(r.body == read_fixture(resp));
    }
}

TEST_CASE_FIXTURE(ApiFixture, "calc-individual - available to every role") {
    const std::string body = fixture("calc-individual/200-control-example-1.request.json");
    for (const char* user : {"user1", "admin1", "owner1"}) {
        INFO("роль: ", user);
        auto token = login(user);
        CHECK(calc(token, body) == 200);
        CHECK(get(HIST, bearer(token)).status == 200);
    }
}

TEST_CASE_FIXTURE(ApiFixture, "calc-individual - requests without a valid token give 401") {
    auto token = login("user1");
    const std::string body = R"(["01.01.2023", 1])";
    CHECK(post(CALC, body).status == 401);
    CHECK(post(CALC, body, bearer("bad")).status == 401);
    CHECK(post(CALC, body, {{"Authorization", token}}).status == 401);  // без "Bearer "
    CHECK(get(HIST).status == 401);
    CHECK(get(HIST, bearer("bad")).status == 401);
    // 401 имеет приоритет над 400
    CHECK(post(CALC, "мусор").status == 401);
}

// История содержит только свои расчёты; время заменяется на <datetime>
TEST_CASE_FIXTURE(ApiFixture, "history-individual - matches fixture") {
    auto tu = login("user1"), ta = login("admin1");
    REQUIRE(calc(tu, fixture("calc-individual/200-control-example-1.request.json")) == 200);
    REQUIRE(calc(ta, fixture("calc-individual/200-control-example-2.request.json")) == 200);

    auto r = get(HIST, bearer(tu));
    CHECK(r.status == 200);
    CHECK(mask_datetime(r.body) == fixture("history/history-individual-user1.response.json"));
}

// №4: limit=-1 приводится к 1
TEST_CASE_FIXTURE(ApiFixture, "history-individual - negative limit gives one entry") {
    auto token = login("user1");
    for (int i = 0; i < 3; ++i) REQUIRE(calc(token, R"(["01.01.2023", 1])") == 200);
    CHECK(count_entries(get(HIST, bearer(token)).body) == 3);
    CHECK(count_entries(get(HIST + "?limit=-1", bearer(token)).body) == 1);
}
