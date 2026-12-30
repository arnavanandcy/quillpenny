/* App preferences: currency, locale, language, theme, default date order, first-run flag */
#ifndef QP_PREFS_H
#define QP_PREFS_H
#include "platform.h"
/* Handles GET/POST /api/prefs. Returns 1 if the path was handled. */
int prefs_api(const char *path, const char *method, const char *body);
/* Reads one preference into out (falls back to the default). */
void prefs_get(const char *key, char *out, size_t cap);
#endif
