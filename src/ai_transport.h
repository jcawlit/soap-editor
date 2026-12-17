/* ai_transport.h — one streamed request to the model, through curl.
 *
 * curl gets the address and the key on a pipe (--config /dev/fd/3) and the
 * request on stdin, so neither shows up in its arguments or in a file.
 */
#ifndef SOAP_AI_TRANSPORT_H
#define SOAP_AI_TRANSPORT_H

#include "ai_chat.h"
#include "ai_config.h"
#include "ai_proc.h"
#include "ai_sse.h"

/* The one place where text leaves and enters. Zeroed = pass through. */
typedef struct {
    void *ctx;
    /* Change the request just before it is sent (:ai inspect shows the
     * result). -1 with `err` set stops it. */
    int (*before_send)(void *ctx, AiStrBuf *payload, char *err, size_t err_sz);
    /* Turn a piece of the answer into what is shown and kept. It may hold
     * text back and add it later. -1 gives the answer up. What the model
     * thinks does not come through here: it has to go back unchanged. */
    int (*after_delta)(void *ctx, const char *in, size_t in_len, AiStrBuf *out);
} AiMiddleware;

typedef struct {
    AiProc proc;
    AiSse sse;
    AiStrBuf log;      /* curl's stderr: its errors, then "http 200" */
    size_t got;        /* bytes of the answer so far */
} AiTransport;

/* The request for this conversation, as it will be sent. 0, or -1 with err. */
int ai_request_build(const AiMiddleware *mw, const AiConfig *conf, const AiChat *chat,
                     const AiExtras *x, AiStrBuf *out, char *err, size_t err_sz);
/* Pass a delta on to `out`, through after_delta if there is one. 0 or -1. */
int ai_request_delta(const AiMiddleware *mw, const char *in, size_t len, AiStrBuf *out);

#define AI_ANTHROPIC_VERSION "2023-06-01"
const char *ai_api_path(AiApi api); /* what goes behind base_url */
const char *ai_api_auth(AiApi api); /* the header for the key, up to the key */

/* curl's config file: address, headers, limits. It holds the key: wipe it.
 * `key` may be NULL. 0, or -1 with err (which never repeats the key). */
int ai_curl_config(const AiConfig *conf, const char *key, AiStrBuf *out, char *err,
                   size_t err_sz);

/* Start it. Reads the key from the environment and takes `payload`. */
int ai_transport_start(AiTransport *t, const char *curl, const AiConfig *conf,
                       AiStrBuf *payload, char *err, size_t err_sz);
/* Its pipes are ready: move what can be moved; fn gets the answer. `ready`
 * says which: stdin, stdout, stderr. Returns 1 if anything arrived. */
int ai_transport_pump(AiTransport *t, const int ready[3], AiEventFn fn, void *ctx);
/* Once curl is gone: what went wrong, as one line; empty if nothing did. */
void ai_transport_error(const AiTransport *t, AiStrBuf *out);
void ai_transport_free(AiTransport *t);  /* stops curl if it still runs */

#endif
