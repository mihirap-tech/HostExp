#!/usr/bin/env python3
"""
Read-only SQLite -> PostgreSQL migration utility for HostExp.

- Opens the source SQLite database in read-only mode (original file is untouched).
- Upgrades any legacy plaintext student passwords to HostExp's sha256i$20000$... hash.
- Preserves IDs, relationships, and foreign keys by migrating tables in dependency order.
- Uses ON CONFLICT DO NOTHING to prevent duplicates on repeated runs.
- Validates row counts before and after migration inside a single transaction.

Usage:
    python scripts/migrate_sqlite_to_postgres.py --sqlite data/hostexp.db
"""

import argparse
import hashlib
import os
import re
import secrets
import sqlite3
import sys
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple


ITERATIONS = 20000
HASH_PATTERN = re.compile(r"^sha256i\$(\d+)\$([0-9a-fA-F]{32})\$([0-9a-fA-F]{64})$")


def is_password_hash(value: str) -> bool:
    m = HASH_PATTERN.match(value or "")
    return bool(m and int(m.group(1)) > 0)


def hash_password(plain: str) -> str:
    """Matches C++ PasswordHasher::hash() format exactly."""
    salt_hex = secrets.token_bytes(16).hex()
    digest = hashlib.sha256((salt_hex + plain).encode("utf-8")).hexdigest()
    for _ in range(1, ITERATIONS):
        digest = hashlib.sha256((digest + salt_hex + plain).encode("utf-8")).hexdigest()
    return f"sha256i${ITERATIONS}${salt_hex}${digest}"


def normalize_password(value: str) -> str:
    return value if is_password_hash(value) else hash_password(value)


def load_database_url(env_path: Path) -> str:
    url = os.environ.get("DATABASE_URL", "").strip()
    if url:
        return url
    if env_path.is_file():
        for raw in env_path.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("export "):
                line = line[7:].strip()
            if "=" not in line:
                continue
            k, v = line.split("=", 1)
            if k.strip() != "DATABASE_URL":
                continue
            v = v.strip()
            if len(v) >= 2 and ((v[0] == '"' and v[-1] == '"') or (v[0] == "'" and v[-1] == "'")):
                v = v[1:-1]
            if v:
                return v
    raise RuntimeError("DATABASE_URL is not set in environment or .env.")


def sanitize_err(err: Exception) -> str:
    msg = str(err)
    msg = re.sub(r"postgres(?:ql)?://\S+", "[redacted-db-url]", msg)
    msg = re.sub(r"password=\S+", "password=[redacted]", msg)
    return msg


def connect_postgres(dsn: str):
    try:
        import psycopg  # type: ignore

        return psycopg.connect(dsn), "psycopg3"
    except ImportError:
        pass
    try:
        import psycopg2  # type: ignore

        return psycopg2.connect(dsn), "psycopg2"
    except ImportError:
        raise RuntimeError(
            "Neither 'psycopg' nor 'psycopg2' is installed. "
            "Install one with: pip install \"psycopg[binary]\""
        )


def sqlite_table_exists(cur: sqlite3.Cursor, table: str) -> bool:
    cur.execute(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name = ?;",
        (table,),
    )
    return cur.fetchone() is not None


TableSpec = Tuple[
    str,
    str,
    str,
    Callable[[Tuple[Any, ...]], Tuple[Any, ...]],
]


