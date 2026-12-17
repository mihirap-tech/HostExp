# 🏠 HostExp
### Hostel Expense Manager

HostExp is a hostel-focused expense management application that helps students track personal spending, plan budgets, manage shared expenses, monitor mess attendance, and understand their financial activity in one place.

It combines a browser-based interface, a modular C++17 backend, and PostgreSQL. It supports everyday hostel transactions such as individual purchases, recurring expenses, shared room purchases, group outings, and mess bills.

> **Track your expenses. Split shared costs. Stay aware of your budget.**

## ✨ What HostExp Does

- Record personal expenses by category, using text descriptions or browser voice input.
- Set daily, weekly, and monthly budgets; track limits and warnings.
- Maintain a monthly allowance.
- Create groups, add members, and split shared expenses equally or by custom amounts.
- Record payers, track balances, and manage settlements.
- Mark daily lunch and dinner attendance; configure meal rates and estimate monthly mess bills.
- View category-wise and month-wise analytics.
- Export expense records and monthly summaries as CSV.
- Ask Budget Buddy supported questions about saved financial activity.

## 🎯 Why HostExp?

Hostel spending spans food, stationery, laundry, shared supplies, group purchases, and mess meals. HostExp brings these records and workflows together.

| Everyday challenge | HostExp functionality |
|---|---|
| Tracking personal expenses consistently | Centralized expense records and categories |
| Staying within planned limits | Daily, weekly, and monthly budget tracking |
| Calculating shared purchases | Equal and custom expense splitting |
| Remembering who owes whom | Group ledger, balances, and settlements |
| Calculating attendance-based mess bills | Daily attendance and monthly bill calculation |
| Understanding spending patterns | Category-wise and month-wise analytics |
| Finding information in transaction history | Budget Buddy questions about saved records |

## 🔄 How HostExp Works

Users interact with the web interface. The C++ backend handles each request, calls the relevant application manager, and reads or updates records in PostgreSQL.

```text
USER
  ↓
WEB INTERFACE (HTML · CSS · JavaScript)
  ↓ HTTP / JSON
C++ HTTP SERVER / API ROUTES
  ↓
APPLICATION MANAGERS
(Expenses · Budgets · Groups · Mess · etc.)
  ↓
DATABASE MANAGER (libpq / connection pool)
  ↓
POSTGRESQL (Supabase / Local)
```

Separate managers handle different responsibilities: for example, `ExpenseManager` handles expense operations, `GroupManager` and `LedgerManager` handle group workflows, and `DatabaseManager` handles database communication.

## 🧩 System Modules

| Module | What it does |
|---|---|
| **Account Management** | Student registration, login, logout, profile information, password recovery, and password reset |
| **Expense Management** | Add, view, and delete personal expenses; use predefined categories |
| **Quick Expense Entry** | Parse short text to identify amount, category, date, and description; browser voice input can provide the text |
| **Budget Management** | Set daily, weekly, and monthly budgets; check spending, remaining amounts, and status |
| **Monthly Allowance** | Store the monthly amount a student receives for budget-related calculations |
| **Group Management** | Create expense groups and maintain member lists |
| **Expense Splitting** | Split shared expenses equally or by custom amounts |
| **Group Ledger** | Record shared expenses and payers, calculate net balances, and record settlements |
| **Mess Management** | Configure lunch and dinner rates, record daily attendance, and calculate monthly bills |
| **Analytics** | Review total, category-wise, and monthly spending and summaries |
| **CSV Export** | Download expense records and monthly summaries |
| **Budget Buddy** | Ask supported natural-language questions about saved expenses, budgets, mess information, groups, and balances |
| **Settings & Recovery** | Manage Gemini consent preference and security-question-based account recovery |

## ⭐ Key Workflows

### 1. Personal Expense Tracking

```text
Enter a short description or use voice input
  ↓
Rule-based expense parser
  ↓
Identify amount · category · date · description
  ↓
Review and add expense
  ↓
Save to personal records
```

For example, `Spent 120 on lunch yesterday` can be parsed to identify the amount, category, and date. The parser uses predefined category keywords and date/amount patterns; it is **not** an external AI language model.

Predefined categories: **Food, Stationery, Laundry, Hostel/Shared Purchases, Miscellaneous.**

