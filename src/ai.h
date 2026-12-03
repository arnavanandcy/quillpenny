/* AI server connection: settings, HTTP client, probe, chat */
#ifndef QP_AI_H
#define QP_AI_H
#include "platform.h"
extern char ai_host[64], ai_key[256];
extern _Atomic int ai_port, ai_context, ai_token_scale, ai_thinking_ok;
void ai_cfg_init(void);
const char *ai_host_snapshot(void);
int ai_has_key(void);
void ai_cfg_lock(void);
void ai_cfg_unlock(void);
int ai_is_local(void);
int ai_norm_host(const char *in, char *out, size_t cap);
int ai_key_ok(const char *k);
void ai_cfg_load(void);
int ai_cfg_save(void);
void ai_env_apply(void);
int ai_spawn_local(void);
int llama_chat_t(const char *payload, char *out, size_t cap, int *status, int timeout_s);
int ai_probe(char *model, size_t mcap);
int model_content(const char *json, char *out, size_t cap);
#endif
