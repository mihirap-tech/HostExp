#include "strategies/CustomSplit.h"
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

CustomSplit::CustomSplit(const std::map<std::string, double>& amounts)
    : amounts(amounts) {}

std::map<std::string, double> CustomSplit::split(
    double total, const std::vector<Member>& members) const {
    if (members.empty()) throw std::invalid_argument("Group has no members.");
    if (!std::isfinite(total) || total <= 0) {
        throw std::invalid_argument("Total must be greater than 0.");
    }
    if (amounts.size() != members.size()) {
        throw std::invalid_argument("You must give an amount for every member (and only members).");
    }

    double sum = 0;
    for (const Member& m : members) {
        auto it = amounts.find(m.getName());
        if (it == amounts.end()) {
            throw std::invalid_argument("No amount given for member: " + m.getName());
        }
        if (it->second < 0) {
            throw std::invalid_argument("Amount cannot be negative for: " + m.getName());
        }
        sum += it->second;
    }

    if (std::fabs(sum - total) > 0.01) {
        std::ostringstream msg;
        msg << std::fixed << std::setprecision(2)
            << "Custom amounts add up to Rs " << sum << " but the total is Rs " << total << ".";
        throw std::invalid_argument(msg.str());
    }
    return amounts;
}

std::string CustomSplit::name() const { return "Custom split"; }