### 2. Budget Monitoring

Set a daily, weekly, or monthly budget, record expenses, and compare spending in the selected period against the limit.

Budget status:
- **Safe:** Spending is below the near-limit threshold.
- **Near:** Spending has reached at least 80% of the configured limit.
- **Over:** Spending has exceeded the configured limit.

### 3. Group Expense Splitting & Settlements

Create a group, add members, record a shared expense, choose a split method, and review the resulting ledger balances and settlements.

- **Equal Split:** Divides the total equally among selected members. Any extra paise are assigned to the first members in split order.
- **Custom Split:** Uses member-specific amounts, which must add up to the total expense.

The ledger tracks shared expenses and settlements, calculates net balances, and can suggest a simplified set of transfers to clear group debts.

### 4. Mess Attendance & Bill Calculation

Configure lunch and dinner rates, mark daily attendance, select a billing month, and calculate the monthly bill. Lunch and dinner attendance are stored separately; the bill uses recorded attendance and the configured rate for each meal.

### 5. Analytics & CSV Reports

The Analytics Manager provides total spending, category-wise totals, monthly totals, and monthly summaries. Users can review these summaries and download expense records or monthly summaries as CSV files.

## 💬 Built-in Budget Buddy

Budget Buddy answers supported questions using the student's own HostExp data. It is implemented in C++ as `ChatbotManager` and is a **rule-based conversational assistant, not a cloud LLM chatbot**. Its built-in questions do not require an external AI service.

It can provide information about:
- Recent expenses and spending totals.
- Category-wise spending and current-month comparisons.
- Budget limits, remaining amounts, and safe daily spending estimates.
- Projected month-end spending based on the current pace.
- Mess bill information.
- Group expenses, dues, and balances.

It also provides a monthly snapshot with total spending, remaining budget or allowance, average daily spending, projected spending, and category breakdowns.

**How it works:** It interprets supported question patterns and calculates responses using application managers and saved records. Answers depend on the data available in HostExp and are not independently verified.

## 🛠️ Technology Stack

| Area | Technology | Purpose |
|---|---|---|
| Backend | **C++17** | Application logic and server-side operations |
| Frontend | **HTML5, CSS3, JavaScript** | Interface and browser interactions |
| HTTP server | **cpp-httplib** | HTTP server and API request handling |
| JSON | **nlohmann/json** | JSON parsing and serialization |
| Database | **PostgreSQL** | Persistent relational data |
| Database connectivity | **libpq** | PostgreSQL connectivity from C++ |
| Build system | **CMake** | Build configuration and dependency management |
| Thread support | **C++ Threads** | Application threading |
| Database hosting | **Supabase** | Managed PostgreSQL hosting option |
| Application hosting | **Render** | Web service deployment target |
| Containerization | **Docker** | Reproducible build and deployment environment |
| Version control | **Git & GitHub** | Source-code management |

Browser voice entry uses the Web Speech API when supported; availability depends on the browser.

## 🏗️ Application Architecture

HostExp follows a modular client-server architecture.

```mermaid
flowchart TD
    U["User"] --> UI["Browser Interface<br/>HTML · CSS · JavaScript"]
    UI <-->|"HTTP / JSON"| API["C++ HTTP API Server"]
    API --> APP["Per-user AppData"]
    APP --> E["Expense Manager"]
    APP --> B["Budget Manager"]
    APP --> G["Group Manager"]
    APP --> L["Ledger Manager"]
    APP --> M["Mess Bill Manager"]
    APP --> A["Analytics Manager"]
    APP --> C["Chatbot Manager"]
    APP --> S["Settings Manager"]
    E --> DBM["Database Manager"]
    B --> DBM
    G --> DBM
    L --> DBM
    M --> DBM
    S --> DBM
    DBM <-->|"libpq"| DB[("PostgreSQL")]
```

| Component | Responsibility |
|---|---|
| **Web Interface** | Displays the application and sends user actions to the backend |
| **ApiServer** | Handles HTTP routes, request validation, sessions, and JSON responses |
| **AppData** | Groups the managers associated with an individual student |
| **ExpenseManager** | Personal expense records |
| **BudgetManager** | Budget limits, allowance, and budget status |
| **GroupManager** | Groups, members, and split strategy use |
| **LedgerManager** | Shared expenses, settlements, and net balances |
| **MessBillManager** | Meal attendance, rates, and bill calculations |
| **AnalyticsManager** | Spending summaries and totals from expense records |
| **ChatbotManager** | Rule-based Budget Buddy responses from application data |
| **DatabaseManager** | PostgreSQL connections, queries, transactions, and schema initialization |

