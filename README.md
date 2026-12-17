# HostExp - Hostel Expense Manager

C++17 backend + HTML/CSS/JS browser UI backed by **PostgreSQL** (`libpq`), ready for local development and cloud deployment on **Render** with **Supabase PostgreSQL**.

## Features

- Accounts with salted iterated SHA-256 passwords (`sha256i$20000$...`) and a "Forgot password?" security question
- Expenses (5 fixed categories), quick add by typing or voice, CSV export
- Budgets (daily / weekly / monthly) with warnings, monthly allowance
- Mess attendance, meal rates and monthly bill
- Groups: equal or custom splits, shared expenses saved with who paid, balances ("Ben owes you Rs 250"), "Mark as paid", history
- Analytics with charts (category donut, monthly and 7-day bars)
- Budget buddy: built-in chatbot that answers questions from your own records

## Architecture

```
Browser (web/)
   |  HTTP + JSON
   v
C++17 HTTP API Server (src/server/ApiServer.cpp)
   |
   v
Managers (Expense, Budget, MessBill, Group, Ledger, Recovery, Settings, Analytics, Chatbot)
   |
   v
DatabaseManager (thread-safe libpq connection pool + RAII wrappers)
   |
   v
PostgreSQL (Supabase or local PostgreSQL)
```

---

## 1. Required Software

### Local Windows Development
- **C++17 compiler**: MSYS2 MinGW-w64 (`g++` >= 9) or Visual Studio 2019/2022 (MSVC)
- **CMake** >= 3.16
- **PostgreSQL client library (`libpq`)**:
  - **Option A (MSYS2 UCRT64)**:
    ```bash
    pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-postgresql
    ```
  - **Option B (Official PostgreSQL installer + CMake)**: Install PostgreSQL from postgresql.org (includes `include/libpq-fe.h` and `lib/libpq.lib`) or install `libpq` via `vcpkg install libpq`.
- **Docker** (optional, for testing the exact Render container locally)

### Linux / Render Deployment
- `build-essential` (`g++` >= 9), `cmake`, `libpq-dev` (build time)
- `libpq5`, `ca-certificates` (runtime)
- On Debian/Ubuntu:
  ```bash
  sudo apt-get update && sudo apt-get install -y build-essential cmake libpq-dev
  ```

---

## 2. Supabase PostgreSQL Setup

