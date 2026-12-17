#ifndef MESSBILL_H
#define MESSBILL_H

#include <string>

// Result of a mess bill calculation (counts + rates -> total).
class MessBill {
private:
    int lunches;
    int dinners;
    double lunchRate;
    double dinnerRate;

public:
    MessBill(int lunches, int dinners, double lunchRate, double dinnerRate);

    int getLunches() const;
    int getDinners() const;
    double getLunchRate() const;
    double getDinnerRate() const;
    double total() const;

    std::string toString() const;
};

#endif
