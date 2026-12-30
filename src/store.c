/* Import storage, review API and schema migration */
#include "app.h"

/* Quillpenny V7.9 - provider-neutral import storage and review API.

   One commit path (uni_commit) serves every adapter (Google Pay, FamX, generic,
   AI-assisted). It is atomic (single SQLite transaction), idempotent (external ids
   are UNIQUE) and records provenance for every staged or imported row.

   The legacy /api/gpay routes map onto the same functions, so existing batches
   created by V7.5-V7.8 keep working after the one-time schema migration. */

/* ---------------------------------------------------------------- migration */
static int uni_col_exists(sqlite3 *c, const char *table, const char *col) {
    char sql[160];
    sqlite3_stmt *q = NULL;
    int found = 0;
    snprintf(sql, sizeof sql, "PRAGMA table_info(%s)", table);
    if (sqlite3_prepare_v2(c, sql, -1, &q, 0) != SQLITE_OK) return 0;
    while (sqlite3_step(q) == SQLITE_ROW)
        if (!strcmp((const char *)sqlite3_column_text(q, 1), col)) found = 1;
    sqlite3_finalize(q);
    return found;
}
static int uni_add_col(sqlite3 *c, const char *table, const char *col, const char *decl) {
    if (uni_col_exists(c, table, col)) return 1;
    char sql[300];
    char *err = NULL;
    snprintf(sql, sizeof sql, "ALTER TABLE %s ADD COLUMN %s %s", table, col, decl);
    int rc = sqlite3_exec(c, sql, NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Migration: %s\n", err ? err : "failed");
        sqlite3_free(err);
    }
    return rc == SQLITE_OK;
}
int uni_scalar(sqlite3 *c, const char *sql) {
    sqlite3_stmt *q = NULL;
    int v = 0;
    if (sqlite3_prepare_v2(c, sql, -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) v = sqlite3_column_int(q, 0);
    if (q) sqlite3_finalize(q);
    return v;
}
/* Back up an existing database before its first migration. Failure is reported, not fatal. */
static void uni_backup_before_migration(sqlite3 *c) {
    if (!uni_scalar(c, "SELECT COUNT(*) FROM transactions")) return;
    char dir[1300], path[1500];
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    char stamp[40];
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", tmv);
    char base[1200];
    snprintf(base, sizeof base, "%s", data_path);
    char *slash = strrchr(base, '/');
    char *bslash = strrchr(base, '\\');
    if (bslash > slash) slash = bslash;
    if (slash) {
        *slash = 0;
        snprintf(dir, sizeof dir, "%s/backup", base);
    } else snprintf(dir, sizeof dir, "backup");
#ifdef _WIN32
    CreateDirectoryA(dir, NULL);
#else
    {
        char cmd[1500];
        snprintf(cmd, sizeof cmd, "mkdir -p \"%s\"", dir);
        if (system(cmd)) return;
    }
#endif
    snprintf(path, sizeof path, "%s/ledger-before-v79-%s.db", dir, stamp);
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "VACUUM INTO ?", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, path, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) == SQLITE_DONE) fprintf(stderr, "Database backed up to %s before migration.\n", path);
        else fprintf(stderr, "WARNING: could not back up database before migration (%s).\n", sqlite3_errmsg(c));
    } else fprintf(stderr, "WARNING: this SQLite build cannot VACUUM INTO; copy data/ledger.db manually before upgrading.\n");
    if (q) sqlite3_finalize(q);
}
/* Idempotent. Creates the V7.5/V7.6 tables if absent, then adds universal-import columns. */
int uni_migrate(void) {
    if (!gp_v76_init()) return 0;
    int version = uni_scalar(db, "PRAGMA user_version");
    if (version < UNI_SCHEMA_VERSION) uni_backup_before_migration(db);
    int ok = 1;
    ok &= uni_add_col(db, "import_batches", "provider", "TEXT");
    ok &= uni_add_col(db, "import_batches", "doc_hash", "TEXT");
    ok &= uni_add_col(db, "import_batches", "filename", "TEXT");
    ok &= uni_add_col(db, "import_batches", "job_id", "INTEGER");
    ok &= uni_add_col(db, "import_batches", "detected", "INTEGER NOT NULL DEFAULT 0");
    ok &= uni_add_col(db, "import_batches", "invalid", "INTEGER NOT NULL DEFAULT 0");
    ok &= uni_add_col(db, "import_batches", "recon_status", "TEXT");
    ok &= uni_add_col(db, "import_batches", "recon_notes", "TEXT");
    ok &= uni_add_col(db, "import_exceptions", "direction", "TEXT");
    ok &= uni_add_col(db, "import_exceptions", "confidence", "TEXT");
    ok &= uni_add_col(db, "import_exceptions", "ref", "TEXT");
    ok &= uni_add_col(db, "import_exceptions", "balance_minor", "INTEGER");
    ok &= uni_add_col(db, "import_exceptions", "span_hash", "TEXT");
    ok &= uni_add_col(db, "import_exceptions", "ai_category", "INTEGER NOT NULL DEFAULT 0");
    ok &= uni_add_col(db, "import_links", "source_page", "INTEGER");
    ok &= uni_add_col(db, "import_links", "confidence", "TEXT");
    ok &= uni_add_col(db, "import_links", "span_hash", "TEXT");
    ok &= uni_add_col(db, "import_links", "ref", "TEXT");
    ok &= execsql("CREATE TABLE IF NOT EXISTS import_jobs(id INTEGER PRIMARY KEY,state TEXT NOT NULL,phase TEXT NOT NULL DEFAULT '',message TEXT NOT NULL DEFAULT '',"
                  "filename TEXT NOT NULL DEFAULT '',file_type TEXT NOT NULL DEFAULT '',doc_hash TEXT NOT NULL DEFAULT '',provider TEXT NOT NULL DEFAULT '',"
                  "use_ai INTEGER NOT NULL DEFAULT 1,pages_done INTEGER NOT NULL DEFAULT 0,pages_total INTEGER NOT NULL DEFAULT 0,candidates INTEGER NOT NULL DEFAULT 0,"
                  "ai_done INTEGER NOT NULL DEFAULT 0,ai_total INTEGER NOT NULL DEFAULT 0,error_code TEXT NOT NULL DEFAULT '',warnings TEXT NOT NULL DEFAULT '',"
                  "batch_id INTEGER,result TEXT NOT NULL DEFAULT '',cancel_requested INTEGER NOT NULL DEFAULT 0,attempts INTEGER NOT NULL DEFAULT 0,"
                  "stage_path TEXT NOT NULL DEFAULT '',created_at TEXT DEFAULT CURRENT_TIMESTAMP,started_at INTEGER NOT NULL DEFAULT 0,updated_at INTEGER NOT NULL DEFAULT 0);"
                  "CREATE INDEX IF NOT EXISTS idx_exc_state ON import_exceptions(state,batch_id);");
    ok &= uni_add_col(db, "import_jobs", "date_order", "TEXT NOT NULL DEFAULT 'auto'");
    ok &= accounts_init(db);
    ok &= uni_add_col(db, "import_jobs", "account_id", "INTEGER");
    ok &= uni_add_col(db, "import_batches", "account_id", "INTEGER");
    ok &= uni_add_col(db, "transactions", "account_id", "INTEGER");
    if (ok && version < UNI_SCHEMA_VERSION) {
        char sql[64];
        snprintf(sql, sizeof sql, "PRAGMA user_version=%d", UNI_SCHEMA_VERSION);
        execsql(sql);
    }
    return ok;
}

