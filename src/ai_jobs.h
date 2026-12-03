/* Background AI jobs: reports and statement interpretation */
#ifndef QP_AI_JOBS_H
#define QP_AI_JOBS_H
#include "platform.h"
extern _Atomic int uni_ai_busy_flag;
extern _Atomic int ai_job_state;
extern int ai_job_kind;
extern char ai_job_message[256];
extern char ai_job_result[65536];
int start_ai_job(const char *payload, int kind);
void ai_report_async(void);
void ai_extract_async(const char *body);
void ai_jobs_init(void);
int ai_job_snapshot(char *msg, size_t mcap, char *result, size_t rcap, int *kind);
#endif
