#include "managers/ChatbotManager.h"
#include "managers/ExpenseParser.h"
#include "models/Category.h"
#include "strategies/EqualSplit.h"
#include "utils/DateUtils.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <iterator>
#include <iomanip>
#include <map>
#include <regex>
#include <set>
#include <sstream>

namespace {

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
const char* const kMonthNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                   "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* const kDayNames[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

std::string lowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int percent(double share) { return static_cast<int>(std::lround(share * 100)); }

// Exact amount: 5420 -> "₹5,420", 33.34 -> "₹33.34" (used where paise matter: splits and group balances)
std::string rsx(double value, bool roundBig = false) {
    const bool negative = value < 0;
    value = std::fabs(value);
    if (roundBig && value >= 100) value = std::round(value);
    std::ostringstream num;
    if (std::fabs(value - std::round(value)) < 0.005) num << static_cast<long long>(std::llround(value));
    else num << std::fixed << std::setprecision(2) << value;
    std::string s = num.str(), frac;
    const std::size_t dot = s.find('.');
    if (dot != std::string::npos) {
        frac = s.substr(dot);
        s = s.substr(0, dot);
    }
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<std::size_t>(i), ",");
    return std::string(negative ? "-" : "") + "\xE2\x82\xB9" + s + frac;
}

// Everyday amount: big numbers are rounded to whole rupees, small ones keep their paise.
std::string rs(double value) { return rsx(value, true); }

std::string niceDate(const std::string& iso) {
    int y, m, d;
    if (!DateUtils::parse(iso, y, m, d)) return iso;
    return std::to_string(d) + " " + kMonthNames[m - 1];
}

