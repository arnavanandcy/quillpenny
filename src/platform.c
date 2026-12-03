/* Platform layer: threads, mutexes, sleeping and directories for Windows and POSIX. */
#include "platform.h"

#ifdef _WIN32
void plat_mutex_init(plat_mutex_t *m) { InitializeCriticalSection(m); }
void plat_mutex_lock(plat_mutex_t *m) { EnterCriticalSection(m); }
void plat_mutex_unlock(plat_mutex_t *m) { LeaveCriticalSection(m); }
void plat_cond_init(plat_cond_t *c) { InitializeConditionVariable(c); }
void plat_cond_wait(plat_cond_t *c, plat_mutex_t *m) { SleepConditionVariableCS(c, m, INFINITE); }
void plat_cond_signal(plat_cond_t *c) { WakeConditionVariable(c); }
typedef struct {
    void (*fn)(void *);
    void *arg;
} plat_start_t;
static DWORD WINAPI plat_trampoline(LPVOID p) {
    plat_start_t s = *(plat_start_t *)p;
    free(p);
    s.fn(s.arg);
    return 0;
}
int plat_thread(void (*fn)(void *), void *arg) {
    plat_start_t *s = (plat_start_t *)malloc(sizeof *s);
    if (!s) return 0;
    s->fn = fn;
    s->arg = arg;
    HANDLE h = CreateThread(NULL, 8u * 1024u * 1024u, plat_trampoline, s, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!h) {
        free(s);
        return 0;
    }
    CloseHandle(h);
    return 1;
}
void uni_sleep_ms(int ms) { Sleep((DWORD)ms); }
void uni_mkdir(const char *path) { CreateDirectoryA(path, NULL); }
#else
void plat_mutex_init(plat_mutex_t *m) { pthread_mutex_init(m, NULL); }
void plat_mutex_lock(plat_mutex_t *m) { pthread_mutex_lock(m); }
void plat_mutex_unlock(plat_mutex_t *m) { pthread_mutex_unlock(m); }
void plat_cond_init(plat_cond_t *c) { pthread_cond_init(c, NULL); }
void plat_cond_wait(plat_cond_t *c, plat_mutex_t *m) { pthread_cond_wait(c, m); }
void plat_cond_signal(plat_cond_t *c) { pthread_cond_signal(c); }
typedef struct {
    void (*fn)(void *);
    void *arg;
} plat_start_t;
static void *plat_trampoline(void *p) {
    plat_start_t s = *(plat_start_t *)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}
int plat_thread(void (*fn)(void *), void *arg) {
    plat_start_t *s = (plat_start_t *)malloc(sizeof *s);
    if (!s) return 0;
    s->fn = fn;
    s->arg = arg;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 8u * 1024u * 1024u);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    int rc = pthread_create(&t, &at, plat_trampoline, s);
    pthread_attr_destroy(&at);
    if (rc != 0) {
        free(s);
        return 0;
    }
    return 1;
}
void uni_sleep_ms(int ms) {
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}
void uni_mkdir(const char *path) {
    char cmd[1500];
    snprintf(cmd, sizeof cmd, "mkdir -p \"%s\"", path);
    if (system(cmd)) { /* ignore */
    }
}
#endif

/* uni_lock_init() must run once, before any other thread starts (main does it). */
static plat_mutex_t uni_mu_;
void uni_lock_init(void) { plat_mutex_init(&uni_mu_); }
void uni_lock(void) { plat_mutex_lock(&uni_mu_); }
void uni_unlock(void) { plat_mutex_unlock(&uni_mu_); }
