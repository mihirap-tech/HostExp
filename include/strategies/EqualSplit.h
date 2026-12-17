#ifndef EQUALSPLIT_H
#define EQUALSPLIT_H

#include "strategies/SplitStrategy.h"

// Everyone pays the same (extra paise are given to the first few members).
class EqualSplit : public SplitStrategy {
public:
    std::map<std::string, double> split(
        double total, const std::vector<Member>& members) const override;
    std::string name() const override;
};

#endif
