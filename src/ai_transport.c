/* ai_transport.c — send a request with curl and read the answer. See
 * ai_transport.h. */
#include "ai_transport.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PUMP_MAX 65536 /* read at most this much at a time: keys stay quick */
#define LOG_MAX 8192   /* kept of curl's stderr: the end, where the status is */

/* ---- what is sent ------------------------------------------------------------------- */

int ai_request_build(const AiMiddleware *mw, const AiConfig *conf, const AiChat *chat,
                     const AiExtras *x, AiStrBuf *out, char *err, size_t err_sz)
{
    ai_chat_request(chat, conf, x, out);
    if (!out->oom && mw->before_send && mw->before_send(mw->ctx, out, err, err_sz) < 0)
        return -1;
    if (out->oom) {
        snprintf(err, err_sz, "Out of memory");
        return -1;
    }
    return 0;
}

int ai_request_delta(const AiMiddleware *mw, const char *in, size_t len, AiStrBuf *out)
{
    if (mw->after_delta)
        return mw->after_delta(mw->ctx, in, len, out);
    ai_strbuf_add(out, in, len);
    return 0;
}

const char *ai_api_path(AiApi api)
{
    return api == AI_API_ANTHROPIC ? "/messages" : "/chat/completions";
}

const char *ai_api_auth(AiApi api)
{
    return api == AI_API_ANTHROPIC ? "x-api-key: " : "Authorization: Bearer ";
}

/* name = "value" in curl's config syntax. -1 if it has control characters:
 * a line break could smuggle in another option or header. */
static int put_option(AiStrBuf *out, const char *name, const char *prefix, const char *value)
{
    ai_strbuf_printf(out, "%s = \"%s", name, prefix);
    for (const char *p = value; *p; p++) {
        if (iscntrl((unsigned char)*p))
            return -1;
        if (*p == '"' || *p == '\\')
            ai_strbuf_add(out, "\\", 1);
        ai_strbuf_add(out, p, 1);
    }
    ai_strbuf_puts(out, "\"\n");
    return 0;
}

int ai_curl_config(const AiConfig *conf, const char *key, AiStrBuf *out, char *err,
                   size_t err_sz)
{
    char url[sizeof conf->base_url + 32];
    int anthropic = conf->api == AI_API_ANTHROPIC;
    snprintf(url, sizeof url, "%s%s", conf->base_url, ai_api_path(conf->api));
    if (key && !ai_config_key_is_safe(conf)) {
        snprintf(err, err_sz, "Not sending the key over http:// (use https://, or no key)");
        return -1;
    }
    /* At its full size from the start: growing would leave copies of the key
     * behind in freed memory. */
    ai_strbuf_reserve(out, AI_PROC_SECRET_MAX);
    int bad = put_option(out, "url", "", url);
    bad |= put_option(out, "header", "", "Content-Type: application/json");
    if (anthropic)
        bad |= put_option(out, "header", "", "anthropic-version: " AI_ANTHROPIC_VERSION);
    if (key && put_option(out, "header", ai_api_auth(conf->api), key) < 0) {
        snprintf(err, err_sz, "$%s has a line break or control character in it",
                 conf->api_key_env);
        return -1;
    }
    ai_strbuf_puts(out, "header = \"Expect:\"\n" /* do not wait for "100 Continue" */
                        "proto = \"=http,https\"\n"
                        "globoff\n"              /* [::1] is an address, not a pattern */
                        "connect-timeout = 15\n"
                        "speed-limit = 1\n"      /* give up after 2 minutes of silence */
                        "speed-time = 120\n");
    if (conf->proxy_url[0]) {
        bad |= put_option(out, "proxy", "", conf->proxy_url);
        ai_strbuf_puts(out, "noproxy = \"\"\n"); /* $NO_PROXY must not go around it */
    }
    if (bad || out->oom || out->len > AI_PROC_SECRET_MAX) {
        snprintf(err, err_sz, "The address, key and proxy are too long or malformed");
        return -1;
    }
    return 0;
}

