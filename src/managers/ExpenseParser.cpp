#include "managers/ExpenseParser.h"
#include "models/Category.h"
#include "utils/DateUtils.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            cur += c;
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

struct Group {
    const char* category;
    std::vector<std::string> keywords;
};

const std::vector<Group>& keywordGroups() {
    static const std::vector<Group> groups = {
        {"Food", {"lunch", "dinner", "breakfast", "snack", "snacks", "food", "chai", "tea", "coffee",
                  "canteen", "meal", "meals", "pizza", "burger", "biryani", "maggi", "juice", "fruit",
                  "fruits", "sweets", "tiffin", "eat", "ate", "restaurant", "cafe", "swiggy", "zomato",
                  "samosa", "paratha", "milk", "bread", "eggs", "icecream", "cold", "drink", "drinks"}},
        {"Stationery", {"pen", "pens", "notebook", "notebooks", "book", "books", "stationery", "xerox",
                        "photocopy", "print", "printout", "printing", "pencil", "marker", "markers", "file",
                        "folder", "paper", "papers", "highlighter", "calculator", "register", "stapler",
                        "ruler", "eraser", "sheets"}},
        {"Laundry", {"laundry", "wash", "washing", "iron", "ironing", "dhobi", "detergent", "clothes",
                     "dryclean"}},
        {"Hostel/Shared Purchases", {"broom", "mop", "bucket", "shared", "common", "roommate", "roommates",
                                     "hostel", "bulb", "extension", "kettle", "fan", "cooler", "wifi",
                                     "electricity", "gas", "cleaning", "dustbin", "curtain", "mattress",
                                     "lock", "tissue", "soap", "room"}},
    };
    return groups;
}

const std::set<std::string>& stopWords() {
    static const std::set<std::string> w = {
        "spent", "spend", "paid", "pay", "bought", "buy", "on", "for", "at", "of", "the", "a", "an", "rs",
        "inr", "rupees", "rupee", "today", "yesterday", "ago", "day", "days", "before", "last", "my", "i",
        "to", "was", "got", "in", "from", "and", "with", "expense", "added", "add", "monday", "tuesday",
        "wednesday", "thursday", "friday", "saturday", "sunday"};
    return w;
}

void eraseFirst(std::string& text, const std::string& what) {
    std::size_t pos = text.find(what);
    if (pos != std::string::npos) text.erase(pos, what.size());
}

}  // namespace

std::string ExpenseParser::guessCategory(const std::string& text) {
    const std::vector<std::string> tokens = words(lower(text));
    std::string best;
    int bestScore = 0;
    for (const Group& g : keywordGroups()) {
        int score = 0;
        for (const std::string& t : tokens) {
            if (std::find(g.keywords.begin(), g.keywords.end(), t) != g.keywords.end()) ++score;
        }
        if (score > bestScore) {
            bestScore = score;
            best = g.category;
        }
    }
    return best;
}

ParsedExpense ExpenseParser::parse(const std::string& input, const std::string& today) {
    ParsedExpense p;
    std::string text = lower(input);
    eraseFirst(text, "\xE2\x82\xB9");   // the rupee sign

    // ---- date ----
    std::smatch m;
    static const std::regex isoRe(R"((\d{4})-(\d{2})-(\d{2}))");
    static const std::regex agoRe(R"((\d+)\s*days?\s*ago)");
    static const char* dayNames[] = {"sunday", "monday", "tuesday", "wednesday",
                                     "thursday", "friday", "saturday"};

    if (std::regex_search(text, m, isoRe) && DateUtils::isValid(m.str())) {
        p.date = m.str();
        text.erase(static_cast<std::size_t>(m.position()), static_cast<std::size_t>(m.length()));
    } else if (text.find("day before yesterday") != std::string::npos) {
        p.date = DateUtils::addDays(today, -2);
        eraseFirst(text, "day before yesterday");
    } else if (text.find("yesterday") != std::string::npos) {
        p.date = DateUtils::addDays(today, -1);
        eraseFirst(text, "yesterday");
    } else if (text.find("today") != std::string::npos) {
        p.date = today;
        eraseFirst(text, "today");
    } else if (std::regex_search(text, m, agoRe)) {
        p.date = DateUtils::addDays(today, -std::stoi(m[1].str()));
        text.erase(static_cast<std::size_t>(m.position()), static_cast<std::size_t>(m.length()));
    } else {
        const int todayWd = DateUtils::weekday(today);
        for (int wd = 0; wd < 7; ++wd) {
            if (text.find(dayNames[wd]) == std::string::npos) continue;
            int diff = (todayWd - wd + 7) % 7;
            if (diff == 0 && text.find("last " + std::string(dayNames[wd])) != std::string::npos) diff = 7;
            p.date = DateUtils::addDays(today, -diff);
            break;
        }
    }
    if (p.date.empty()) p.date = today;

    // ---- amount: a number next to a currency word wins, otherwise the largest number ----
    static const std::regex numRe(R"((\d+(?:,\d{3})*(?:\.\d+)?|\.\d+))");
    static const std::regex curAfterRe(R"((\d+(?:,\d{3})*(?:\.\d+)?)\s*(?:rs|inr|rupees?|/-))");
    static const std::regex curBeforeRe(R"((?:rs\.?|inr)\s*(\d+(?:,\d{3})*(?:\.\d+)?))");

    auto toNumber = [](std::string s) {
        s.erase(std::remove(s.begin(), s.end(), ','), s.end());
        return std::stod(s);
    };

    double amount = 0;
    std::string chosen;
    if (std::regex_search(text, m, curAfterRe) || std::regex_search(text, m, curBeforeRe)) {
        chosen = m[1].str();
        amount = toNumber(chosen);
    } else {
        for (std::sregex_iterator it(text.begin(), text.end(), numRe), end; it != end; ++it) {
            double v = toNumber(it->str());
            if (v > amount) {
                amount = v;
                chosen = it->str();
            }
        }
    }
    if (amount > 0 && std::isfinite(amount)) {
        p.ok = true;
        p.amount = amount;
        eraseFirst(text, chosen);
    }

    // ---- category ----
    p.category = guessCategory(text);
    if (p.category.empty()) p.category = "Miscellaneous";

    // ---- description: what is left after removing filler words and numbers ----
    std::ostringstream desc;
    bool first = true;
    for (const std::string& w : words(text)) {
        if (stopWords().count(w)) continue;
        if (std::all_of(w.begin(), w.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) continue;
        if (!first) desc << ' ';
        desc << w;
        first = false;
    }
    p.description = desc.str();
    if (!p.description.empty()) {
        p.description[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(p.description[0])));
    }
    return p;
}
