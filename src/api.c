/* The /api/ routes */
#include "app.h"

/* The chosen account; -1 when the request does not mention one (keep what is stored). */
static long long account_field(const char *body) {
    char v[24];
    field(body, "account_id", v, sizeof v);
    return *v ? atoll(v) : -1;
}
void api(const char *path, const char *method, const char *body, size_t len) {
    rp = 0;
    response[0] = 0;
    sqlite3_stmt *q = NULL;
    char a[8192], b[8192], c[8192], d[8192], e[8192], f[8192];
    if (prefs_api(path, method, body) || export_api(path, method, body, len) || ask_api(path, method, body) || accounts_api(path, method, body) || redact_api(path, method, body)) return;
    if ((!strcmp(path, "/api/gpay/page") || !strcmp(path, "/api/import/page")) && !strcmp(method, "POST")) {
        uni_page_api(body);
        return;
    }
    if ((!strcmp(path, "/api/gpay/bulk") || !strcmp(path, "/api/import/bulk")) && !strcmp(method, "POST")) {
        uni_bulk_api(body);
        return;
    }
    if ((!strcmp(path, "/api/gpay/import") || !strcmp(path, "/api/import/import")) && !strcmp(method, "POST")) {
        uni_lock();
        uni_load_self_name(db);
        gp_import_api(body);
        uni_unlock();
        return;
    }
    if ((!strcmp(path, "/api/gpay/batches") || !strcmp(path, "/api/import/batches")) && !strcmp(method, "GET")) {
        uni_batches_api();
        return;
    }
    if ((!strcmp(path, "/api/gpay/exceptions") || !strcmp(path, "/api/import/exceptions")) && !strcmp(method, "GET")) {
        uni_exceptions_api();
        return;
    }
    if ((!strcmp(path, "/api/gpay/resolve") || !strcmp(path, "/api/import/resolve")) && !strcmp(method, "POST")) {
        uni_resolve_api(body);
        return;
    }
    if ((!strcmp(path, "/api/gpay/undo") || !strcmp(path, "/api/import/undo")) && !strcmp(method, "POST")) {
        uni_undo_api(body);
        return;
    }
    if (!strcmp(path, "/api/job/start") && !strcmp(method, "POST")) {
        uni_job_start_api(body);
        return;
    }
    if (!strcmp(path, "/api/job/list") && !strcmp(method, "GET")) {
        uni_job_list_api();
        return;
    }
    if (!strcmp(path, "/api/job/cancel") && !strcmp(method, "POST")) {
        uni_job_simple_api(body, "cancel");
        return;
    }
    if (!strcmp(path, "/api/job/retry") && !strcmp(method, "POST")) {
        uni_job_simple_api(body, "retry");
        return;
    }
    if (!strcmp(path, "/api/job/discard") && !strcmp(method, "POST")) {
        uni_job_simple_api(body, "discard");
        return;
    }
    if ((!strcmp(path, "/api/gpay/suggest_batch") || !strcmp(path, "/api/import/suggest_batch")) && !strcmp(method, "POST")) {
        char records[2400], safe[4900], payload[7000];
        field(body, "records", records, sizeof records);
        if (!*records || strlen(records) > 2200) {
            error("Select a small classification batch.");
            return;
        }
        esc(records, safe, sizeof safe);
        snprintf(payload, sizeof payload, "{\"messages\":[{\"role\":\"system\",\"content\":\"Return ONLY a JSON array of objects with keys id (integer) and category (one of Food,Travel,Shopping,Bills,Entertainment,Education,Health,Other). Keep input IDs unchanged. Do not guess accounting type, amount or date. When uncertain use Other. No Markdown or reasoning.\"},{\"role\":\"user\",\"content\":\"%s\"}],\"temperature\":0,\"max_tokens\":350,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}", safe);
        if (!start_ai_job(payload, 3)) {
            error("Another AI request is active.");
            return;
        }
        add("{\"ok\":true,\"state\":\"running\"}");
        return;
    }
    if ((!strcmp(path, "/api/gpay/suggest") || !strcmp(path, "/api/import/suggest")) && !strcmp(method, "POST")) {
        char desc[512], safe[1200], payload[4000];
        field(body, "description", desc, sizeof desc);
        if (!*desc || strlen(desc) > 450) {
            error("Select one valid transaction description.");
            return;
        }
        esc(desc, safe, sizeof safe);
        snprintf(payload, sizeof payload, "{\"messages\":[{\"role\":\"system\",\"content\":\"Classify this payment description. Reply ONLY with one category from Food,Travel,Shopping,Bills,Entertainment,Education,Health,Other. If uncertain reply Other. Do not infer that incoming transfers are earnings. No explanation.\"},{\"role\":\"user\",\"content\":\"%s\"}],\"temperature\":0,\"max_tokens\":80,\"stream\":false,\"chat_template_kwargs\":{\"enable_thinking\":false}}", safe);
        if (!start_ai_job(payload, 3)) {
            error("Another AI request is active.");
            return;
        }
        add("{\"ok\":true,\"state\":\"running\"}");
        return;
    }
    if (!strcmp(path, "/api/pdf/extract") && !strcmp(method, "POST")) {
        pdf_extract_api(body);
        return;
    }
    if (!strcmp(path, "/api/ping") && !strcmp(method, "POST")) {
        life_last_ping = time(NULL);
        life_bye_at = 0;
        add("{\"ok\":true}");
        return;
    }
    if (!strcmp(path, "/api/bye") && !strcmp(method, "POST")) {
        life_bye_at = time(NULL);
        add("{\"ok\":true}");
        return;
    }
    if (!strcmp(path, "/api/quit") && !strcmp(method, "POST")) {
        life_bye_at = time(NULL) - LIFE_BYE_S;
        life_last_ping = life_bye_at - 1;
        uni_job_busy = 0;
        add("{\"ok\":true,\"message\":\"Shutting down.\"}");
        return;
    }
    if (!strcmp(path, "/api/ai/start") && !strcmp(method, "POST")) {
        if (!ai_is_local()) {
            char m[200];
            snprintf(m, sizeof m, "The AI server is set to %s:%d. Start it on that machine; this button only starts the local model.", ai_host_snapshot(), ai_port);
            error(m);
            return;
        }
        ai_env_apply();
        {
            char statepath[1200];
            snprintf(statepath, sizeof statepath, "%s/logs/ai-state.json", root);
            FILE *sf = fopen(statepath, "wb");
            if (sf) {
                fputs("{\"state\":\"starting\",\"message\":\"Launching local model runtime...\"}", sf);
                fclose(sf);
            }
        }
#ifdef _WIN32
        /* Fixed, local script path: no user input is interpolated into the command. */
        STARTUPINFOA si = {0};
        PROCESS_INFORMATION pi = {0};
        si.cb = sizeof(si);
        char command[] = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\\start_ai.ps1";
        if (CreateProcessA(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            add("{\"ok\":true,\"message\":\"Local model startup requested. Check status shortly.\"}");
        } else error("Could not start AI setup. Check that PowerShell and tools/start_ai.ps1 are available.");
#else
        if (ai_spawn_local()) add("{\"ok\":true,\"message\":\"Local model startup requested. Check status shortly.\"}");
        else error("tools/start_ai.sh was not found. Start llama-server yourself or restore that file.");
#endif
        return;
    }
    if (!strcmp(path, "/api/ai/status")) {
        char remote[4096];
        int status = 0;
        int pr = 0;
        char mid[256] = "";
        (void)remote;
        (void)status;
        pr = ai_probe(mid, sizeof mid);
        if (pr > 0) {
            if (pr == 2) {
                char mesc[600], out[900];
                esc(mid, mesc, sizeof mesc);
                snprintf(out, sizeof out, "{\"state\":\"ready\",\"message\":\"Local AI model is ready.\",\"model\":\"%s\"}", mesc);
                add(out);
            } else add("{\"state\":\"loading\",\"message\":\"Model runtime is responding; weights or context are still loading.\"}");
        } else {
            char statepath[1200], buf[2048] = {0}, stage[128], msg[256];
            snprintf(statepath, sizeof statepath, "%s/logs/ai-state.json", root);
            FILE *fp = fopen(statepath, "rb");
            if (fp) {
                size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
                buf[n] = 0;
                fclose(fp);
            }
            field(buf, "state", stage, sizeof stage);
            field(buf, "message", msg, sizeof msg);
            if (!strcmp(stage, "starting") || !strcmp(stage, "loading") || !strcmp(stage, "downloading")) {
                char em[512], json[768];
                esc(*msg ? msg : "Starting offline model...", em, sizeof em);
                snprintf(json, sizeof json, "{\"state\":\"loading\",\"message\":\"%s\"}", em);
                add(json);
            } else if (!strcmp(stage, "failed")) {
                char em[512], json[768];
                esc(*msg ? msg : "Model startup failed. Check logs/ai-runtime.log.", em, sizeof em);
                snprintf(json, sizeof json, "{\"state\":\"failed\",\"message\":\"%s\"}", em);
                add(json);
            } else if (ai_is_local()) add("{\"state\":\"unavailable\",\"message\":\"The AI is off. Everything else works without it. To use it, put a GGUF model in models/ and select Start offline AI in Insights.\"}");
            else {
                char um[300];
                snprintf(um, sizeof um, "{\"state\":\"unavailable\",\"message\":\"The AI server at %s:%d is not reachable. Check Settings, AI server.\"}", ai_host_snapshot(), ai_port);
                add(um);
            }
        }
        return;
    }
    if (!strcmp(path, "/api/ai/settings")) {
        if (!strcmp(method, "POST")) {
            char h[64], hn[64], pt[16], cx[16], k[260], ck[8];
            field(body, "host", h, sizeof h);
            field(body, "port", pt, sizeof pt);
            field(body, "context", cx, sizeof cx);
            field(body, "api_key", k, sizeof k);
            field(body, "clear_key", ck, sizeof ck);
            {
                char ts[8];
                field(body, "token_scale", ts, sizeof ts);
                if (*ts) {
                    int v = atoi(ts);
                    if (v != 1 && v != 2 && v != 4) {
                        error("Answer length must be 1, 2 or 4.");
                        return;
                    }
                    ai_cfg_lock();
                    ai_token_scale = v;
                    ai_cfg_unlock();
                }
            }
            if (!ai_norm_host(h, hn, sizeof hn)) {
                error("Enter localhost, 127.0.0.1 or an IPv4 address such as 192.168.1.20.");
                return;
            }
            int p = atoi(pt), c = atoi(cx);
            if (p < 1 || p > 65535) {
                error("The port must be between 1 and 65535.");
                return;
            }
            if (c < 2048 || c > 65536) {
                error("The context size must be between 2048 and 65536 tokens.");
                return;
            }
            if (*k && !ai_key_ok(k)) {
                error("The API key may only contain visible characters (no quotes or backslashes), up to 200 characters.");
                return;
            }
            ai_cfg_lock();
            snprintf(ai_host, sizeof ai_host, "%s", hn);
            ai_port = p;
            ai_context = c;
            ai_thinking_ok = 1;
            if (*k) snprintf(ai_key, sizeof ai_key, "%s", k);
            else if (!strcmp(ck, "1")) ai_key[0] = 0;
            int saved = ai_cfg_save();
            ai_cfg_unlock();
            if (!saved) {
                error("Could not save the AI settings.");
                return;
            }
            ok();
            return;
        }
        {
            char out[300];
            snprintf(out, sizeof out, "{\"host\":\"%s\",\"port\":%d,\"context\":%d,\"token_scale\":%d,\"has_key\":%s,\"local\":%s}", ai_host_snapshot(), ai_port, ai_context, ai_token_scale, ai_has_key() ? "true" : "false", ai_is_local() ? "true" : "false");
            add(out);
        }
        return;
    }
    if (!strcmp(path, "/api/ai/test") && !strcmp(method, "POST")) {
        char mid[256] = "", me[600], out[1000];
        int pr = ai_probe(mid, sizeof mid);
        esc(mid, me, sizeof me);
        snprintf(out, sizeof out, "{\"reachable\":%s,\"ready\":%s,\"model\":\"%s\",\"local\":%s}", pr > 0 ? "true" : "false", pr == 2 ? "true" : "false", me, ai_is_local() ? "true" : "false");
        add(out);
        return;
    }
    if (!strcmp(path, "/api/ai/generate") && !strcmp(method, "POST")) {
        ai_report_async();
        return;
    }
    if (!strcmp(path, "/api/ai/extract") && !strcmp(method, "POST")) {
        ai_extract_async(body);
        return;
    }
    if (!strcmp(path, "/api/ai/job")) {
        char rawmsg[256], msg[512], result[65536], raw[65536];
        int kind = 0;
        int st = ai_job_snapshot(rawmsg, sizeof rawmsg, raw, sizeof raw, &kind);
        esc(rawmsg, msg, sizeof msg);
        if (st == 2 && kind >= 2) {
            esc(raw, result, sizeof result);
            add("{\"state\":\"complete\",\"kind\":\"extract\",\"result\":\"");
            add(result);
            add("\",\"message\":\"");
            add(msg);
            add("\"}");
        } else {
            char buf[768];
            snprintf(buf, sizeof buf, "{\"state\":\"%s\",\"message\":\"%s\"}", st == 1 ? "running" : st == 2 ? "complete"
                                                                                                 : st == 3   ? "failed"
                                                                                                             : "idle",
                     msg);
            add(buf);
        }
        return;
    }
    if (!strcmp(path, "/api/health")) {
        add("{\"ok\":true,\"backend\":\"C11\",\"database\":\"SQLite\",\"version\":\"" QP_VERSION "\"}");
        return;
    }
    if (!strcmp(path, "/api/demo/remove") && !strcmp(method, "POST")) {
        if (!execsql("DELETE FROM transactions WHERE source='csv' AND notes='Fictional demonstration data'")) {
            error("The sample data could not be removed.");
            return;
        }
        snprintf(response, sizeof response, "{\"ok\":true,\"removed\":%d}", sqlite3_changes(db));
        rp = strlen(response);
        return;
    }
    if (!strcmp(path, "/api/profile")) {
        if (!strcmp(method, "POST")) {
            field(body, "nickname", a, sizeof a);
            if (!*a || strlen(a) > 80) {
                error("Enter a nickname of 1 to 80 characters.");
                return;
            }
            sqlite3_prepare_v2(db, "INSERT INTO profile(id,nickname,currency) VALUES(1,?,'INR') ON CONFLICT(id) DO UPDATE SET nickname=excluded.nickname", -1, &q, 0);
            sqlite3_bind_text(q, 1, a, -1, SQLITE_TRANSIENT);
            int rc = sqlite3_step(q);
            sqlite3_finalize(q);
            if (rc != SQLITE_DONE) {
                error("Could not save profile.");
                return;
            }
            ok();
            return;
        }
        sqlite3_prepare_v2(db, "SELECT nickname,currency FROM profile WHERE id=1", -1, &q, 0);
        if (sqlite3_step(q) == SQLITE_ROW) {
            esc((const char *)sqlite3_column_text(q, 0), a, sizeof a);
            prefs_get("currency", b, sizeof b);
            snprintf(response, sizeof response, "{\"exists\":true,\"nickname\":\"%s\",\"currency\":\"%s\"}", a, b);
        } else strcpy(response, "{\"exists\":false}");
        rp = strlen(response);
        sqlite3_finalize(q);
        return;
    }
    if (!strcmp(path, "/api/categories")) {
        add("{\"categories\":[");
        sqlite3_prepare_v2(db, "SELECT name FROM categories ORDER BY name", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            esc((const char *)sqlite3_column_text(q, 0), a, sizeof a);
            if (i++) add(",");
            add("\"");
            add(a);
            add("\"");
        }
        sqlite3_finalize(q);
        add("]}");
        return;
    }
    if (!strcmp(path, "/api/transactions") && !strcmp(method, "GET")) {
        /* The whole ledger: the dashboard periods and budget details are computed from these rows. */
        SBuf out = {0};
        sb_add(&out, "{\"transactions\":[");
        sqlite3_prepare_v2(db, "SELECT t.id,t.date,t.description,t.type,t.category,t.notes,t.amount_minor,t.source,COALESCE(" TX_ACCOUNT ",0) FROM transactions t ORDER BY t.date DESC,t.id DESC", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            static const char *const K[] = {"date", "description", "type", "category", "notes"};
            sb_addf(&out, "%s{\"id\":%lld", i++ ? "," : "", (long long)sqlite3_column_int64(q, 0));
            for (int k = 0; k < 5; k++) {
                sb_addf(&out, ",\"%s\":", K[k]);
                sb_json(&out, (const char *)sqlite3_column_text(q, k + 1));
            }
            sb_addf(&out, ",\"amount_minor\":%lld,\"source\":", (long long)sqlite3_column_int64(q, 6));
            sb_json(&out, (const char *)sqlite3_column_text(q, 7));
            sb_addf(&out, ",\"account_id\":%lld}", (long long)sqlite3_column_int64(q, 8));
        }
        sqlite3_finalize(q);
        sb_add(&out, "]}");
        if (out.failed) {
            sb_free(&out);
            error("Not enough memory to list the transactions.");
            return;
        }
        resp_take(&out, "application/json");
        return;
    }
    if (!strcmp(path, "/api/transactions") && !strcmp(method, "POST")) {
        field(body, "date", a, sizeof a);
        field(body, "description", b, sizeof b);
        field(body, "type", c, sizeof c);
        field(body, "category", d, sizeof d);
        field(body, "amount", e, sizeof e);
        field(body, "notes", f, sizeof f);
        int valid = 0;
        long long amt = money_minor(e, &valid);
        if (!valid || amt <= 0) {
            error("Amount must be a positive number with up to two decimal places.");
            return;
        }
        if (!valid_date(a)) {
            error("Enter a valid date in YYYY-MM-DD format.");
            return;
        }
        if (!*b || strlen(b) > 500) {
            error("Description must contain 1 to 500 characters.");
            return;
        }
        if (strcmp(c, "expense") && strcmp(c, "income") && strcmp(c, "transfer") && strcmp(c, "refund") && strcmp(c, "adjustment")) {
            error("Choose a valid transaction type.");
            return;
        }
        if (!*d) strcpy(d, "Other");
        sqlite3_prepare_v2(db, "INSERT INTO transactions(date,description,type,category,amount_minor,notes,account_id) VALUES(?,?,?,?,?,?,(SELECT id FROM accounts WHERE id=?))", -1, &q, 0);
        sqlite3_bind_text(q, 1, a, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, b, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 3, c, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 4, d, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 5, amt);
        sqlite3_bind_text(q, 6, f, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 7, account_field(body));
        int rc = sqlite3_step(q);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE) {
            fprintf(stderr, "SQLite: insert failed (%d): %s\n", rc, sqlite3_errmsg(db));
            error("Transaction could not be saved to the database.");
            return;
        }
        ok();
        return;
    }
    if (!strncmp(path, "/api/transactions/", 18) && !strcmp(method, "PUT")) {
        long long id = atoll(path + 18);
        field(body, "date", a, sizeof a);
        field(body, "description", b, sizeof b);
        field(body, "type", c, sizeof c);
        field(body, "category", d, sizeof d);
        field(body, "amount", e, sizeof e);
        field(body, "notes", f, sizeof f);
        int valid = 0;
        long long amt = money_minor(e, &valid);
        if (id <= 0 || !valid || amt <= 0 || !valid_date(a) || !*b || strlen(b) > 500 || (strcmp(c, "expense") && strcmp(c, "income") && strcmp(c, "transfer") && strcmp(c, "refund") && strcmp(c, "adjustment") && strcmp(c, "unspecified"))) {
            error("Check the date, description, transaction type and positive amount before saving.");
            return;
        }
        if (!*d) strcpy(d, "Other");
        if (sqlite3_prepare_v2(db, "UPDATE transactions SET date=?,description=?,type=?,category=?,amount_minor=?,notes=?,account_id=CASE WHEN ?8<0 THEN account_id ELSE (SELECT id FROM accounts WHERE id=?8) END WHERE id=?7", -1, &q, 0) != SQLITE_OK) {
            error("Database could not prepare the update.");
            return;
        }
        sqlite3_bind_text(q, 1, a, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, b, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 3, c, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 4, d, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 5, amt);
        sqlite3_bind_text(q, 6, f, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 7, id);
        sqlite3_bind_int64(q, 8, account_field(body));
        int rc = sqlite3_step(q);
        int changed = sqlite3_changes(db);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE || !changed) {
            error("Transaction not found or update failed.");
            return;
        }
        ok();
        return;
    }
    if (!strcmp(path, "/api/import/batch") && !strcmp(method, "POST")) {
        const char *start = strchr(body, '[');
        if (!start) {
            error("Expected a JSON array of transactions.");
            return;
        }
        if (!execsql("BEGIN IMMEDIATE")) {
            error("Database is busy. No records were imported.");
            return;
        }
        sqlite3_stmt *ins = NULL;
        int failed = 0, count = 0;
        if (sqlite3_prepare_v2(db, "INSERT INTO transactions(date,description,type,category,amount_minor,notes,source) VALUES(?,?,?,?,?,?,'csv')", -1, &ins, 0) != SQLITE_OK) failed = 1;
        const char *pos = start + 1;
        while (!failed && *pos) {
            while (isspace((unsigned char)*pos) || *pos == ',') pos++;
            if (*pos == ']') break;
            if (*pos != '{') {
                failed = 1;
                break;
            }
            const char *begin = pos;
            int quoted = 0, slash = 0, depth = 0;
            do {
                char ch = *pos++;
                if (quoted) {
                    if (slash) slash = 0;
                    else if (ch == '\\') slash = 1;
                    else if (ch == '"') quoted = 0;
                } else if (ch == '"') quoted = 1;
                else if (ch == '{') depth++;
                else if (ch == '}') depth--;
            } while (*pos && depth > 0);
            if (depth || quoted || pos - begin > 12000 || count >= 2000) {
                failed = 1;
                break;
            }
            char item[12001];
            memcpy(item, begin, (size_t)(pos - begin));
            item[pos - begin] = 0;
            field(item, "date", a, sizeof a);
            field(item, "description", b, sizeof b);
            field(item, "type", c, sizeof c);
            field(item, "category", d, sizeof d);
            field(item, "amount", e, sizeof e);
            field(item, "notes", f, sizeof f);
            int valid = 0;
            long long amt = money_minor(e, &valid);
            if (!valid || amt <= 0 || !valid_date(a) || !*b || strlen(b) > 500 || (strcmp(c, "expense") && strcmp(c, "income") && strcmp(c, "transfer") && strcmp(c, "refund") && strcmp(c, "adjustment") && strcmp(c, "unspecified"))) {
                failed = 1;
                break;
            }
            if (!*d) strcpy(d, "Other");
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
            sqlite3_bind_text(ins, 1, a, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 2, b, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 3, c, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 4, d, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins, 5, amt);
            sqlite3_bind_text(ins, 6, f, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(ins) != SQLITE_DONE) {
                failed = 1;
                break;
            }
            count++;
        }
        if (ins) sqlite3_finalize(ins);
        if (!count) failed = 1;
        if (failed) {
            execsql("ROLLBACK");
            error("Import rejected: one or more records are invalid. No transactions were saved. Check the preview and retry.");
            return;
        }
        if (!execsql("COMMIT")) {
            execsql("ROLLBACK");
            error("Import could not be committed. No records were saved.");
            return;
        }
        snprintf(response, sizeof response, "{\"ok\":true,\"imported\":%d}", count);
        rp = strlen(response);
        return;
    }
    if (!strncmp(path, "/api/transactions/", 18) && !strcmp(method, "DELETE")) {
        long long id = atoll(path + 18);
        if (id <= 0) {
            error("Invalid transaction ID.");
            return;
        }
        sqlite3_prepare_v2(db, "DELETE FROM transactions WHERE id=?", -1, &q, 0);
        sqlite3_bind_int64(q, 1, id);
        int rc = sqlite3_step(q);
        int changed = sqlite3_changes(db);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE || !changed) {
            error("Transaction was not found or could not be deleted.");
            return;
        }
        ok();
        return;
    }
    if (!strcmp(path, "/api/analytics")) {
        long long income = 0, expense = 0, refund = 0, transfer = 0;
        sqlite3_prepare_v2(db, "SELECT type,COALESCE(SUM(amount_minor),0) FROM transactions GROUP BY type", -1, &q, 0);
        while (sqlite3_step(q) == SQLITE_ROW) {
            const char *t = (const char *)sqlite3_column_text(q, 0);
            long long v = sqlite3_column_int64(q, 1);
            if (!strcmp(t, "income")) income = v;
            else if (!strcmp(t, "expense")) expense = v;
            else if (!strcmp(t, "refund")) refund = v;
            else if (!strcmp(t, "transfer")) transfer = v;
        }
        sqlite3_finalize(q);
        char s[512];
        snprintf(s, sizeof s, "{\"income\":%lld,\"expenses\":%lld,\"refunds\":%lld,\"transfers\":%lld,\"net\":%lld,\"categories\":[", income, expense, refund, transfer, income - expense + refund);
        add(s);
        sqlite3_prepare_v2(db, "SELECT category,SUM(amount_minor) FROM transactions WHERE type='expense' GROUP BY category ORDER BY SUM(amount_minor) DESC", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (i++) add(",");
            esc((const char *)sqlite3_column_text(q, 0), a, sizeof a);
            snprintf(s, sizeof s, "{\"category\":\"%s\",\"amount\":%lld}", a, sqlite3_column_int64(q, 1));
            add(s);
        }
        sqlite3_finalize(q);
        add("],\"months\":[");
        sqlite3_prepare_v2(db, "SELECT substr(date,1,7),SUM(CASE WHEN type='expense' THEN amount_minor ELSE 0 END),SUM(CASE WHEN type='income' THEN amount_minor ELSE 0 END) FROM transactions WHERE type IN ('expense','income') GROUP BY substr(date,1,7) ORDER BY 1 DESC LIMIT 12", -1, &q, 0);
        i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (i++) add(",");
            snprintf(s, sizeof s, "{\"month\":\"%s\",\"expenses\":%lld,\"income\":%lld}", sqlite3_column_text(q, 0), sqlite3_column_int64(q, 1), sqlite3_column_int64(q, 2));
            add(s);
        }
        sqlite3_finalize(q);
        add("]}");
        return;
    }
    if (!strcmp(path, "/api/budgets") && !strcmp(method, "GET")) {
        add("{\"budgets\":[");
        sqlite3_prepare_v2(db, "SELECT b.id,b.month,b.category,b.limit_minor,COALESCE((SELECT SUM(t.amount_minor) FROM transactions t WHERE t.category=b.category AND t.type='expense' AND substr(t.date,1,7)=b.month),0) FROM budgets b ORDER BY b.month DESC,b.category", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (i++) add(",");
            esc((const char *)sqlite3_column_text(q, 2), a, sizeof a);
            char s[512];
            snprintf(s, sizeof s, "{\"id\":%d,\"month\":\"%s\",\"category\":\"%s\",\"limit\":%lld,\"spent\":%lld}", sqlite3_column_int(q, 0), sqlite3_column_text(q, 1), a, sqlite3_column_int64(q, 3), sqlite3_column_int64(q, 4));
            add(s);
        }
        sqlite3_finalize(q);
        add("]}");
        return;
    }
    if (!strcmp(path, "/api/budgets") && !strcmp(method, "POST")) {
        field(body, "month", a, sizeof a);
        field(body, "category", b, sizeof b);
        field(body, "amount", c, sizeof c);
        int v = 0;
        long long amt = money_minor(c, &v);
        if (strlen(a) != 7 || a[4] != '-' || !v || amt <= 0 || !*b) {
            error("Enter a month, category and positive budget amount.");
            return;
        }
        sqlite3_prepare_v2(db, "INSERT INTO budgets(month,category,limit_minor) VALUES(?,?,?) ON CONFLICT(month,category) DO UPDATE SET limit_minor=excluded.limit_minor", -1, &q, 0);
        sqlite3_bind_text(q, 1, a, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, b, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(q, 3, amt);
        int rc = sqlite3_step(q);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE) {
            error("Could not save budget.");
            return;
        }
        ok();
        return;
    }
    if (!strcmp(path, "/api/rules") && !strcmp(method, "GET")) {
        add("{\"rules\":[");
        sqlite3_prepare_v2(db, "SELECT id,keyword,category FROM rules ORDER BY id DESC", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (i++) add(",");
            esc((const char *)sqlite3_column_text(q, 1), a, sizeof a);
            esc((const char *)sqlite3_column_text(q, 2), b, sizeof b);
            char s[1024];
            snprintf(s, sizeof s, "{\"id\":%d,\"keyword\":\"%s\",\"category\":\"%s\"}", sqlite3_column_int(q, 0), a, b);
            add(s);
        }
        sqlite3_finalize(q);
        add("]}");
        return;
    }
    if (!strcmp(path, "/api/rules") && !strcmp(method, "POST")) {
        field(body, "keyword", a, sizeof a);
        field(body, "category", b, sizeof b);
        if (!*a || !*b || strlen(a) > 120) {
            error("Enter a keyword and category.");
            return;
        }
        sqlite3_prepare_v2(db, "INSERT INTO rules(keyword,category) VALUES(?,?)", -1, &q, 0);
        sqlite3_bind_text(q, 1, a, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, b, -1, SQLITE_TRANSIENT);
        int rc = sqlite3_step(q);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE) {
            error("Could not save rule.");
            return;
        }
        ok();
        return;
    }
    if (!strcmp(path, "/api/insights/local") && !strcmp(method, "POST")) {
        long long income = 0, expenses = 0, refunds = 0;
        sqlite3_prepare_v2(db, "SELECT type,COALESCE(SUM(amount_minor),0) FROM transactions GROUP BY type", -1, &q, 0);
        while (sqlite3_step(q) == SQLITE_ROW) {
            const char *t = (const char *)sqlite3_column_text(q, 0);
            long long v = sqlite3_column_int64(q, 1);
            if (!strcmp(t, "income")) income = v;
            else if (!strcmp(t, "expense")) expenses = v;
            else if (!strcmp(t, "refund")) refunds = v;
        }
        sqlite3_finalize(q);
        if (!income && !expenses && !refunds) {
            error("Add financial transactions before generating a report.");
            return;
        }
        char report[4096], cur[16], t1[48], t2[48], t3[48], t4[48];
        prefs_get("currency", cur, sizeof cur);
        money_text(t1, sizeof t1, cur, income);
        money_text(t2, sizeof t2, cur, expenses);
        money_text(t3, sizeof t3, cur, refunds);
        money_text(t4, sizeof t4, cur, income - expenses + refunds);
        snprintf(report, sizeof report, "FINANCIAL SNAPSHOT (DETERMINISTIC C REPORT)\n\nTotal recorded income: %s\nTotal recorded expenses: %s\nRefunds: %s\nNet cash flow: %s\n\nThese values were calculated directly from SQLite records by the C engine. Transfers are excluded from income and expense totals. This is not a generative AI report.", t1, t2, t3, t4);
        sqlite3_prepare_v2(db, "INSERT INTO reports(period,body) VALUES('All time',?)", -1, &q, 0);
        sqlite3_bind_text(q, 1, report, -1, SQLITE_TRANSIENT);
        int rc = sqlite3_step(q);
        sqlite3_finalize(q);
        if (rc != SQLITE_DONE) {
            error("Could not save the local report.");
            return;
        }
        ok();
        return;
    }
    if (!strcmp(path, "/api/reports")) {
        add("{\"reports\":[");
        sqlite3_prepare_v2(db, "SELECT id,period,body,created_at FROM reports ORDER BY id DESC LIMIT 30", -1, &q, 0);
        int i = 0;
        while (sqlite3_step(q) == SQLITE_ROW) {
            if (i++) add(",");
            esc((const char *)sqlite3_column_text(q, 2), a, sizeof a);
            char s[16000];
            snprintf(s, sizeof s, "{\"id\":%d,\"period\":\"%s\",\"body\":\"%s\",\"created\":\"%s\"}", sqlite3_column_int(q, 0), sqlite3_column_text(q, 1), a, sqlite3_column_text(q, 3));
            add(s);
        }
        sqlite3_finalize(q);
        add("]}");
        return;
    }
    error("This operation is not available in this build.");
}
