#include "strategies/EqualSplit.h"
#include <cmath>
#include <stdexcept>

std::map<std::string, double> EqualSplit::split(
    double total, const std::vector<Member>& members) const {
    if (members.empty()) throw std::invalid_argument("Group has no members.");
    if (!std::isfinite(total) || total <= 0) {
        throw std::invalid_argument("Total must be greater than 0.");
    }

    // Work in paise (integers) so 100 / 3 does not lose or invent money.
    const long long totalPaise = std::llround(total * 100.0);
    const long long n = static_cast<long long>(members.size());
    const long long base = totalPaise / n;
    const long long remainder = totalPaise % n;

    std::map<std::string, double> result;
    for (long long i = 0; i < n; ++i) {
        long long paise = base + (i < remainder ? 1 : 0);
        result[members[static_cast<std::size_t>(i)].getName()] = paise / 100.0;
    }
    return result;
}

std::string EqualSplit::name() const { return "Equal split"; }
