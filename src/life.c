/* Lifecycle: stop the app and the local model when the browser is gone */
#include "app.h"

/* V7.9.1 lifecycle: the app and the local model must not outlive the browser tab.
   - UI posts /api/ping every ~15 s. If pings stop (tab/browser closed) for LIFE_GRACE_S, or the page says
     goodbye and no ping returns within LIFE_BYE_S, the server stops llama-server and exits (CMD window closes).
   - Shutdown is deferred while an import or AI call is running.
   - llama-server PID is recorded by tools/start_ai.ps1 (Windows) or tools/start_ai.sh (Linux, macOS) in logs/llama.pid; stale servers are killed at startup. */
#define LIFE_GRACE_S 240
#define LIFE_BYE_S 12
_Atomic time_t life_last_ping = 0, life_bye_at = 0;

static void life_kill_llama(void) {
#ifdef _WIN32
    char pidpath[1200], cmd[256];
    snprintf(pidpath, sizeof pidpath, "%s/logs/llama.pid", root);
    FILE *f = fopen(pidpath, "rb");
    if (f) {
        long pid = 0;
        if (fscanf(f, "%ld", &pid) == 1 && pid > 0) {
            snprintf(cmd, sizeof cmd, "taskkill /PID %ld /T /F >nul 2>nul", pid);
            system(cmd);
        }
        fclose(f);
        remove(pidpath);
    }
    system("taskkill /IM llama-server.exe /T /F >nul 2>nul");
    {
        char sp[1200];
        snprintf(sp, sizeof sp, "%s/logs/ai-state.json", root);
        FILE *s = fopen(sp, "wb");
        if (s) {
            fputs("{\"state\":\"stopped\",\"message\":\"Local model stopped.\"}", s);
            fclose(s);
        }
    }
#else
    char pidpath[1200];
    snprintf(pidpath, sizeof pidpath, "%s/logs/llama.pid", root);
    FILE *f = fopen(pidpath, "rb");
    if (f) {
        long pid = 0;
        if (fscanf(f, "%ld", &pid) == 1 && pid > 1) {
            /* The pid file may be stale and the number reused: only stop a process that is really llama-server. */
            char cmd[96], name[256] = "";
            snprintf(cmd, sizeof cmd, "ps -p %ld -o args= 2>/dev/null", pid);
            FILE *pp = popen(cmd, "r");
            if (pp) {
                if (!fgets(name, sizeof name, pp)) name[0] = 0;
                pclose(pp);
            }
            if (strstr(name, "llama")) kill((pid_t)pid, SIGTERM);
        }
        fclose(f);
        remove(pidpath);
        char sp[1200];
        snprintf(sp, sizeof sp, "%s/logs/ai-state.json", root);
        FILE *s = fopen(sp, "wb");
        if (s) {
            fputs("{\"state\":\"stopped\",\"message\":\"Local model stopped.\"}", s);
            fclose(s);
        }
    }
#endif
}
static void life_shutdown(const char *why) {
    printf("[QUILLPENNY] %s. Stopping local model and exiting.\n", why);
    fflush(stdout);
    life_kill_llama();
    exit(0);
}
static void life_watchdog(void *arg) {
    (void)arg;
    while (1) {
        uni_sleep_ms(2000);
        if (!life_last_ping) continue; /* no page has ever connected: stay up (manual API use/tests) */
        if (uni_job_busy || ai_job_state == 1 || uni_ai_busy_flag) continue;
        time_t now = time(NULL);
        if (life_bye_at && now - life_bye_at >= LIFE_BYE_S && life_last_ping <= life_bye_at) life_shutdown("Browser closed");
        if (now - life_last_ping >= LIFE_GRACE_S) life_shutdown("No browser activity");
    }
}
void life_start(void) {
    life_kill_llama(); /* clear any orphan from a previous run */
    plat_thread(life_watchdog, NULL);
}
