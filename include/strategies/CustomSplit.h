#ifndef CUSTOMSPLIT_H
#define CUSTOMSPLIT_H

#include "strategies/SplitStrategy.h"

// Each member pays an amount the user decides. Amounts must add up to the total.
class CustomSplit : public SplitStrategy {
private:
    std::map<std::string, double> amounts;

public:
    explicit CustomSplit(const std::map<std::string, double>& amounts);

    std::map<std::string, double> split(
        double total, const std::vector<Member>& members) const override;
    std::string name() const override;
};

#endif
