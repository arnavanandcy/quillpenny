/* Runs a helper program (Poppler, Tesseract) without a shell, so file names are never interpreted */
#include "app.h"
#ifndef _WIN32
#include <spawn.h>
extern char **environ;
#endif

int proc_run(const char *dir, const char *prog, const char *const *args, int timeout_s) {
#ifdef _WIN32
    char exe[1400], cmd[8000];
    int n = snprintf(exe, sizeof exe, "%s\\runtime\\%s\\%s.exe", root, dir, prog);
    if (n < 0 || (size_t)n >= sizeof exe) return -1;
    n = snprintf(cmd, sizeof cmd, "\"%s\"", exe);
    for (int i = 0; args[i] && n > 0 && (size_t)n < sizeof cmd; i++) {
        if (strchr(args[i], '"')) return -1; /* not a valid character in Windows file names */
        n += snprintf(cmd + n, sizeof cmd - (size_t)n, " \"%s\"", args[i]);
    }
    if (n < 0 || (size_t)n >= sizeof cmd) return -1;
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof si;
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return -1;
    DWORD wait = WaitForSingleObject(pi.hProcess, (DWORD)timeout_s * 1000), code = 1;
    if (wait == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
    else GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait == WAIT_TIMEOUT ? -2 : (int)code;
#else
    (void)dir;
    char *argv[32];
    int n = 0;
    argv[n++] = (char *)prog;
    for (int i = 0; args[i] && n < 31; i++) argv[n++] = (char *)args[i];
    argv[n] = NULL;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    int rc = posix_spawnp(&pid, prog, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc) return -1;
    int st = 0;
    for (long waited = 0;; waited += 50) {
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) break;
        if (r < 0) return -1;
        if (waited > timeout_s * 1000L) {
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
            return -2;
        }
        uni_sleep_ms(50);
    }
    if (!WIFEXITED(st)) return -1;
    return WEXITSTATUS(st) == 127 ? -1 : WEXITSTATUS(st);
#endif
}
