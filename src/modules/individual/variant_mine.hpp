#pragma once
// ============================================================================
// ВАРИАНТ: календарные вычисления и операции с датами.
//
// Вход:  ["ДД.ММ.ГГГГ", N]          N — целое в [-36500, 36500]
// Выход: ["Новая дата: ДД.ММ.ГГГГ", "День недели: ...", "Разница: X дней"]
//
// Даты переводятся в порядковый номер дня (от 01.01.1970) по алгоритму
// Говарда Хиннанта; <ctime> не используется (см. docs/chapter2-logic.md).
//
// ВАЖНО: имя namespace должно остаться TaskVariant — так работает task.hpp.
// ============================================================================

#include <string>
#include "../../json.hpp"

namespace TaskVariant {

    // Границы допустимого результата: номера дней для 01.01.0001 и 31.12.9999.
    constexpr long long MIN_DAY_NUMBER = -719162;
    constexpr long long MAX_DAY_NUMBER = 2932896;

    // ------------------------------------------------------------------------
    // Структура входных данных.
    // parse_error — parse() не умеет вернуть ошибку, поэтому её сообщает флаг;
    // validate() проверяет его первым.
    // ------------------------------------------------------------------------
    struct Input {
        bool      parse_error;
        int       day, month, year;
        long long days;
    };

    // ------------------------------------------------------------------------
    // Структура выходных данных.
    // ------------------------------------------------------------------------
    struct Output {
        std::string new_date;   // ДД.ММ.ГГГГ
        std::string weekday;    // название дня недели
        std::string diff;       // «X дней» с правильным склонением
    };

    // ------------------------------------------------------------------------
    // Вспомогательные функции календаря.
    // ------------------------------------------------------------------------
    inline bool is_leap(int y) {
        return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    }

    // Число дней в месяце.
    inline int dim(int y, int m) {
        static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (m == 2 && is_leap(y)) return 29;
        return d[m - 1];
    }

    inline long long floor_div(long long a, long long b) {
        long long q = a / b;
        if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
        return q;
    }