/* ------------------------------------------------------------------- commit */
static const char *uni_direction_or_null(const URow *r) { return r->direction[0] ? r->direction : NULL; }

int uni_commit(sqlite3 *c, const URow *rows, int n, const char *provider, const char *doc_hash, const char *filename,
               long long job_id, const UReport *rep, UCommit *res) {
    memset(res, 0, sizeof *res);
    res->detected = n;
    if (sqlite3_exec(c, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) return 0;
    sqlite3_stmt *batch = NULL, *lookup = NULL, *ins = NULL, *link = NULL, *dir = NULL, *pend = NULL, *upd = NULL;
    int fail = 0;
    long long batch_id = 0;
    if (sqlite3_prepare_v2(c, "INSERT INTO import_batches(source,provider,doc_hash,filename,job_id,recon_status,recon_notes) VALUES(?,?,?,?,?,?,?)", -1, &batch, 0) != SQLITE_OK) fail = 1;
    else {
        sqlite3_bind_text(batch, 1, provider, -1, SQLITE_STATIC);
        sqlite3_bind_text(batch, 2, provider, -1, SQLITE_STATIC);
        sqlite3_bind_text(batch, 3, doc_hash, -1, SQLITE_STATIC);
        sqlite3_bind_text(batch, 4, filename, -1, SQLITE_STATIC);
        sqlite3_bind_int64(batch, 5, job_id);
        sqlite3_bind_text(batch, 6, rep ? rep->status : "", -1, SQLITE_STATIC);
        sqlite3_bind_text(batch, 7, rep ? rep->notes : "", -1, SQLITE_STATIC);
        if (sqlite3_step(batch) != SQLITE_DONE) fail = 1;
        else batch_id = sqlite3_last_insert_rowid(c);
    }
    if (batch) sqlite3_finalize(batch);
    if (!fail && (sqlite3_prepare_v2(c, "SELECT 1 FROM import_links WHERE external_id=? UNION SELECT 1 FROM import_exceptions WHERE external_id=? LIMIT 1", -1, &lookup, 0) != SQLITE_OK ||
                  sqlite3_prepare_v2(c, "INSERT INTO transactions(date,description,type,amount_minor,category,notes,source) VALUES(?,?,?,?,?,'Imported statement','pdf')", -1, &ins, 0) != SQLITE_OK ||
                  sqlite3_prepare_v2(c, "INSERT INTO import_links(transaction_id,batch_id,provider,external_id,original_date,original_amount,original_description,original_type,original_category,source_page,confidence,span_hash,ref) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)", -1, &link, 0) != SQLITE_OK ||
                  sqlite3_prepare_v2(c, "INSERT OR REPLACE INTO import_direction(transaction_id,direction,origin) VALUES(?,?,?)", -1, &dir, 0) != SQLITE_OK ||
                  sqlite3_prepare_v2(c, "INSERT INTO import_exceptions(batch_id,external_id,date,description,amount_minor,kind,category,source_page,reason,direction,confidence,ref,balance_minor,span_hash,ai_category) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)", -1, &pend, 0) != SQLITE_OK ||
                  sqlite3_prepare_v2(c, "UPDATE import_batches SET imported=?,pending=?,duplicates=?,detected=?,invalid=? WHERE id=?", -1, &upd, 0) != SQLITE_OK)) fail = 1;
    for (int i = 0; !fail && i < n; i++) {
        const URow *r = &rows[i];
        if (!r->valid) {
            res->invalid++;
            continue;
        }
        sqlite3_reset(lookup);
        sqlite3_clear_bindings(lookup);
        sqlite3_bind_text(lookup, 1, r->external, -1, SQLITE_STATIC);
        sqlite3_bind_text(lookup, 2, r->external, -1, SQLITE_STATIC);
        int e = sqlite3_step(lookup);
        if (e == SQLITE_ROW) {
            res->duplicates++;
            continue;
        }
        if (e != SQLITE_DONE) {
            fail = 1;
            break;
        }
        if (r->auto_ok) {
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            sqlite3_bind_text(ins, 1, r->date, -1, SQLITE_STATIC);
            sqlite3_bind_text(ins, 2, r->desc, -1, SQLITE_STATIC);
            sqlite3_bind_text(ins, 3, r->kind, -1, SQLITE_STATIC);
            sqlite3_bind_int64(ins, 4, r->paise);
            sqlite3_bind_text(ins, 5, r->category, -1, SQLITE_STATIC);
            if (sqlite3_step(ins) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            long long txid = sqlite3_last_insert_rowid(c);
            sqlite3_reset(link);
            sqlite3_clear_bindings(link);
            sqlite3_bind_int64(link, 1, txid);
            sqlite3_bind_int64(link, 2, batch_id);
            sqlite3_bind_text(link, 3, provider, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 4, r->external, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 5, r->date, -1, SQLITE_STATIC);
            sqlite3_bind_int64(link, 6, r->paise);
            sqlite3_bind_text(link, 7, r->desc, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 8, r->kind, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 9, r->category, -1, SQLITE_STATIC);
            sqlite3_bind_int(link, 10, r->page);
            sqlite3_bind_text(link, 11, r->confidence, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 12, r->span, -1, SQLITE_STATIC);
            sqlite3_bind_text(link, 13, r->ref, -1, SQLITE_STATIC);
            if (sqlite3_step(link) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            if (r->direction[0]) {
                sqlite3_reset(dir);
                sqlite3_clear_bindings(dir);
                sqlite3_bind_int64(dir, 1, txid);
                sqlite3_bind_text(dir, 2, r->direction, -1, SQLITE_STATIC);
                sqlite3_bind_text(dir, 3, provider, -1, SQLITE_STATIC);
                if (sqlite3_step(dir) != SQLITE_DONE) {
                    fail = 1;
                    break;
                }
            }
            res->imported++;
        } else {
            sqlite3_reset(pend);
            sqlite3_clear_bindings(pend);
            sqlite3_bind_int64(pend, 1, batch_id);
            sqlite3_bind_text(pend, 2, r->external, -1, SQLITE_STATIC);
            sqlite3_bind_text(pend, 3, r->date, -1, SQLITE_STATIC);
            sqlite3_bind_text(pend, 4, r->desc, -1, SQLITE_STATIC);
            sqlite3_bind_int64(pend, 5, r->paise);
            sqlite3_bind_text(pend, 6, r->kind, -1, SQLITE_STATIC);
            sqlite3_bind_text(pend, 7, r->category, -1, SQLITE_STATIC);
            sqlite3_bind_int(pend, 8, r->page);
            sqlite3_bind_text(pend, 9, r->reason, -1, SQLITE_STATIC);
            const char *d = uni_direction_or_null(r);
            if (d) sqlite3_bind_text(pend, 10, d, -1, SQLITE_STATIC);
            else sqlite3_bind_null(pend, 10);
            sqlite3_bind_text(pend, 11, r->confidence, -1, SQLITE_STATIC);
            sqlite3_bind_text(pend, 12, r->ref, -1, SQLITE_STATIC);
            if (r->balance_valid) sqlite3_bind_int64(pend, 13, r->balance);
            else sqlite3_bind_null(pend, 13);
            sqlite3_bind_text(pend, 14, r->span, -1, SQLITE_STATIC);
            sqlite3_bind_int(pend, 15, r->ai_cat);
            if (sqlite3_step(pend) != SQLITE_DONE) {
                fail = 1;
                break;
            }
            res->held++;
        }
    }
    if (!fail) {
        sqlite3_bind_int(upd, 1, res->imported);
        sqlite3_bind_int(upd, 2, res->held);
        sqlite3_bind_int(upd, 3, res->duplicates);
        sqlite3_bind_int(upd, 4, res->detected);
        sqlite3_bind_int(upd, 5, res->invalid);
        sqlite3_bind_int64(upd, 6, batch_id);
        if (sqlite3_step(upd) != SQLITE_DONE) fail = 1;
    }
    if (lookup) sqlite3_finalize(lookup);
    if (ins) sqlite3_finalize(ins);
    if (link) sqlite3_finalize(link);
    if (dir) sqlite3_finalize(dir);
    if (pend) sqlite3_finalize(pend);
    if (upd) sqlite3_finalize(upd);
    if (fail || sqlite3_exec(c, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(c, "ROLLBACK", NULL, NULL, NULL);
        return 0;
    }
    res->batch_id = batch_id;
    return 1;
}

/* ------------------------------------------------------------- review APIs */
#define UNI_DIR_EXPR "COALESCE(direction,CASE WHEN description LIKE 'Received from %' OR description LIKE 'From %' THEN 'incoming' ELSE 'outgoing' END)"

static void uni_row_json(sqlite3_stmt *q, int first) {
    char desc[2048], reason[400], ref[200], line[3400];
    esc((const char *)sqlite3_column_text(q, 3), desc, sizeof desc);
    esc((const char *)sqlite3_column_text(q, 8), reason, sizeof reason);
    esc((const char *)sqlite3_column_text(q, 11), ref, sizeof ref);
    const char *prov = (const char *)sqlite3_column_text(q, 13);
    snprintf(line, sizeof line, "%s{\"id\":%d,\"batch_id\":%d,\"date\":\"%s\",\"description\":\"%s\",\"amount_minor\":%lld,\"kind\":\"%s\",\"category\":\"%s\",\"page\":%d,\"reason\":\"%s\",\"direction\":\"%s\",\"confidence\":\"%s\",\"ref\":\"%s\",\"ai\":%d,\"provider\":\"%s\"}",
             first ? "" : ",", sqlite3_column_int(q, 0), sqlite3_column_int(q, 1), sqlite3_column_text(q, 2), desc, sqlite3_column_int64(q, 4),
             sqlite3_column_text(q, 5), sqlite3_column_text(q, 6), sqlite3_column_int(q, 7), reason, sqlite3_column_text(q, 9),
             sqlite3_column_text(q, 10) ? (const char *)sqlite3_column_text(q, 10) : "", ref, sqlite3_column_int(q, 12), prov ? prov : "");
    add(line);
}
#define UNI_SELECT_COLS "SELECT e.id,e.batch_id,e.date,e.description,e.amount_minor,e.kind,e.category,e.source_page,e.reason,COALESCE(e.direction,CASE WHEN e.description LIKE 'Received from %' OR e.description LIKE 'From %' THEN 'incoming' ELSE 'outgoing' END),e.confidence,COALESCE(e.ref,''),e.ai_category,COALESCE(b.provider,b.source)"

void uni_page_api(const char *body) {
    char v[48], term[128], direction[24], conf[12];
    field(body, "batch_id", v, sizeof v);
    long long batch = atoll(v);
    field(body, "offset", v, sizeof v);
    int offset = atoi(v);
    field(body, "limit", v, sizeof v);
    int limit = atoi(v);
    if (offset < 0) offset = 0;
    if (limit < 1 || limit > 100) limit = 25;
    field(body, "search", term, sizeof term);
    field(body, "direction", direction, sizeof direction);
    field(body, "confidence", conf, sizeof conf);
    if (strcmp(direction, "incoming") && strcmp(direction, "outgoing")) direction[0] = 0;
    if (strcmp(conf, "high") && strcmp(conf, "medium") && strcmp(conf, "low")) conf[0] = 0;
    char pattern[260];
    snprintf(pattern, sizeof pattern, "%%%s%%", term);
    const char *where = " FROM import_exceptions e JOIN import_batches b ON b.id=e.batch_id WHERE e.state='pending' AND (?=0 OR e.batch_id=?) AND (e.description LIKE ? OR e.date LIKE ? OR COALESCE(e.ref,'') LIKE ?) AND (?='' OR COALESCE(e.direction,CASE WHEN e.description LIKE 'Received from %' OR e.description LIKE 'From %' THEN 'incoming' ELSE 'outgoing' END)=?) AND (?='' OR e.confidence=?)";
    char sql[2600];
    sqlite3_stmt *q = NULL;
    snprintf(sql, sizeof sql, "SELECT COUNT(*)%s", where);
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) != SQLITE_OK) {
        error("Cannot query pending count.");
        return;
    }
    sqlite3_bind_int64(q, 1, batch);
    sqlite3_bind_int64(q, 2, batch);
    sqlite3_bind_text(q, 3, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 4, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 5, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 6, direction, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 7, direction, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 8, conf, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 9, conf, -1, SQLITE_TRANSIENT);
    int total = 0;
    if (sqlite3_step(q) == SQLITE_ROW) total = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    snprintf(sql, sizeof sql, "%s%s ORDER BY e.id LIMIT ? OFFSET ?", UNI_SELECT_COLS, where);
    if (sqlite3_prepare_v2(db, sql, -1, &q, 0) != SQLITE_OK) {
        error("Cannot query pending page.");
        return;
    }
    sqlite3_bind_int64(q, 1, batch);
    sqlite3_bind_int64(q, 2, batch);
    sqlite3_bind_text(q, 3, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 4, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 5, pattern, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 6, direction, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 7, direction, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 8, conf, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 9, conf, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(q, 10, limit);
    sqlite3_bind_int64(q, 11, offset);
    char hdr[200];
    snprintf(hdr, sizeof hdr, "{\"total\":%d,\"limit\":%d,\"offset\":%d,\"items\":[", total, limit, offset);
    add(hdr);
    int i = 0;
    while (sqlite3_step(q) == SQLITE_ROW) uni_row_json(q, !i++);
    sqlite3_finalize(q);
    add("]}");
}
void uni_exceptions_api(void) {
    sqlite3_stmt *q = NULL;
    int i = 0;
    add("{\"exceptions\":[");
    if (sqlite3_prepare_v2(db, UNI_SELECT_COLS " FROM import_exceptions e JOIN import_batches b ON b.id=e.batch_id WHERE e.state='pending' ORDER BY e.id LIMIT 600", -1, &q, 0) == SQLITE_OK) {
        while (sqlite3_step(q) == SQLITE_ROW) uni_row_json(q, !i++);
    }
    if (q) sqlite3_finalize(q);
    add("]}");
}

static int uni_valid_kind(const char *k) { return !strcmp(k, "expense") || !strcmp(k, "income") || !strcmp(k, "transfer") || !strcmp(k, "refund"); }

/* Approve one exception inside an open transaction. */
static int uni_approve_one(sqlite3_stmt *ins, sqlite3_stmt *link, sqlite3_stmt *mark, sqlite3_stmt *dir, long long id, long long batch,
                           const char *external, const char *date, const char *desc, long long amount, const char *kind, const char *category,
                           const char *direction, int page, const char *conf, const char *ref, const char *note) {
    sqlite3_reset(ins);
    sqlite3_clear_bindings(ins);
    sqlite3_bind_text(ins, 1, date, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 2, desc, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 3, kind, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(ins, 4, amount);
    sqlite3_bind_text(ins, 5, category, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(ins, 6, note, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(ins) != SQLITE_DONE) return 0;
    long long txid = sqlite3_last_insert_rowid(db);
    sqlite3_reset(link);
    sqlite3_clear_bindings(link);
    sqlite3_bind_int64(link, 1, txid);
    sqlite3_bind_int64(link, 2, batch);
    sqlite3_bind_int64(link, 3, batch);
    sqlite3_bind_text(link, 4, external, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(link, 5, date, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(link, 6, amount);
    sqlite3_bind_text(link, 7, desc, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(link, 8, kind, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(link, 9, category, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(link, 10, page);
    sqlite3_bind_text(link, 11, conf, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(link, 12, ref, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(link) != SQLITE_DONE) return 0;
    sqlite3_reset(dir);
    sqlite3_clear_bindings(dir);
    sqlite3_bind_int64(dir, 1, txid);
    sqlite3_bind_text(dir, 2, direction, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(dir) != SQLITE_DONE) return 0;
    sqlite3_reset(mark);
    sqlite3_clear_bindings(mark);
    sqlite3_bind_int64(mark, 1, id);
    if (sqlite3_step(mark) != SQLITE_DONE || sqlite3_changes(db) != 1) return 0;
    return 1;
}

/* Bulk approve/reject. policy: "unspecified" (default) keeps unknown types out of
   totals; "by_direction" maps outgoing->expense and incoming->income for unknown types. */
void uni_bulk_api(const char *body) {
    char v[48], ids[8192], policy[24], action[16];
    field(body, "batch_id", v, sizeof v);
    long long batch = atoll(v);
    field(body, "ids", ids, sizeof ids);
    field(body, "policy", policy, sizeof policy);
    field(body, "action", action, sizeof action);
    int reject = !strcmp(action, "reject"), by_direction = !strcmp(policy, "by_direction");
    if (batch <= 0) {
        error("Select a valid batch before bulk approval.");
        return;
    }
    long long selected[1000];
    int nsel = 0;
    for (char *t = strtok(ids, ","); t; t = strtok(NULL, ",")) {
        char *end = NULL;
        long long id = strtoll(t, &end, 10);
        if (id <= 0 || *end || nsel >= 1000) {
            error("Invalid selection.");
            return;
        }
        selected[nsel++] = id;
    }
    if (reject && !nsel) {
        error("Select the records to reject.");
        return;
    }
    if (!execsql("BEGIN IMMEDIATE")) {
        error("Database busy.");
        return;
    }
    sqlite3_stmt *q = NULL, *ins = NULL, *link = NULL, *mark = NULL, *dir = NULL, *rej = NULL;
    int fail = 0, approved = 0, unspecified = 0, rejected = 0;
    if (sqlite3_prepare_v2(db, "SELECT id,external_id,date,description,amount_minor,kind,category,source_page,COALESCE(direction,CASE WHEN description LIKE 'Received from %' OR description LIKE 'From %' THEN 'incoming' ELSE 'outgoing' END),COALESCE(confidence,''),COALESCE(ref,'') FROM import_exceptions WHERE batch_id=? AND state='pending' ORDER BY id", -1, &q, 0) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "INSERT INTO transactions(date,description,type,amount_minor,category,notes,source) VALUES(?,?,?,?,?,?,'pdf')", -1, &ins, 0) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "INSERT INTO import_links(transaction_id,batch_id,provider,external_id,original_date,original_amount,original_description,original_type,original_category,source_page,confidence,ref) VALUES(?,?,(SELECT COALESCE(provider,source) FROM import_batches WHERE id=?),?,?,?,?,?,?,?,?,?)", -1, &link, 0) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "UPDATE import_exceptions SET state='approved' WHERE id=? AND state='pending'", -1, &mark, 0) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO import_direction(transaction_id,direction) VALUES(?,?)", -1, &dir, 0) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "UPDATE import_exceptions SET state='rejected' WHERE id=? AND state='pending'", -1, &rej, 0) != SQLITE_OK) fail = 1;
    if (!fail) {
        sqlite3_bind_int64(q, 1, batch);
        while (!fail && sqlite3_step(q) == SQLITE_ROW) {
            long long id = sqlite3_column_int64(q, 0);
            if (nsel) {
                int found = 0;
                for (int j = 0; j < nsel; j++)
                    if (selected[j] == id) found = 1;
                if (!found) continue;
            }
            if (reject) {
                sqlite3_reset(rej);
                sqlite3_clear_bindings(rej);
                sqlite3_bind_int64(rej, 1, id);
                if (sqlite3_step(rej) != SQLITE_DONE) fail = 1;
                else rejected++;
                continue;
            }
            const char *kind = (const char *)sqlite3_column_text(q, 5), *direction = (const char *)sqlite3_column_text(q, 8);
            const char *finalkind = uni_valid_kind(kind) ? kind : (by_direction ? (!strcmp(direction, "incoming") ? "income" : "expense") : "unspecified");
            const char *note = !strcmp(finalkind, "unspecified") ? "Bulk approved; accounting type unverified" : (uni_valid_kind(kind) ? "Bulk approved" : "Bulk approved by direction; confirm accounting type");
            if (!uni_approve_one(ins, link, mark, dir, id, batch, (const char *)sqlite3_column_text(q, 1), (const char *)sqlite3_column_text(q, 2), (const char *)sqlite3_column_text(q, 3),
                                 sqlite3_column_int64(q, 4), finalkind, (const char *)sqlite3_column_text(q, 6), direction, sqlite3_column_int(q, 7),
                                 (const char *)sqlite3_column_text(q, 9), (const char *)sqlite3_column_text(q, 10), note)) {
                fail = 1;
                break;
            }
            approved++;
            if (!strcmp(finalkind, "unspecified")) unspecified++;
        }
    }
    if (q) sqlite3_finalize(q);
    if (ins) sqlite3_finalize(ins);
    if (link) sqlite3_finalize(link);
    if (mark) sqlite3_finalize(mark);
    if (dir) sqlite3_finalize(dir);
    if (rej) sqlite3_finalize(rej);
    if (!fail) {
        sqlite3_stmt *audit = NULL;
        if (sqlite3_prepare_v2(db, "INSERT INTO import_actions(batch_id,action,affected) VALUES(?,?,?)", -1, &audit, 0) != SQLITE_OK) fail = 1;
        else {
            sqlite3_bind_int64(audit, 1, batch);
            sqlite3_bind_text(audit, 2, reject ? "bulk_reject" : by_direction ? "bulk_approve_by_direction"
                                                                              : "bulk_approve",
                              -1, SQLITE_STATIC);
            sqlite3_bind_int(audit, 3, reject ? rejected : approved);
            if (sqlite3_step(audit) != SQLITE_DONE) fail = 1;
        }
        if (audit) sqlite3_finalize(audit);
    }
    if (fail || !execsql("COMMIT")) {
        execsql("ROLLBACK");
        error("Bulk action failed; all changes rolled back.");
        return;
    }
    snprintf(response, sizeof response, "{\"ok\":true,\"approved\":%d,\"unspecified\":%d,\"rejected\":%d,\"skipped_duplicates\":0,\"failed_validation\":0,\"batch_id\":%lld}", approved, unspecified, rejected, batch);
    rp = strlen(response);
}

void uni_resolve_api(const char *body) {
    char idstr[32], kind[32], category[64], action[24];
    field(body, "id", idstr, sizeof idstr);
    field(body, "type", kind, sizeof kind);
    field(body, "category", category, sizeof category);
    field(body, "action", action, sizeof action);
    long long id = atoll(idstr);
    if (id <= 0 || (strcmp(action, "approve") && strcmp(action, "reject"))) {
        error("Invalid exception action.");
        return;
    }
    if (!strcmp(action, "approve") && !uni_valid_kind(kind) && strcmp(kind, "unspecified")) {
        error("Choose an accounting type before approval.");
        return;
    }
    if (!*category) strcpy(category, "Other");
    if (!execsql("BEGIN IMMEDIATE")) {
        error("Database busy.");
        return;
    }
    sqlite3_stmt *q = NULL, *ins = NULL, *link = NULL, *mark = NULL, *dir = NULL;
    int fail = 0;
    char date[16] = {0}, desc[512] = {0}, external[200] = {0}, direction[12] = {0}, conf[12] = {0}, ref[100] = {0};
    long long amount = 0, batchid = 0;
    int page = 0;
    if (sqlite3_prepare_v2(db, "SELECT batch_id,external_id,date,description,amount_minor,source_page,COALESCE(direction,CASE WHEN description LIKE 'Received from %' OR description LIKE 'From %' THEN 'incoming' ELSE 'outgoing' END),COALESCE(confidence,''),COALESCE(ref,'') FROM import_exceptions WHERE id=? AND state='pending'", -1, &q, 0) != SQLITE_OK) fail = 1;
    else {
        sqlite3_bind_int64(q, 1, id);
        if (sqlite3_step(q) == SQLITE_ROW) {
            batchid = sqlite3_column_int64(q, 0);
            snprintf(external, sizeof external, "%s", sqlite3_column_text(q, 1));
            snprintf(date, sizeof date, "%s", sqlite3_column_text(q, 2));
            snprintf(desc, sizeof desc, "%s", sqlite3_column_text(q, 3));
            amount = sqlite3_column_int64(q, 4);
            page = sqlite3_column_int(q, 5);
            snprintf(direction, sizeof direction, "%s", sqlite3_column_text(q, 6));
            snprintf(conf, sizeof conf, "%s", sqlite3_column_text(q, 7));
            snprintf(ref, sizeof ref, "%s", sqlite3_column_text(q, 8));
        } else fail = 1;
    }
    if (q) sqlite3_finalize(q);
    if (!fail && !strcmp(action, "approve")) {
        if (sqlite3_prepare_v2(db, "INSERT INTO transactions(date,description,type,amount_minor,category,notes,source) VALUES(?,?,?,?,?,?,'pdf')", -1, &ins, 0) != SQLITE_OK ||
            sqlite3_prepare_v2(db, "INSERT INTO import_links(transaction_id,batch_id,provider,external_id,original_date,original_amount,original_description,original_type,original_category,source_page,confidence,ref) VALUES(?,?,(SELECT COALESCE(provider,source) FROM import_batches WHERE id=?),?,?,?,?,?,?,?,?,?)", -1, &link, 0) != SQLITE_OK ||
            sqlite3_prepare_v2(db, "UPDATE import_exceptions SET state='approved' WHERE id=? AND state='pending'", -1, &mark, 0) != SQLITE_OK ||
            sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO import_direction(transaction_id,direction) VALUES(?,?)", -1, &dir, 0) != SQLITE_OK) fail = 1;
        if (!fail && !uni_approve_one(ins, link, mark, dir, id, batchid, external, date, desc, amount, kind, category, direction, page, conf, ref, "Approved statement import")) fail = 1;
        if (ins) sqlite3_finalize(ins);
        if (link) sqlite3_finalize(link);
        if (mark) sqlite3_finalize(mark);
        if (dir) sqlite3_finalize(dir);
    } else if (!fail) {
        if (sqlite3_prepare_v2(db, "UPDATE import_exceptions SET state='rejected' WHERE id=? AND state='pending'", -1, &q, 0) != SQLITE_OK) fail = 1;
        else {
            sqlite3_bind_int64(q, 1, id);
            if (sqlite3_step(q) != SQLITE_DONE) fail = 1;
        }
        if (q) sqlite3_finalize(q);
    }
    if (fail || !execsql("COMMIT")) {
        execsql("ROLLBACK");
        error("Could not resolve exception; no changes saved.");
        return;
    }
    ok();
}

void uni_batches_api(void) {
    sqlite3_stmt *q = NULL;
    int i = 0;
    add("{\"batches\":[");
    if (sqlite3_prepare_v2(db, "SELECT b.id,b.created_at,b.imported,(SELECT COUNT(*) FROM import_exceptions e WHERE e.batch_id=b.id AND e.state='pending'),b.duplicates,COALESCE(b.provider,b.source),COALESCE(b.filename,''),b.detected,b.invalid,COALESCE(b.recon_status,''),COALESCE(b.recon_notes,''),"
                               "(SELECT COUNT(*) FROM import_exceptions e WHERE e.batch_id=b.id AND e.state='approved'),(SELECT COUNT(*) FROM import_exceptions e WHERE e.batch_id=b.id AND e.state='rejected') FROM import_batches b ORDER BY b.id DESC LIMIT 60",
                           -1, &q, 0) == SQLITE_OK) {
        while (sqlite3_step(q) == SQLITE_ROW) {
            char fn[300], notes[1800], line[2600];
            esc((const char *)sqlite3_column_text(q, 6), fn, sizeof fn);
            esc((const char *)sqlite3_column_text(q, 10), notes, sizeof notes);
            snprintf(line, sizeof line, "%s{\"id\":%lld,\"created\":\"%s\",\"imported\":%d,\"pending\":%d,\"duplicates\":%d,\"provider\":\"%s\",\"filename\":\"%s\",\"detected\":%d,\"invalid\":%d,\"recon\":\"%s\",\"recon_notes\":\"%s\",\"approved\":%d,\"rejected\":%d}",
                     i++ ? "," : "", sqlite3_column_int64(q, 0), sqlite3_column_text(q, 1), sqlite3_column_int(q, 2), sqlite3_column_int(q, 3), sqlite3_column_int(q, 4), sqlite3_column_text(q, 5), fn,
                     sqlite3_column_int(q, 7), sqlite3_column_int(q, 8), sqlite3_column_text(q, 9), notes, sqlite3_column_int(q, 11), sqlite3_column_int(q, 12));
            add(line);
        }
    }
    if (q) sqlite3_finalize(q);
    add("]}");
}

void uni_undo_api(const char *body) {
    char idstr[32];
    field(body, "batch_id", idstr, sizeof idstr);
    long long id = atoll(idstr);
    if (id <= 0 || !execsql("BEGIN IMMEDIATE")) {
        error("Invalid batch or database busy.");
        return;
    }
    sqlite3_stmt *q = NULL;
    int fail = 0, modified = 0;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM import_links l JOIN transactions t ON t.id=l.transaction_id WHERE l.batch_id=? AND (t.date!=l.original_date OR t.amount_minor!=l.original_amount OR t.description!=l.original_description OR t.type!=l.original_type OR t.category!=l.original_category)", -1, &q, 0) != SQLITE_OK) fail = 1;
    else {
        sqlite3_bind_int64(q, 1, id);
        if (sqlite3_step(q) == SQLITE_ROW) modified = sqlite3_column_int(q, 0);
        else fail = 1;
    }
    if (q) sqlite3_finalize(q);
    q = NULL;
    if (modified) {
        execsql("ROLLBACK");
        error("Some imported transactions were edited. Restore or resolve those edits before undo.");
        return;
    }
    const char *sql[] = {"DELETE FROM transactions WHERE id IN (SELECT transaction_id FROM import_links WHERE batch_id=?)", "DELETE FROM import_links WHERE batch_id=?",
                         "DELETE FROM import_exceptions WHERE batch_id=?", "DELETE FROM import_actions WHERE batch_id=?", "DELETE FROM import_batches WHERE id=?"};
    for (int i = 0; !fail && i < 5; i++) {
        if (sqlite3_prepare_v2(db, sql[i], -1, &q, 0) != SQLITE_OK) fail = 1;
        else {
            sqlite3_bind_int64(q, 1, id);
            if (sqlite3_step(q) != SQLITE_DONE) fail = 1;
        }
        if (q) sqlite3_finalize(q);
        q = NULL;
    }
    if (fail || !execsql("COMMIT")) {
        execsql("ROLLBACK");
        error("Undo failed and was rolled back.");
        return;
    }
    ok();
}
