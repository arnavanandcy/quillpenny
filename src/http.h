/* HTTP server: request parsing, security checks, worker pool */
#ifndef QP_HTTP_H
#define QP_HTTP_H
#include "platform.h"
void http_serve(int listen_fd);
#endif