int ai_transport_start(AiTransport *t, const char *curl, const AiConfig *conf,
                       AiStrBuf *payload, char *err, size_t err_sz)
{
    const char *var = conf->api_key_env, *key = var[0] ? getenv(var) : NULL;
    if (var[0] && (!key || !key[0])) {
        snprintf(err, err_sz, "$%s is not set (no key needed? leave api_key_env empty)", var);
        return -1;
    }
    AiStrBuf secret = { 0 }; /* wiped below */
    char *argv[] = { (char *)curl, "-q" /* no ~/.curlrc; must come first */, "-sS", "-N",
                     "--config", AI_PROC_SECRET_PATH, "--data-binary", "@-",
                     "--write-out", "%{stderr}http %{http_code}\n", NULL };
    AiSpawn s = { .argv = argv, .input = payload, .secret = &secret,
                  .drop_env = var[0] ? var : NULL };
    *t = (AiTransport){ 0 };
    int rc = ai_curl_config(conf, key, &secret, err, err_sz);
    if (rc == 0 && (rc = ai_proc_start(&t->proc, &s)) < 0)
        snprintf(err, err_sz, "Cannot start curl: %s", strerror(errno));
    ai_strbuf_wipe(&secret);
    return rc;
}

/* ---- what comes back ------------------------------------------------------------------- */

static int read_answer(AiTransport *t, AiEventFn fn, void *ctx)
{
    char buf[8192];
    int any = 0;
    for (size_t got = 0; got < PUMP_MAX && t->proc.out >= 0;) {
        ssize_t n = ai_proc_read(&t->proc.out, buf, sizeof buf);
        if (n < 0)
            ai_sse_end(&t->sse, fn, ctx);
        if (n <= 0)
            break;
        ai_sse_feed(&t->sse, buf, (size_t)n, fn, ctx);
        got += (size_t)n;
        t->got += (size_t)n;
        any = 1;
    }
    return any;
}

static void read_log(AiTransport *t)
{
    char buf[1024];
    ssize_t n = ai_proc_read(&t->proc.err, buf, sizeof buf);
    if (n <= 0)
        return;
    ai_strbuf_add(&t->log, buf, (size_t)n);
    if (!t->log.oom && t->log.len > LOG_MAX) {
        size_t drop = t->log.len - LOG_MAX;
        memmove(t->log.s, t->log.s + drop, LOG_MAX + 1);
        t->log.len = LOG_MAX;
    }
}

int ai_transport_pump(AiTransport *t, const int ready[3], AiEventFn fn, void *ctx)
{
    int any = 0;
    if (ready[0] && t->proc.in >= 0)
        ai_proc_write(&t->proc);
    if (ready[1] && t->proc.out >= 0)
        any = read_answer(t, fn, ctx);
    if (ready[2] && t->proc.err >= 0)
        read_log(t);
    return any;
}

/* The start of the last line that begins with `with`, or NULL. */
static const char *last_line(const char *s, const char *with)
{
    const char *found = NULL;
    for (const char *l = s; l; l = strchr(l, '\n'), l = l ? l + 1 : NULL)
        if (strncmp(l, with, strlen(with)) == 0)
            found = l;
    return found;
}

void ai_transport_error(const AiTransport *t, AiStrBuf *out)
{
    const char *log = ai_strbuf_str(&t->log);
    const char *status = last_line(log, "http ");
    long http = status ? strtol(status + 5, NULL, 10) : 0;
    const char *curl = last_line(log, "curl: ");
    const AiStrBuf *body = &t->sse.other;
    if (t->proc.exit_code == 127) {
        ai_strbuf_puts(out, "cannot run curl: is it installed?");
    } else if (http >= 300 || (http && http < 200)) {
        ai_strbuf_printf(out, "HTTP %ld: ", http);
        if (body->len)
            ai_error_text(body->s, body->len, out);
        else
            ai_strbuf_puts(out, http < 400 ? "base_url redirects elsewhere" : "no explanation");
    } else if (t->proc.exit_code) {
        if (curl)
            ai_error_text(curl, strcspn(curl, "\n"), out);
        else
            ai_strbuf_printf(out, "curl failed (exit %d)", t->proc.exit_code);
    } else if (!t->sse.events) {
        ai_strbuf_puts(out, "the server did not stream an answer");
        ai_strbuf_puts(out, body->len ? ": " : "");
        ai_error_text(ai_strbuf_str(body), body->len, out);
    }
}

void ai_transport_free(AiTransport *t)
{
    ai_proc_kill(&t->proc);
    ai_sse_free(&t->sse);
    ai_strbuf_free(&t->log);
    *t = (AiTransport){ 0 };
}
