#ifndef EXPORTMANAGER_H
#define EXPORTMANAGER_H

#include <string>
#include <vector>
#include "managers/AnalyticsManager.h"
#include "models/Expense.h"

// Builds reports as CSV (open them in Excel / Google Sheets).
class ExportManager {
public:
    // CSV text (used by the web server for downloads).
    static std::string expensesToCsv(const std::vector<Expense>& expenses);
    static std::string summaryToCsv(const MonthlySummary& summary);

    // Same content written to a file. Throws std::runtime_error if it cannot be written.
    static void exportExpensesCsv(const std::string& path, const std::vector<Expense>& expenses);
    static void exportMonthlySummaryCsv(const std::string& path, const MonthlySummary& summary);
};

#endif
