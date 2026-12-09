// ============================================================================
// Авторизация и права доступа: /api/v1.1/auth/*, /api/v1.1/admin/stats.
// Каждый TEST_CASE работает со свежей БД.
// ============================================================================
#include "api_fixture.hpp"

using namespace test_support;

// №1: 401 без токена, 403 без прав
TEST_CASE_FIXTURE(ApiFixture, "rbac - admin endpoints without token give 401") {
    CHECK(get(USERS).status == 401);
    CHECK(get(API + "/admin/stats").status == 401);
    CHECK(del(USERS, R"({"username":"x"})").status == 401);
}

TEST_CASE_FIXTURE(ApiFixture, "rbac - admin endpoints for role user give 403") {
    auto user = bearer(login("user1"));
    CHECK(get(USERS, user).status == 403);
    CHECK(get(API + "/admin/stats", user).status == 403);
    CHECK(del(USERS, R"({"username":"x"})", user).status == 403);
    CHECK(get(USERS, bearer(login("admin1"))).status == 200);
}

// №2: кто кому может менять пароль
TEST_CASE_FIXTURE(ApiFixture, "password change - permissions by role") {
    auto tu = login("user1"), ta = login("admin1"), to = login("owner1");
    CHECK(change_password(tu, "admin1", "hacked") == 403);   // user -> чужой
    CHECK(change_password(ta, "owner1", "hacked") == 403);   // admin -> owner
    CHECK(change_password(ta, "user1", "user1") == 200);     // admin -> user
    CHECK(change_password(ta, "admin1", "admin1") == 200);   // admin -> себе
    CHECK(change_password(to, "admin1", "admin1") == 200);   // owner -> admin
    CHECK_FALSE(login("owner1", "owner1").empty());           // пароль owner не изменён
}

// №8: несуществующий пользователь и короткий пароль
TEST_CASE_FIXTURE(ApiFixture, "password change - unknown user and short password") {
    auto tu = login("user1"), ta = login("admin1"), to = login("owner1");
    CHECK(change_password(ta, "nobody", "abcd") == 404);
    CHECK(change_password(to, "nobody", "abcd") == 404);
    CHECK(change_password(tu, "nobody", "abcd") == 403);     // права проверяются раньше
    CHECK(change_password(ta, "user1", "abc") == 400);
}

TEST_CASE_FIXTURE(ApiFixture, "password change by admin revokes target sessions") {
    REQUIRE(post(REG, creds("victim", "victim")).status == 200);
    auto ta = login("admin1");
    auto v1 = login("victim", "victim");
    auto v2 = login("victim", "victim");
    REQUIRE_FALSE(v1.empty());
    REQUIRE_FALSE(v2.empty());

    CHECK(get(PROFILE, bearer(v1)).status == 200);
    CHECK(change_password(ta, "victim", "newpass") == 200);
    CHECK(get(PROFILE, bearer(v1)).status == 401);
    CHECK(get(PROFILE, bearer(v2)).status == 401);
    CHECK_FALSE(login("victim", "newpass").empty());
}

TEST_CASE_FIXTURE(ApiFixture, "password change by self keeps own token") {
    REQUIRE(post(REG, creds("victim", "victim")).status == 200);
    auto v = login("victim", "victim");
    REQUIRE_FALSE(v.empty());
    CHECK(change_password(v, "victim", "another") == 200);
    CHECK(get(PROFILE, bearer(v)).status == 200);
}

TEST_CASE_FIXTURE(ApiFixture, "delete user - sessions and login are gone") {
    REQUIRE(post(REG, creds("victim", "victim")).status == 200);
    auto ta = login("admin1");
    auto v = login("victim", "victim");
    REQUIRE_FALSE(v.empty());
    // У пользователя есть расчёт: удаление не должно ломаться на связанных записях
    CHECK(calc(v, R"(["01.01.2023", 1])") == 200);

    CHECK(del(USERS, R"({"username":"victim"})", bearer(ta)).status == 200);
    CHECK(get(PROFILE, bearer(v)).status == 401);
    CHECK(login("victim", "victim").empty());
    CHECK(del(USERS, R"({"username":"victim"})", bearer(ta)).status == 404);
}

TEST_CASE_FIXTURE(ApiFixture, "auth - escaped quotes in JSON strings") {
    // Тело: {"username":"a\"b","password":"pass\"word"}
    CHECK(post(REG, creds(R"(a\"b)", R"(pass\"word)")).status == 200);
    CHECK(post(LOGIN, creds(R"(a\"b)", R"(pass\"word)")).status == 200);
}

TEST_CASE_FIXTURE(ApiFixture, "auth - brute-force lockout after 5 failures") {
    for (int i = 0; i < 5; ++i) post(LOGIN, creds("user1", "wrong"));
    CHECK(post(LOGIN, creds("user1", "wrong")).status == 429);
    CHECK(post(LOGIN, creds("user1", "user1")).status == 429);   // верный пароль тоже ждёт
    CHECK(post(LOGIN, creds("admin1", "admin1")).status == 200); // другие имена не блокируются
}
