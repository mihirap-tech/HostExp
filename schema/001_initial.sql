-- HostExp PostgreSQL Schema (Migration 001)
-- Preserves all 14 tables, primary keys, foreign keys, and constraints from SQLite.

CREATE TABLE IF NOT EXISTS schema_migrations (
    version    INTEGER PRIMARY KEY,
    name       TEXT NOT NULL,
    applied_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS students (
    username TEXT PRIMARY KEY,
    name     TEXT NOT NULL,
    password TEXT NOT NULL,
    roll_no  TEXT NOT NULL,
    room_no  TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS expenses (
    owner       TEXT NOT NULL REFERENCES students(username),
    id          INTEGER NOT NULL,
    amount      NUMERIC NOT NULL CHECK (amount > 0),
    category    TEXT NOT NULL,
    date        TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    PRIMARY KEY (owner, id)
);

CREATE TABLE IF NOT EXISTS budgets (
    owner        TEXT NOT NULL REFERENCES students(username),
    period       TEXT NOT NULL,
    limit_amount NUMERIC NOT NULL CHECK (limit_amount > 0),
    PRIMARY KEY (owner, period)
);

CREATE TABLE IF NOT EXISTS mess_rates (
    owner       TEXT PRIMARY KEY REFERENCES students(username),
    lunch_rate  NUMERIC NOT NULL,
    dinner_rate NUMERIC NOT NULL
);

CREATE TABLE IF NOT EXISTS attendance (
    owner  TEXT NOT NULL REFERENCES students(username),
    date   TEXT NOT NULL,
    lunch  BOOLEAN NOT NULL,
    dinner BOOLEAN NOT NULL,
    PRIMARY KEY (owner, date)
);

CREATE TABLE IF NOT EXISTS expense_groups (
    owner TEXT NOT NULL REFERENCES students(username),
    name  TEXT NOT NULL,
    PRIMARY KEY (owner, name)
);

CREATE TABLE IF NOT EXISTS group_members (
    owner       TEXT NOT NULL,
    group_name  TEXT NOT NULL,
    member_name TEXT NOT NULL,
    PRIMARY KEY (owner, group_name, member_name),
    FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name)
);

CREATE TABLE IF NOT EXISTS group_expenses (
    owner       TEXT NOT NULL REFERENCES students(username),
    id          INTEGER NOT NULL,
    group_name  TEXT NOT NULL,
    payer       TEXT NOT NULL,
    total       NUMERIC NOT NULL CHECK (total > 0),
    description TEXT NOT NULL DEFAULT '',
    date        TEXT NOT NULL,
    PRIMARY KEY (owner, id),
    FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name)
);

CREATE TABLE IF NOT EXISTS group_shares (
    owner      TEXT NOT NULL,
    expense_id INTEGER NOT NULL,
    member     TEXT NOT NULL,
    amount     NUMERIC NOT NULL,
    PRIMARY KEY (owner, expense_id, member),
    FOREIGN KEY (owner, expense_id) REFERENCES group_expenses(owner, id)
);

CREATE TABLE IF NOT EXISTS group_settlements (
    owner       TEXT NOT NULL REFERENCES students(username),
    id          INTEGER NOT NULL,
    group_name  TEXT NOT NULL,
    from_member TEXT NOT NULL,
    to_member   TEXT NOT NULL,
    amount      NUMERIC NOT NULL CHECK (amount > 0),
    date        TEXT NOT NULL,
    PRIMARY KEY (owner, id),
    FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name)
);

CREATE TABLE IF NOT EXISTS group_me (
    owner      TEXT NOT NULL,
    group_name TEXT NOT NULL,
    member     TEXT NOT NULL,
    PRIMARY KEY (owner, group_name),
    FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name)
);

CREATE TABLE IF NOT EXISTS settings (
    owner             TEXT PRIMARY KEY REFERENCES students(username),
    monthly_allowance NUMERIC NOT NULL
);

CREATE TABLE IF NOT EXISTS recovery (
    owner       TEXT PRIMARY KEY REFERENCES students(username),
    question    TEXT NOT NULL,
    salt        TEXT NOT NULL,
    answer_hash TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS ai_consent (
    owner   TEXT PRIMARY KEY REFERENCES students(username),
    allowed BOOLEAN NOT NULL
);
