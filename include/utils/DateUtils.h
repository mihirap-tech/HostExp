#ifndef DATEUTILS_H
#define DATEUTILS_H

// Small helper functions for dates stored as "YYYY-MM-DD" strings.
// Header-only (everything is inline) so no extra .cpp file is needed.

#include <cctype>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <string>

namespace DateUtils {

inline bool isLeap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

inline int daysInMonth(int y, int m) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && isLeap(y)) return 29;
    return days[m - 1];
}

// Strictly checks the format YYYY-MM-DD and splits it into numbers.
inline bool parse(const std::string& d, int& y, int& m, int& day) {
    if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (i == 4 || i == 7) continue;
        if (!std::isdigit(static_cast<unsigned char>(d[i]))) return false;
    }
    y = std::stoi(d.substr(0, 4));
    m = std::stoi(d.substr(5, 2));
    day = std::stoi(d.substr(8, 2));
    if (m < 1 || m > 12) return false;
    if (day < 1 || day > daysInMonth(y, m)) return false;
    return true;
}

inline bool isValid(const std::string& d) {
    int y, m, day;
    return parse(d, y, m, day);
}

// "YYYY-MM" part of a valid date.
inline std::string monthOf(const std::string& d) {
    return d.substr(0, 7);
}

// "YYYY-MM" check (used for monthly reports and bills).
inline bool isValidMonth(const std::string& month) {
    return month.size() == 7 && isValid(month + "-01");
}

// Number of days since 1970-01-01 (lets us subtract two dates).
inline long toDays(const std::string& d) {
    int y, m, day;
    if (!parse(d, y, m, day)) {
        throw std::invalid_argument("Invalid date (use YYYY-MM-DD): " + d);
    }
    y -= (m <= 2);
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// Opposite of toDays: days since 1970-01-01 -> "YYYY-MM-DD".
inline std::string fromDays(long z) {
    z += 719468;
    const long era = (z >= 0 ? z : z - 146096) / 146097;
    const long doe = z - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long mp = (5 * doy + 2) / 153;
    const long d = doy - (153 * mp + 2) / 5 + 1;
    const long m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%04ld-%02ld-%02ld", y, m, d);
    return std::string(buf);
}

inline std::string addDays(const std::string& date, int days) {
    return fromDays(toDays(date) + days);
}

// 0 = Sunday ... 6 = Saturday
inline int weekday(const std::string& date) {
    long d = toDays(date);
    return static_cast<int>(((d + 4) % 7 + 7) % 7);
}

inline std::string today() {
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", lt);
    return std::string(buf);
}

}  // namespace DateUtils

#endif