## 🗄️ Database

HostExp uses **PostgreSQL** as its active database, accessed from C++ through `libpq`. The database stores account information and each student's expenses, budgets, mess records, groups, shared expenses, settlements, settings, and recovery information.

### Main Tables

| Table | Purpose |
|---|---|
| `students` | Student account and profile information |
| `expenses` | Personal expense records |
| `budgets` | Daily, weekly, and monthly budget limits |
| `mess_rates` | Lunch and dinner rates |
| `attendance` | Daily lunch and dinner attendance |
| `expense_groups` | Expense group records |
| `group_members` | Group membership |
| `group_expenses` | Shared group expenses |
| `group_shares` | Member-wise shares of shared expenses |
| `group_settlements` | Payments made to settle group dues |
| `group_me` | Current student's selected identity within a group |
| `settings` | User-specific settings |
| `recovery` | Password recovery question and answer hash |
| `ai_consent` | User's Gemini AI consent preference |
| `schema_migrations` | Database schema version tracking |

### Database Implementation

The PostgreSQL layer includes:
- A connection pool with a maximum of eight connections.
- RAII-based connection, query-result, and transaction handling.
- Parameterized queries through `PQexecParams`.
- PostgreSQL conflict-handling operations for inserts and updates.
- Transactions for multi-step group expense operations.
- Schema initialization and version tracking through `schema_migrations`.

The repository also contains `schema/001_initial.sql` as a reference SQL schema.

### SQLite Migration Utility

The project retains SQLite source files and includes `scripts/migrate_sqlite_to_postgres.py`, a utility intended to transfer records from an existing SQLite database to PostgreSQL. This is an optional migration step; configuring PostgreSQL alone does **not** transfer records from an old SQLite database.

## 📁 Project Structure

The repository separates C++ declarations and implementation, frontend assets, database schema, migration utilities, and deployment configuration.

```text
HostExp/
├── extras/
│   ├── console_main.cpp
│   └── optional_gemini/
│       ├── GeminiClient.cpp / GeminiClient.h
│       ├── HttpClient.cpp / HttpClient.h
│       └── SecretStore.cpp / SecretStore.h
├── include/
│   ├── app/
│   ├── managers/
│   ├── models/
│   ├── server/
│   ├── strategies/
│   └── utils/
├── src/
│   ├── main.cpp
│   ├── managers/
│   ├── models/
│   ├── server/
│   ├── strategies/
│   └── utils/
├── web/
│   └── index.html
├── schema/
│   └── 001_initial.sql
├── scripts/
│   └── migrate_sqlite_to_postgres.py
├── sqlite/
│   ├── shell.c
│   ├── sqlite3.c
│   ├── sqlite3.h
│   └── sqlite3ext.h
├── third_party/
│   ├── httplib.h
│   └── json.hpp
├── CMakeLists.txt
├── Dockerfile
├── .dockerignore
├── .env.example
├── .gitignore
├── render.yaml
├── build.bat
├── build_console.bat
└── run.bat
```

| Directory / file | Description |
|---|---|
| `include/` | C++ header files and declarations |
| `src/` | Main C++ implementation |
| `extras/` | Console application and optional Gemini-related components |
| `web/` | Browser frontend |
| `schema/` | PostgreSQL schema definition |
| `scripts/` | SQLite-to-PostgreSQL migration utility |
| `sqlite/` | Retained SQLite source files |
| `third_party/` | Third-party header dependencies |
| `CMakeLists.txt` | Main CMake build configuration |
| `Dockerfile` | Container build instructions |
| `render.yaml` | Render service configuration |
| `.env.example` | Environment configuration template |
| `.gitignore` | Files excluded from Git tracking |

## 🚀 Getting Started

Follow these steps to build and run HostExp locally.

### Prerequisites

- Git
- C++17-compatible compiler
- CMake 3.16 or newer
- PostgreSQL client development library (`libpq`)
- Access to a PostgreSQL database

