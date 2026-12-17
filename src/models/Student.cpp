#include "models/Student.h"

Student::Student(const std::string& name, const std::string& username,
                 const std::string& password, const std::string& rollNo,
                 const std::string& roomNo)
    : User(name, username, password), rollNo(rollNo), roomNo(roomNo) {}

const std::string& Student::getRollNo() const { return rollNo; }
const std::string& Student::getRoomNo() const { return roomNo; }

std::string Student::getRole() const { return "Student"; }

std::string Student::describe() const {
    return getName() + " (Room " + roomNo + ")";
}
