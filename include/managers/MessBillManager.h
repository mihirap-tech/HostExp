#ifndef MESSBILLMANAGER_H
#define MESSBILLMANAGER_H

#include <string>
#include <vector>
#include "models/Attendance.h"
#include "models/MessBill.h"

class DatabaseManager;   // forward declaration

class MessBillManager {
private:
    std::vector<Attendance> records;
    double lunchRate;
    double dinnerRate;
    DatabaseManager* db;     // nullptr = memory-only mode
    std::string owner;       // username that owns these records

public:
    // Default rates (if nothing saved yet): Rs 40 lunch, Rs 50 dinner
    explicit MessBillManager(DatabaseManager* db = nullptr, const std::string& owner = "");

    void setRates(double newLunchRate, double newDinnerRate);
    double getLunchRate() const;
    double getDinnerRate() const;

    // Creates the day's record, or updates it if that date already exists.
    void markAttendance(const std::string& date, bool lunch, bool dinner);

    MessBill calculateBill(const std::string& month) const;   // "YYYY-MM"
    std::size_t recordCount() const;
    const std::vector<Attendance>& getRecords() const;
};

#endif
