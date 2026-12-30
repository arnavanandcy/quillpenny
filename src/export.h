/* Data portability: CSV, JSON and Excel export; database backup and restore */
#ifndef QP_EXPORT_H
#define QP_EXPORT_H
#include "platform.h"
#define RESTORE_MAX (64L * 1024 * 1024)
/* Handles /api/export/<format>, /api/backup and /api/restore. body may hold binary data (len bytes). Returns 1 if handled. */
int export_api(const char *path, const char *method, const char *body, size_t len);
#endif
