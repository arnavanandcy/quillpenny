/* Platform layer: system headers, sockets, threads, mutexes and small OS helpers.
   Everything that differs between Windows (MinGW-w64) and POSIX (Linux, macOS) lives here or behind
   the functions declared in this file. Every .c file includes it first, through app.h. */
#ifndef QP_PLATFORM_H
#define QP_PLATFORM_H
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>
#include <stdatomic.h>
#ifndef _WIN32
#include <pthread.h>
#endif
#include "../vendor/sqlite3.h"
#include "version.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define CLOSE closesocket
typedef int socklen_t;
#else
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#define CLOSE close
#endif

/* Thread-local storage: each worker thread has its own copy (response buffer, database connection, parser scratch). */
#define TLS _Thread_local

/* Mutex and condition variable */
#ifdef _WIN32
typedef CRITICAL_SECTION plat_mutex_t;
typedef CONDITION_VARIABLE plat_cond_t;
#else
typedef pthread_mutex_t plat_mutex_t;
typedef pthread_cond_t plat_cond_t;
#endif
void plat_mutex_init(plat_mutex_t *m);
void plat_mutex_lock(plat_mutex_t *m);
void plat_mutex_unlock(plat_mutex_t *m);
void plat_cond_init(plat_cond_t *c);
void plat_cond_wait(plat_cond_t *c, plat_mutex_t *m);
void plat_cond_signal(plat_cond_t *c);

/* Starts a detached thread (8 MB stack: request handlers keep large buffers on the stack). Returns 1 on success. */
int plat_thread(void (*fn)(void *), void *arg);
void uni_sleep_ms(int ms);
void uni_mkdir(const char *path);

/* One global lock that keeps statement imports from running at the same time (see jobs.c and api.c). */
void uni_lock_init(void);
void uni_lock(void);
void uni_unlock(void);
#endif