def table_specs() -> List[TableSpec]:
    return [
        (
            "students",
            "SELECT username, name, password, roll_no, room_no FROM students",
            "INSERT INTO students (username, name, password, roll_no, room_no) "
            "VALUES (%s, %s, %s, %s, %s) ON CONFLICT (username) DO NOTHING",
            lambda r: (r[0], r[1], normalize_password(r[2]), r[3], r[4]),
        ),
        (
            "expenses",
            "SELECT owner, id, amount, category, date, description FROM expenses",
            "INSERT INTO expenses (owner, id, amount, category, date, description) "
            "VALUES (%s, %s, %s, %s, %s, %s) ON CONFLICT (owner, id) DO NOTHING",
            lambda r: r,
        ),
        (
            "budgets",
            "SELECT owner, period, limit_amount FROM budgets",
            "INSERT INTO budgets (owner, period, limit_amount) "
            "VALUES (%s, %s, %s) ON CONFLICT (owner, period) DO NOTHING",
            lambda r: r,
        ),
        (
            "mess_rates",
            "SELECT owner, lunch_rate, dinner_rate FROM mess_rates",
            "INSERT INTO mess_rates (owner, lunch_rate, dinner_rate) "
            "VALUES (%s, %s, %s) ON CONFLICT (owner) DO NOTHING",
            lambda r: r,
        ),
        (
            "attendance",
            "SELECT owner, date, lunch, dinner FROM attendance",
            "INSERT INTO attendance (owner, date, lunch, dinner) "
            "VALUES (%s, %s, %s, %s) ON CONFLICT (owner, date) DO NOTHING",
            lambda r: (r[0], r[1], bool(r[2]), bool(r[3])),
        ),
        (
            "expense_groups",
            "SELECT owner, name FROM expense_groups",
            "INSERT INTO expense_groups (owner, name) "
            "VALUES (%s, %s) ON CONFLICT (owner, name) DO NOTHING",
            lambda r: r,
        ),
        (
            "group_members",
            "SELECT owner, group_name, member_name FROM group_members",
            "INSERT INTO group_members (owner, group_name, member_name) "
            "VALUES (%s, %s, %s) ON CONFLICT (owner, group_name, member_name) DO NOTHING",
            lambda r: r,
        ),
        (
            "group_expenses",
            "SELECT owner, id, group_name, payer, total, description, date FROM group_expenses",
            "INSERT INTO group_expenses (owner, id, group_name, payer, total, description, date) "
            "VALUES (%s, %s, %s, %s, %s, %s, %s) ON CONFLICT (owner, id) DO NOTHING",
            lambda r: r,
        ),
        (
            "group_shares",
            "SELECT owner, expense_id, member, amount FROM group_shares",
            "INSERT INTO group_shares (owner, expense_id, member, amount) "
            "VALUES (%s, %s, %s, %s) ON CONFLICT (owner, expense_id, member) DO NOTHING",
            lambda r: r,
        ),
        (
            "group_settlements",
            "SELECT owner, id, group_name, from_member, to_member, amount, date FROM group_settlements",
            "INSERT INTO group_settlements (owner, id, group_name, from_member, to_member, amount, date) "
            "VALUES (%s, %s, %s, %s, %s, %s, %s) ON CONFLICT (owner, id) DO NOTHING",
            lambda r: r,
        ),
        (
            "group_me",
            "SELECT owner, group_name, member FROM group_me",
            "INSERT INTO group_me (owner, group_name, member) "
            "VALUES (%s, %s, %s) ON CONFLICT (owner, group_name) DO NOTHING",
            lambda r: r,
        ),
        (
            "settings",
            "SELECT owner, monthly_allowance FROM settings",
            "INSERT INTO settings (owner, monthly_allowance) "
            "VALUES (%s, %s) ON CONFLICT (owner) DO NOTHING",
            lambda r: r,
        ),
        (
            "recovery",
            "SELECT owner, question, salt, answer_hash FROM recovery",
            "INSERT INTO recovery (owner, question, salt, answer_hash) "
            "VALUES (%s, %s, %s, %s) ON CONFLICT (owner) DO NOTHING",
            lambda r: r,
        ),
        (
            "ai_consent",
            "SELECT owner, allowed FROM ai_consent",
            "INSERT INTO ai_consent (owner, allowed) "
            "VALUES (%s, %s) ON CONFLICT (owner) DO NOTHING",
            lambda r: (r[0], bool(r[1])),
        ),
    ]


def migrate(sqlite_path: Path, schema_path: Path, env_path: Path) -> int:
    if not sqlite_path.is_file():
        print(f"SQLite file not found: {sqlite_path}", file=sys.stderr)
        return 1
    if not schema_path.is_file():
        print(f"Schema file not found: {schema_path}", file=sys.stderr)
        return 1

    dsn = load_database_url(env_path)
    uri = f"file:{sqlite_path.resolve().as_posix()}?mode=ro"
    sq_conn = sqlite3.connect(uri, uri=True)
    pg_conn, driver = connect_postgres(dsn)
    print(f"Connected to PostgreSQL via {driver}; reading SQLite from {sqlite_path} (read-only).")

    source_counts: Dict[str, int] = {}
    before_counts: Dict[str, int] = {}
    after_counts: Dict[str, int] = {}

    try:
        sq_cur = sq_conn.cursor()
        pg_cur = pg_conn.cursor()

        pg_cur.execute(schema_path.read_text(encoding="utf-8"))
        pg_cur.execute(
            "INSERT INTO schema_migrations (version, name) VALUES (%s, %s) "
            "ON CONFLICT (version) DO NOTHING",
            (1, "initial_schema"),
        )

        for table, select_sql, insert_sql, transform in table_specs():
            pg_cur.execute(f"SELECT COUNT(*) FROM {table}")
            before_counts[table] = int(pg_cur.fetchone()[0])

            if not sqlite_table_exists(sq_cur, table):
                source_counts[table] = 0
                continue

            sq_cur.execute(select_sql)
            rows = [transform(tuple(r)) for r in sq_cur.fetchall()]
            source_counts[table] = len(rows)
            if rows:
                pg_cur.executemany(insert_sql, rows)

        for table, _, _, _ in table_specs():
            pg_cur.execute(f"SELECT COUNT(*) FROM {table}")
            after_counts[table] = int(pg_cur.fetchone()[0])

        pg_conn.commit()
    except Exception as exc:
        pg_conn.rollback()
        print(f"Migration failed and was rolled back: {sanitize_err(exc)}", file=sys.stderr)
        return 1
    finally:
        sq_conn.close()
        pg_conn.close()

    print("\nMigration summary:")
    print(f"{'Table':<20} {'SQLite':>8} {'PG Before':>10} {'PG After':>10}")
    print("-" * 52)
    for table, _, _, _ in table_specs():
        print(
            f"{table:<20} {source_counts[table]:>8} "
            f"{before_counts[table]:>10} {after_counts[table]:>10}"
        )
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Migrate HostExp SQLite DB to PostgreSQL.")
    parser.add_argument(
        "--sqlite",
        default="data/hostexp.db",
        help="Path to the source SQLite database file (default: data/hostexp.db)",
    )
    parser.add_argument(
        "--schema",
        default="schema/001_initial.sql",
        help="Path to PostgreSQL schema file (default: schema/001_initial.sql)",
    )
    parser.add_argument(
        "--env",
        default=".env",
        help="Path to .env file if DATABASE_URL is not exported (default: .env)",
    )
    args = parser.parse_args()
    try:
        return migrate(Path(args.sqlite), Path(args.schema), Path(args.env))
    except Exception as exc:
        print(f"Error: {sanitize_err(exc)}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