    // Номер дня от 01.01.1970 (отрицательный — до этой даты).
    inline long long days_from_civil(long long y, int m, int d) {
        y -= (m <= 2) ? 1 : 0;
        long long era = floor_div(y, 400);
        long long yoe = y - era * 400;
        long long mp  = (m + 9) % 12;
        long long doy = (153 * mp + 2) / 5 + d - 1;
        long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    // Обратное преобразование: номер дня → (год, месяц, день).
    inline void civil_from_days(long long n, int& y, int& m, int& d) {
        long long z   = n + 719468;
        long long era = floor_div(z, 146097);
        long long doe = z - era * 146097;
        long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        long long yy  = yoe + era * 400;
        long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        long long mp  = (5 * doy + 2) / 153;
        d = (int)(doy - (153 * mp + 2) / 5 + 1);
        m = (int)(mp < 10 ? mp + 3 : mp - 9);
        y = (int)(yy + (m <= 2 ? 1 : 0));
    }

    // Число с ведущими нулями до заданной ширины.
    inline std::string pad(long long v, size_t width) {
        std::string s = std::to_string(v);
        while (s.size() < width) s = "0" + s;
        return s;
    }

    // ------------------------------------------------------------------------
    // Проверка входных данных.
    // Возвращает "" если всё ок, иначе — текст ошибки.
    // ------------------------------------------------------------------------
    inline std::string validate(const Input& in) {
        if (in.parse_error)
            return "body must be [\"DD.MM.YYYY\", days]";
        if (in.year < 1 || in.year > 9999)
            return "year must be in [1, 9999]";
        if (in.month < 1 || in.month > 12)
            return "month must be in [1, 12]";
        if (in.day < 1 || in.day > dim(in.year, in.month))
            return "day is out of range for the given month";
        if (in.days < -36500 || in.days > 36500)
            return "days must be in [-36500, 36500]";
        long long n = days_from_civil(in.year, in.month, in.day) + in.days;
        if (n < MIN_DAY_NUMBER || n > MAX_DAY_NUMBER)
            return "resulting date must be in [01.01.0001, 31.12.9999]";
        return "";
    }

    // ------------------------------------------------------------------------
    // Основные расчёты.
    // ------------------------------------------------------------------------
    inline Output calculate(const Input& in) {
        static const char* names[7] = {
            "понедельник", "вторник", "среда", "четверг",
            "пятница", "суббота", "воскресенье"
        };

        long long n = days_from_civil(in.year, in.month, in.day) + in.days;
        int y, m, d;
        civil_from_days(n, y, m, d);

        // 01.01.1970 — четверг, значит индекс (n + 3) mod 7, 0 = понедельник.
        int wd = (int)(((n + 3) % 7 + 7) % 7);

        long long a = in.days < 0 ? -in.days : in.days;
        const char* word;
        if (a % 100 >= 11 && a % 100 <= 14) word = "дней";
        else if (a % 10 == 1)               word = "день";
        else if (a % 10 >= 2 && a % 10 <= 4) word = "дня";
        else                                word = "дней";

        Output out;
        out.new_date = pad(d, 2) + "." + pad(m, 2) + "." + pad(y, 4);
        out.weekday  = names[wd];
        out.diff     = std::to_string(in.days) + " " + word;
        return out;
    }

    // ------------------------------------------------------------------------
    // Разбор JSON-тела запроса в Input. Строгий: ["ДД.ММ.ГГГГ", N] и ничего
    // после ']' (тело сохраняется в БД как есть и выдаётся в истории).
    // ------------------------------------------------------------------------
    inline Input parse(const std::string& body) {
        Input in{};
        in.parse_error = true;

        size_t p = 0, n = body.size();
        auto ws = [&]() {
            while (p < n && (body[p] == ' ' || body[p] == '\t' ||
                             body[p] == '\n' || body[p] == '\r')) ++p;
        };
        auto digit = [&](size_t i) { return i < n && body[i] >= '0' && body[i] <= '9'; };

        ws();
        if (p >= n || body[p] != '[') return in;
        ++p; ws();

        // Строка с датой: без экранирования и управляющих символов.
        if (p >= n || body[p] != '"') return in;
        ++p;
        size_t q = p;
        while (q < n && body[q] != '"') {
            if (body[q] == '\\' || (unsigned char)body[q] < 0x20) return in;
            ++q;
        }
        if (q >= n) return in;
        std::string s = body.substr(p, q - p);
        p = q + 1;

        if (s.size() != 10 || s[2] != '.' || s[5] != '.') return in;
        for (size_t i : {0, 1, 3, 4, 6, 7, 8, 9})
            if (s[i] < '0' || s[i] > '9') return in;
        in.day   = std::stoi(s.substr(0, 2));
        in.month = std::stoi(s.substr(3, 2));
        in.year  = std::stoi(s.substr(6, 4));

        ws();
        if (p >= n || body[p] != ',') return in;
        ++p; ws();

        // Целое: [-] 1..9 цифр, без ведущих нулей (кроме самого «0»).
        bool neg = false;
        if (p < n && body[p] == '-') { neg = true; ++p; }
        size_t start = p;
        while (digit(p)) ++p;
        size_t len = p - start;
        if (len < 1 || len > 9) return in;
        if (len > 1 && body[start] == '0') return in;
        long long v = std::stoll(body.substr(start, len));
        in.days = neg ? -v : v;

        ws();
        if (p >= n || body[p] != ']') return in;
        ++p; ws();
        if (p != n) return in;

        in.parse_error = false;
        return in;
    }

    // ------------------------------------------------------------------------
    // Формирование JSON-ответа: массив из трёх строк.
    // ------------------------------------------------------------------------
    inline std::string to_json(const Output& out) {
        auto q = [](const std::string& s) { return "\"" + jesc(s) + "\""; };
        JArr a;
        a.add(q("Новая дата: " + out.new_date));
        a.add(q("День недели: " + out.weekday));
        a.add(q("Разница: " + out.diff));
        return a.str();
    }

} // namespace TaskVariant