1. Create a project in [Supabase](https://supabase.com/).
2. Open **Project Settings -> Database** (or click **Connect** at the top of the dashboard).
3. Choose the **Session Pooler** connection string (URI tab).
   - **Important (IPv4 compatibility for Render)**: Render's web service outbound network uses IPv4, whereas Supabase's *Direct Connection* (`db.<ref>.supabase.co:5432`) uses IPv6 by default. Using Supabase's **Session Pooler** (`aws-0-<region>.pooler.supabase.com:5432`) provides IPv4 connectivity and full PostgreSQL feature compatibility.
4. Append `?sslmode=require` if not already present:
   ```
   postgresql://postgres.<project-ref>:<YOUR-DB-PASSWORD>@aws-0-<region>.pooler.supabase.com:5432/postgres?sslmode=require
   ```
5. Schema tables are created automatically on first startup by `DatabaseManager` (tracked in `schema_migrations`). You can also inspect or run [schema/001_initial.sql](schema/001_initial.sql) manually in the Supabase SQL Editor.

---

## 3. Local Configuration & Build

### Configure `DATABASE_URL` locally
1. Copy `.env.example` to `.env`:
   ```powershell
   Copy-Item .env.example .env
   ```
2. Edit `.env` and set your `DATABASE_URL` (never commit `.env` to GitHub).
   Alternatively, export `DATABASE_URL` in your shell:
   ```powershell
   $env:DATABASE_URL="postgresql://USER:PASSWORD@HOST:5432/postgres?sslmode=require"
   ```

### Build with CMake (Linux / macOS / Windows)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```
On Windows with an official PostgreSQL installation, pass `-DPostgreSQL_ROOT="C:\Program Files\PostgreSQL\17"` if CMake does not auto-detect `libpq`.

### Build with `build.bat` (Windows MinGW/g++)
```powershell
.\build.bat
```

### Run locally
From the project root (next to `web/`):
```bash
# Linux / macOS
./build/hostexp

# Windows
.\build\hostexp.exe
# or .\run.bat
```
Open `http://localhost:8080` in your browser. To use another port: `hostexp 8081` (or set `PORT=8081`).

### Forgot-password CLI (admin reset)
```bash
./hostexp --reset-password <username> <new password>
```

---

## 4. Migrating Existing SQLite Data (Optional)

If you have an existing `data/hostexp.db` SQLite file from an earlier version of HostExp:

1. Keep `data/hostexp.db` untouched as a backup.
2. Install Python PostgreSQL driver:
   ```bash
   pip install "psycopg[binary]"
   ```
3. Run the migration script (reads SQLite in read-only mode, upgrades any legacy plaintext passwords, preserves IDs/foreign keys, and prints row counts):
   ```bash
   python scripts/migrate_sqlite_to_postgres.py --sqlite data/hostexp.db
   ```

---

## 5. Deploying to Render

HostExp uses the included `Dockerfile` (and optional `render.yaml` Blueprint) because Render deploys C++ services via Docker.

1. Push your repository to GitHub (verify `.env`, `build/`, `data/`, and `*.exe` are excluded by `.gitignore`).
2. In the [Render Dashboard](https://dashboard.render.com/), click **New + -> Web Service** and connect your repository.
3. Select **Docker** as the Runtime (or deploy via `render.yaml` Blueprint).
4. If configuring manually without Docker (e.g. a custom Linux VM):
   - **Build command**: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel`
   - **Start command**: `./build/hostexp`
   With the included `Dockerfile`, Render builds and runs `./hostexp` automatically (`CMD ["./hostexp"]`).
5. Set **Environment Variables** in Render:
   - `DATABASE_URL` = your Supabase **Session Pooler** URI (`...?sslmode=require`)
   - `HOST` = `0.0.0.0` (Render sets `PORT` automatically; `hostexp` reads `PORT` and defaults to `8080`)
6. Deploy and verify:
   - Check Render **Logs** for: `<N> student(s) loaded from PostgreSQL` and `Listening on http://0.0.0.0:<PORT>`.
   - Open your Render URL (`https://<your-app>.onrender.com`), register a test account, add an expense, restart the Render service, and confirm the data persists across restarts.

---

## 6. Troubleshooting

- **`DATABASE_URL is not set`**: Ensure `DATABASE_URL` is configured in Render Environment Variables, exported in your shell, or placed in `.env` in the working directory.
- **`Network is unreachable` / IPv6 error connecting to Supabase**: Switch from Supabase's Direct connection (`db.<ref>.supabase.co`) to the **Session Pooler** connection string (`aws-0-<region>.pooler.supabase.com:5432`) for IPv4 support.
- **`SSL error` or `pg_hba.conf` rejection**: Ensure `?sslmode=require` is included in `DATABASE_URL` and `ca-certificates` is installed in the runtime environment.
- **`password authentication failed`**: Verify the database password in `DATABASE_URL` (URL-encode special characters like `@`, `#`, `%`, `/` in the password) and check the Supabase username format (`postgres.<project-ref>` for pooler connections).
- **`Warning: web folder 'web' not found`**: Start `hostexp` from the repository root directory where `web/index.html` is located.

---

## Project Layout

- `src/server/ApiServer.cpp`: HTTP API routes and static file serving
- `src/managers/DatabaseManager.cpp`: PostgreSQL (`libpq`) connection pool, RAII wrappers, parameterized queries, transactions, and auto-migration
- `schema/001_initial.sql`: Reference PostgreSQL DDL for all 14 tables + `schema_migrations`
- `scripts/migrate_sqlite_to_postgres.py`: Optional read-only SQLite-to-PostgreSQL data migration utility
- `web/index.html`: Single-page browser UI
- `extras/console_main.cpp`: Optional text-menu CLI (build with `build_console.bat`)
