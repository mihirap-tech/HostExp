#include "models/Attendance.h"
#include "utils/DateUtils.h"
#include <stdexcept>

Attendance::Attendance(const std::string& date, bool lunch, bool dinner)
    : date(date), lunch(lunch), dinner(dinner) {
    if (!DateUtils::isValid(date)) {
        throw std::invalid_argument("Invalid date (use YYYY-MM-DD): " + date);
    }
}

const std::string& Attendance::getDate() const { return date; }
bool Attendance::hadLunch() const { return lunch; }
bool Attendance::hadDinner() const { return dinner; }
void Attendance::setLunch(bool value) { lunch = value; }
void Attendance::setDinner(bool value) { dinner = value; }