On Windows, use a supported MSYS2 MinGW-w64 or Visual Studio toolchain with the PostgreSQL development library available.

For Debian / Ubuntu:

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake libpq-dev
```

### 1. Clone the Repository

```bash
git clone <YOUR_REPOSITORY_URL>
cd HostExp
```

### 2. Create the Local Environment File

Windows PowerShell:

```powershell
Copy-Item .env.example .env
```

macOS / Linux:

```bash
cp .env.example .env
```

Edit `.env` and provide your PostgreSQL connection string.

### 3. Build the Application

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### 4. Run HostExp

Run the executable from the project root so the application can locate the `web/` folder and local `.env` file.

Windows:

```powershell
.\build\hostexp.exe
```

Linux / macOS:

```bash
./build/hostexp
```

The default port is `8080`. Open `http://localhost:8080` in your browser. A different port can be supplied as a command-line argument or through the `PORT` environment variable.

### 5. Password Reset Command

```bash
hostexp --reset-password <username> <new-password>
```

Run this command with the required database connection configured.

## ⚙️ Configuration

HostExp uses environment variables for database connectivity and server configuration.

| Variable | Purpose |
|---|---|
| `DATABASE_URL` | PostgreSQL connection string |
| `PORT` | HTTP server port; defaults to `8080` |
| `HOST` | Server bind address; defaults to `0.0.0.0` |

Example `.env`:

```env
DATABASE_URL=postgresql://username:password@host:5432/database?sslmode=require
PORT=8080
HOST=0.0.0.0
```

Replace the example values with your provider's PostgreSQL connection details.

**Configuration notes:**
- The application first checks the process environment for `DATABASE_URL`; if unset, it looks for `.env` in the current working directory.
- `PORT` and `HOST` are read from the process environment. The local `.env` loader currently reads `DATABASE_URL`.
- Never commit your actual `.env` file or share database credentials publicly.

## ☁️ Deployment Setup

The repository includes configuration for deploying the C++ application on **Render** and using **Supabase PostgreSQL**.

| Component | Platform | Role |
|---|---|---|
| Source code | GitHub | Repository hosting |
| Backend application | Render | Runs the HostExp web service |
| Database | Supabase | Hosts PostgreSQL |
| Build environment | Docker | Builds the C++ application and required dependencies |

Deployment flow:

```text
GitHub Repository
  ↓
Render Service
  ↓
Docker Build
  ↓
HostExp Backend
  ↓
Supabase PostgreSQL
```

### Deployment Outline

1. Push the project repository to GitHub.
2. Create a Render Web Service connected to the repository.
3. Use the repository's Dockerfile as the build configuration.
4. Add `DATABASE_URL` in Render's environment settings.
5. Set `HOST` to `0.0.0.0`; Render supplies `PORT`.
6. Deploy and inspect build and runtime logs.
7. Test registration, login, expense operations, group workflows, mess calculations, and persistence after a service restart.

The included `render.yaml` describes a Docker-based web service and requests `DATABASE_URL` to be supplied separately.

**Deployment status:** The repository contains deployment configuration, but a successful live deployment and end-to-end production test should be confirmed separately.

## 🔐 Security & Data Handling

The project includes:
- Password storage using the application's salted, iterated SHA-256 password-hashing format.
- Parameterized database queries through `libpq`.
- RAII wrappers for database connections and transactions.
- Salted hashes for recovery answers.
- Temporary lockout after repeated incorrect recovery attempts.
- A Gemini AI consent preference, disabled by default.

### Git Ignore Rules

The repository's `.gitignore` excludes sensitive and generated files, including `.env` and local environment files, local database files, build directories and compiled binaries, Python cache files, and editor / operating-system metadata.

The `.env.example` template is intended to be committed and should contain placeholders only.

## 🛣️ Future Improvements

- More detailed expense visualizations and financial summaries.
- Improved budget alerts and spending insights.
- Additional group settlement workflows.
- Expanded automated testing for database and API operations.
- More robust shared-state handling for multi-instance deployment.
- Enhanced backup and recovery workflows.
- Further development of optional AI-assisted features.

---

<p align="center">
  <strong>HostExp — Making hostel expense management simpler, clearer, and more organized.</strong>
</p>
