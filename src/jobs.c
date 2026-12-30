/* Durable import jobs and their worker thread */
#include "app.h"

_Atomic int uni_job_busy = 0;
/* Quillpenny V7.9 - durable statement import jobs.

   Lifecycle: queued -> extracting -> parsing -> validating -> committing ->
   interpreting (optional AI) -> completed | failed | cancelled.

   - The UI only starts a job and polls /api/job/list; navigating or reloading the
     page never cancels or restarts work.
   - A single worker thread owns its own SQLite connection and serialises jobs, so
     two imports can never fight over the one llama.cpp slot.
   - Verified rows are committed BEFORE any model call. A model failure, timeout or
     cancellation can therefore never block saving independently verified data.
   - Uploaded files are kept in data/staging/ only until the job completes (or is
     discarded) so that Retry works after a failure or an application restart. */

static void uni_staging_dir(char *out, size_t cap) { snprintf(out, cap, "%s/data/staging", root); }

/* ------------------------------------------------------------ job records */
static void job_set(sqlite3 *c, long long id, const char *state, const char *phase, const char *msg) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET state=?,phase=?,message=?,updated_at=? WHERE id=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_text(q, 1, state, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, phase, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 3, msg, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(q, 4, (long long)time(NULL));
    sqlite3_bind_int64(q, 5, id);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
static void job_counts(sqlite3 *c, long long id, int pages_done, int pages_total, int candidates, int ai_done, int ai_total) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET pages_done=?,pages_total=?,candidates=?,ai_done=?,ai_total=?,updated_at=? WHERE id=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_int(q, 1, pages_done);
    sqlite3_bind_int(q, 2, pages_total);
    sqlite3_bind_int(q, 3, candidates);
    sqlite3_bind_int(q, 4, ai_done);
    sqlite3_bind_int(q, 5, ai_total);
    sqlite3_bind_int64(q, 6, (long long)time(NULL));
    sqlite3_bind_int64(q, 7, id);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
static void job_ai_progress(sqlite3 *c, long long id, int candidates, int ai_done, int ai_total) {
    sqlite3_stmt *q = NULL; /* touches only the AI counters so page/candidate figures survive */
    if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET candidates=CASE WHEN ?>0 THEN ? ELSE candidates END,ai_done=?,ai_total=?,updated_at=? WHERE id=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_int(q, 1, candidates);
    sqlite3_bind_int(q, 2, candidates);
    sqlite3_bind_int(q, 3, ai_done);
    sqlite3_bind_int(q, 4, ai_total);
    sqlite3_bind_int64(q, 5, (long long)time(NULL));
    sqlite3_bind_int64(q, 6, id);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
static void job_warn(sqlite3 *c, long long id, const char *msg) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET warnings=CASE WHEN warnings='' THEN ?1 ELSE warnings||char(10)||?1 END WHERE id=?2", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_text(q, 1, msg, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(q, 2, id);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
static void job_fail(sqlite3 *c, long long id, const char *code, const char *msg) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET state='failed',phase='failed',error_code=?,message=?,updated_at=? WHERE id=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_text(q, 1, code, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, msg, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(q, 3, (long long)time(NULL));
    sqlite3_bind_int64(q, 4, id);
    sqlite3_step(q);
    sqlite3_finalize(q);
}
static int job_cancelled(sqlite3 *c, long long id) {
    sqlite3_stmt *q = NULL;
    int v = 0;
    if (sqlite3_prepare_v2(c, "SELECT cancel_requested FROM import_jobs WHERE id=?", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_int64(q, 1, id);
        if (sqlite3_step(q) == SQLITE_ROW) v = sqlite3_column_int(q, 0);
    }
    if (q) sqlite3_finalize(q);
    return v;
}
static void job_finish_cancelled(sqlite3 *c, long long id) { job_set(c, id, "cancelled", "cancelled", "Import cancelled. Nothing was saved."); }

/* ----------------------------------------------------------- text staging */
static char *uni_read_file(const char *path, size_t max, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = (char *)malloc(max + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, max, f);
    fclose(f);
    buf[n] = 0;
    *len = n;
    return buf;
}
int uni_run_pdftotext(const char *in, const char *out, char *err, size_t cap) {
    err[0] = 0;
#ifdef _WIN32
    char exe[1400], args[3500];
    snprintf(exe, sizeof exe, "%s\\runtime\\poppler\\pdftotext.exe", root);
    snprintf(args, sizeof args, "\"%s\" -layout -enc UTF-8 \"%s\" \"%s\"", exe, in, out);
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof si;
    int rc = -1;
    if (CreateProcessA(exe, args, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        DWORD wait = WaitForSingleObject(pi.hProcess, 120000), exitcode = 1;
        if (wait == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 1);
            snprintf(err, cap, "pdftotext timed out after 120 s");
        } else if (GetExitCodeProcess(pi.hProcess, &exitcode)) rc = (int)exitcode;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else snprintf(err, cap, "runtime/poppler/pdftotext.exe could not be started");
    if (rc != 0 && !err[0]) snprintf(err, cap, "pdftotext exited with code %d", rc);
    return rc == 0;
#else
    char errfile[1500], cmd[4200];
    snprintf(errfile, sizeof errfile, "%s.err", out);
    snprintf(cmd, sizeof cmd, "pdftotext -layout -enc UTF-8 \"%s\" \"%s\" >/dev/null 2>\"%s\"", in, out, errfile);
    int rc = system(cmd);
    FILE *f = fopen(errfile, "rb");
    if (f) {
        size_t n = fread(err, 1, cap - 1, f);
        err[n] = 0;
        fclose(f);
        remove(errfile);
        for (char *p = err; *p; p++)
            if (*p == '\n' || *p == '\r') *p = ' ';
    }
    if (rc != 0 && !err[0]) snprintf(err, cap, "pdftotext exited with status %d (is Poppler installed?)", rc);
    return rc == 0;
#endif
}

/* ------------------------------------------------- provider adapters (V7.5+) */
static int uni_is_gpay(const char *t) { return uni_ci_find(t, "UPI Transaction ID:") && (uni_ci_find(t, "Paid to ") || uni_ci_find(t, "Received from ") || uni_ci_find(t, "Top-up to UPI Lite")); }
static int uni_is_famx(const char *t) {
    const char *o = uni_ci_find(t, "Opening Balance");
    if (!o) return 0;
    const char *d = uni_ci_find(o, "Total Deposit");
    return d && d - o < 250 && uni_ci_find(t, "Txn ID:") && uni_ci_find(t, "Closing balance");
}
static int uni_gp_incoming(const char *desc) { return !strncmp(desc, "Received from ", 14) || !strncmp(desc, "From ", 5); }

/* Copy the legacy adapters' global rows into canonical rows. Must hold uni_lock. */
static int uni_from_gp(URow *out, int cap, int famx) {
    int n = gp_count < cap ? gp_count : cap;
    for (int i = 0; i < n; i++) {
        URow *r = &out[i];
        GPRow *g = &gp_rows[i];
        memset(r, 0, sizeof *r);
        snprintf(r->date, sizeof r->date, "%s", g->date);
        snprintf(r->desc, sizeof r->desc, "%s", g->desc);
        snprintf(r->ref, sizeof r->ref, "%s", famx && !strncmp(g->upi, "famx:", 5) ? g->upi + 5 : g->upi);
        snprintf(r->external, sizeof r->external, "%s", g->upi); /* unchanged ids keep dedupe with V7.5-V7.8 imports */
        snprintf(r->kind, sizeof r->kind, "%s", g->kind);
        snprintf(r->category, sizeof r->category, "%s", g->category);
        snprintf(r->reason, sizeof r->reason, "%s", g->reason);
        snprintf(r->direction, sizeof r->direction, "%s", uni_gp_incoming(g->desc) ? "incoming" : "outgoing");
        snprintf(r->confidence, sizeof r->confidence, "high");
        r->paise = g->paise;
        r->page = g->page;
        r->valid = g->valid;
        r->auto_ok = g->auto_ok;
        if (famx && famx_balance_valid[i]) {
            r->balance = famx_balances[i];
            r->balance_valid = 1;
        }
        char key[200];
        snprintf(key, sizeof key, "%s|%s|%lld|%s", g->date, g->desc, g->paise, g->upi);
        snprintf(r->span, sizeof r->span, "%016llx", (unsigned long long)uni_fnv(UNI_FNV_INIT, key));
    }
    return n;
}

/* Same arithmetic as the strict V7.8 FamX importer, but reports instead of aborting.
   On a mismatch the rows are still staged (all held for review), never silently dropped. */
static int uni_famx_check(const char *text, int count, long long fdep, long long fwith, UReport *rep, char *msg, size_t cap) {
    long long hdep = 0, hwith = 0, opening = 0, closing = 0;
    if (!famx_header(text, &hdep, &hwith, &opening, &closing)) {
        snprintf(msg, cap, "FamX statement header was not readable.");
        return 0;
    }
    rep->has_open = rep->has_close = rep->has_hcredit = rep->has_hdebit = 1;
    rep->opening = opening;
    rep->closing = closing;
    rep->hdr_credit = hdep;
    rep->hdr_debit = hwith;
    if (opening + hdep - hwith != closing) {
        snprintf(msg, cap, "FamX header equation fails: opening + deposits - withdrawals != closing.");
        return 0;
    }
    if (hdep != fdep || hwith != fwith) {
        snprintf(msg, cap, "FamX transaction totals differ from the statement header.");
        return 0;
    }
    for (int i = 0; i < count; i++) {
        if (!famx_balance_valid[i]) {
            if (i > 0 && i + 1 < count && famx_balance_valid[i - 1] && famx_balance_valid[i + 1] && famx_balances[i - 1] == famx_balances[i + 1] &&
                gp_rows[i - 1].paise == gp_rows[i].paise && gp_has(gp_rows[i - 1].desc, "From ") && gp_has(gp_rows[i].desc, "To ")) {
                gp_rows[i - 1].auto_ok = 0;
                gp_rows[i].auto_ok = 0;
                strcpy(gp_rows[i - 1].reason, "Reversal pair: review authorization");
                strcpy(gp_rows[i].reason, "Reversal pair: no running balance");
                continue;
            }
            snprintf(msg, cap, "FamX row %d has no running balance and no matching reversal.", i + 1);
            return 0;
        }
        if (i + 1 < count && !famx_balance_valid[i + 1] && i + 2 < count && famx_balance_valid[i + 2] && gp_rows[i].paise == gp_rows[i + 1].paise &&
            gp_has(gp_rows[i].desc, "From ") && gp_has(gp_rows[i + 1].desc, "To ") && famx_balances[i] == famx_balances[i + 2]) continue;
        long long previous = (i + 1 < count) ? famx_balances[i + 1] : opening;
        long long delta = gp_has(gp_rows[i].desc, "From ") ? gp_rows[i].paise : -gp_rows[i].paise;
        if (previous + delta != famx_balances[i]) {
            snprintf(msg, cap, "FamX running balance breaks at row %d.", i + 1);
            return 0;
        }
    }
    if (famx_balances[0] != closing) {
        snprintf(msg, cap, "FamX latest balance differs from the statement closing balance.");
        return 0;
    }
    return 1;
}

/* ----------------------------------------------------------------- local AI */
static int uni_ai_ready(void) {
    return ai_probe(NULL, 0) == 2;
}
static void uni_ai_state_message(char *out, size_t cap) {
    char p[1200], buf[1024] = {0};
    snprintf(p, sizeof p, "%s/logs/ai-state.json", root);
    FILE *f = fopen(p, "rb");
    out[0] = 0;
    if (f) {
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = 0;
        fclose(f);
        char st[64], msg[256];
        field(buf, "state", st, sizeof st);
        field(buf, "message", msg, sizeof msg);
        if (!strcmp(st, "failed")) snprintf(out, cap, "%s", msg);
    }
}
static int uni_ai_start_runtime(void) {
    if (!ai_is_local()) return 0;
    char sp[1200];
    snprintf(sp, sizeof sp, "%s/logs/ai-state.json", root);
    FILE *sf = fopen(sp, "wb");
    if (sf) {
        fputs("{\"state\":\"starting\",\"message\":\"Launching local model runtime...\"}", sf);
        fclose(sf);
    }
#ifdef _WIN32
    ai_env_apply();
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof si;
    char command[] = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\\start_ai.ps1";
    if (CreateProcessA(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 1;
    }
    return 0;
#else
    return ai_spawn_local();
#endif
}
/* Make sure the model is serving. Returns 1 when ready. Cancellable; never blocks forever. */
static int uni_ai_ensure(sqlite3 *c, long long job, int wait_seconds) {
    if (uni_ai_ready()) return 1;
    char m[256];
    uni_ai_state_message(m, sizeof m);
    if (m[0]) {
        char w[400];
        snprintf(w, sizeof w, "AI is unavailable: %s", m);
        job_warn(c, job, w);
        return 0;
    }
    if (!ai_is_local()) {
        char w[200];
        snprintf(w, sizeof w, "The AI server at %s:%d is not reachable.", ai_host_snapshot(), ai_port);
        job_warn(c, job, w);
        return 0;
    }
    if (!uni_ai_start_runtime()) {
        job_warn(c, job, "The offline AI is not installed, so categories come from the built-in rules only.");
        return 0;
    }
    for (int s = 0; s < wait_seconds; s += 2) {
        if (job_cancelled(c, job)) return 0;
        char msg[200];
        snprintf(msg, sizeof msg, "Starting the offline AI model: %ds. Imported data is already safe.", s);
        job_set(c, job, "interpreting", "ai_start", msg);
        uni_sleep_ms(2000);
        if (uni_ai_ready()) return 1;
        uni_ai_state_message(m, sizeof m);
        if (m[0]) {
            char w[400];
            snprintf(w, sizeof w, "AI start failed: %s", m);
            job_warn(c, job, w);
            return 0;
        }
    }
    job_warn(c, job, "AI did not become ready in time; see logs/ai-runtime.log.");
    return 0;
}
/* One bounded chat completion. Returns 1 with out filled, else 0 with err describing why. */
static int uni_ai_call(sqlite3 *c, long long job, const char *system, const char *user, int max_tokens, int timeout_s, char *out, size_t cap, char *err, size_t errcap, int *http_status) {
    static char escu[60000], escs[2000];
    char *payload = (char *)malloc(70000), *remote = (char *)malloc(512 * 1024);
    if (!payload || !remote) {
        free(payload);
        free(remote);
        snprintf(err, errcap, "out of memory");
        return 0;
    }
    esc(user, escu, sizeof escu);
    esc(system, escs, sizeof escs);
    snprintf(payload, 70000, "{\"messages\":[{\"role\":\"system\",\"content\":\"%s\"},{\"role\":\"user\",\"content\":\"%s\"}],\"temperature\":0,\"max_tokens\":%d,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}", escs, escu, max_tokens);
    /* share the single llama.cpp slot with report/suggestion jobs */
    for (int w = 0; ai_job_state == 1 && w < 600; w++) {
        if (job_cancelled(c, job)) {
            free(payload);
            free(remote);
            snprintf(err, errcap, "cancelled");
            return 0;
        }
        uni_sleep_ms(500);
    }
    uni_ai_busy_flag = 1;
    int status = 0, okh = llama_chat_t(payload, remote, 512 * 1024, &status, timeout_s);
    uni_ai_busy_flag = 0;
    if (http_status) *http_status = status;
    int result = 0;
    if (!okh) snprintf(err, errcap, "model did not answer within %d s (or is not running)", timeout_s);
    else if (status != 200) snprintf(err, errcap, "model returned HTTP %d%s", status, status == 400 ? " (prompt exceeded the context window)" : "");
    else if (!model_content(remote, out, cap) || !out[0]) snprintf(err, errcap, "model returned no usable final answer");
    else result = 1;
    free(payload);
    free(remote);
    return result;
}
/* Minimal scanner for flat JSON objects inside an array. */
static const char *uni_next_object(const char *p, char *obj, size_t cap) {
    while (*p && *p != '{') p++;
    if (!*p) return NULL;
    const char *s = p;
    int q = 0, sl = 0;
    for (; *p; p++) {
        if (q) {
            if (sl) sl = 0;
            else if (*p == '\\') sl = 1;
            else if (*p == '"') q = 0;
        } else if (*p == '"') q = 1;
        else if (*p == '}') {
            p++;
            break;
        }
    }
    size_t n = (size_t)(p - s);
    if (n >= cap) n = cap - 1;
    memcpy(obj, s, n);
    obj[n] = 0;
    return p;
}
static int uni_category_ok(const char *c) {
    static const char *L[] = {"Food", "Travel", "Shopping", "Bills", "Entertainment", "Education", "Health", "Other", NULL};
    for (int i = 0; L[i]; i++)
        if (!strcmp(c, L[i])) return 1;
    return 0;
}

/* Phase: ask the model for a spending category on held rows. Category only; never type, amount or date. */
static void uni_ai_categorize(sqlite3 *c, long long job, long long batch, int *categorized) {
    *categorized = 0;
    long long ids[400];
    char descs[400][110];
    int n = 0;
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(c, "SELECT id,description FROM import_exceptions WHERE batch_id=?1 AND state='pending' AND category='Other' AND ai_category=0 UNION ALL SELECT -t.id,t.description FROM import_links l JOIN transactions t ON t.id=l.transaction_id WHERE l.batch_id=?1 AND t.category='Other' AND t.type='expense' LIMIT 300", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_int64(q, 1, batch);
    while (n < 300 && sqlite3_step(q) == SQLITE_ROW) {
        ids[n] = sqlite3_column_int64(q, 0);
        snprintf(descs[n], sizeof descs[n], "%.100s", sqlite3_column_text(q, 1));
        n++;
    }
    sqlite3_finalize(q);
    if (!n) return;
    if (!uni_ai_ensure(c, job, 240)) return;
    const int PER = 12;
    int batches = (n + PER - 1) / PER, failures = 0;
    char *out = (char *)malloc(65536);
    if (!out) return;
    for (int b = 0; b < batches; b++) {
        if (job_cancelled(c, job)) {
            job_warn(c, job, "AI classification was cancelled; imported records were kept (use Undo batch to remove them).");
            break;
        }
        char msg[200];
        snprintf(msg, sizeof msg, "The AI is suggesting categories: batch %d of %d. Imported data is already saved.", b + 1, batches);
        job_set(c, job, "interpreting", "ai_categorize", msg);
        job_ai_progress(c, job, 0, b, batches);
        char user[4096];
        int pos = 0;
        int lo = b * PER, hi = lo + PER < n ? lo + PER : n;
        for (int i = lo; i < hi; i++) pos += snprintf(user + pos, sizeof user - pos, "%lld: %s\n", ids[i], descs[i]);
        char err[300];
        int status = 0;
        int ok = uni_ai_call(c, job, "Return ONLY a JSON array of objects with keys id (integer) and category (one of Food,Travel,Shopping,Bills,Entertainment,Education,Health,Other). Keep input ids unchanged. Never decide whether a payment is income or expense and never output amounts or dates. When uncertain use Other. No Markdown, no reasoning.",
                             user, 40 + 24 * (hi - lo), 150, out, 65536, err, sizeof err, &status);
        if (!ok) {
            if (!strcmp(err, "cancelled")) break;
            failures++;
            char w[400];
            snprintf(w, sizeof w, "AI batch %d failed: %s.", b + 1, err);
            job_warn(c, job, w);
            if (failures >= 2) {
                job_warn(c, job, "Stopped AI classification after two failed batches; remaining records keep category Other.");
                break;
            }
            continue;
        }
        failures = 0;
        const char *p = strchr(out, '[');
        char obj[400];
        sqlite3_stmt *u = NULL, *ut = NULL;
        sqlite3_prepare_v2(c, "UPDATE transactions SET category=? WHERE id=? AND category='Other'", -1, &ut, 0);
        sqlite3_prepare_v2(c, "UPDATE import_exceptions SET category=?,ai_category=1,reason=reason||' · AI-suggested category (type unverified)' WHERE id=? AND state='pending' AND category='Other'", -1, &u, 0);
        while (p && u && (p = uni_next_object(p, obj, sizeof obj))) {
            char idb[32], cat[48];
            field(obj, "id", idb, sizeof idb);
            field(obj, "category", cat, sizeof cat);
            long long id = atoll(idb);
            int member = 0;
            for (int i = lo; i < hi; i++)
                if (ids[i] == id) member = 1;
            if (!member || !uni_category_ok(cat) || !strcmp(cat, "Other")) continue;
            if (id < 0 && ut) {
                sqlite3_reset(ut);
                sqlite3_clear_bindings(ut);
                sqlite3_bind_text(ut, 1, cat, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(ut, 2, -id);
                if (sqlite3_step(ut) == SQLITE_DONE && sqlite3_changes(c)) {
                    (*categorized)++;
                    char sq[160];
                    snprintf(sq, sizeof sq, "UPDATE import_links SET category=(SELECT category FROM transactions WHERE id=%lld) WHERE transaction_id=%lld", -id, -id);
                    sqlite3_exec(c, sq, NULL, NULL, NULL);
                }
                continue;
            }
            sqlite3_reset(u);
            sqlite3_clear_bindings(u);
            sqlite3_bind_text(u, 1, cat, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(u, 2, id);
            if (sqlite3_step(u) == SQLITE_DONE && sqlite3_changes(c)) (*categorized)++;
        }
        if (u) sqlite3_finalize(u);
        if (ut) sqlite3_finalize(ut);
    }
    free(out);
    job_ai_progress(c, job, 0, batches, batches);
}

/* ----------------------------------------- AI-assisted extraction (fallback) */
/* Only used when the deterministic parser finds nothing. Every value the model returns must
   be found in the source chunk (date and amount), otherwise it is discarded as fabricated.
   Rows are never auto-imported: they are staged for review. */
static int uni_chunk_has_amount(const char *chunk, long long paise) {
    for (const char *p = chunk; *p; p++) {
        if (!isdigit((unsigned char)*p) || (p > chunk && (isalnum((unsigned char)p[-1]) || p[-1] == '.'))) continue;
        char buf[40];
        int n = 0;
        const char *q = p;
        while ((isdigit((unsigned char)*q) || *q == ',' || (*q == '.' && isdigit((unsigned char)q[1]))) && n < 30) {
            if (*q != ',') buf[n++] = *q;
            q++;
        }
        buf[n] = 0;
        int ok = 0;
        long long v = money_minor(buf, &ok);
        if (ok && v == paise) return 1;
        p = q - 1;
    }
    return 0;
}
static int uni_chunk_has_date(const char *chunk, const char *iso) {
    for (int dmy = 0; dmy < 2; dmy++)
        for (const char *p = chunk; *p; p++) {
            if ((p > chunk && isalnum((unsigned char)p[-1])) || !isalnum((unsigned char)*p)) continue;
            char t[11];
            int n = uni_scan_date(p, dmy, t);
            if (n && !strcmp(t, iso)) return 1;
        }
    return 0;
}
static int uni_ai_extract_rows(sqlite3 *c, long long job, const char *text, URow *rows, int cap) {
    if (!uni_ai_ensure(c, job, 240)) return -1;
    /* chunk on line boundaries */
    int n = 0, chunks = 0;
    size_t len = strlen(text);
    const size_t LIMIT = 2400;
    size_t *starts = (size_t *)malloc(sizeof(size_t) * 2000), *ends = (size_t *)malloc(sizeof(size_t) * 2000);
    if (!starts || !ends) {
        free(starts);
        free(ends);
        return -1;
    }
    size_t pos = 0;
    while (pos < len && chunks < 1990) {
        size_t end = pos;
        size_t last_nl = pos;
        while (end < len && end - pos < LIMIT) {
            if (text[end] == '\n') last_nl = end;
            end++;
        }
        if (end < len && last_nl > pos) end = last_nl;
        size_t k = pos;
        int blank = 1;
        for (; k < end; k++)
            if (!isspace((unsigned char)text[k])) {
                blank = 0;
                break;
            }
        if (!blank) {
            starts[chunks] = pos;
            ends[chunks] = end;
            chunks++;
        }
        pos = end < len && text[end] == '\n' ? end + 1 : end;
        if (end == pos && end < len) pos++;
    }
    if (chunks > 40) {
        job_warn(c, job, "Statement is long: AI-assisted extraction processed only the first 40 sections. Export a shorter range or a CSV.");
        chunks = 40;
    }
    char *out = (char *)malloc(65536), *chunk = (char *)malloc(LIMIT + 16);
    int failures = 0, done = 0;
    time_t t0 = time(NULL);
    for (int ci = 0; ci < chunks; ci++) {
        if (job_cancelled(c, job)) break;
        if (time(NULL) - t0 > 1500) {
            job_warn(c, job, "AI-assisted extraction stopped at the 25 minute budget.");
            break;
        }
        size_t cl = ends[ci] - starts[ci];
        memcpy(chunk, text + starts[ci], cl);
        chunk[cl] = 0;
        for (char *z = chunk; *z; z++)
            if (*z == '\f') *z = ' ';
        uni_normalize_line(chunk);
        char msg[200];
        snprintf(msg, sizeof msg, "The AI is reading unfamiliar layout: section %d of %d. Nothing is saved until you review.", ci + 1, chunks);
        job_set(c, job, "interpreting", "ai_extract", msg);
        job_ai_progress(c, job, n, ci, chunks);
        char err[300];
        int status = 0;
        int ok = uni_ai_call(c, job, "You extract bank statement transactions. Return ONLY a JSON array of objects with keys date (YYYY-MM-DD), description (short), direction (debit or credit) and amount (digits with optional decimal point, exactly as printed, no currency symbol). Copy values exactly from the text. Never invent rows. Ignore balances, totals and headings. If there are none return []. No Markdown, no reasoning.",
                             chunk, 900, 200, out, 65536, err, sizeof err, &status);
        if (!ok) {
            if (!strcmp(err, "cancelled")) break;
            failures++;
            char w[400];
            snprintf(w, sizeof w, "AI section %d failed: %s.", ci + 1, err);
            job_warn(c, job, w);
            if (failures >= 3) {
                job_warn(c, job, "Stopped AI-assisted extraction after three failed sections.");
                break;
            }
            continue;
        }
        failures = 0;
        done++;
        const char *p = strchr(out, '[');
        char obj[900];
        while (p && (p = uni_next_object(p, obj, sizeof obj)) && n < cap) {
            char date[24], desc[300], dir[16], amt[40];
            field(obj, "date", date, sizeof date);
            field(obj, "description", desc, sizeof desc);
            field(obj, "direction", dir, sizeof dir);
            field(obj, "amount", amt, sizeof amt);
            int okm = 0;
            long long paise = money_minor(amt, &okm);
            if (!okm || paise <= 0 || !valid_date(date) || !desc[0]) continue;
            if (strcmp(dir, "debit") && strcmp(dir, "credit")) continue;
            if (!uni_chunk_has_amount(chunk, paise) || !uni_chunk_has_date(chunk, date)) continue; /* fabricated: not in the source text */
            URow *r = &rows[n];
            memset(r, 0, sizeof *r);
            memcpy(r->date, date, 11);
            snprintf(r->desc, sizeof r->desc, "%.500s", desc);
            r->paise = paise;
            snprintf(r->direction, sizeof r->direction, "%s", !strcmp(dir, "credit") ? "incoming" : "outgoing");
            snprintf(r->kind, sizeof r->kind, "unknown");
            snprintf(r->category, sizeof r->category, "Other");
            snprintf(r->confidence, sizeof r->confidence, "low");
            snprintf(r->reason, sizeof r->reason, "AI-assisted extraction (no parser support): compare with the statement");
            r->page = 1;
            r->valid = 1;
            r->auto_ok = 0;
            snprintf(r->span, sizeof r->span, "%016llx", (unsigned long long)uni_fnv(UNI_FNV_INIT, chunk));
            n++;
        }
    }
    free(out);
    free(chunk);
    free(starts);
    free(ends);
    job_ai_progress(c, job, n, chunks, chunks);
    (void)done;
    return n;
}

/* ------------------------------------------------------------------ worker */
void uni_load_self_name(sqlite3 *c) {
    sqlite3_stmt *q = NULL;
    uni_self_name[0] = 0;
    if (sqlite3_prepare_v2(c, "SELECT nickname FROM profile WHERE id=1", -1, &q, 0) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) {
        const char *n = (const char *)sqlite3_column_text(q, 0);
        if (n && strlen(n) >= 4) snprintf(uni_self_name, sizeof uni_self_name, "%s", n); /* very short nicknames would match everything */
    }
    if (q) sqlite3_finalize(q);
}
static void uni_remove_staging(long long id) {
    char dir[1100], p[1300];
    uni_staging_dir(dir, sizeof dir);
    const char *ext[] = {"pdf", "txt", "txt.err", NULL};
    for (int i = 0; ext[i]; i++) {
        snprintf(p, sizeof p, "%s/job_%lld.%s", dir, id, ext[i]);
        remove(p);
    }
}

static void uni_result_json(char *out, size_t cap, const UCommit *r, const UReport *rep, const char *provider, int categorized, const char *route) {
    char notes[1700];
    esc(rep ? rep->notes : "", notes, sizeof notes);
    snprintf(out, cap, "{\"batch_id\":%lld,\"detected\":%d,\"imported\":%d,\"pending\":%d,\"duplicates\":%d,\"invalid\":%d,\"provider\":\"%s\",\"route\":\"%s\",\"recon\":\"%s\",\"recon_notes\":\"%s\",\"pages\":%d,\"gross_in\":%lld,\"gross_out\":%lld,\"ai_categorized\":%d}",
             r->batch_id, r->detected, r->imported, r->held, r->duplicates, r->invalid, provider, route, rep ? rep->status : "", notes, rep ? rep->pages : 0, rep ? rep->sum_credit : 0, rep ? rep->sum_debit : 0, categorized);
}

typedef struct {
    sqlite3 *c;
    long long id;
} OcrCtx;
static int ocr_progress(void *p, int page) {
    OcrCtx *x = (OcrCtx *)p;
    char m[120];
    snprintf(m, sizeof m, "This PDF is a scan. Reading page %d with OCR…", page);
    job_set(x->c, x->id, "extracting", "ocr", m);
    return job_cancelled(x->c, x->id);
}
/* The choice made for this import wins, then the saved preference, then detection (US locale: month first when undecided). */
static UOpts job_date_opts(const char *order) {
    char pref[16], locale[24];
    UOpts o = {-1, 1, 0};
    prefs_get("date_order", pref, sizeof pref);
    prefs_get("locale", locale, sizeof locale);
    if (!strcmp(locale, "en-US")) o.fallback = 0;
    char cur[16];
    prefs_get("currency", cur, sizeof cur);
    o.whole = currency_whole(cur);
    if (!strcmp(order, "dmy") || !strcmp(order, "mdy")) snprintf(pref, sizeof pref, "%s", order);
    if (!strcmp(pref, "dmy")) o.order = 1;
    else if (!strcmp(pref, "mdy")) o.order = 0;
    return o;
}
static void job_process(sqlite3 *c, long long id) {
    sqlite3_stmt *q = NULL;
    char file_type[16] = "", filename[300] = "", doc_hash[136] = "", order[8] = "auto";
    int use_ai = 1;
    long long account = 0;
    if (sqlite3_prepare_v2(c, "SELECT file_type,filename,doc_hash,use_ai,date_order,account_id FROM import_jobs WHERE id=?", -1, &q, 0) != SQLITE_OK) return;
    sqlite3_bind_int64(q, 1, id);
    if (sqlite3_step(q) == SQLITE_ROW) {
        snprintf(file_type, sizeof file_type, "%s", sqlite3_column_text(q, 0));
        snprintf(filename, sizeof filename, "%s", sqlite3_column_text(q, 1));
        snprintf(doc_hash, sizeof doc_hash, "%s", sqlite3_column_text(q, 2));
        use_ai = sqlite3_column_int(q, 3);
        snprintf(order, sizeof order, "%s", sqlite3_column_text(q, 4));
        account = sqlite3_column_int64(q, 5);
    }
    sqlite3_finalize(q);
    {
        sqlite3_stmt *u = NULL;
        if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET attempts=attempts+1,started_at=?,error_code='',cancel_requested=0 WHERE id=?", -1, &u, 0) == SQLITE_OK) {
            sqlite3_bind_int64(u, 1, (long long)time(NULL));
            sqlite3_bind_int64(u, 2, id);
            sqlite3_step(u);
            sqlite3_finalize(u);
        }
    }

    char dir[1100], pdf[1300], txt[1300], err[400];
    uni_staging_dir(dir, sizeof dir);
    snprintf(pdf, sizeof pdf, "%s/job_%lld.pdf", dir, id);
    snprintf(txt, sizeof txt, "%s/job_%lld.txt", dir, id);
    char *text = NULL;
    size_t tlen = 0;
    int used_ocr = 0;
    URow *rows = NULL;

    /* 1. extraction */
    job_set(c, id, "extracting", "extract", !strcmp(file_type, "pdf") ? "Extracting text from the PDF with Poppler…" : "Reading the text file…");
    if (!strcmp(file_type, "pdf")) {
        FILE *probe = fopen(pdf, "rb");
        if (!probe) {
            text = uni_read_file(txt, 8u << 20, &tlen);
            if (!text || !tlen) {
                free(text);
                job_fail(c, id, "staging_missing", "The staged file is gone. Select the statement again.");
                return;
            }
        } else {
            fclose(probe);
            char out_txt[1300];
            snprintf(out_txt, sizeof out_txt, "%s/job_%lld_extract.txt", dir, id);
            if (!uni_run_pdftotext(pdf, out_txt, err, sizeof err)) {
                char m[600];
                snprintf(m, sizeof m, "PDF text extraction failed: %s. On Windows keep Poppler in runtime/poppler/ (with its DLLs).", err);
                remove(out_txt);
                job_fail(c, id, "extract_failed", m);
                return;
            }
            text = uni_read_file(out_txt, 8u << 20, &tlen);
            remove(out_txt);
            if (!text) {
                job_fail(c, id, "extract_failed", "Poppler produced no output file.");
                return;
            }
            {
                FILE *tf = fopen(txt, "wb");
                if (tf) {
                    fwrite(text, 1, tlen, tf);
                    fclose(tf);
                }
            } /* staged text for retry */
        }
    } else {
        text = uni_read_file(txt, 8u << 20, &tlen);
        if (!text || !tlen) {
            free(text);
            job_fail(c, id, "staging_missing", "The staged text file is gone. Select the statement again.");
            return;
        }
    }
    if (tlen >= (8u << 20)) {
        free(text);
        job_fail(c, id, "too_large", "Extracted text exceeds 8 MB; export a shorter date range. Nothing was saved.");
        return;
    }
    {
        size_t nonspace = 0;
        for (size_t i = 0; i < tlen && nonspace < 25; i++)
            if (!isspace((unsigned char)text[i]) && text[i] != '\f') nonspace++;
        if (nonspace < 25) {
            free(text);
            text = NULL;
            if (!strcmp(file_type, "pdf") && ocr_available()) {
                char work[1300];
                int pages = 0;
                OcrCtx ctx = {c, id};
                snprintf(work, sizeof work, "%s/job_%lld_ocr", dir, id);
                text = ocr_pdf(pdf, work, &pages, ocr_progress, &ctx);
                if (job_cancelled(c, id)) {
                    free(text);
                    job_finish_cancelled(c, id);
                    return;
                }
            }
            if (!text) {
                job_fail(c, id, "no_text", ocr_available() ? "No readable text was found, even with OCR. Export a text PDF or CSV from your bank." : "No selectable text was found. The PDF may be a scan. Install Tesseract to read scans (see README), or export a text PDF or CSV.");
                return;
            }
            tlen = strlen(text);
            used_ocr = 1;
        }
    }
    int pages_total = 1;
    for (size_t i = 0; i < tlen; i++)
        if (text[i] == '\f') pages_total++;
    {
        size_t i = tlen;
        while (i && (text[i - 1] == ' ' || text[i - 1] == '\n' || text[i - 1] == '\r')) i--;
        if (i && text[i - 1] == '\f') pages_total--;
    }
    job_counts(c, id, 0, pages_total, 0, 0, 0);
    if (job_cancelled(c, id)) {
        free(text);
        job_finish_cancelled(c, id);
        return;
    }

    /* 2. parsing */
    job_set(c, id, "parsing", "parse", "Detecting the statement layout and reading transactions…");
    rows = (URow *)calloc(UNI_MAX_ROWS, sizeof(URow));
    if (!rows) {
        free(text);
        job_fail(c, id, "memory", "Not enough memory to parse this statement.");
        return;
    }
    UReport rep;
    memset(&rep, 0, sizeof rep);
    char provider[16] = "generic";
    const char *route = "generic parser";
    int n = -1, adapter_done = 0;
    uni_load_self_name(c);
    uni_lock();
    int fmt = fmt_detect(text);
    if (fmt) {
        char *work = (char *)malloc(tlen + 1), cur[4] = "", want[8];
        if (work) {
            UOpts opts = job_date_opts(order);
            memcpy(work, text, tlen + 1);
            n = fmt_parse(fmt, work, rows, UNI_MAX_ROWS, &rep, &opts, cur);
            free(work);
        }
        prefs_get("currency", want, sizeof want);
        if (n > 0 && cur[0] && strcmp(cur, want)) { /* never add another currency to the totals on our own */
            char m[300];
            snprintf(m, sizeof m, "This file is in %s but the ledger is in %s. Every row waits for review and no amount is converted.", cur, want);
            job_warn(c, id, m);
            for (int i = 0; i < n; i++) {
                rows[i].auto_ok = 0;
                if (rows[i].valid) snprintf(rows[i].reason, sizeof rows[i].reason, "The file is in %s, the ledger is in %s", cur, want);
            }
        }
        snprintf(provider, sizeof provider, "%s", fmt_label(fmt));
        route = "structured bank file";
        adapter_done = 1;
    } else if (uni_is_famx(text)) {
        long long fdep = 0, fwith = 0;
        int cnt = famx_parse(text, &fdep, &fwith);
        if (cnt > 0) {
            char msg[300];
            memset(&rep, 0, sizeof rep);
            snprintf(rep.provider, sizeof rep.provider, "famx");
            int good = uni_famx_check(text, cnt, fdep, fwith, &rep, msg, sizeof msg);
            n = uni_from_gp(rows, UNI_MAX_ROWS, 1);
            snprintf(rep.status, sizeof rep.status, "%s", good ? "reconciled" : "mismatch");
            rep.pages = pages_total;
            rep.detected = n;
            rep.sum_credit = gp_received;
            rep.sum_debit = gp_sent;
            snprintf(rep.notes, sizeof rep.notes, "%s", good ? "FamX header equation, transaction totals and every running balance reconcile." : msg);
            if (!good)
                for (int i = 0; i < n; i++) rows[i].auto_ok = 0;
            snprintf(provider, sizeof provider, "famx");
            route = "FamX adapter";
            adapter_done = 1;
        }
    } else if (uni_is_gpay(text)) {
        int cnt = gp_parse(text);
        if (cnt > 0) {
            long long hs = 0, hr = 0;
            int hok = gp_header_totals(text, &hs, &hr);
            memset(&rep, 0, sizeof rep);
            snprintf(rep.provider, sizeof rep.provider, "google_pay");
            n = uni_from_gp(rows, UNI_MAX_ROWS, 0);
            rep.pages = pages_total;
            rep.detected = n;
            rep.sum_credit = gp_received;
            rep.sum_debit = gp_sent;
            if (hok) {
                rep.has_hcredit = rep.has_hdebit = 1;
                rep.hdr_credit = hr;
                rep.hdr_debit = hs;
            }
            int match = hok && hs == gp_sent && hr == gp_received;
            snprintf(rep.status, sizeof rep.status, "%s", !hok ? "unverified" : match ? "reconciled"
                                                                                      : "mismatch");
            snprintf(rep.notes, sizeof rep.notes, "%s", !hok ? "Statement header totals were not found; gross sent/received could not be verified." : match ? "Gross sent and received match the statement header (UPI Lite top-ups excluded)."
                                                                                                                                                            : "Gross sent/received differ from the statement header: every record is held for review.");
            if (hok && !match)
                for (int i = 0; i < n; i++) rows[i].auto_ok = 0;
            snprintf(provider, sizeof provider, "google_pay");
            route = "Google Pay adapter";
            adapter_done = 1;
        }
    }
    uni_unlock();
    if (fmt && n <= 0) {
        free(text);
        free(rows);
        if (n == -2) job_fail(c, id, "too_many_rows", "More than 20,000 transactions were detected. Import a shorter date range.");
        else job_fail(c, id, "no_rows", "The file was recognised, but it contains no booked transactions. Nothing was saved.");
        return;
    }
    if (!adapter_done) {
        char *work = (char *)malloc(tlen + 1); /* the parser splits its input into lines in place */
        if (!work) {
            free(text);
            free(rows);
            job_fail(c, id, "memory", "Not enough memory to parse this statement.");
            return;
        }
        memcpy(work, text, tlen + 1);
        UOpts opts = job_date_opts(order);
        n = uni_parse_generic_opts(work, rows, UNI_MAX_ROWS, &rep, &opts);
        free(work);
        if (n > 0 && rep.yearless) job_warn(c, id, "The rows have no year. It was taken from the dates in the statement header; check the first and last rows.");
        if (n == -2) {
            free(text);
            free(rows);
            job_fail(c, id, "too_many_rows", "More than 20,000 transactions were detected. Import a shorter date range.");
            return;
        }
        if (n > 0) { uni_assign_identity(rows, n, "generic"); }
        pages_total = rep.pages > pages_total ? rep.pages : pages_total;
    }
    if (n > 0 && rep.date_ambiguous) job_warn(c, id, rep.dmy ? "Every date in this file fits both day/month and month/day. They were read as day/month. If that is wrong, undo this import, choose Month/day and import the file again." : "Every date in this file fits both day/month and month/day. They were read as month/day. If that is wrong, undo this import, choose Day/month and import the file again.");
    if (used_ocr) {
        job_warn(c, id, "This scan was read with OCR, which can mistake one digit for another. Every row waits for your review.");
        for (int i = 0; i < n; i++) {
            rows[i].auto_ok = 0;
            if (rows[i].valid) snprintf(rows[i].reason, sizeof rows[i].reason, rows[i].chain_ok ? "Read with OCR; the running balance agrees" : "Read with OCR: compare with the statement");
        }
        route = "OCR";
    }
    int valid_rows = 0;
    for (int i = 0; i < n; i++)
        if (rows[i].valid) valid_rows++;
    job_counts(c, id, pages_total, pages_total, n > 0 ? n : 0, 0, 0);
    if (job_cancelled(c, id)) {
        free(text);
        free(rows);
        job_finish_cancelled(c, id);
        return;
    }

    /* 2b. nothing recognised: AI-assisted extraction with source verification */
    if (valid_rows == 0) {
        if (!use_ai) {
            free(text);
            free(rows);
            job_fail(c, id, "no_rows", "No transactions were recognised in this layout and AI assistance was turned off. Nothing was saved.");
            return;
        }
        job_warn(c, id, "No parser recognised this layout; using AI-assisted extraction. Every value is checked against the source text and all rows go to review.");
        n = uni_ai_extract_rows(c, id, text, rows, UNI_MAX_ROWS);
        if (job_cancelled(c, id)) {
            free(text);
            free(rows);
            job_finish_cancelled(c, id);
            return;
        }
        if (n <= 0) {
            free(text);
            free(rows);
            job_fail(c, id, n < 0 ? "ai_unavailable" : "no_rows", n < 0 ? "No parser recognised this layout and the local AI is not available. Start the offline AI (Insights) and retry, or export a CSV. Nothing was saved." : "No transactions could be verified in this document. Nothing was saved.");
            return;
        }
        memset(&rep, 0, sizeof rep);
        snprintf(rep.provider, sizeof rep.provider, "generic");
        snprintf(rep.status, sizeof rep.status, "unverified");
        rep.pages = pages_total;
        rep.detected = n;
        snprintf(rep.notes, sizeof rep.notes, "AI-assisted extraction: values were matched to the source text but not reconciled against balances.");
        uni_assign_identity(rows, n, "ai");
        snprintf(provider, sizeof provider, "generic");
        route = "AI-assisted extraction";
    }

    /* 3. validate + commit (atomic) */
    job_set(c, id, "validating", "validate", "Validating dates, amounts and reconciliation…");
    if (job_cancelled(c, id)) {
        free(text);
        free(rows);
        job_finish_cancelled(c, id);
        return;
    }
    {
        char m[500];
        snprintf(m, sizeof m, "Saving %d transactions to SQLite in one transaction…", n);
        job_set(c, id, "committing", "commit", m);
    }
    UCommit res;
    if (!uni_commit(c, rows, n, provider, doc_hash, filename, id, &rep, &res)) {
        free(text);
        free(rows);
        job_fail(c, id, "commit_failed", "Database transaction failed and was rolled back. Nothing was saved. Retry the import.");
        return;
    }
    accounts_statement(c, account, res.batch_id, rows, n, &rep);
    {
        sqlite3_stmt *u = NULL;
        char rj[3000];
        uni_result_json(rj, sizeof rj, &res, &rep, provider, 0, route);
        if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET batch_id=?,provider=?,result=?,candidates=? WHERE id=?", -1, &u, 0) == SQLITE_OK) {
            sqlite3_bind_int64(u, 1, res.batch_id);
            sqlite3_bind_text(u, 2, provider, -1, SQLITE_STATIC);
            sqlite3_bind_text(u, 3, rj, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(u, 4, n);
            sqlite3_bind_int64(u, 5, id);
            sqlite3_step(u);
            sqlite3_finalize(u);
        }
    }
    free(text);
    free(rows);

    /* 4. optional AI categories for held rows; failures only add warnings */
    int categorized = 0;
    if (use_ai && (res.held > 0 || res.imported > 0)) uni_ai_categorize(c, id, res.batch_id, &categorized);
    else if (!use_ai && res.held > 0) job_warn(c, id, "AI assistance was turned off: held records keep category Other.");
    {
        sqlite3_stmt *u = NULL;
        char rj[3000];
        uni_result_json(rj, sizeof rj, &res, &rep, provider, categorized, route);
        if (sqlite3_prepare_v2(c, "UPDATE import_jobs SET result=? WHERE id=?", -1, &u, 0) == SQLITE_OK) {
            sqlite3_bind_text(u, 1, rj, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(u, 2, id);
            sqlite3_step(u);
            sqlite3_finalize(u);
        }
    }
    char done[400];
    snprintf(done, sizeof done, "Import complete: %d saved, %d held for review, %d already present.", res.imported, res.held, res.duplicates);
    job_set(c, id, "completed", "done", done);
    uni_remove_staging(id);
}

static void uni_worker(void *arg) {
    (void)arg;
    sqlite3 *c = NULL;
    if (sqlite3_open(data_path, &c) != SQLITE_OK) {
        return;
    }
    sqlite3_busy_timeout(c, 8000);
    sqlite3_exec(c, "PRAGMA foreign_keys=ON", NULL, NULL, NULL);
    db = c; /* this thread's connection, for helpers that use the thread-local db */
    for (;;) {
        long long id = 0;
        sqlite3_stmt *q = NULL;
        if (sqlite3_prepare_v2(c, "SELECT id FROM import_jobs WHERE state='queued' ORDER BY id LIMIT 1", -1, &q, 0) == SQLITE_OK) {
            if (sqlite3_step(q) == SQLITE_ROW) id = sqlite3_column_int64(q, 0);
        }
        if (q) sqlite3_finalize(q);
        if (id) {
            uni_job_busy = 1;
            job_process(c, id);
            uni_job_busy = 0;
        } else uni_sleep_ms(250);
    }
}
int uni_start_worker(void) {
    /* Restart recovery: anything that was mid-flight is either already committed or safely retryable. */
    execsql("UPDATE import_jobs SET state='completed',phase='done',message='Import finished; AI classification was interrupted by an application restart.',updated_at=strftime('%s','now') WHERE state IN ('extracting','parsing','validating','committing','interpreting') AND batch_id IS NOT NULL");
    execsql("UPDATE import_jobs SET state='failed',phase='failed',error_code='interrupted',message='The app was closed during this import. Nothing was partially saved. Press Retry to run it again.',updated_at=strftime('%s','now') WHERE state IN ('extracting','parsing','validating','committing','interpreting') AND batch_id IS NULL");
    if (!plat_thread(uni_worker, NULL)) return 0;
    return 1;
}

/* --------------------------------------------------------------- job APIs */
void uni_job_start_api(const char *body) {
    char filename[300], type[16], useai[16];
    field(body, "filename", filename, sizeof filename);
    field(body, "file_type", type, sizeof type);
    field(body, "use_ai", useai, sizeof useai);
    char order[16];
    field(body, "date_order", order, sizeof order);
    char acct[24];
    field(body, "account_id", acct, sizeof acct);
    if (strcmp(order, "dmy") && strcmp(order, "mdy")) strcpy(order, "auto");
    for (char *p = filename; *p; p++)
        if (*p == '/' || *p == '\\' || (unsigned char)*p < 32) *p = '_';
    if (!*filename) strcpy(filename, "statement");
    int use_ai = strcmp(useai, "false") && strcmp(useai, "0");
    if (uni_scalar(db, "SELECT COUNT(*) FROM import_jobs WHERE state IN ('queued','extracting','parsing','validating','committing','interpreting')") >= 3) {
        error("Three imports are already waiting. Let them finish or cancel one first.");
        return;
    }
    unsigned char *data = NULL;
    size_t dlen = 0;
    const char *ext;
    if (!strcmp(type, "pdf")) {
        char *enc = (char *)malloc(10 * 1024 * 1024 + 8);
        unsigned char *bytes = (unsigned char *)malloc(7 * 1024 * 1024 + 8);
        if (!enc || !bytes) {
            free(enc);
            free(bytes);
            error("Not enough memory for this upload.");
            return;
        }
        field(body, "base64", enc, 10 * 1024 * 1024);
        if (!decode64(enc, bytes, 7 * 1024 * 1024, &dlen) || dlen < 8 || memcmp(bytes, "%PDF-", 5)) {
            free(enc);
            free(bytes);
            error("Invalid PDF file, or the file exceeds 7 MB.");
            return;
        }
        free(enc);
        data = bytes;
        ext = "pdf";
    } else if (!strcmp(type, "txt")) {
        char *t = (char *)malloc(3u << 20);
        if (!t) {
            error("Not enough memory.");
            return;
        }
        field(body, "text", t, 3u << 20);
        dlen = strlen(t);
        if (dlen < 25) {
            free(t);
            error("No readable statement text was supplied.");
            return;
        }
        data = (unsigned char *)t;
        ext = "txt";
    } else {
        error("Unsupported import type.");
        return;
    }
    char hash[136];
    uni_sha512_hex(data, dlen, hash);
    char dir[1100], path[1300];
    uni_staging_dir(dir, sizeof dir);
    {
        char d2[1100];
        snprintf(d2, sizeof d2, "%s/data", root);
        uni_mkdir(d2);
    }
    uni_mkdir(dir);
    sqlite3_stmt *q = NULL;
    long long id = 0;
    if (sqlite3_prepare_v2(db, "INSERT INTO import_jobs(state,phase,message,filename,file_type,doc_hash,use_ai,updated_at,date_order,account_id) VALUES('queued','queued','Waiting for the import worker…',?,?,?,?,?,?,(SELECT id FROM accounts WHERE id=?))", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_text(q, 1, filename, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, type, -1, SQLITE_STATIC);
        sqlite3_bind_text(q, 3, hash, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(q, 4, use_ai);
        sqlite3_bind_int64(q, 5, (long long)time(NULL));
        sqlite3_bind_text(q, 6, order, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 7, atoll(acct));
        if (sqlite3_step(q) == SQLITE_DONE) id = sqlite3_last_insert_rowid(db);
    }
    if (q) sqlite3_finalize(q);
    if (!id) {
        free(data);
        error("Could not create the import job.");
        return;
    }
    snprintf(path, sizeof path, "%s/job_%lld.%s", dir, id, ext);
    FILE *f = fopen(path, "wb");
    int wrote = f && fwrite(data, 1, dlen, f) == dlen;
    if (f) fclose(f);
    free(data);
    if (!wrote) {
        job_fail(db, id, "staging_failed", "Could not write the private staging file in data/staging.");
        error("Could not stage the uploaded file.");
        return;
    }
    /* the first job that lands moves the Overview from "empty" to "processing" immediately */
    snprintf(response, sizeof response, "{\"ok\":true,\"job_id\":%lld,\"doc_hash\":\"%s\"}", id, hash);
    rp = strlen(response);
}
static void uni_job_json(sqlite3_stmt *q, int first) {
    char msg[800], warn[3000], fn[400], line[5600];
    esc((const char *)sqlite3_column_text(q, 3), msg, sizeof msg);
    esc((const char *)sqlite3_column_text(q, 14), warn, sizeof warn);
    esc((const char *)sqlite3_column_text(q, 5), fn, sizeof fn);
    const char *result = (const char *)sqlite3_column_text(q, 15);
    if (!result || !*result) result = "null";
    long long started = sqlite3_column_int64(q, 16), updated = sqlite3_column_int64(q, 17), now = (long long)time(NULL);
    const char *state = (const char *)sqlite3_column_text(q, 1);
    int active = strcmp(state, "completed") && strcmp(state, "failed") && strcmp(state, "cancelled");
    long long elapsed = started ? ((active ? now : updated) - started) : 0;
    if (elapsed < 0) elapsed = 0;
    snprintf(line, sizeof line, "%s{\"id\":%lld,\"state\":\"%s\",\"phase\":\"%s\",\"message\":\"%s\",\"filename\":\"%s\",\"file_type\":\"%s\",\"provider\":\"%s\",\"pages_done\":%d,\"pages_total\":%d,\"candidates\":%d,\"ai_done\":%d,\"ai_total\":%d,\"error_code\":\"%s\",\"warnings\":\"%s\",\"batch_id\":%lld,\"attempts\":%d,\"elapsed\":%lld,\"active\":%s,\"cancel_requested\":%d,\"result\":%s}",
             first ? "" : ",", sqlite3_column_int64(q, 0), state, sqlite3_column_text(q, 2), msg, fn, sqlite3_column_text(q, 6), sqlite3_column_text(q, 7),
             sqlite3_column_int(q, 8), sqlite3_column_int(q, 9), sqlite3_column_int(q, 10), sqlite3_column_int(q, 11), sqlite3_column_int(q, 12), sqlite3_column_text(q, 13), warn,
             sqlite3_column_int64(q, 18), sqlite3_column_int(q, 19), elapsed, active ? "true" : "false", sqlite3_column_int(q, 20), result);
    add(line);
}
void uni_job_list_api(void) {
    sqlite3_stmt *q = NULL;
    int i = 0;
    add("{\"jobs\":[");
    if (sqlite3_prepare_v2(db, "SELECT id,state,phase,message,0,filename,file_type,provider,pages_done,pages_total,candidates,ai_done,ai_total,error_code,warnings,result,started_at,updated_at,COALESCE(batch_id,0),attempts,cancel_requested FROM import_jobs WHERE state!='discarded' ORDER BY id DESC LIMIT 6", -1, &q, 0) == SQLITE_OK)
        while (sqlite3_step(q) == SQLITE_ROW) uni_job_json(q, !i++);
    if (q) sqlite3_finalize(q);
    char tail[160];
    snprintf(tail, sizeof tail, "],\"pending\":%d,\"active\":%d}", uni_scalar(db, "SELECT COUNT(*) FROM import_exceptions WHERE state='pending'"),
             uni_scalar(db, "SELECT COUNT(*) FROM import_jobs WHERE state IN ('queued','extracting','parsing','validating','committing','interpreting')"));
    add(tail);
}
void uni_job_simple_api(const char *body, const char *action) {
    char v[32];
    field(body, "job_id", v, sizeof v);
    long long id = atoll(v);
    if (id <= 0) {
        error("Select an import job.");
        return;
    }
    sqlite3_stmt *q = NULL;
    char state[24] = "";
    if (sqlite3_prepare_v2(db, "SELECT state FROM import_jobs WHERE id=?", -1, &q, 0) == SQLITE_OK) {
        sqlite3_bind_int64(q, 1, id);
        if (sqlite3_step(q) == SQLITE_ROW) snprintf(state, sizeof state, "%s", sqlite3_column_text(q, 0));
    }
    if (q) sqlite3_finalize(q);
    if (!*state) {
        error("Import job not found.");
        return;
    }
    int active = strcmp(state, "completed") && strcmp(state, "failed") && strcmp(state, "cancelled") && strcmp(state, "discarded");
    const char *sql = NULL;
    if (!strcmp(action, "cancel")) {
        if (!active) {
            error("This import is not running.");
            return;
        }
        sql = !strcmp(state, "queued") ? "UPDATE import_jobs SET state='cancelled',phase='cancelled',message='Import cancelled before it started. Nothing was saved.',cancel_requested=1,updated_at=strftime('%s','now') WHERE id=?"
                                       : "UPDATE import_jobs SET cancel_requested=1,message='Cancelling… waiting for the current step to finish.',updated_at=strftime('%s','now') WHERE id=?";
    } else if (!strcmp(action, "retry")) {
        if (strcmp(state, "failed") && strcmp(state, "cancelled")) {
            error("Only failed or cancelled imports can be retried.");
            return;
        }
        char dir[1100], p1[1300], p2[1300];
        uni_staging_dir(dir, sizeof dir);
        snprintf(p1, sizeof p1, "%s/job_%lld.pdf", dir, id);
        snprintf(p2, sizeof p2, "%s/job_%lld.txt", dir, id);
        FILE *a = fopen(p1, "rb"), *b = fopen(p2, "rb");
        int have = a || b;
        if (a) fclose(a);
        if (b) fclose(b);
        if (!have) {
            error("The staged file is no longer available. Select the statement again.");
            return;
        }
        sql = "UPDATE import_jobs SET state='queued',phase='queued',message='Queued for retry…',error_code='',warnings='',cancel_requested=0,pages_done=0,candidates=0,ai_done=0,ai_total=0,updated_at=strftime('%s','now') WHERE id=?";
    } else if (!strcmp(action, "discard")) {
        if (active) {
            error("Cancel the import before discarding it.");
            return;
        }
        uni_remove_staging(id);
        sql = "UPDATE import_jobs SET state='discarded' WHERE id=?";
    }
    if (!sql || sqlite3_prepare_v2(db, sql, -1, &q, 0) != SQLITE_OK) {
        error("Could not update the import job.");
        return;
    }
    sqlite3_bind_int64(q, 1, id);
    int rc = sqlite3_step(q);
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE) {
        error("Could not update the import job.");
        return;
    }
    ok();
}
