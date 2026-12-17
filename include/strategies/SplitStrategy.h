#ifndef SPLITSTRATEGY_H
#define SPLITSTRATEGY_H

#include <map>
#include <string>
#include <vector>
#include "models/Member.h"

// ABSTRACT strategy: defines WHAT a split does, not HOW.
// Derived classes decide how the total is divided (POLYMORPHISM).
class SplitStrategy {
public:
    virtual ~SplitStrategy() = default;

    // Returns: member name -> amount that member owes.
    virtual std::map<std::string, double> split(
        double total, const std::vector<Member>& members) const = 0;

    virtual std::string name() const = 0;
};

#endif
