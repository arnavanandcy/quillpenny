/* Runs a helper program (Poppler, Tesseract) without a shell */
#ifndef QP_PROC_H
#define QP_PROC_H
#include "platform.h"
/* dir: folder under runtime/ that holds the program on Windows; elsewhere the program is found through PATH.
   args: NULL-terminated, without the program name. Returns the exit code, -1 when it could not start, -2 on timeout. */
int proc_run(const char *dir, const char *prog, const char *const *args, int timeout_s);
#endif
