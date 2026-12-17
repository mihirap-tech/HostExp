#ifndef LEDGERTYPES_H
#define LEDGERTYPES_H

#include <map>
#include <string>

// One bill paid by a group member and shared between members.
struct SharedExpense {
    int id = 0;
    std::string group, payer, description, date;
    double total = 0;
    std::map<std::string, double> shares;   // member -> what that member's share is
};

// A payment between two members that clears (part of) a debt.
struct Settlement {
    int id = 0;
    std::string group, from, to, date;
    double amount = 0;
};

// "from" should pay "to" this amount.
struct Transfer {
    std::string from, to;
    double amount = 0;
};

#endif
