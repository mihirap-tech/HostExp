#ifndef STUDENT_H
#define STUDENT_H

#include <string>
#include "models/User.h"

// INHERITANCE: Student IS-A User.
class Student : public User {
private:
    std::string rollNo;
    std::string roomNo;

public:
    Student(const std::string& name, const std::string& username,
            const std::string& password, const std::string& rollNo,
            const std::string& roomNo);

    const std::string& getRollNo() const;
    const std::string& getRoomNo() const;

    // POLYMORPHISM: overrides of the pure virtual functions in User.
    std::string getRole() const override;
    std::string describe() const override;
};

#endif
