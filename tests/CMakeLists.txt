# ============================================================================
# Тесты проекта.
#   unit_tests — модульные тесты TaskVariant (без сервера и HTTP);
#   api_tests  — тесты эндпоинтов: каждый TEST_CASE запускает настоящий
#                rest_server в отдельной временной папке со свежей БД;
#                эталонные запросы/ответы — файлы в api/fixtures/.
# Каждый TEST_CASE регистрируется в CTest как отдельный тест
# (doctest_discover_tests), поэтому виден в Test Explorer Visual Studio.
# ============================================================================

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/doctest.cmake)

# Общие настройки для всех тестовых программ
add_library(test_common INTERFACE)
target_include_directories(test_common INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
    ${PROJECT_SOURCE_DIR}/src)
target_compile_features(test_common INTERFACE cxx_std_17)
# doctest подключает стандартные заголовки вместо предварительных объявлений std::
target_compile_definitions(test_common INTERFACE
    DOCTEST_CONFIG_USE_STD_HEADERS
    DOCTEST_CONFIG_TREAT_CHAR_STAR_AS_STRING)   # const char* в отчёте — текстом
if(MSVC)
    # Убираем /W3 из флагов по умолчанию (только в этой папке), чтобы задать /W4
    string(REGEX REPLACE "/W[0-4]" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    # Исходники тестов в UTF-8 (кириллица в ожидаемых строках)
    target_compile_options(test_common INTERFACE /utf-8 /EHsc /W4 /bigobj)
endif()
if(WIN32)
    target_compile_definitions(test_common INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# main() для doctest собирается один раз
add_library(doctest_main STATIC doctest_main.cpp)
target_link_libraries(doctest_main PUBLIC test_common)

# ---- Модульные тесты --------------------------------------------------------
add_executable(unit_tests unit/test_variant.cpp)
target_link_libraries(unit_tests PRIVATE doctest_main)
doctest_discover_tests(unit_tests
    TEST_PREFIX "unit:"
    PROPERTIES LABELS unit TIMEOUT 120)

# ---- Тесты эндпоинтов -------------------------------------------------------
add_executable(api_tests
    api/test_calc_individual.cpp
    api/test_auth_rbac.cpp
    api/test_public.cpp)
target_link_libraries(api_tests PRIVATE doctest_main Threads::Threads)
if(WIN32)
    target_link_libraries(api_tests PRIVATE ws2_32)
endif()
# Путь к тестируемому серверу (пересобирается перед тестами) и к фикстурам
target_compile_definitions(api_tests PRIVATE
    REST_SERVER_EXE="$<TARGET_FILE:rest_server>"
    FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/api/fixtures")
add_dependencies(api_tests rest_server)
# Порт 8080 зашит в сервер — тесты API нельзя запускать параллельно
doctest_discover_tests(api_tests
    TEST_PREFIX "api:"
    PROPERTIES LABELS api RESOURCE_LOCK rest_server_port_8080 TIMEOUT 120)
