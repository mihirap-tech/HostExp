#ifndef ATTENDANCE_H
#define ATTENDANCE_H

#include <string>

// Mess attendance for one day: did the student eat lunch / dinner?
class Attendance {
private:
    std::string date;   // YYYY-MM-DD
    bool lunch;
    bool dinner;

public:
    Attendance(const std::string& date, bool lunch, bool dinner);

    const std::string& getDate() const;
    bool hadLunch() const;
    bool hadDinner() const;

    void setLunch(bool value);
    void setDinner(bool value);
};

#endif
