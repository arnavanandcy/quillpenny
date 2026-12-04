/* SQLite connection and schema */
#include "app.h"

/* SQLite access. Every thread that serves a request owns one connection (db), opened by db_open_thread(). */
TLS sqlite3 *db;
int execsql(const char *sql) {
    char *err = NULL;
    int rc = sqlite3_exec(db, sql, NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "SQLite: %s\n", err ? err : "unknown");
        sqlite3_free(err);
    }
    return rc == SQLITE_OK;
}
static const char SCHEMA_SQL[] = "PRAGMA foreign_keys=ON;PRAGMA journal_mode=WAL;CREATE TABLE IF NOT EXISTS profile(id INTEGER PRIMARY KEY CHECK(id=1),nickname TEXT NOT NULL,currency TEXT NOT NULL DEFAULT 'INR');CREATE TABLE IF NOT EXISTS app_settings(key TEXT PRIMARY KEY,value TEXT NOT NULL);CREATE TABLE IF NOT EXISTS categories(id INTEGER PRIMARY KEY,name TEXT UNIQUE NOT NULL);CREATE TABLE IF NOT EXISTS transactions(id INTEGER PRIMARY KEY, date TEXT NOT NULL,description TEXT NOT NULL,type TEXT NOT NULL,amount_minor INTEGER NOT NULL,category TEXT NOT NULL DEFAULT 'Other',notes TEXT NOT NULL DEFAULT '',source TEXT NOT NULL DEFAULT 'manual',created_at TEXT DEFAULT CURRENT_TIMESTAMP);CREATE INDEX IF NOT EXISTS idx_tx_date ON transactions(date);CREATE INDEX IF NOT EXISTS idx_tx_category ON transactions(category);CREATE TABLE IF NOT EXISTS budgets(id INTEGER PRIMARY KEY,month TEXT NOT NULL,category TEXT NOT NULL,limit_minor INTEGER NOT NULL,UNIQUE(month,category));CREATE TABLE IF NOT EXISTS rules(id INTEGER PRIMARY KEY,keyword TEXT NOT NULL,category TEXT NOT NULL);CREATE TABLE IF NOT EXISTS reports(id INTEGER PRIMARY KEY,period TEXT,body TEXT,created_at TEXT DEFAULT CURRENT_TIMESTAMP);INSERT OR IGNORE INTO categories(name) VALUES('Food'),('Travel'),('Shopping'),('Bills'),('Entertainment'),('Education'),('Health'),('Other');";
/* Opens this thread's connection. Returns 1 on success. */
int db_open_thread(void) {
    if (db) return 1;
    if (sqlite3_open(data_path, &db) != SQLITE_OK) {
        if (db) {
            sqlite3_close(db);
            db = NULL;
        }
        return 0;
    }
    sqlite3_busy_timeout(db, 15000); /* writers queue behind each other; a slow disk must not turn a short wait into an error */
    sqlite3_exec(db, "PRAGMA foreign_keys=ON", NULL, NULL, NULL);
    return 1;
}
void db_close_thread(void) {
    if (db) {
        sqlite3_close(db);
        db = NULL;
    }
}
/* Startup: open, create the base schema (idempotent) on the calling thread's connection. */
int initdb(void) {
    if (!db_open_thread()) return 0;
    /* A database written by a newer release must never be opened (and silently altered) by an older one. */
    sqlite3_stmt *q = NULL;
    int version = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) version = sqlite3_column_int(q, 0);
    if (q) sqlite3_finalize(q);
    if (version > UNI_SCHEMA_VERSION) {
        fprintf(stderr, "This database was created by a newer version of Quillpenny (data format %d; this version understands up to %d).\nNothing was changed. Install the newer version, or restore a backup from the data/backup folder.\n", version, UNI_SCHEMA_VERSION);
        db_close_thread();
        return 0;
    }
    return execsql(SCHEMA_SQL);
}
