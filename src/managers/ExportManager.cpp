#include "managers/ExportManager.h"
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace {

// Wrap a field in quotes if it contains a comma, quote or newline (CSV rules).
std::string csvField(const std::string& text) {
    if (text.find_first_of(",\"\n\r") == std::string::npos) return text;
    std::string out = "\"";
    for (char c : text) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += "\"";
    return out;
}

void writeFile(const std::string& path, const std::string& content) {
    std::ofstream file(path);
    if (!file) throw std::runtime_error("Cannot write to file: " + path);
    file << content;
    if (!file) throw std::runtime_error("Error while writing file: " + path);
}

}  // namespace

std::string ExportManager::expensesToCsv(const std::vector<Expense>& expenses) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2);
    out << "Id,Date,Category,Amount,Description\n";
    for (const Expense& e : expenses) {
        out << e.getId() << ',' << e.getDate() << ',' << csvField(e.getCategory().getName())
            << ',' << e.getAmount() << ',' << csvField(e.getDescription()) << '\n';
    }
    return out.str();
}

std::string ExportManager::summaryToCsv(const MonthlySummary& summary) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2);
    out << "Month," << summary.month << '\n'
        << "Expenses," << summary.count << '\n'
        << "Total," << summary.total << '\n'
        << "Top category," << csvField(summary.topCategory) << "\n\n"
        << "Category,Total\n";
    for (const auto& pair : summary.categoryTotals) {
        out << csvField(pair.first) << ',' << pair.second << '\n';
    }
    return out.str();
}

void ExportManager::exportExpensesCsv(const std::string& path, const std::vector<Expense>& expenses) {
    writeFile(path, expensesToCsv(expenses));
}

void ExportManager::exportMonthlySummaryCsv(const std::string& path, const MonthlySummary& summary) {
    writeFile(path, summaryToCsv(summary));
}
