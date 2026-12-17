#include "managers/MessBillManager.h"
#include "managers/DatabaseManager.h"
#include "utils/DateUtils.h"
#include <cmath>
#include <stdexcept>

MessBillManager::MessBillManager(DatabaseManager* db, const std::string& owner)
    : lunchRate(40.0), dinnerRate(50.0), db(db), owner(owner) {
    if (db) {
        db->loadMessRates(owner, lunchRate, dinnerRate);   // keeps defaults if nothing saved
        records = db->loadAttendance(owner);
    }
}

void MessBillManager::setRates(double newLunchRate, double newDinnerRate) {
    if (!std::isfinite(newLunchRate) || !std::isfinite(newDinnerRate) ||
        newLunchRate < 0 || newDinnerRate < 0) {
        throw std::invalid_argument("Rates cannot be negative.");
    }
    if (db) db->saveMessRates(owner, newLunchRate, newDinnerRate);
    lunchRate = newLunchRate;
    dinnerRate = newDinnerRate;
}

double MessBillManager::getLunchRate() const { return lunchRate; }
double MessBillManager::getDinnerRate() const { return dinnerRate; }

void MessBillManager::markAttendance(const std::string& date, bool lunch, bool dinner) {
    Attendance record(date, lunch, dinner);        // validates the date
    if (db) db->saveAttendance(owner, record);     // INSERT OR REPLACE: create or update the day

    for (Attendance& a : records) {
        if (a.getDate() == date) {
            a.setLunch(lunch);
            a.setDinner(dinner);
            return;
        }
    }
    records.push_back(record);
}

MessBill MessBillManager::calculateBill(const std::string& month) const {
    if (!DateUtils::isValidMonth(month)) {
        throw std::invalid_argument("Invalid month (use YYYY-MM): " + month);
    }
    int lunches = 0, dinners = 0;
    for (const Attendance& a : records) {
        if (DateUtils::monthOf(a.getDate()) != month) continue;
        if (a.hadLunch()) ++lunches;
        if (a.hadDinner()) ++dinners;
    }
    return MessBill(lunches, dinners, lunchRate, dinnerRate);
}

std::size_t MessBillManager::recordCount() const { return records.size(); }

const std::vector<Attendance>& MessBillManager::getRecords() const { return records; }