std::string prevMonthOf(const std::string& month) {
    int y = std::stoi(month.substr(0, 4)), m = std::stoi(month.substr(5, 2));
    if (--m == 0) {
        m = 12;
        --y;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d", y, m);
    return buf;
}

std::string monthName(const std::string& month) { return kMonthNames[std::stoi(month.substr(5, 2)) - 1]; }

// ---------------------------------------------------------------------------
// Reading what the user typed: words, stems, numbers, typos
// ---------------------------------------------------------------------------
std::vector<std::string> wordsOf(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (std::isalnum(c)) {
            cur += static_cast<char>(std::tolower(c));
        } else if (c == '\'') {
            continue;                                              // what's -> whats
        } else if (c == 0xE2 && i + 2 < text.size() &&
                   static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(text[i + 2]) == 0x99) {
            i += 2;                                                // curly apostrophe
        } else if (!cur.empty()) {                                 // anything else (space, emoji, rupee sign) splits words
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Crude stemmer so "spending", "spent", "spends" all become "spend". Used on both sides of every match.
std::string stemWord(std::string w) {
    static const std::map<std::string, std::string> irregular = {
        {"spent", "spend"}, {"bought", "buy"}, {"paid", "pay"}, {"ate", "eat"}, {"went", "go"},
        {"owed", "owe"}, {"owes", "owe"}, {"owing", "owe"}, {"lunches", "lunch"}, {"whats", "what"},
        {"hows", "how"}, {"im", "i"}, {"ive", "i"}, {"dont", "do"}, {"cant", "can"}, {"u", "you"},
        {"ur", "your"}, {"r", "are"}, {"pls", "please"}, {"plz", "please"}, {"wanna", "want"},
        {"gonna", "go"}, {"rupees", "rs"}, {"rupee", "rs"}, {"inr", "rs"}, {"monthend", "end"},
        {"todays", "today"}, {"tmrw", "tomorrow"}, {"cheaper", "cheapest"}, {"smaller", "smallest"}};
    auto it = irregular.find(w);
    if (it != irregular.end()) w = it->second;
    auto ends = [&](const char* suf) {
        const std::size_t n = std::strlen(suf);
        return w.size() > n && w.compare(w.size() - n, n, suf) == 0;
    };
    for (int i = 0; i < 3; ++i) {
        if (w.size() > 4 && ends("ies")) w = w.substr(0, w.size() - 3) + "y";
        else if (w.size() > 5 && ends("ing")) w.resize(w.size() - 3);
        else if (w.size() > 4 && ends("ed")) w.resize(w.size() - 2);
        else if (w.size() > 4 && (ends("sses") || ends("ses") || ends("xes") || ends("ches") ||
                                  ends("shes") || ends("zes"))) w.resize(w.size() - 2);
        else if (w.size() > 3 && ends("s") && !ends("ss") && !ends("us")) w.resize(w.size() - 1);
        else break;
    }
    if (w.size() > 2 && w.back() == 'e') w.pop_back();
    if (w.size() > 3 && w[w.size() - 1] == w[w.size() - 2] && !std::strchr("aeiouls", w.back())) w.pop_back();
    return w;
}

const std::set<std::string>& stopWords() {
    static const std::set<std::string> s = [] {
        std::set<std::string> out;
        for (const char* w : {"the", "a", "an", "is", "are", "am", "was", "were", "be", "been", "do", "did",
                              "does", "my", "me", "i", "you", "your", "it", "its", "this", "that", "to", "of",
                              "on", "in", "for", "at", "by", "with", "and", "or", "what", "which", "how",
                              "can", "could", "would", "should", "will", "tell", "show", "give", "please",
                              "about", "there", "any", "some", "if", "so", "just", "now", "get", "got",
                              "than", "then", "as", "from", "up", "out", "into", "have", "has", "had",
                              "want", "need", "like", "thing", "one", "much", "many", "more", "most", "our",
                              "we", "us", "they", "them", "he", "she", "ok", "okay", "hey", "hi", "hello"}) {
            out.insert(stemWord(w));
        }
        return out;
    }();
    return s;
}

std::vector<double> numbersIn(const std::string& raw) {
    static const std::regex re(R"((\d+(?:,\d{3})*(?:\.\d+)?)\s*(k\b)?)", std::regex::icase);
    std::vector<double> out;
    for (std::sregex_iterator it(raw.begin(), raw.end(), re), end; it != end; ++it) {
        std::string digits = (*it)[1].str();
        digits.erase(std::remove(digits.begin(), digits.end(), ','), digits.end());
        double v = std::stod(digits);
        if ((*it)[2].matched) v *= 1000;
        out.push_back(v);
    }
    return out;
}

int editDistance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

// ---------------------------------------------------------------------------
// Every question the bot knows. A "rule" is a list of word groups; the rule matches when EVERY
// group has at least one of its words in the message ("a|b" = a or b, "!a|b" = none of them).
// ---------------------------------------------------------------------------
enum class Id {
    Greet, Thanks, Bye, HowAreYou, WhoAreYou, IsAi, Joke, FeelBad, Compliment,
    MenuAll, MenuExpenses, MenuBudget, MenuMess, MenuGroups, MenuAnalytics, MenuHelp,
    // expenses
    SpentTotal, Biggest, Cheapest, LastN, LoggedToday,
    // budget
    Afford, WhatIf, SaveGoal, SafeToday, SafeDaily, SafeWeekly, ReduceDaily, BudgetStatus, PlanBudget,
    Survive, HowBroke, Cooked,
    // mess
    MessSkip, MessMeals, MessToday, MessVsFood, MessCompare, MessProjection, MessBill,
    // groups
    SplitQuick, IOwe, OwesMe, PendingGroup,
    // analytics
    CompareMonths, TopDay, CategoryUp, Unnecessary, Pattern, Summary, ReduceWhat, Tips, OneChange,
    FocusNext, Roast,
    // help about HostExp
    HelpAdd, HelpBudget, HelpSplit, HelpMess, HelpExport, HelpVoice, HelpPassword, HelpAllowance
};

struct Rule {
    std::vector<std::vector<std::string>> groups;   // stemmed words
    std::vector<bool> negative;
};

struct Entry {
    Id id;
    std::string section;      // "expenses" "budget" "mess" "groups" "analytics" "help" or "talk"
    std::string canonical;    // the example question shown as a button
    std::vector<Rule> rules;
    int weight;
    bool needsNumber;
    int maxWords;
};

Rule parseRule(const std::string& text) {
    Rule r;
    std::istringstream in(text);
    std::string group;
    while (in >> group) {
        const bool neg = !group.empty() && group[0] == '!';
        if (neg) group.erase(0, 1);
        std::vector<std::string> alts;
        std::istringstream g(group);
        std::string word;
        while (std::getline(g, word, '|')) {
            if (!word.empty()) alts.push_back(stemWord(word));
        }
        r.groups.push_back(alts);
        r.negative.push_back(neg);
    }
    return r;
}

const std::vector<Entry>& table() {
    static const std::vector<Entry> t = [] {
        struct Def { Id id; const char* section; const char* canonical; std::vector<const char*> rules; int weight; bool needsNumber; int maxWords; };
        const std::vector<Def> defs = {
            // ---- small talk (low priority, short messages only) ----
            {Id::Greet, "talk", "Hi!", {"hi|hello|hey|yo|sup|hola|namaste|heyy|hii|hiii|heya|howdy|gm|morning|evening|afternoon"}, 1, false, 4},
            {Id::Thanks, "talk", "Thanks!", {"thank|thanks|thx|ty|tysm|thankyou|appreciate|cheers"}, 1, false, 7},
            {Id::Bye, "talk", "Bye!", {"bye|goodbye|cya|later|gn|goodnight|tata|ttyl"}, 1, false, 4},
            {Id::HowAreYou, "talk", "How are you?", {"how are you", "wassup|whatsup|sup", "what up"}, 2, false, 5},
            {Id::WhoAreYou, "talk", "Who are you?", {"who you", "your name", "introduce|yourself"}, 2, false, 6},
            {Id::IsAi, "talk", "Are you AI?", {"you ai|bot|robot|chatgpt|gemini|human|machine|real"}, 1, false, 8},
            {Id::Joke, "talk", "Tell me a joke", {"joke|funny|laugh|meme|humor|humour"}, 2, false, 8},
            {Id::FeelBad, "talk", "I'm stressed", {"sad|stress|stressed|anxious|worried|tension|depressed|overwhelmed|panic|lonely|tired|burnout|scared|hopeless|worry"}, 1, false, 16},
            {Id::Compliment, "talk", "You're great", {"love|best|great|awesome|amazing|nice|cool|good|smart|helpful|goat|fire|genius you|bot|buddy|ur"}, 1, false, 8},
            // ---- menus ----
            {Id::MenuAll, "talk", "What can you do?", {"what|which you do|can|ask|help|know|answer|offer", "menu|options|commands|features|capabilities|topics", "help|start|begin"}, -1, false, 99},
            // ---- expenses ----
            {Id::SpentTotal, "expenses", "How much did I spend this month?", {"much|total|overall|sum spend|expense", "spend today|week|yesterday|month|ever", "much|total|many spend|expense last|previous|prior !than|compare|vs|versus|more|less|difference|change"}, 1, false, 99},
            {Id::Biggest, "expenses", "What was my biggest expense this month?", {"biggest|largest|highest|costliest|priciest|expensive|maximum|big spend|expense|buy|purchase|payment|cost|transaction"}, 0, false, 99},
            {Id::Cheapest, "expenses", "What was my cheapest expense?", {"cheapest|smallest|lowest|least|minimum|tiniest|cheap spend|expense|buy|purchase|payment|cost|transaction"}, 0, false, 99},
            {Id::LastN, "expenses", "Show my last 5 expenses.", {"last|recent|latest|previous spend|expense|purchase|transaction|entry|entrie|buy", "show|list|display expense|transaction|entry|entrie|purchase"}, 0, false, 99},
            {Id::LoggedToday, "expenses", "Did I log my expenses today?", {"log|add|enter|record|forget|forgot|remember|track|note|update|save today expense|spend|transaction|entry"}, 1, false, 99},
            // ---- budget ----
            {Id::Afford, "budget", "Can I afford \xE2\x82\xB9" "500?", {"afford"}, 4, false, 99},
            {Id::Afford, "alias", "Can I afford it?", {"can|could|should|shall buy|purchase|order|get"}, 1, true, 99},
            {Id::WhatIf, "budget", "What if I spend \xE2\x82\xB9" "300 more on food?", {"if spend|buy|order|eat|get|add|pay more|extra|another|additional", "suppose|assume|imagine spend|buy|order|more|extra"}, 1, false, 99},
            {Id::SaveGoal, "budget", "I want to save \xE2\x82\xB9" "1000 by month-end.", {"save|saving|goal|target|aim|reach|keep month|end|by|day|daily|per|spend|much"}, 4, true, 99},
            {Id::SafeToday, "budget", "How much can I safely spend today?", {"safe|safely|allowed today|now|tonight", "can spend today|now|tonight", "left|remaining|leftover today"}, 1, false, 99},
            {Id::SafeDaily, "budget", "What's my safe daily spending limit?", {"safe|safely|allowed|recommended|ideal daily|day|everyday|per limit|spend|allowance|budget|cap", "daily|day limit|allowance|cap"}, 1, false, 99},
            {Id::SafeWeekly, "budget", "What's my safe weekly spending limit?", {"week|weekly safe|limit|allowed|allowance|cap|budget|safely", "weekly|week limit|allowance|cap|budget|safe"}, 1, false, 99},
            {Id::ReduceDaily, "budget", "How much should I reduce my daily spending?", {"reduce|cut|lower|decrease|trim|less|drop|lessen daily|day|everyday|per"}, 3, false, 99},
            {Id::BudgetStatus, "budget", "Am I within budget?", {"within|over|exceed|under|status|left|remain|track|ok|okay|fine budget|limit"}, 0, false, 99},
            {Id::PlanBudget, "budget", "Plan my budget.", {"plan|allocate|distribute|divide|organize|manage|create|build|make budget|allowance|money|pocket|spending"}, 0, false, 99},
            {Id::Survive, "budget", "Help me survive until the end of the month.", {"survive|survival", "until|till|through|rest|remainder month|end"}, 3, false, 99},
            {Id::HowBroke, "budget", "How broke will I be if I buy a \xE2\x82\xB9" "1500 jacket?", {"broke buy|purchase|get|order|if|will|pay"}, 4, false, 99},
            {Id::Cooked, "budget", "Am I cooked financially this month?", {"cooked|doomed|screwed|toast|fried|dead", "financially|finance|financial", "broke !buy|purchase|order|if|get|pay|will"}, 2, false, 99},
            // ---- mess ----
            {Id::MessSkip, "mess", "How much would I save by skipping 4 dinners?", {"skip|miss|bunk|without|cancel dinner|lunch|meal|mess"}, 5, false, 99},
            {Id::MessMeals, "mess", "How many meals did I attend this month?", {"many|count|number meal|lunch|dinner|attend|attendance|mess"}, 2, false, 99},
            {Id::MessToday, "mess", "Did I mark today's mess attendance?", {"today attendance|mess|meal mark|log|fill|did|have|forget|forgot|done|update", "attendance today"}, 2, false, 99},
            {Id::MessVsFood, "mess", "Am I spending more on mess than my other food expenses?", {"mess food|eat|outside|canteen|other|restaurant|order|zomato|swiggy more|than|vs|versus|compare|higher|most|less|bigger"}, 3, false, 99},
            {Id::MessCompare, "mess", "Compare my mess spending with last month.", {"mess last|previous|prior|earlier|before|compare|vs|versus"}, 4, false, 99},
            {Id::MessProjection, "mess", "What will my mess bill be at month-end?", {"mess end|forecast|project|estimate|expect|predict|will|keep|going|likely|month"}, 2, false, 99},
            {Id::MessBill, "mess", "What's my mess bill?", {"mess bill|charge|cost|due|total|amount|pay|much", "mess"}, 0, false, 99},
            // ---- groups ----
            {Id::SplitQuick, "groups", "Split \xE2\x82\xB9" "450 among 4 people.", {"split|divide|share|cut among|between|ways|people|person|friend|roommate|head|each|equally|per"}, 2, true, 99},
            {Id::IOwe, "groups", "How much do I owe Anu?", {"owe i|my|do|should|have !me"}, 4, false, 99},
            {Id::OwesMe, "groups", "Who owes me money?", {"owe me", "who|anyone|anybody|everyone|someone|friend owe"}, 4, false, 99},
            {Id::PendingGroup, "groups", "What's pending in Room 204?", {"pending|unsettled|balance|outstanding|settle|ledger|dues|due"}, 3, false, 99},
            // ---- analytics ----
            {Id::CompareMonths, "analytics", "How does this month compare with last month?", {"compare|comparison|vs|versus|difference|differ month|last|previous|prior", "last|previous|prior month more|less|higher|lower|than|change|up|down|spend|expense"}, 2, false, 99},
            {Id::TopDay, "analytics", "Which day did I spend the most, and what's my daily average?", {"day|date spend|expense most|high|big|max|more|biggest|peak|busiest|heavy|worst", "average|avg daily|day|per"}, 2, false, 99},
            {Id::CategoryUp, "analytics", "Which category went up the most compared with last month?", {"category up|more|increase|rise|jump|grow|went|high|most|biggest last|previous|prior|compare|month|before"}, 3, false, 99},
            {Id::Unnecessary, "analytics", "What are my unnecessary expenses?", {"unnecessary|useless|wasteful|waste|needless|avoidable|nonessential|frivolous|pointless|wasted"}, 4, false, 99},
            {Id::Pattern, "analytics", "What spending pattern do you notice?", {"pattern|trend|habit|notice|observation|behaviour|behavior|insight"}, 4, false, 99},
            {Id::Summary, "analytics", "Give me a summary of my spending this month.", {"summary|summarise|summarize|overview|recap|rundown|snapshot|report|breakdown"}, 3, false, 99},
            {Id::ReduceWhat, "analytics", "What should I reduce my spending on?", {"reduce|cut|lower|decrease|trim|lessen|less|drop what|where|which|category|area"}, 1, false, 99},
            {Id::Tips, "analytics", "Give me personalized saving tips.", {"tip|advice|suggestion|suggest|hack|idea|recommend|recommendation", "how save"}, 3, false, 99},
            {Id::OneChange, "analytics", "What is one thing I should change about my spending?", {"one|single|main|first|key|top change|improve|fix|switch|adjust"}, 3, false, 99},
            {Id::FocusNext, "analytics", "What should I focus on next month?", {"next|upcoming|coming month"}, 2, false, 99},
            {Id::Roast, "analytics", "Roast my spending this month.", {"roast|savage|judge|rate|expose|clown|destroy"}, 4, false, 99},
            // ---- how to use HostExp ----
            {Id::HelpAdd, "help", "How do I add an expense?", {"how|where|way|can|do add|log|enter|record|put|create|make|insert expense|spend|entry|transaction"}, 2, false, 99},
            {Id::HelpBudget, "help", "How do I set a budget?", {"how|where|can|do set|make|create|change|edit|add|update|define budget|limit"}, 2, false, 99},
            {Id::HelpSplit, "help", "How do I split a bill with my roommates?", {"how|where|can|do split|group|share|settle|ledger|roommate|owe"}, 2, false, 99},
            {Id::HelpMess, "help", "How do I mark my mess attendance?", {"how|where|can|do mark|fill|log|add|set|update|enter|change mess|attendance|meal|lunch|dinner|rate"}, 2, false, 99},
            {Id::HelpExport, "help", "How do I export my data?", {"export|download|csv|excel|spreadsheet|backup"}, 3, false, 99},
            {Id::HelpVoice, "help", "Can I add expenses with my voice?", {"voice|mic|microphone|speak|speech|dictate|audio"}, 2, false, 99},
            {Id::HelpPassword, "help", "I forgot my password, what do I do?", {"forgot|forget|reset|change|lost|recover|locked password|login|account"}, 3, false, 99},
            {Id::HelpAllowance, "help", "Where do I set my monthly allowance?", {"allowance|pocket|income|salary|stipend set|where|how|add|enter|change|update"}, 2, false, 99},
        };
        std::vector<Entry> out;
        for (const Def& d : defs) {
            Entry e{d.id, d.section, d.canonical, {}, d.weight, d.needsNumber, d.maxWords};
            for (const char* r : d.rules) e.rules.push_back(parseRule(r));
            out.push_back(e);
        }
        return out;
    }();
    return t;
}

// How strongly does this rule match? 0 = not at all, otherwise the number of word groups it needed.
int ruleScore(const Rule& r, const std::set<std::string>& words) {
    for (std::size_t i = 0; i < r.groups.size(); ++i) {
        bool any = false;
        for (const std::string& w : r.groups[i]) {
            if (words.count(w)) { any = true; break; }
        }
        if (r.negative[i] ? any : !any) return 0;
    }
    return static_cast<int>(r.groups.size());
}

// Every word the bot knows, used to fix typos ("expnse" -> "expense").
const std::set<std::string>& vocabulary() {
    static const std::set<std::string> v = [] {
        std::set<std::string> out;
        for (const Entry& e : table()) {
            for (const Rule& r : e.rules) for (const auto& g : r.groups) for (const auto& w : g) out.insert(w);
            for (const std::string& w : wordsOf(e.canonical)) out.insert(stemWord(w));
        }
        for (const char* w : {"food", "stationery", "laundry", "hostel", "shared", "miscellaneous", "snack",
                              "chai", "coffee", "friend", "roommate", "dinner", "lunch", "budget", "expense",
                              "category", "attendance", "average", "daily", "weekly", "monthly"}) {
            out.insert(stemWord(w));
        }
        return out;
    }();
    return v;
}

std::string fixTypo(const std::string& stem) {
    const auto& vocab = vocabulary();
    if (stem.size() < 4 || vocab.count(stem) || stopWords().count(stem) ||
        std::all_of(stem.begin(), stem.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
        return stem;
    }
    const int limit = stem.size() >= 8 ? 2 : 1;
    std::string best = stem;
    int bestDist = limit + 1;
    for (const std::string& w : vocab) {
        if (w[0] != stem[0] || std::abs(static_cast<int>(w.size()) - static_cast<int>(stem.size())) > limit) continue;
        const int d = editDistance(stem, w);
        if (d < bestDist) {
            bestDist = d;
            best = w;
        }
    }
    return best;
}

}  // namespace

// ===========================================================================
//  The answers. Each one reads the student's own records and talks like a friend.
// ===========================================================================
namespace {

struct Debt {
    std::string group, other;
    double amount;
};

class Engine {
public:
    const ExpenseManager& expenses;
    const BudgetManager& budget;
    const MessBillManager& mess;
    const GroupManager& groups;
    const LedgerManager& ledger;
    const MonthSnapshot& s;
    std::string raw, low, today, month, prevMonth;
    std::vector<double> nums;
    std::size_t seed;

    Engine(const ExpenseManager& e, const BudgetManager& b, const MessBillManager& m, const GroupManager& g,
           const LedgerManager& l, const MonthSnapshot& snap, const std::string& message, const std::string& todayDate)
        : expenses(e), budget(b), mess(m), groups(g), ledger(l), s(snap), raw(message), low(lowerStr(message)),
          today(todayDate), month(DateUtils::monthOf(todayDate)), prevMonth(prevMonthOf(month)),
          nums(numbersIn(message)),
          seed(std::hash<std::string>()(message) ^ static_cast<std::size_t>(std::time(nullptr))) {}

    // ---------- small tools ----------
    bool has(const char* text) const { return low.find(text) != std::string::npos; }
    std::string pick(std::initializer_list<const char*> v) const {
        auto it = v.begin();
        std::advance(it, static_cast<long>(seed % v.size()));
        return *it;
    }
    const std::vector<Expense>& all() const { return expenses.getAll(); }
    int daysIncl() const { return s.daysLeft + 1; }   // days left including today

    std::vector<const Expense*> inMonth(const std::string& m, const std::string& category = "") const {
        std::vector<const Expense*> out;
        for (const Expense& e : all()) {
            if (DateUtils::monthOf(e.getDate()) != m) continue;
            if (!category.empty() && e.getCategory().getName() != category) continue;
            out.push_back(&e);
        }
        return out;
    }
    static double total(const std::vector<const Expense*>& v) {
        double t = 0;
        for (const Expense* e : v) t += e->getAmount();
        return t;
    }
    double spentOn(const std::string& date) const {
        double t = 0;
        for (const Expense& e : all()) if (e.getDate() == date) t += e.getAmount();
        return t;
    }
    static std::string describe(const Expense& e) {
        return e.getDescription().empty() ? e.getCategory().getName() : e.getDescription();
    }
    std::string detectCategory() const {
        if (has("misc")) return "Miscellaneous";
        if (has("hostel") || has("shared")) return "Hostel/Shared Purchases";
        if (has("laundry")) return "Laundry";
        if (has("stationery")) return "Stationery";
        if (has("food")) return "Food";
        return ExpenseParser::guessCategory(raw);
    }
    // Spending per category in `m`, only counting days 1..upToDay.
    std::map<std::string, double> catTotals(const std::string& m, int upToDay) const {
        std::map<std::string, double> out;
        for (const Expense& e : all()) {
            int y, mo, d;
            if (DateUtils::monthOf(e.getDate()) != m || !DateUtils::parse(e.getDate(), y, mo, d) || d > upToDay) continue;
            out[e.getCategory().getName()] += e.getAmount();
        }
        return out;
    }
    int cutDayLastMonth() const {
        int y, m, d;
        DateUtils::parse(prevMonth + "-01", y, m, d);
        return std::min(s.day, DateUtils::daysInMonth(y, m));
    }
    double todaySpent() const { return spentOn(today); }
    // Today's allowance if the rest of the month's money is spread evenly (today included).
    double baseline() const { return s.hasLimit ? std::max(0.0, (s.remaining + todaySpent()) / daysIncl()) : 0; }

    std::string needLimit() const {
        return "I can't judge that without a limit 😅 set a monthly budget (Budget page) or your allowance (Settings) and ask me again. For now: you've spent " +
               rs(s.spent) + " this month.";
    }

    std::vector<Debt> debts(bool owedToMe) const {
        std::vector<Debt> out;
        for (const std::string& g : groups.groupNames()) {
            const std::string me = ledger.getMe(g);
            if (me.empty()) continue;
            for (const Transfer& t : ledger.simplify(g)) {
                if (owedToMe && t.to == me) out.push_back({g, t.from, t.amount});
                if (!owedToMe && t.from == me) out.push_back({g, t.to, t.amount});
            }
        }
        return out;
    }
    bool anyGroup() const { return !groups.groupNames().empty(); }
    bool anyMe() const {
        for (const std::string& g : groups.groupNames()) if (!ledger.getMe(g).empty()) return true;
        return false;
    }
    std::string groupHint() const {
        if (!anyGroup()) return "You haven't made a group yet 👀 create one on the Groups page, add your roommates, then log shared bills there.";
        return "Open the Groups page and pick which member is you, so I know who's who 👤";
    }

    // ---------- small talk ----------
    std::string greet() const {
        std::string t = pick({"Heyyy 👋 I'm Budget Buddy, your money bestie.", "Yo! 👋 Budget Buddy here, ready to talk money.",
                              "Hiii 😎 Budget Buddy at your service."});
        if (!all().empty() && spentOn(today) == 0) t += "\nPsst, you haven't logged anything today 👀 want to add something?";
        return t;
    }
    std::string thanks() const { return pick({"Anytime bestie 💜", "No worries, that's what I'm here for 😌", "Always got you 🫶"}); }
    std::string bye() const { return pick({"Byeee 👋 go touch grass, I'll keep an eye on your wallet.", "Later! 👋 don't forget to log your spends 😉", "See ya! ✌️ stay broke-proof."}); }
    std::string howAreYou() const { return pick({"Doing great, I live inside a spreadsheet, it's vibes 😎 how's your wallet?", "Honestly? Thriving. Zero bills, infinite math 🧮 what about you?"}); }
    std::string whoAreYou() const {
        return "I'm Budget Buddy 🤖💜, the chatbot inside HostExp. I read your expenses, budget, mess and groups, and talk about them like a friend would.";
    }
    std::string isAi() const {
        return "I'm a bot built right into HostExp 🤖 I don't use any outside AI, I just crunch YOUR numbers on this computer, so your chats stay private. "
               "That also means I'm best at money stuff 😅 ask me about spending, budgets, mess or groups.";
    }
    std::string joke() const {
        return pick({"Why did the wallet go to therapy? It had too many issues with letting go 😭💸",
                     "My bank balance and my phone battery have one thing in common: both drop at the worst time 🔋",
                     "Money can't buy happiness, but it can buy mess food and that's close enough 🍛",
                     "I told my wallet we should take a break. It said 'bro, I'm already empty' 💀"});
    }
    std::string feelBad() const {
        return "Hey, I got you 💜 money stress is real, but it feels smaller once you see the numbers. Take a breath. "
               "Want me to check how your month is going, or help you make a plan to stretch what you have? "
               "And if it's feeling heavier than money, please talk to a friend, a family member or someone you trust.";
    }
    std::string compliment() const { return pick({"Stoppp 🥹 you're making me blush, I'm just a few hundred lines of code 💜", "Aww thanks! You're the one doing the budgeting, I just hype you up 🙌"}); }

    // ---------- expenses ----------
    std::string spentTotal() const {
        const std::string category = detectCategory();
        const bool allTime = has("all time") || has("overall") || has("ever");
        const bool isToday = has("today");
        const bool isWeek = has("week");
        const bool isYesterday = has("yesterday");
        const bool isLast = (has("last month") || has("previous month") || has("prior month"));
        std::string label = "this month";
        if (allTime) label = "overall";
        else if (isToday) label = "today";
        else if (isYesterday) label = "yesterday";
        else if (isWeek) label = "in the last 7 days";
        else if (isLast) label = "last month";
        const long todayDays = DateUtils::toDays(today);
        double sum = 0;
        int count = 0;
        for (const Expense& e : all()) {
            if (!category.empty() && e.getCategory().getName() != category) continue;
            bool in;
            if (allTime) in = true;
            else if (isToday) in = e.getDate() == today;
            else if (isYesterday) in = e.getDate() == DateUtils::addDays(today, -1);
            else if (isWeek) in = todayDays - DateUtils::toDays(e.getDate()) >= 0 && todayDays - DateUtils::toDays(e.getDate()) <= 6;
            else if (isLast) in = DateUtils::monthOf(e.getDate()) == prevMonth;
            else in = DateUtils::monthOf(e.getDate()) == month;
            if (!in) continue;
            sum += e.getAmount();
            ++count;
        }
        if (count == 0) return "Nothing logged " + label + (category.empty() ? "" : " for " + category) + " yet 🤷 add an expense and I'll do the math.";
        std::ostringstream out;
        out << "You've spent " << rs(sum) << (category.empty() ? "" : " on " + category) << " " << label << " across " << count
            << (count == 1 ? " expense." : " expenses.");
        if (label == "this month" && category.empty() && s.hasLimit) out << " That's " << percent(sum / s.limit) << "% of your " << rs(s.limit) << " limit.";
        return out.str();
    }

    std::string biggestOrCheapest(bool biggest) const {
        const std::string category = detectCategory();
        const bool allTime = has("ever") || has("all time") || has("overall");
        std::vector<const Expense*> list;
        for (const Expense& e : all()) {
            if (!category.empty() && e.getCategory().getName() != category) continue;
            if (!allTime && DateUtils::monthOf(e.getDate()) != month) continue;
            list.push_back(&e);
        }
        const std::string when = allTime ? "ever" : "this month";
        if (list.empty()) return "Bro you haven't logged anything " + std::string(allTime ? "" : "this month ") + (category.empty() ? "" : "for " + category + " ") + "yet 😭 add some expenses and I'll go detective mode 🔍";
        const Expense* best = list[0];
        double sum = 0;
        for (const Expense* e : list) {
            sum += e->getAmount();
            if (biggest ? e->getAmount() > best->getAmount() : e->getAmount() < best->getAmount()) best = e;
        }
        std::ostringstream out;
        out << (biggest ? "Biggest one " : "Cheapest one ") << when << (category.empty() ? "" : " in " + category) << ": " << rs(best->getAmount())
            << " on " << describe(*best) << " (" << best->getCategory().getName() << ", " << niceDate(best->getDate()) << ").";
        if (biggest) {
            const int pct = percent(best->getAmount() / sum);
            out << " That's " << pct << "% of everything you spent" << (category.empty() ? "" : " on " + category) << " " << when << ". "
                << (pct >= 40 ? "ngl that one hurt 😬" : pct >= 15 ? "solid chunk 💀" : "honestly not that scary 😌");
        } else {
            out << " tiny, but lowkey these add up 👀";
        }
        return out.str();
    }

    std::string lastN() const {
        int n = nums.empty() ? 5 : static_cast<int>(nums[0]);
        n = std::max(1, std::min(n, 15));
        if (all().empty()) return "Nothing logged yet 🫥 add your first expense on the Expenses page.";
        std::vector<const Expense*> list;
        for (const Expense& e : all()) list.push_back(&e);
        std::sort(list.begin(), list.end(), [](const Expense* a, const Expense* b) {
            return a->getDate() != b->getDate() ? a->getDate() > b->getDate() : a->getId() > b->getId();
        });
        if (static_cast<int>(list.size()) > n) list.resize(static_cast<std::size_t>(n));
        std::ostringstream out;
        out << "Here's your last " << list.size() << " 🧾\n";
        double sum = 0;
        for (const Expense* e : list) {
            out << "• " << niceDate(e->getDate()) << " · " << describe(*e) << " (" << e->getCategory().getName() << ") · " << rs(e->getAmount()) << "\n";
            sum += e->getAmount();
        }
        out << "Together: " << rs(sum);
        return out.str();
    }

    std::string loggedToday() const {
        int count = 0;
        double sum = 0;
        const Expense* last = nullptr;
        for (const Expense& e : all()) {
            if (e.getDate() == today) {
                ++count;
                sum += e.getAmount();
            }
            if (!last || e.getDate() > last->getDate() || (e.getDate() == last->getDate() && e.getId() > last->getId())) last = &e;
        }
        if (count > 0) return "Yep ✅ " + std::to_string(count) + (count == 1 ? " expense" : " expenses") + " logged today, " + rs(sum) + " total. You're on it 🙌";
        if (!last) return "Nope 😬 and you haven't logged anything yet. Start on the Expenses page, or just type something like 'spent 120 on lunch' in Quick add.";
        return "Nope 😬 nothing logged today. Quick, add it before you forget! Expenses page → Quick add (you can even type 'spent 120 on lunch'). Your last one was " +
               niceDate(last->getDate()) + ": " + describe(*last) + ", " + rs(last->getAmount()) + ".";
    }

    // ---------- budget ----------
    std::string afford() const {
        if (nums.empty()) return "Tell me the price! Like \"Can I afford \xE2\x82\xB9" "500?\" \xF0\x9F\x92\xB8";
        if (!s.hasLimit) return needLimit();
        const double x = nums[0];
        const int d = daysIncl();
        const double rem = std::max(0.0, s.remaining), after = s.remaining - x;
        std::ostringstream out;
        if (x > rem) {
            out << "Nahh bestie \xF0\x9F\x9A\xAB " << rs(x) << " is more than the " << rs(rem) << " you have left this month. You'd end up " << rs(x - rem) << " over your limit.";
        } else if (after / d < (s.remaining / d) * 0.5) {
            out << "Technically yes, but it's tight \xF0\x9F\x98\xAC After " << rs(x) << " you'd have " << rs(after) << " for " << d << " days, that's "
                << rs(after / d) << "/day instead of " << rs(s.remaining / d) << "/day.";
        } else {
            out << "Yeah you're good \xE2\x9C\x85 After " << rs(x) << " you'd still have " << rs(after) << " (" << rs(after / d) << "/day for " << d << " days). Just don't make it a habit lol.";
        }
        return out.str();
    }

    std::string whatIf() const {
        if (nums.empty()) return "How much more are we talking? Try \"What if I spend \xE2\x82\xB9" "300 more on food?\" \xF0\x9F\x8D\x95";
        const double x = nums[0];
        std::string cat = detectCategory();
        if (cat.empty()) cat = "Food";
        const double catNow = s.byCategory.count(cat) ? s.byCategory.at(cat) : 0;
        std::ostringstream out;
        out << "If you spend " << rs(x) << " more on " << cat << ": " << cat << " goes " << rs(catNow) << " \xE2\x86\x92 " << rs(catNow + x)
            << ", and your month total goes " << rs(s.spent) << " \xE2\x86\x92 " << rs(s.spent + x) << ".";
        if (s.hasLimit) {
            const double rem = s.remaining - x, d = daysIncl();
            if (rem < 0) out << " That puts you " << rs(-rem) << " OVER your limit \xF0\x9F\x98\xAC";
            else out << " You'd have " << rs(rem) << " left, about " << rs(rem / d) << "/day for " << daysIncl() << " days."
                     << (rem / d < (s.remaining / d) * 0.5 ? " Pretty tight though \xF0\x9F\x91\x80" : " Still chill \xF0\x9F\x98\x8E");
        }
        return out.str();
    }

    std::string saveGoal() const {
        if (!s.hasLimit) return needLimit();
        const double y = nums[0];
        const double canSave = std::max(0.0, s.limit - s.spent);
        std::ostringstream out;
        if (y > canSave) {
            out << "That's a stretch \xF0\x9F\x98\x85 you've spent " << rs(s.spent) << " of " << rs(s.limit) << ", so the most you can still save this month is " << rs(canSave) << ".";
            return out.str();
        }
        const double spendable = s.limit - y - s.spent, perDay = spendable / daysIncl();
        out << "To save " << rs(y) << " by month-end you can spend up to " << rs(spendable) << " more, about " << rs(perDay) << "/day for " << daysIncl() << " days. ";
        if (s.perDay > perDay) out << "Your average so far is " << rs(s.perDay) << "/day, so trim about " << rs(s.perDay - perDay) << "/day \xF0\x9F\x94\xA7";
        else out << "Your average so far is " << rs(s.perDay) << "/day, so you're already on track \xE2\x9C\x85";
        return out.str();
    }

    std::string safeToday() const {
        if (!s.hasLimit) return needLimit();
        if (s.remaining <= 0) return "You've already used your whole limit for the month \xF0\x9F\x98\xAD anything you spend now goes over. Essentials only!";
        const double b = baseline(), left = b - todaySpent();
        if (left <= 0) return "Today's budget is already gone \xF0\x9F\x98\xAD (about " + rs(b) + " for today, you've spent " + rs(todaySpent()) + "). Try a no-spend rest of the day, tomorrow's a fresh start.";
        return "You can safely spend about " + rs(left) + " more today \xF0\x9F\x92\xB8 (today's allowance is roughly " + rs(b) + ", spent so far " + rs(todaySpent()) + ").";
    }

    std::string safeDaily() const {
        if (!s.hasLimit) return needLimit();
        if (s.remaining <= 0) return "There's no safe daily limit left, you've used up your " + rs(s.limit) + " \xF0\x9F\x98\xAC Keep it to essentials for the rest of the month.";
        std::ostringstream out;
        out << "Your safe daily limit is about " << rs(baseline()) << "/day for the next " << daysIncl() << " days (" << rs(s.remaining) << " left). ";
        out << (s.perDay > baseline() ? "You've been averaging " + rs(s.perDay) + "/day, a bit above that \xF0\x9F\x91\x80" : "You've been averaging " + rs(s.perDay) + "/day, so you're good \xE2\x9C\x85");
        return out.str();
    }

    double last7Spent() const {
        const long t = DateUtils::toDays(today);
        double sum = 0;
        for (const Expense& e : all()) {
            const long diff = t - DateUtils::toDays(e.getDate());
            if (diff >= 0 && diff <= 6) sum += e.getAmount();
        }
        return sum;
    }

    std::string safeWeekly() const {
        if (!s.hasLimit) return needLimit();
        if (s.remaining <= 0) return "You're already at your limit for the month \xF0\x9F\x98\xAC so the safe weekly amount is basically zero. Essentials only!";
        const double week = std::min(baseline() * 7, s.remaining + todaySpent());
        return "Your safe weekly limit is about " + rs(week) + " \xF0\x9F\x93\x85 In the last 7 days you spent " + rs(last7Spent()) + ", " +
               (last7Spent() > week ? "which is above it \xF0\x9F\x91\x80" : "so you're within it \xE2\x9C\x85");
    }

    std::string reduceDaily() const {
        if (!s.hasLimit) return needLimit();
        const double pace = last7Spent() > 0 ? last7Spent() / 7.0 : s.perDay, target = baseline();
        if (s.remaining <= 0) return "You're already past your limit \xF0\x9F\x98\xAC From here, aim for as close to zero extra spending as you can, essentials only.";
        if (pace <= target) return "You're spending about " + rs(pace) + "/day lately and your safe limit is " + rs(target) + "/day, so no need to cut, you're good \xF0\x9F\x91\x8F";
        return "Lately you're at about " + rs(pace) + "/day but your safe limit is " + rs(target) + "/day. Trim around " + rs(pace - target) + "/day (" +
               std::to_string(percent((pace - target) / pace)) + "%) and you'll make it to month-end \xF0\x9F\x92\xAA";
    }

    std::string budgetStatus() const {
        const BudgetPeriod periods[] = {BudgetPeriod::Daily, BudgetPeriod::Weekly, BudgetPeriod::Monthly};
        std::ostringstream out;
        bool any = false;
        for (BudgetPeriod p : periods) {
            if (!budget.hasBudget(p)) continue;
            any = true;
            const BudgetStatus st = budget.checkStatus(p, all(), today);
            out << (st.level == BudgetLevel::Safe ? "\xF0\x9F\x9F\xA2 " : st.level == BudgetLevel::Near ? "\xF0\x9F\x9F\xA1 " : "\xF0\x9F\x94\xB4 ")
                << periodToString(p) << ": " << rs(st.spent) << " of " << rs(st.limit) << " ("
                << (st.remaining >= 0 ? rs(st.remaining) + " left" : rs(-st.remaining) + " over") << ")\n";
        }
        if (!any) return "You haven't set a budget yet \xF0\x9F\x98\x85 open the Budget page, pick Daily, Weekly or Monthly and set a limit, then I'll keep score for you.";
        std::string text = out.str();
        text.pop_back();
        return text;
    }

    std::string planBudget() const {
        double base = s.hasLimit ? s.limit : 0;
        for (double n : nums) if (n >= 100) { base = n; break; }
        if (base <= 0) return "Tell me how much you get each month, like \"Plan my budget for 8000\", or set your monthly allowance in Settings and I'll split it up for you \xF0\x9F\x92\x9C";
        struct Share { const char* name; int pct; };
        const Share plan[] = {{"Food", 45}, {"Hostel/Shared Purchases", 15}, {"Stationery", 10}, {"Laundry", 10}, {"Miscellaneous", 10}, {"Savings", 10}};
        std::ostringstream out;
        out << "Okay here's a solid plan for " << rs(base) << " a month \xF0\x9F\x93\x9D\n";
        for (const Share& sh : plan) out << "\xE2\x80\xA2 " << sh.name << ": " << rs(base * sh.pct / 100.0) << " (" << sh.pct << "%)\n";
        out << "That's about " << rs(base * 0.9 / s.daysInMonth) << " a day to spend.";
        if (s.spent > 0 && !s.topCategory.empty())
            out << " Btw " << s.topCategory << " is your biggest category so far at " << percent(s.topShare) << "% of your spending \xF0\x9F\x91\x80";
        return out.str();
    }

    std::string survive() const {
        if (!s.hasLimit) return needLimit();
        std::ostringstream out;
        if (s.remaining <= 0) {
            out << "Okay real talk: you're already " << rs(-s.remaining) << " past your limit \xF0\x9F\x98\xAC but don't panic, here's the plan:\n"
                << "1) Essentials only for the rest of the month (mess, laundry, must-buys)\n"
                << "2) Pause everything in " << (s.topCategory.empty() ? "your biggest category" : s.topCategory) << "\n"
                << "3) Ask friends to settle what they owe you (Groups page)\n"
                << "4) If you can, top up your allowance or talk to home early \xF0\x9F\x93\x9E";
        } else {
            out << "Survival mode ON \xF0\x9F\xAB\xA1 You have " << rs(s.remaining) << " for " << daysIncl() << " days, so " << rs(s.remaining / daysIncl()) << "/day max.\n"
                << "1) Cap yourself at " << rs(s.remaining / daysIncl()) << "/day\n"
                << "2) Cut " << (s.topCategory.empty() ? "your biggest category" : s.topCategory) << " first"
                << (s.topShare > 0 ? " (" + std::to_string(percent(s.topShare)) + "% of your spending)" : "") << "\n"
                << "3) Eat at the mess, skip the delivery apps \xF0\x9F\x8D\xB1\n"
                << "4) Put shared bills in Groups so you only pay your share";
        }
        return out.str();
    }

    std::string howBroke() const {
        if (nums.empty()) return "Tell me the price: \"How broke will I be if I buy a \xE2\x82\xB9" "1500 jacket?\" \xF0\x9F\x91\x80";
        if (!s.hasLimit) return needLimit();
        const double x = nums[0], after = s.remaining - x, per = after / daysIncl(), before = s.remaining / daysIncl();
        std::ostringstream out;
        out << "If you buy it (" << rs(x) << "), you'd have " << (after >= 0 ? rs(after) + " left" : rs(-after) + " in the red") << " for " << daysIncl() << " days. ";
        if (after < 0) out << "Broke-broke \xF0\x9F\x92\x80 not worth it unless you really need it.";
        else if (per < before * 0.3) out << "That's about " << rs(per) << "/day, instant noodles era \xF0\x9F\x8D\x9C";
        else if (per < before * 0.7) out << "That's about " << rs(per) << "/day (down from " << rs(before) << "), a little tight \xF0\x9F\x98\xAC";
        else out << "That's still " << rs(per) << "/day, barely a scratch \xF0\x9F\x98\x8E";
        return out.str();
    }

    std::string cooked() const {
        if (!s.hasLimit) return needLimit();
        const double ratio = s.projected / s.limit;
        std::ostringstream out;
        out << "At " << rs(s.perDay) << "/day you're heading for about " << rs(s.projected) << " vs your " << rs(s.limit) << " limit. ";
        if (s.spent <= 0) return "You haven't logged any spending yet, so I can't tell \xF0\x9F\x98\x85 add some expenses and ask me again.";
        if (ratio <= 0.8) out << "Verdict: NOT cooked \xF0\x9F\x9F\xA2 you're eating good, keep it up \xF0\x9F\x98\x8E";
        else if (ratio <= 1.0) out << "Verdict: lightly toasted \xF0\x9F\x8D\x9E close to the line, stay careful.";
        else if (ratio <= 1.15) out << "Verdict: medium cooked \xF0\x9F\x8D\xB3 about " << rs(s.projected - s.limit) << " over, but you can fix it. Try " << rs(s.safePerDay) << "/day from here.";
        else out << "Verdict: well-done cooked \xF0\x9F\x92\x80 about " << rs(s.projected - s.limit) << " over. Ask me \"Help me survive until the end of the month\" and we'll fix it together \xF0\x9F\x92\xAA";
        return out.str();
    }

    // ---------- mess ----------
    std::string messSkip() const {
        const int n = nums.empty() ? 1 : std::max(1, static_cast<int>(nums[0]));
        const bool lunch = has("lunch") && !has("dinner");
        const double rate = lunch ? mess.getLunchRate() : mess.getDinnerRate(), save = n * rate;
        std::ostringstream out;
        out << "Skipping " << n << (lunch ? " lunch" : " dinner") << (n == 1 ? "" : (lunch ? "es" : "s")) << " saves you " << rs(save) << " (" << rs(rate) << " each) \xF0\x9F\x8D\xBD\xEF\xB8\x8F";
        if (s.messBill > 0) out << " That's " << percent(save / s.messBill) << "% of your mess bill so far (" << rs(s.messBill) << ").";
        return out.str();
    }

    std::string messMeals() const {
        const MessBill b = mess.calculateBill(month);
        const int total = b.getLunches() + b.getDinners();
        if (total == 0) return "No mess meals marked this month yet \xF0\x9F\x8D\xB1 mark them on the Mess page and I'll count.";
        return "This month you attended " + std::to_string(total) + " meals \xF0\x9F\x8D\xB1 (" + std::to_string(b.getLunches()) + " lunches + " + std::to_string(b.getDinners()) +
               " dinners). That's " + std::to_string(percent(static_cast<double>(total) / (2.0 * s.day))) + "% of all the meals so far.";
    }

    std::string messToday() const {
        for (const Attendance& a : mess.getRecords()) {
            if (a.getDate() == today) {
                return std::string("Yep \xE2\x9C\x85 you marked today: lunch ") + (a.hadLunch() ? "\xE2\x9C\x85" : "\xE2\x9D\x8C") + ", dinner " + (a.hadDinner() ? "\xE2\x9C\x85" : "\xE2\x9D\x8C") + ". You're on top of it \xF0\x9F\x99\x8C";
            }
        }
        return "Nope \xF0\x9F\x98\xAC you haven't marked today's mess attendance. Mess page \xE2\x86\x92 tick lunch and dinner \xE2\x86\x92 Save.";
    }

    std::string messVsFood() const {
        const double food = total(inMonth(month, "Food"));
        std::ostringstream out;
        out << "Mess bill: " << rs(s.messBill) << " vs other food you logged: " << rs(food) << ". ";
        if (s.messBill == 0 && food == 0) return "I don't have any mess or food spending for this month yet \xF0\x9F\xA4\xB7";
        out << (s.messBill > food ? "Mess is the bigger chunk (" + std::to_string(percent(s.messBill / (s.messBill + food))) + "% of your eating money) \xF0\x9F\x8D\x9B"
                                  : "Outside food is bigger (" + std::to_string(percent(food / (s.messBill + food))) + "% of your eating money), the mess is cheaper per meal \xF0\x9F\x91\x80");
        return out.str();
    }

    std::string messCompare() const {
        const MessBill now = mess.calculateBill(month), prev = mess.calculateBill(prevMonth);
        if (prev.total() == 0) return "I have no mess records for last month to compare \xF0\x9F\x93\x85 this month so far: " + rs(now.total()) + " (" + std::to_string(now.getLunches()) + " lunches, " + std::to_string(now.getDinners()) + " dinners).";
        std::ostringstream out;
        out << "This month so far: " << rs(now.total()) << " (" << now.getLunches() << " lunches, " << now.getDinners() << " dinners). " << monthName(prevMonth)
            << " full month: " << rs(prev.total()) << " (" << prev.getLunches() << " lunches, " << prev.getDinners() << " dinners). ";
        const double proj = s.day > 0 ? now.total() / s.day * s.daysInMonth : 0;
        out << "At this pace you'd end around " << rs(proj) << ", " << (proj > prev.total() ? rs(proj - prev.total()) + " more" : rs(prev.total() - proj) + " less") << " than last month.";
        return out.str();
    }

    std::string messProjection() const {
        const MessBill b = mess.calculateBill(month);
        const double lr = mess.getLunchRate(), dr = mess.getDinnerRate();
        const double fullMonth = s.daysInMonth * (lr + dr);
        if (b.getLunches() + b.getDinners() == 0) {
            return "No meals marked this month yet \xF0\x9F\x8D\xB1 If you ate every lunch and dinner the bill would be " + rs(fullMonth) + " for the month. Mark your meals on the Mess page and I'll predict it properly.";
        }
        const double proj = (static_cast<double>(b.getLunches()) / s.day * s.daysInMonth) * lr + (static_cast<double>(b.getDinners()) / s.day * s.daysInMonth) * dr;
        return "So far: " + std::to_string(b.getLunches()) + " lunches + " + std::to_string(b.getDinners()) + " dinners = " + rs(b.total()) + ". If you keep going like this, your mess bill will land around " +
               rs(proj) + " by month-end \xF0\x9F\x8D\x9B (max possible if you eat everything: " + rs(fullMonth) + ").";
    }

    std::string messBill() const {
        const MessBill b = mess.calculateBill(month);
        return "Your mess bill for " + month + " is " + rs(b.total()) + " so far \xF0\x9F\x8D\xB1 (" + std::to_string(b.getLunches()) + " lunches \xC3\x97 " + rs(b.getLunchRate()) + " + " +
               std::to_string(b.getDinners()) + " dinners \xC3\x97 " + rs(b.getDinnerRate()) + ").";
    }

    // ---------- analytics ----------
    std::string compareMonths() const {
        const double prevFull = total(inMonth(prevMonth));
        if (prevFull <= 0) return "I don't have any expenses from last month to compare with \xF0\x9F\x93\x85 check back next month, I'll have the receipts \xF0\x9F\x98\x8C";
        const auto now = catTotals(month, s.day), before = catTotals(prevMonth, cutDayLastMonth());
        double prevSame = 0;
        for (const auto& p : before) prevSame += p.second;
        const double diff = s.spent - prevSame;
        std::ostringstream out;
        out << "This month so far: " << rs(s.spent) << ". Same stretch last month (1-" << cutDayLastMonth() << " " << monthName(prevMonth) << "): " << rs(prevSame) << " \xE2\x86\x92 ";
        if (std::fabs(diff) < 1) out << "basically the same \xF0\x9F\xA4\x9D";
        else if (diff > 0) out << "you're up " << rs(diff) << (prevSame > 0 ? " (+" + std::to_string(percent(diff / prevSame)) + "%)" : "") << " \xF0\x9F\x93\x88";
        else out << "you're down " << rs(-diff) << " (" << percent(diff / prevSame) << "%) \xF0\x9F\x93\x89 nice!";
        out << "\nAll of " << monthName(prevMonth) << " was " << rs(prevFull) << ".";
        std::string bigCat;
        double bigDelta = 0;
        std::set<std::string> cats;
        for (const auto& p : now) cats.insert(p.first);
        for (const auto& p : before) cats.insert(p.first);
        for (const std::string& c : cats) {
            const double d = (now.count(c) ? now.at(c) : 0) - (before.count(c) ? before.at(c) : 0);
            if (std::fabs(d) > std::fabs(bigDelta)) {
                bigDelta = d;
                bigCat = c;
            }
        }
        if (!bigCat.empty()) out << "\nBiggest change: " << bigCat << " (" << (bigDelta > 0 ? "+" : "-") << rs(std::fabs(bigDelta)) << ").";
        return out.str();
    }

    std::string topDay() const {
        std::map<std::string, double> byDay;
        std::map<std::string, int> count;
        for (const Expense* e : inMonth(month)) {
            byDay[e->getDate()] += e->getAmount();
            ++count[e->getDate()];
        }
        if (byDay.empty()) return "Nothing logged this month yet \xF0\x9F\xA5\xB2 add some expenses and I'll find your priciest day.";
        auto best = byDay.begin();
        for (auto it = byDay.begin(); it != byDay.end(); ++it) if (it->second > best->second) best = it;
        std::ostringstream out;
        out << "Your priciest day this month: " << kDayNames[DateUtils::weekday(best->first)] << " " << niceDate(best->first) << ", " << rs(best->second)
            << " across " << count[best->first] << (count[best->first] == 1 ? " expense" : " expenses") << " \xF0\x9F\x92\xB8\n"
            << "Daily average: " << rs(s.perDay) << "/day over " << s.day << " days, or " << rs(s.spent / byDay.size()) << " on the " << byDay.size() << " days you actually spent.";
        return out.str();
    }

    std::string categoryUp() const {
        const auto now = catTotals(month, s.day), before = catTotals(prevMonth, cutDayLastMonth());
        if (before.empty()) return "I need last month's expenses to compare categories \xF0\x9F\x93\x85 check back next month!";
        std::string up, down;
        double upD = 0, downD = 0;
        std::set<std::string> cats;
        for (const auto& p : now) cats.insert(p.first);
        for (const auto& p : before) cats.insert(p.first);
        for (const std::string& c : cats) {
            const double d = (now.count(c) ? now.at(c) : 0) - (before.count(c) ? before.at(c) : 0);
            if (d > upD) { upD = d; up = c; }
            if (d < downD) { downD = d; down = c; }
        }
        std::ostringstream out;
        if (up.empty()) out << "Nothing went up compared with the same stretch last month \xF0\x9F\x8E\x89";
        else out << up << " jumped the most: " << rs(now.count(up) ? now.at(up) : 0) << " vs " << rs(before.count(up) ? before.at(up) : 0) << " (+" << rs(upD) << ") \xF0\x9F\x93\x88 " << pick({"that's the one to watch \xF0\x9F\x91\x80", "lowkey suspicious \xF0\x9F\x95\xB5\xEF\xB8\x8F"});
        if (!down.empty()) out << "\nBiggest drop: " << down << " (-" << rs(-downD) << ") \xF0\x9F\x91\x8F";
        return out.str();
    }

    std::vector<const Expense*> unnecessaryList() const {
        static const char* const words[] = {"snack", "chai", "tea", "coffee", "juice", "pizza", "burger", "maggi", "zomato", "swiggy", "icecream",
                                            "cold", "drink", "sweet", "samosa", "fries", "chocolate", "cake", "party", "movie", "game", "netflix", "shopping", "treat"};
        std::vector<const Expense*> out;
        for (const Expense* e : inMonth(month)) {
            const std::string d = lowerStr(e->getDescription());
            bool flag = e->getCategory().getName() == "Miscellaneous";
            for (const char* w : words) if (d.find(w) != std::string::npos) flag = true;
            if (flag) out.push_back(e);
        }
        std::sort(out.begin(), out.end(), [](const Expense* a, const Expense* b) { return a->getAmount() > b->getAmount(); });
        return out;
    }

    std::string unnecessary() const {
        const auto list = unnecessaryList();
        if (list.empty()) return "I don't see anything flagged this month \xF0\x9F\x98\x8C no Miscellaneous spends and no snack, treat or party entries. Clean! (I judge by category and words like chai, snacks, zomato, movie, so you know best what's really needed.)";
        std::ostringstream out;
        out << "Things that look optional this month \xF0\x9F\x91\x80 total " << rs(total(list)) << " (" << percent(total(list) / std::max(1.0, s.spent)) << "% of your spending):\n";
        for (std::size_t i = 0; i < list.size() && i < 5; ++i) out << "\xE2\x80\xA2 " << niceDate(list[i]->getDate()) << " \xC2\xB7 " << describe(*list[i]) << " \xC2\xB7 " << rs(list[i]->getAmount()) << "\n";
        out << "I'm guessing from the category and words like chai/snacks/zomato, so you decide what's really unnecessary \xF0\x9F\x98\x89";
        return out.str();
    }

    std::string pattern() const {
        const auto list = inMonth(month);
        if (list.size() < 3) return "I need at least 3 expenses this month to spot a pattern \xF0\x9F\x95\xB5\xEF\xB8\x8F keep logging and ask me again!";
        double weekend = 0, weekday = 0, small = 0;
        int smallCount = 0;
        std::map<int, double> byWd;
        for (const Expense* e : list) {
            const int wd = DateUtils::weekday(e->getDate());
            byWd[wd] += e->getAmount();
            (wd == 0 || wd == 6 ? weekend : weekday) += e->getAmount();
            if (e->getAmount() <= 100) {
                small += e->getAmount();
                ++smallCount;
            }
        }
        auto busiest = byWd.begin();
        for (auto it = byWd.begin(); it != byWd.end(); ++it) if (it->second > busiest->second) busiest = it;
        std::ostringstream out;
        out << "Here's what I notice \xF0\x9F\x95\xB5\xEF\xB8\x8F\n";
        out << "\xE2\x80\xA2 " << kDayNames[busiest->first] << "s are your priciest days (" << rs(busiest->second) << " this month)\n";
        out << "\xE2\x80\xA2 Weekends: " << percent(weekend / (weekend + weekday)) << "% of your spending" << (weekend / (weekend + weekday) > 0.4 ? " (weekend spender alert \xF0\x9F\x8E\x89)" : "") << "\n";
        if (smallCount >= 4) out << "\xE2\x80\xA2 " << smallCount << " small buys under \xE2\x82\xB9" "100 add up to " << rs(small) << " (little spends, big total \xF0\x9F\x98\xAC)\n";
        if (!s.topCategory.empty()) out << "\xE2\x80\xA2 " << s.topCategory << " is " << percent(s.topShare) << "% of everything\n";
        const double l7 = last7Spent();
        double p7 = 0;
        const long t = DateUtils::toDays(today);
        for (const Expense& e : all()) {
            const long diff = t - DateUtils::toDays(e.getDate());
            if (diff >= 7 && diff <= 13) p7 += e.getAmount();
        }
        if (p7 > 0) out << "\xE2\x80\xA2 Last 7 days: " << rs(l7) << " vs " << rs(p7) << " the week before (" << (l7 > p7 ? "trending up \xF0\x9F\x93\x88" : "trending down \xF0\x9F\x93\x89") << ")\n";
        std::string text = out.str();
        text.pop_back();
        return text;
    }

    std::string summary() const {
        if (s.spent <= 0) return "No spending logged this month yet \xF0\x9F\xA4\xB7 add your first expense and I'll write you a recap.";
        std::ostringstream out;
        out << "Your " << monthName(month) << " so far \xF0\x9F\x93\x8A\n";
        out << "\xE2\x80\xA2 Spent " << rs(s.spent) << " across " << inMonth(month).size() << " expenses (" << rs(s.perDay) << "/day)\n";
        if (!s.topCategory.empty()) out << "\xE2\x80\xA2 Top category: " << s.topCategory << ", " << rs(s.byCategory.at(s.topCategory)) << " (" << percent(s.topShare) << "%)\n";
        const auto list = inMonth(month);
        const Expense* big = list[0];
        for (const Expense* e : list) if (e->getAmount() > big->getAmount()) big = e;
        out << "\xE2\x80\xA2 Biggest single spend: " << rs(big->getAmount()) << " on " << describe(*big) << " (" << niceDate(big->getDate()) << ")\n";
        if (s.hasLimit) out << "\xE2\x80\xA2 Limit " << rs(s.limit) << ": " << (s.remaining >= 0 ? rs(s.remaining) + " left" : rs(-s.remaining) + " over") << ", pace says " << rs(s.projected) << " by month-end\n";
        if (s.messBill > 0) out << "\xE2\x80\xA2 Mess bill: " << rs(s.messBill) << "\n";
        std::string text = out.str();
        text.pop_back();
        return text;
    }

    std::string reduceWhat() const {
        if (s.spent <= 0 || s.topCategory.empty()) return "I need a few expenses first \xF0\x9F\x98\x85 log some spending and I'll tell you where to cut.";
        const double topAmount = s.byCategory.at(s.topCategory), unn = total(unnecessaryList());
        std::ostringstream out;
        out << "Start with " << s.topCategory << " \xF0\x9F\x8E\xAF it's " << percent(s.topShare) << "% of your spending (" << rs(topAmount) << "). Cutting 15% there saves about " << rs(topAmount * 0.15) << " a month.";
        if (unn > 0) out << "\nAlso, " << rs(unn) << " went on stuff that looks optional (snacks, treats, miscellaneous). Trim that and you won't even feel it \xF0\x9F\x98\x8C";
        return out.str();
    }

    std::string tips() const {
        const std::string c = s.topCategory.empty() ? "Food" : s.topCategory;
        std::ostringstream out;
        out << "Saving tips, tuned to your biggest category (" << c << ") \xF0\x9F\x92\xA1\n";
        if (c == "Food") out << "\xE2\x80\xA2 Eat at the mess when you can, delivery apps add fees that add up\n\xE2\x80\xA2 Carry water and a snack instead of buying at the canteen\n\xE2\x80\xA2 Split big orders with roommates (Groups page) so fees get shared";
        else if (c == "Stationery") out << "\xE2\x80\xA2 Buy notebooks and pens in bulk or from the stationery store, not the campus shop\n\xE2\x80\xA2 Share textbooks and photocopy only the chapters you need\n\xE2\x80\xA2 Check seniors for second-hand books first";
        else if (c == "Laundry") out << "\xE2\x80\xA2 Wash in full loads instead of a few clothes at a time\n\xE2\x80\xA2 Wear things twice before washing when you can\n\xE2\x80\xA2 Split detergent and supplies with roommates";
        else if (c == "Hostel/Shared Purchases") out << "\xE2\x80\xA2 Log shared buys in Groups so you only pay your share\n\xE2\x80\xA2 Buy common stuff together in bulk\n\xE2\x80\xA2 Ask before buying, someone in the room may already have it";
        else out << "\xE2\x80\xA2 Try a 24-hour rule: wait a day before any unplanned buy\n\xE2\x80\xA2 Put misc spends into proper categories so you can see where they go\n\xE2\x80\xA2 Set a small weekly cap for this category";
        if (s.spent > 0) out << "\nYou're spending " << rs(s.byCategory.count(c) ? s.byCategory.at(c) : 0) << " on " << c << " this month, so even a 10% cut is " << rs((s.byCategory.count(c) ? s.byCategory.at(c) : 0) * 0.1) << " back in your pocket.";
        return out.str();
    }

    std::string oneChange() const {
        if (s.spent <= 0) return "Log your spending for a few days first \xF0\x9F\x93\x9D that's the one change that makes everything else work.";
        if (!s.hasLimit) return "Set a monthly budget or your allowance \xF0\x9F\x8E\xAF right now you're spending without a target, and that's the one thing I'd change. (Budget page or Settings)";
        const double unn = total(unnecessaryList());
        if (s.projected > s.limit)
            return "Cut " + (s.topCategory.empty() ? std::string("your biggest category") : s.topCategory) + " a little \xF0\x9F\x8E\xAF at your pace you'll end near " + rs(s.projected) + " vs a " + rs(s.limit) +
                   " limit. Dropping about " + rs(s.perDay - s.safePerDay > 0 ? s.perDay - s.safePerDay : 0) + " a day fixes it.";
        if (unn > s.spent * 0.2) return "Trim the optional stuff \xF0\x9F\x8E\xAF " + rs(unn) + " (" + std::to_string(percent(unn / s.spent)) + "% of spending) went on snacks, treats and misc. That's your easiest win.";
        return "Honestly? Keep doing what you're doing \xF0\x9F\x91\x8F you're on track. The one upgrade: log every expense the same day so nothing slips.";
    }

    std::string focusNext() const {
        std::ostringstream out;
        out << "For next month, focus on these \xF0\x9F\x8E\xAF\n";
        if (!s.hasLimit) out << "1) Set a monthly budget or allowance so I can track your pace\n";
        else out << "1) Keep to " << rs(s.limit / s.daysInMonth) << "/day (your limit spread over the month)\n";
        out << "2) " << (s.topCategory.empty() ? "Watch your biggest category" : "Trim " + s.topCategory + " by 10% (about " + rs(s.byCategory.at(s.topCategory) * 0.1) + ")") << "\n";
        out << "3) Log expenses the same day and mark your mess attendance daily\n";
        out << "4) Settle any group debts early so nothing piles up \xF0\x9F\xA4\x9D";
        return out.str();
    }

    std::string roast() const {
        if (s.spent <= 0) return "Can't roast an empty wallet \xF0\x9F\x98\xAD log some spending first, I need material \xF0\x9F\x94\xA5";
        std::ostringstream out;
        out << "Alright, you asked for it \xF0\x9F\x94\xA5\n";
        const std::string c = s.topCategory;
        if (c == "Food") out << "\xE2\x80\xA2 " << percent(s.topShare) << "% on food? Your wallet isn't empty, it's just full of snacks \xF0\x9F\x8D\x95\n";
        else if (c == "Stationery") out << "\xE2\x80\xA2 " << percent(s.topShare) << "% on stationery? So many pens, and still no assignment done \xF0\x9F\x96\x8A\xEF\xB8\x8F\n";
        else if (c == "Laundry") out << "\xE2\x80\xA2 Laundry is your top spend? Sir, your clothes are cleaner than your budget \xF0\x9F\xA7\xBA\n";
        else if (c == "Hostel/Shared Purchases") out << "\xE2\x80\xA2 Biggest spend is shared stuff? You're basically the roommate who buys everything for everyone \xF0\x9F\x99\x83\n";
        else out << "\xE2\x80\xA2 Miscellaneous on top? Even YOU don't know where your money goes \xF0\x9F\xA4\xA1\n";
        const auto list = inMonth(month);
        int smallCount = 0;
        for (const Expense* e : list) if (e->getAmount() <= 100) ++smallCount;
        if (smallCount >= 4) out << "\xE2\x80\xA2 " << smallCount << " tiny purchases this month. Death by a thousand chai cups \xE2\x98\x95\n";
        if (s.hasLimit && s.projected > s.limit) out << "\xE2\x80\xA2 Heading to " << rs(s.projected) << " on a " << rs(s.limit) << " budget. Math is not your love language huh \xF0\x9F\x93\x89\n";
        else if (s.hasLimit) out << "\xE2\x80\xA2 You're actually within budget?? Who are you and what did you do with the broke student \xF0\x9F\x98\xB3\n";
        out << "(roasted with love, you're doing fine \xF0\x9F\x92\x9C)";
        return out.str();
    }

    // ---------- groups ----------
    std::string splitQuick() const {
        double amount = 0;
        int people = 0;
        static const std::regex peopleRe(R"((?:among|between|with|for|by)\s+(\d+)|(\d+)\s*(?:people|persons|person|friends|ways|heads|roommates|guys|members))", std::regex::icase);
        std::smatch m;
        if (std::regex_search(raw, m, peopleRe)) people = std::stoi(m[1].matched ? m[1].str() : m[2].str());
        if (people <= 0 && nums.size() >= 2) people = static_cast<int>(nums[1]);
        for (double n : nums) if (n != people || nums.size() == 1) { amount = n; break; }
        if (amount <= 0 || people < 2) return "Tell me the amount and how many people, like \"Split \xE2\x82\xB9" "450 among 4 people\" \xF0\x9F\xA4\x9D";
        if (people > 100) return "That's a big squad \xF0\x9F\x98\x85 I can split between 2 and 100 people.";
        std::vector<Member> members;
        for (int i = 1; i <= people; ++i) members.push_back(Member("P" + std::to_string(i)));
        const auto shares = EqualSplit().split(amount, members);
        double lo = shares.begin()->second, hi = lo;
        for (const auto& p : shares) {
            lo = std::min(lo, p.second);
            hi = std::max(hi, p.second);
        }
        std::ostringstream out;
        out << rsx(amount) << " between " << people << " people \xF0\x9F\xA4\x9D ";
        if (hi - lo < 0.001) out << rsx(lo) << " each.";
        else out << "everyone pays " << rsx(lo) << ", and a few pay " << rsx(hi) << " so the extra paise add up exactly.";
        out << " Want it saved? Add it as a shared expense in the Groups page.";
        return out.str();
    }

    std::string owesMe() const {
        if (!anyGroup() || !anyMe()) return groupHint();
        const std::string who = detectMember();
        auto list = debts(true);
        if (!who.empty()) list.erase(std::remove_if(list.begin(), list.end(), [&](const Debt& d) { return d.other != who; }), list.end());
        if (list.empty()) return (who.empty() ? std::string("Nobody owes you anything right now \xF0\x9F\x8E\x89 all settled!") : who + " doesn't owe you anything right now \xE2\x9C\x85");
        std::ostringstream out;
        double sum = 0;
        out << pick({"Okay, time to collect \xF0\x9F\x92\xB0\n", "Here's who owes you \xF0\x9F\x91\x80\n"});
        for (const Debt& d : list) {
            out << "\xE2\x80\xA2 " << d.other << " owes you " << rsx(d.amount) << " (" << d.group << ")\n";
            sum += d.amount;
        }
        out << "Total coming your way: " << rsx(sum);
        return out.str();
    }

    // A member name mentioned in the message ("owe Anu"), or "".
    std::string detectMember() const {
        std::string found;
        for (const std::string& g : groups.groupNames()) {
            const std::string me = ledger.getMe(g);
            for (const Member& m : groups.getGroup(g).getMembers()) {
                if (m.getName() == me || m.getName().empty()) continue;
                if (low.find(lowerStr(m.getName())) != std::string::npos) found = m.getName();
            }
        }
        return found;
    }

    std::string iOwe() const {
        if (!anyGroup() || !anyMe()) return groupHint();
        const std::string who = detectMember();
        auto list = debts(false);
        if (!who.empty()) {
            list.erase(std::remove_if(list.begin(), list.end(), [&](const Debt& d) { return d.other != who; }), list.end());
            if (list.empty()) {
                for (const Debt& d : debts(true)) if (d.other == who) return "You don't owe " + who + " anything, " + who + " actually owes YOU " + rsx(d.amount) + " \xF0\x9F\x98\x8E";
                return "You and " + who + " are all square \xF0\x9F\xA4\x9D";
            }
        }
        if (list.empty()) return "You don't owe anyone anything \xF0\x9F\x8E\x89 clean slate!";
        std::ostringstream out;
        double sum = 0;
        out << "Here's what you owe \xF0\x9F\x92\xB8\n";
        for (const Debt& d : list) {
            out << "\xE2\x80\xA2 You owe " << d.other << " " << rsx(d.amount) << " (" << d.group << ")\n";
            sum += d.amount;
        }
        out << "Total to pay: " << rsx(sum) << ". Use 'Mark as paid' on the Groups page once you've sent it \xE2\x9C\x85";
        return out.str();
    }

    std::string pendingGroup() const {
        if (!anyGroup()) return groupHint();
        std::vector<std::string> names;
        for (const std::string& g : groups.groupNames()) if (low.find(lowerStr(g)) != std::string::npos) names.push_back(g);
        if (names.empty()) names = groups.groupNames();
        std::ostringstream out;
        for (const std::string& g : names) {
            const auto transfers = ledger.simplify(g);
            out << "\xF0\x9F\x91\xA5 " << g << ": ";
            if (transfers.empty()) {
                out << "all settled \xE2\x9C\x85\n";
                continue;
            }
            out << transfers.size() << " pending\n";
            const std::string me = ledger.getMe(g);
            for (const Transfer& t : transfers) {
                out << "\xE2\x80\xA2 " << (t.from == me ? "You" : t.from) << (t.from == me ? " owe " : " owes ") << (t.to == me ? "you" : t.to) << " " << rsx(t.amount) << "\n";
            }
        }
        std::string text = out.str();
        text.pop_back();
        return text;
    }

    // ---------- how to use HostExp ----------
    static std::string help(Id id) {
        switch (id) {
            case Id::HelpAdd: return "Easy \xF0\x9F\x92\xB8 Expenses page \xE2\x86\x92 type it in Quick add (like 'spent 120 on lunch yesterday') and hit Confirm, or use the Add expense form (amount, category, date). You can even tap the mic \xF0\x9F\x8E\xA4 in Chrome or Edge.";
            case Id::HelpBudget: return "Budget page \xE2\x86\x92 pick Daily, Weekly or Monthly, type your limit, Save \xF0\x9F\x92\xB0 I'll warn you when you're close or over. Also set your monthly allowance in Settings so I can plan with you.";
            case Id::HelpSplit: return "Groups page \xF0\x9F\x91\xA5 create a group (tick 'add me'), add your roommates, then 'Add shared expense': who paid, how much, equal or custom split. Balances show who owes whom, and 'Mark as paid' clears a debt \xF0\x9F\xA4\x9D";
            case Id::HelpMess: return "Mess page \xF0\x9F\x8D\xB1 pick the date, tick lunch and dinner, Save (or tap a day on the calendar to edit it). Set your meal rates there too and the bill updates itself.";
            case Id::HelpExport: return "Analytics page \xF0\x9F\x93\x8A \xE2\x86\x92 'Expenses CSV' or 'Summary CSV' (the Expenses page has an Export button too). Opens in Excel or Google Sheets.";
            case Id::HelpVoice: return "Yep \xF0\x9F\x8E\xA4 tap the mic next to Quick add (or in this chat) and just say it, like 'spent 120 on lunch yesterday'. Works in Chrome and Edge.";
            case Id::HelpPassword: return "No stress \xF0\x9F\x94\x90 on the login screen click 'Forgot password?', enter your username, answer your security question and set a new password. No question set yet? Ask the app owner to reset it.";
            case Id::HelpAllowance: return "Settings page \xE2\x86\x92 'Monthly allowance' \xE2\x86\x92 type what you get each month \xE2\x86\x92 Save \xF0\x9F\x92\x9C I use it to plan your budget and check your pace.";
            default: return "";
        }
    }
};

}  // namespace

// ===========================================================================
//  Putting it together: understand the message, answer it, suggest what to ask next
// ===========================================================================
namespace {

const char* const kMenuText =
    "I can help with 6 things:\n"
    "💸 Expenses — find, compare and analyze spending\n"
    "💰 Budget — check limits and plan spending\n"
    "🍱 Mess — track attendance and predict bills\n"
    "👥 Groups — split expenses and track who owes whom\n"
    "📊 Analytics — find spending patterns and trends\n"
    "⚙️ HostExp — explain how to use any feature";

std::vector<std::string> categoryChips() {
    return {"💸 Expenses", "💰 Budget", "🍱 Mess", "👥 Groups", "📊 Analytics", "⚙️ HostExp"};
}

// The example question shown on a button (uses the student's real group and friend names when they exist).
std::string chipFor(const Entry& e, const Engine& eng) {
    if (e.id == Id::PendingGroup && !eng.groups.groupNames().empty()) return "What's pending in " + eng.groups.groupNames()[0] + "?";
    if (e.id == Id::IOwe) {
        for (const std::string& g : eng.groups.groupNames()) {
            for (const Member& m : eng.groups.getGroup(g).getMembers()) {
                if (m.getName() != eng.ledger.getMe(g)) return "How much do I owe " + m.getName() + "?";
            }
        }
    }
    return e.canonical;
}

std::vector<std::string> sectionChips(const std::string& section, const Engine& eng) {
    std::vector<std::string> out;
    for (const Entry& e : table()) if (e.section == section) out.push_back(chipFor(e, eng));
    if (section == "expenses") out.push_back("What is my most expensive food expense?");
    return out;
}

std::vector<std::string> relatedChips(const Entry& cur, const Engine& eng) {
    std::vector<std::string> out;
    if (cur.section == "talk") return categoryChips();
    std::vector<const Entry*> same;
    for (const Entry& e : table()) if (e.section == cur.section) same.push_back(&e);
    std::size_t at = 0;
    for (std::size_t i = 0; i < same.size(); ++i) if (same[i]->id == cur.id) at = i;
    for (std::size_t k = 1; k <= 3 && k < same.size(); ++k) out.push_back(chipFor(*same[(at + k) % same.size()], eng));
    out.push_back("📋 More questions");
    return out;
}

std::string answerFor(const Engine& e, Id id) {
    switch (id) {
        case Id::Greet: return e.greet();
        case Id::Thanks: return e.thanks();
        case Id::Bye: return e.bye();
        case Id::HowAreYou: return e.howAreYou();
        case Id::WhoAreYou: return e.whoAreYou();
        case Id::IsAi: return e.isAi();
        case Id::Joke: return e.joke();
        case Id::FeelBad: return e.feelBad();
        case Id::Compliment: return e.compliment();
        case Id::SpentTotal: return e.spentTotal();
        case Id::Biggest: return e.biggestOrCheapest(true);
        case Id::Cheapest: return e.biggestOrCheapest(false);
        case Id::LastN: return e.lastN();
        case Id::LoggedToday: return e.loggedToday();
        case Id::Afford: return e.afford();
        case Id::WhatIf: return e.whatIf();
        case Id::SaveGoal: return e.saveGoal();
        case Id::SafeToday: return e.safeToday();
        case Id::SafeDaily: return e.safeDaily();
        case Id::SafeWeekly: return e.safeWeekly();
        case Id::ReduceDaily: return e.reduceDaily();
        case Id::BudgetStatus: return e.budgetStatus();
        case Id::PlanBudget: return e.planBudget();
        case Id::Survive: return e.survive();
        case Id::HowBroke: return e.howBroke();
        case Id::Cooked: return e.cooked();
        case Id::MessSkip: return e.messSkip();
        case Id::MessMeals: return e.messMeals();
        case Id::MessToday: return e.messToday();
        case Id::MessVsFood: return e.messVsFood();
        case Id::MessCompare: return e.messCompare();
        case Id::MessProjection: return e.messProjection();
        case Id::MessBill: return e.messBill();
        case Id::SplitQuick: return e.splitQuick();
        case Id::IOwe: return e.iOwe();
        case Id::OwesMe: return e.owesMe();
        case Id::PendingGroup: return e.pendingGroup();
        case Id::CompareMonths: return e.compareMonths();
        case Id::TopDay: return e.topDay();
        case Id::CategoryUp: return e.categoryUp();
        case Id::Unnecessary: return e.unnecessary();
        case Id::Pattern: return e.pattern();
        case Id::Summary: return e.summary();
        case Id::ReduceWhat: return e.reduceWhat();
        case Id::Tips: return e.tips();
        case Id::OneChange: return e.oneChange();
        case Id::FocusNext: return e.focusNext();
        case Id::Roast: return e.roast();
        default: return Engine::help(id);
    }
}

std::set<std::string> contentSet(const std::string& text) {
    std::set<std::string> out;
    for (const std::string& w : wordsOf(text)) {
        const std::string st = fixTypo(stemWord(w));
        if (!stopWords().count(st)) out.insert(st);
    }
    return out;
}

// Which part of the app does this message seem to be about? ("" if it can't tell)
std::string guessSection(const std::set<std::string>& stems) {
    struct Hint { const char* section; std::vector<const char*> words; };
    static const std::vector<Hint> hints = {
        {"mess", {"mess", "meal", "lunch", "dinner", "attend"}},
        {"groups", {"split", "group", "owe", "friend", "roommate", "settle", "pending", "share"}},
        {"budget", {"budget", "limit", "afford", "save", "allowance", "broke", "safe", "survive", "money"}},
        {"analytics", {"pattern", "trend", "compare", "summary", "category", "habit", "average", "waste"}},
        {"help", {"how", "where", "export", "password", "voice", "mic", "setting", "feature", "app"}},
        {"expenses", {"expense", "spend", "buy", "cost", "price", "pay", "transaction", "food", "laundry", "stationery", "log"}}};
    std::string best;
    int bestHits = 0;
    for (const Hint& h : hints) {
        int hits = 0;
        for (const char* w : h.words) if (stems.count(stemWord(w))) ++hits;
        if (hits > bestHits) {
            bestHits = hits;
            best = h.section;
        }
    }
    return best;
}

}  // namespace

ChatbotManager::ChatbotManager(const ExpenseManager& expenses, const BudgetManager& budget,
                               const MessBillManager& mess, const GroupManager& groups,
                               const LedgerManager& ledger)
    : expenses(expenses), budget(budget), mess(mess), groups(groups), ledger(ledger) {}

MonthSnapshot ChatbotManager::snapshot(const std::string& today) const {
    MonthSnapshot s;
    int y = 0, m = 0, d = 0;
    DateUtils::parse(today, y, m, d);
    s.month = DateUtils::monthOf(today);
    s.day = d;
    s.daysInMonth = DateUtils::daysInMonth(y, m);
    s.daysLeft = s.daysInMonth - d;
    s.allowance = budget.getMonthlyAllowance();

    for (const Expense& e : expenses.getAll()) {
        if (DateUtils::monthOf(e.getDate()) != s.month) continue;
        s.spent += e.getAmount();
        s.byCategory[e.getCategory().getName()] += e.getAmount();
    }
    double best = 0;
    for (const auto& pair : s.byCategory) {
        if (pair.second > best) {
            best = pair.second;
            s.topCategory = pair.first;
        }
    }
    if (!s.topCategory.empty() && s.spent > 0) s.topShare = s.byCategory[s.topCategory] / s.spent;

    if (budget.hasBudget(BudgetPeriod::Monthly)) {
        s.limit = budget.getLimit(BudgetPeriod::Monthly);
        s.hasLimit = true;
    } else if (s.allowance > 0) {
        s.limit = s.allowance;
        s.hasLimit = true;
    }
    s.remaining = s.limit - s.spent;
    s.perDay = s.day > 0 ? s.spent / s.day : 0;
    s.projected = s.perDay * s.daysInMonth;
    const double room = std::max(0.0, s.remaining);
    s.safePerDay = s.daysLeft > 0 ? room / s.daysLeft : room;
    s.messBill = mess.calculateBill(s.month).total();
    return s;
}

ChatReply ChatbotManager::reply(const std::string& message, const std::string& today) const {
    const MonthSnapshot snap = snapshot(today);
    Engine eng(expenses, budget, mess, groups, ledger, snap, message, today);
    ChatReply r;
    const std::string low = lowerStr(message);

    try {
        // 1) Safety first: someone in real distress gets care, not a budget lecture.
        for (const char* k : {"suicid", "kill myself", "end my life", "want to die", "wanna die", "hurt myself", "self harm", "self-harm",
                              "no reason to live", "better off dead"}) {
            if (low.find(k) != std::string::npos) {
                r.text = "I'm really glad you told me, and I'm sorry things feel this heavy right now 💜 You don't have to carry it alone. "
                         "Please reach out to someone you trust right now, a friend, a family member or a warden. "
                         "If you're in India you can call Tele-MANAS on 14416 or Kiran on 1800-599-0019, both free and open all day. "
                         "If you might act on these thoughts, please call your local emergency number or go to the nearest hospital. "
                         "Money problems can be sorted out, and you matter more than any number here.";
                return r;
            }
        }

        const std::vector<std::string> words = wordsOf(message);
        if (words.empty()) {
            r.text = std::string("Hey 👋 ") + kMenuText + "\n\nTap one below 👇";
            r.suggestions = categoryChips();
            return r;
        }

        // 2) A button like "💰 Budget" (or just the word) opens that section's questions.
        {
            static const std::set<std::string> filler = {"me", "show", "about", "with", "help", "question", "questions", "the", "my", "some",
                                                         "more", "see", "on", "for", "please", "ask", "stuff", "section", "menu", "list", "all"};
            std::vector<std::string> core;
            for (const std::string& w : words) if (!filler.count(w)) core.push_back(stemWord(w));
            if (core.size() == 1) {
                static const std::map<std::string, std::pair<std::string, std::string>> sections = {
                    {stemWord("expenses"), {"expenses", "Expenses 💸 — find, compare and analyze your spending. Pick one 👇"}},
                    {stemWord("budget"), {"budget", "Budget 💰 — check your limits and plan your money. Pick one 👇"}},
                    {stemWord("mess"), {"mess", "Mess 🍱 — track attendance and predict your bill. Pick one 👇"}},
                    {stemWord("groups"), {"groups", "Groups 👥 — split costs and see who owes whom. Pick one 👇"}},
                    {stemWord("analytics"), {"analytics", "Analytics 📊 — spot patterns and trends. Pick one 👇"}},
                    {stemWord("hostexp"), {"help", "HostExp ⚙️ — I'll walk you through any feature. Pick one 👇"}}};
                auto it = sections.find(core[0]);
                if (it != sections.end()) {
                    r.text = it->second.second;
                    r.suggestions = sectionChips(it->second.first, eng);
                    return r;
                }
            }
            if (words.size() <= 2 && (core.empty() || (core.size() == 1 && (core[0] == "more" || core[0] == stemWord("questions"))))) {
                r.text = std::string("Here's what I can do 👇\n") + kMenuText;
                r.suggestions = categoryChips();
                return r;
            }
        }

        // 3) Match the message to a known question (rules first, typos forgiven).
        std::set<std::string> stems;
        for (const std::string& w : words) stems.insert(fixTypo(stemWord(w)));
        const Entry* best = nullptr;
        int bestScore = -100;
        for (const Entry& e : table()) {
            if (static_cast<int>(words.size()) > e.maxWords) continue;
            if (e.needsNumber && eng.nums.empty()) continue;
            int sc = 0;
            for (const Rule& rule : e.rules) sc = std::max(sc, ruleScore(rule, stems));
            if (sc == 0) continue;
            sc += e.weight;
            if (!best || sc > bestScore) {
                bestScore = sc;
                best = &e;
            }
        }

        // 4) No rule matched: find the closest known questions by shared words.
        std::vector<std::pair<double, const Entry*>> close;
        if (!best) {
            const std::set<std::string> mine = contentSet(message);
            for (const Entry& e : table()) {
                if (e.section == "talk" || e.section == "alias") continue;
                const std::set<std::string> theirs = contentSet(e.canonical);
                std::size_t common = 0;
                for (const std::string& w : mine) if (theirs.count(w)) ++common;
                const std::size_t unionSize = mine.size() + theirs.size() - common;
                const double j = unionSize ? static_cast<double>(common) / static_cast<double>(unionSize) : 0;
                if (j >= 0.15) close.push_back({j, &e});
            }
            std::sort(close.begin(), close.end(), [](const std::pair<double, const Entry*>& a, const std::pair<double, const Entry*>& b) { return a.first > b.first; });
            if (!close.empty() && close.front().first >= 0.5) best = close.front().second;
        }

        if (best) {
            switch (best->id) {
                case Id::Greet:
                    r.text = eng.greet() + "\n\n" + kMenuText + "\n\nTap one below 👇";
                    r.suggestions = categoryChips();
                    return r;
                case Id::MenuAll:
                    r.text = std::string(kMenuText) + "\n\nTap one below 👇";
                    r.suggestions = categoryChips();
                    return r;
                default:
                    r.text = answerFor(eng, best->id);
                    r.suggestions = relatedChips(*best, eng);
                    return r;
            }
        }

        // 5) Not answerable: offer the closest questions, or show the menu again.
        std::vector<std::string> offer;
        for (std::size_t i = 0; i < close.size() && offer.size() < 3; ++i) offer.push_back(chipFor(*close[i].second, eng));
        const std::string section = guessSection(stems);
        if (!section.empty()) {
            for (const Entry& e : table()) {
                if (e.section != section || offer.size() >= 4) continue;
                const std::string chip = chipFor(e, eng);
                if (std::find(offer.begin(), offer.end(), chip) == offer.end()) offer.push_back(chip);
            }
        }
        if (!offer.empty()) {
            r.text = "Hmm, I can't answer that one exactly 😅 but I found some questions that look close. Want an answer to any of these?";
            r.suggestions = offer;
            return r;
        }
        r.text = std::string("Okay, that one's outside my brain 🧠💨 I can't answer it, but here's what I'm good at:\n") + kMenuText +
                 "\n\nPick a category below, then choose a question 👇";
        r.suggestions = categoryChips();
        return r;
    } catch (const std::exception&) {
        r.text = "Oops, my brain glitched 😵 try asking that another way, or pick one of these:";
        r.suggestions = categoryChips();
        return r;
    }
}
