#include "models/MessBill.h"
#include <iomanip>
#include <sstream>
#include <stdexcept>

MessBill::MessBill(int lunches, int dinners, double lunchRate, double dinnerRate)
    : lunches(lunches), dinners(dinners), lunchRate(lunchRate), dinnerRate(dinnerRate) {
    if (lunches < 0 || dinners < 0) {
        throw std::invalid_argument("Meal counts cannot be negative.");
    }
    if (lunchRate < 0 || dinnerRate < 0) {
        throw std::invalid_argument("Meal rates cannot be negative.");
    }
}

int MessBill::getLunches() const { return lunches; }
int MessBill::getDinners() const { return dinners; }
double MessBill::getLunchRate() const { return lunchRate; }
double MessBill::getDinnerRate() const { return dinnerRate; }

double MessBill::total() const {
    return lunches * lunchRate + dinners * dinnerRate;
}

std::string MessBill::toString() const {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2)
        << "Lunches: " << lunches << " x Rs " << lunchRate << " = Rs " << lunches * lunchRate << "\n"
        << "Dinners: " << dinners << " x Rs " << dinnerRate << " = Rs " << dinners * dinnerRate << "\n"
        << "TOTAL BILL: Rs " << total();
    return out.str();
}
