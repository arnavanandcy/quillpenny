/* Program entry point */
#include "app.h"

int main(int argc, char **argv) {
    if (argc > 1) snprintf(root, sizeof root, "%s", argv[1]);
    if (argc > 2) snprintf(data_path, sizeof data_path, "%s", argv[2]);
    if (argc > 3) server_port = atoi(argv[3]);
    {
        unsigned char rb[32];
        if (!secure_random(rb, sizeof rb)) {
            fprintf(stderr, "Could not get secure random bytes for the session token.\n");
            return 1;
        }
        for (int i = 0; i < 32; i++) snprintf(token + 2 * i, 3, "%02x", rb[i]);
    }
    if (!initdb()) {
        fprintf(stderr, "Could not initialize SQLite at %s\n", data_path);
        return 1;
    }
    uni_lock_init();
    ai_cfg_init();
    ai_jobs_init();
    ai_cfg_load();
    if (!uni_migrate()) fprintf(stderr, "WARNING: import schema migration reported a problem.\n");
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#else
    signal(SIGPIPE, SIG_IGN); /* a browser that disconnects mid-response must not kill the server */
#endif
    int s = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        perror("socket");
        return 1;
    }
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)server_port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof opt);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(s, 16) != 0) {
        fprintf(stderr, "Could not start local server on port %d. Another instance may be running.\n", server_port);
        return 1;
    }
    if (!uni_start_worker()) fprintf(stderr, "WARNING: import worker could not start; statement imports are unavailable.\n");
    life_start();
    printf("Quillpenny " QP_VERSION " ready: http://127.0.0.1:%d/?token=%s\n", server_port, token);
    fflush(stdout);
#ifdef _WIN32
    char launch_url[256];
    snprintf(launch_url, sizeof launch_url, "http://127.0.0.1:%d/?token=%s", server_port, token);
    ShellExecuteA(NULL, "open", launch_url, NULL, NULL, SW_SHOWNORMAL);
#endif
    db_close_thread(); /* the main thread only accepts connections; each worker opens its own connection */
    http_serve(s);
    return 0;
}
