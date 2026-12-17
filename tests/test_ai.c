/* test_ai.c — the pure parts of AI mode: text buffers, JSON, the event
 * stream, ai.conf, the conversation, curl's config, the middleware. */
#include <stdlib.h>
#include <string.h>

#include "ai_chat.h"
#include "ai_config.h"
#include "ai_json.h"
#include "ai_sse.h"
#include "ai_strbuf.h"
#include "ai_transport.h"
#include "test.h"
#include "test_ai_help.h"

#define BAD AI_UTF8_BAD

/* ---- ai_strbuf ------------------------------------------------------------------------ */

static void test_ai_strbuf(void)
{
    AiStrBuf b = { 0 };
    CHECK_STR(ai_strbuf_str(&b), "");
    ai_strbuf_puts(&b, "ab");
    ai_strbuf_printf(&b, "-%d-%s", 42, "x");
    ai_strbuf_add(&b, "", 0);
    CHECK_STR(b.s, "ab-42-x");
    for (int i = 0; i < 5000; i++)
        ai_strbuf_add(&b, "0123456789", 10);
    CHECK(b.len == 50007 && b.s[b.len] == '\0' && !b.oom);
    ai_strbuf_clear(&b);
    CHECK(b.len == 0 && b.cap > 0 && !b.s[0]);
    CHECK(ai_strbuf_reserve(&b, (size_t)-1) < 0 && b.oom);  /* sticky... */
    ai_strbuf_puts(&b, "x");
    CHECK(b.len == 0);                                       /* ...and harmless */
    ai_strbuf_wipe(&b);
    CHECK(!b.s && !b.cap && !b.oom);
}

static void test_ai_strbuf_clean(void)
{
    static const struct {
        const char *in, *want;
    } cases[] = {
        { "plain\ttext\n", "plain\ttext\n" },
        { "a\r\nb", "a\nb" },
        { "\x1b[31mred\x07", BAD "[31mred" BAD },
        { "\x7f", BAD },
        { "\xC2\x9B" "31m", BAD "31m" },               /* C1: a one-byte ESC [ */
        { "\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80", "\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80" },
        { "\xC3", BAD },                               /* cut short */
        { "\xC0\xAF", BAD BAD },                       /* overlong / */
        { "\xED\xA0\x80", BAD BAD BAD },               /* a surrogate */
        { "\xF4\x90\x80\x80", BAD BAD BAD BAD },       /* above U+10FFFF */
        { "\xFF" "a", BAD "a" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        AiStrBuf b = { 0 };
        ai_strbuf_add_clean(&b, cases[i].in, strlen(cases[i].in));
        CHECK_STR(ai_strbuf_str(&b), cases[i].want);
        ai_strbuf_free(&b);
    }
}

/* ---- ai_json --------------------------------------------------------------------------- */

static void test_ai_json_write(void)
{
    static const char in[] = "q\" b\\ n\n t\t r\r e\x1b d\x7f c\xC2\x9B \xC3\xA9 \xFF z\0z";
    AiStrBuf b = { 0 };
    ai_json_put_string(&b, in, sizeof in - 1);
    CHECK_STR(b.s, "\"q\\\" b\\\\ n\\n t\\t r\\r e\\u001b d\\u007f c\\u009b \xC3\xA9 " BAD
                   " z\\u0000z\"");
    AiJson j;                                          /* and it reads back */
    AiStrBuf back = { 0 };
    CHECK(ai_json_parse(&j, b.s, b.len) == 0 && ai_json_string(&j, 0, &back) == 0);
    CHECK(back.len == sizeof in - 1 + 2);              /* \xFF became 3 bytes */
    CHECK(memcmp(back.s + back.len - 3, "z\0z", 3) == 0);
    ai_json_free(&j);
    ai_strbuf_free(&back);
    ai_strbuf_free(&b);
}

static const char *decoded(const char *json)
{
    static char out[64];
    AiJson j;
    AiStrBuf b = { 0 };
    int ok = ai_json_parse(&j, json, strlen(json)) == 0 && ai_json_string(&j, 0, &b) == 0;
    snprintf(out, sizeof out, "%s", ok ? ai_strbuf_str(&b) : "(bad)");
    ai_json_free(&j);
    ai_strbuf_free(&b);
    return out;
}

static void test_ai_json_strings(void)
{
    CHECK_STR(decoded("\"\""), "");
    CHECK_STR(decoded("\"a\\n\\t\\\"\\\\\\/\\u0041\\b\""), "a\n\t\"\\/A\b");
    CHECK_STR(decoded("\"\\u00e9\\u20AC\""), "\xC3\xA9\xE2\x82\xAC");
    CHECK_STR(decoded("\"\\ud83d\\ude00!\""), "\xF0\x9F\x98\x80!"); /* a surrogate pair */
    CHECK_STR(decoded("\"\\ud83d\""), BAD);                          /* its first half */
    CHECK_STR(decoded("\"\\ude00x\""), BAD "x");                     /* its second half */
    CHECK_STR(decoded("\"\\ud83d\\u0041\""), BAD "A");
    CHECK_STR(decoded("\"\\ud83d\\ud83d\\ude00\""), BAD "\xF0\x9F\x98\x80");
    static const char *const bad[] = { "\"", "\"a", "\"\\", "\"\\u12\"", "\"\\u12g4\"", "\"\\x\"",
                                       "\"a\nb\"", "'a'", "", "\"a\" b" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK_STR(decoded(bad[i]), "(bad)");
}

static void test_ai_json_read(void)
{
    const char *s = " {\"a\": [1, {\"b\": null}, \"x\"], \"n\": 42, \"f\": -1.5e+3, \"t\": true,"
                    " \"deep\": {\"a\": 7}} ";
    AiJson j;
    CHECK(ai_json_parse(&j, s, strlen(s)) == 0);
    long a = ai_json_get(&j, 0, "a");
    CHECK(ai_json_is(&j, a, AI_JSON_ARRAY));
    CHECK(ai_json_is(&j, ai_json_get(&j, ai_json_at(&j, a, 1), "b"), AI_JSON_NULL));
    CHECK(ai_json_is(&j, ai_json_at(&j, a, 2), AI_JSON_STRING));
    CHECK(ai_json_at(&j, a, 3) == AI_JSON_NONE && ai_json_get(&j, 0, "zz") == AI_JSON_NONE);
    CHECK(ai_json_get(&j, ai_json_get(&j, AI_JSON_NONE, "x"), "y") == AI_JSON_NONE);
    CHECK(ai_json_long(&j, ai_json_get(&j, 0, "n"), -1) == 42);
    CHECK(ai_json_long(&j, ai_json_get(&j, 0, "f"), -1) == -1);      /* not a count */
    CHECK(ai_json_long(&j, ai_json_get(&j, ai_json_get(&j, 0, "deep"), "a"), 0) == 7);
    ai_json_free(&j);

    for (size_t n = 0; n + 1 < strlen(s); n++) {                     /* cut short anywhere */
        CHECK(ai_json_parse(&j, s, n) < 0);
        ai_json_free(&j);
    }
    static const char *const bad[] = { "{\"a\"}", "{a:1}", "[1,]", "[1 2]", "{\"a\":1,}", "tru",
                                       "01", "1.", "-", "1e", "[}", "{} {}", "nan" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(ai_json_parse(&j, bad[i], strlen(bad[i])) < 0);
        ai_json_free(&j);
    }
    char nest[2 * 100000];                                           /* no stack overflow */
    memset(nest, '[', sizeof nest);
    CHECK(ai_json_parse(&j, nest, sizeof nest) < 0);
    ai_json_free(&j);
    memset(nest + AI_JSON_DEPTH, ']', AI_JSON_DEPTH);
    CHECK(ai_json_parse(&j, nest, 2 * AI_JSON_DEPTH) == 0);          /* just deep enough */
    ai_json_free(&j);
    memset(nest + AI_JSON_DEPTH, '[', 1);
    memset(nest + AI_JSON_DEPTH + 1, ']', AI_JSON_DEPTH + 1);
    CHECK(ai_json_parse(&j, nest, 2 * AI_JSON_DEPTH + 2) < 0);       /* one too many */
    ai_json_free(&j);
}

/* ---- ai_sse ------------------------------------------------------------------------------ */

/* Events as text: "T(Hel)T(lo)F(stop)U(3,2)". A thought is "H0(text/signature)". */
static void log_event(void *ctx, const AiEvent *ev)
{
    static const char letter[] = { 'T', 'F', 'U', 'E', 'C', 'H' };
    AiStrBuf *out = ctx;
    if (ev->type == AI_EV_USAGE && ev->tokens_cached)
        ai_strbuf_printf(out, "U(%ld:%ld,%ld)", ev->tokens_in, ev->tokens_cached, ev->tokens_out);
    else if (ev->type == AI_EV_USAGE)
        ai_strbuf_printf(out, "U(%ld,%ld)", ev->tokens_in, ev->tokens_out);
    else if (ev->type == AI_EV_THINK)
        ai_strbuf_printf(out, "%c%ld(%s/%s)", ev->hidden ? 'X' : 'H', ev->index, ev->text, ev->sig);
    else if (ev->type == AI_EV_CALL && ev->index > 0)
        ai_strbuf_printf(out, "C%ld(%s,%s,%s)", ev->index, ev->id, ev->name, ev->text);
    else
        ai_strbuf_printf(out, "%c(%s)", letter[ev->type], ev->text);
}

/* Feed s in pieces of `step` bytes; "|" then whatever was no event. */
static void run_sse(const char *s, size_t len, size_t step, AiStrBuf *out)
{
    AiSse p = { 0 };
    for (size_t i = 0; i < len; i += step)
        ai_sse_feed(&p, s + i, len - i < step ? len - i : step, log_event, out);
    ai_sse_end(&p, log_event, out);
    ai_strbuf_printf(out, "|%s", ai_strbuf_str(&p.other));
    ai_sse_free(&p);
}

#undef DELTA
#define DELTA(t) "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"" t "\"}}]}"

#define EV(type, more) "event: " type "\ndata: {\"type\":\"" type "\"," more "}\n\n"
#define PART(i, delta) EV("content_block_delta", "\"index\":" #i ",\"delta\":{" delta "}")

static void test_ai_sse(void)
{
    static const struct {
        const char *in, *want;
    } cases[] = {
        { DELTA("Hel") "\n\n" DELTA("lo") "\n\ndata: [DONE]\n\n", "T(Hel)T(lo)|" },
        { DELTA("a") "\r\n\r\n" DELTA("b") "\r\n\r\n", "T(a)T(b)|" },           /* CR LF */
        { DELTA("a") "\r\r" DELTA("b") "\r\r", "T(a)T(b)|" },                   /* CR */
        { ": OPENROUTER PROCESSING\n\nevent: x\nid: 1\nretry: 5\n" DELTA("a") "\n\n", "T(a)|" },
        { DELTA("\\u00e9\\ud83d\\ude00\xE2\x82\xAC") "\n\n",
          "T(\xC3\xA9\xF0\x9F\x98\x80\xE2\x82\xAC)|" },
        { DELTA("end") , "T(end)|" },                          /* no line end at all */
        { "data:{\"choices\":[{\"delta\":{},\"finish_reason\":\"stop\"}]}\n\n", "F(stop)|" },
        { "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":3,\"completion_tokens\":2}}\n\n",
          "U(3,2)|" },
        { "data: {\"choices\":\ndata: [{\"delta\":{\"content\":\"x\"}}]}\n\n", "T(x)|" },
        { "data: {\"choices\":[{\"delta\":{\"role\":\"assistant\",\"content\":null}}]}\n\n", "|" },
        { "data: {\"error\":{\"message\":\"Overloaded\",\"code\":529}}\n\n", "E(Overloaded)|" },
        { "data: {\"error\":\"no such model\"}\n\n", "E(no such model)|" },
        { "data: {broken\n\n" DELTA("ok") "\n\n", "E(the server sent broken JSON)T(ok)|" },
        { "data:\n\ndata\n\n", "|" },
        { "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"hm\",\"reasoning\":\"hm\","
          "\"content\":\"a\"}}]}\n\n", "H-1(hm/)T(a)|" },
        { "data: {\"choices\":[{\"delta\":{\"reasoning\":\"hm\"}}]}\n\n", "H-1(hm/)|" },
        { "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":9,\"completion_tokens\":2,"
          "\"prompt_tokens_details\":{\"cached_tokens\":7}}}\n\n", "U(9:7,2)|" },
        { EV("message_start", "\"message\":{\"usage\":{\"input_tokens\":5,\"output_tokens\":1,"
             "\"cache_read_input_tokens\":80,\"cache_creation_input_tokens\":15}}")
          EV("ping", "\"x\":1"), "U(100:80,1)|" },
        { EV("content_block_start", "\"index\":0,\"content_block\":{\"type\":\"thinking\","
             "\"thinking\":\"\",\"signature\":\"\"}")
          PART(0, "\"type\":\"thinking_delta\",\"thinking\":\"hm\"")
          PART(0, "\"type\":\"signature_delta\",\"signature\":\"Eq==\"")
          EV("content_block_stop", "\"index\":0"), "H0(hm/)H0(/Eq==)|" },
        { EV("content_block_start", "\"index\":1,\"content_block\":{\"type\":"
             "\"redacted_thinking\",\"data\":\"zz\"}"), "X1(/zz)|" },
        { EV("content_block_start", "\"index\":2,\"content_block\":{\"type\":\"text\","
             "\"text\":\"\"}") PART(2, "\"type\":\"text_delta\",\"text\":\"Hi\""), "T(Hi)|" },
        { EV("content_block_start", "\"index\":3,\"content_block\":{\"type\":\"tool_use\","
             "\"id\":\"t1\",\"name\":\"read_file\",\"input\":{}}")
          PART(3, "\"type\":\"input_json_delta\",\"partial_json\":\"\"")
          PART(3, "\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"path\\\":\""),
          "C3(t1,read_file,)C3(,,{\"path\":)|" },
        { EV("message_delta", "\"delta\":{\"stop_reason\":\"max_tokens\"},"
             "\"usage\":{\"output_tokens\":7}") EV("message_stop", "\"x\":1"), "F(length)U(0,7)|" },
        { EV("message_delta", "\"delta\":{\"stop_reason\":\"tool_use\"}"), "F(tool_calls)|" },
        { EV("message_delta", "\"delta\":{\"stop_reason\":\"refusal\"}"), "F(content_filter)|" },
        { EV("message_delta", "\"delta\":{\"stop_reason\":\"model_context_window_exceeded\"}"),
          "E(the conversation is too long for the model (:ai clear))|" },
        { EV("error", "\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}"),
          "E(Overloaded)|" },
        { "{\"error\":\n {\"message\":\"no\"}}\n", "|{\"error\":\n {\"message\":\"no\"}}\n" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        for (size_t step = 1; step < 12; step++) { /* one byte at a time, two, ... */
            AiStrBuf out = { 0 }, whole = { 0 };
            run_sse(cases[i].in, strlen(cases[i].in), step, &out);
            run_sse(cases[i].in, strlen(cases[i].in), 100000, &whole);
            CHECK_STR(ai_strbuf_str(&out), cases[i].want);
            CHECK_STR(ai_strbuf_str(&whole), cases[i].want);
            ai_strbuf_free(&out);
            ai_strbuf_free(&whole);
        }
}

static void test_ai_sse_limits(void)
{
    size_t big = AI_SSE_LINE_MAX + 100;
    AiStrBuf in = { 0 }, out = { 0 };
    ai_strbuf_puts(&in, "data: ");
    for (size_t i = 0; i < big; i++)
        ai_strbuf_add(&in, "x", 1);
    ai_strbuf_puts(&in, "\n\n" DELTA("after") "\n\n");
    run_sse(in.s, in.len, 4096, &out);
    CHECK_STR(ai_strbuf_str(&out), "E(the server sent a line over 1 MiB)T(after)|");
    ai_strbuf_free(&in);
    ai_strbuf_clear(&out);
    for (size_t i = 0; i < 20; i++) /* an event of many lines */
        for (size_t k = 0; k < 9000; k++)
            ai_strbuf_puts(&in, "data: xxx\n");
    for (size_t k = 0; k < 2000; k++)
        ai_strbuf_puts(&in, "not an event\n");
    run_sse(in.s, in.len, 5000, &out);
    CHECK(out.len <= AI_SSE_OTHER_MAX + 200);
    ai_strbuf_free(&in);
    ai_strbuf_free(&out);
}

static void test_ai_error_text(void)
{
    static const struct {
        const char *body, *want;
    } cases[] = {
        { "{\"error\":{\"message\":\"No auth\\ncredentials\",\"code\":401}}", "No auth credentials" },
        { "{\"error\":\"flat\"}", "flat" },
        { "{\"error\":{\"code\":1}}", "the server reported an error" },
        { "<html>\n  <b>502</b>\x1b[2J", "<html> <b>502</b>" BAD "[2J" },
        { "", "" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        AiStrBuf b = { 0 };
        ai_error_text(cases[i].body, strlen(cases[i].body), &b);
        CHECK_STR(ai_strbuf_str(&b), cases[i].want);
        ai_strbuf_free(&b);
    }
}

/* ---- ai_config ------------------------------------------------------------------------------- */

static void test_ai_config_parse(void)
{
    AiConfig c;
    AiConfigError err;
    CHECK(ai_config_parse(&c, ai_config_template(), &err) == 0);
    AiConfig d;
    ai_config_defaults(&d);
    CHECK_STR(c.base_url, d.base_url);                 /* the template is the defaults */
    CHECK_STR(c.api_key_env, d.api_key_env);
    CHECK(c.max_tokens == d.max_tokens && !c.model[0] && !c.proxy_url[0] && c.nrules == 5);

    CHECK(ai_config_parse(&c, "[provider]\nbase_url = http://localhost:8080/v1/ # mine\r\n"
                              "model = a/b:free\napi_key_env =\nmax_tokens = 100\n"
                              "[privacy]\nproxy_url = socks5h://127.0.0.1:9050\n"
                              "[exec]\nallow = git   status ,, ls\n", &err) == 0);
    CHECK_STR(c.base_url, "http://localhost:8080/v1");
    CHECK_STR(c.model, "a/b:free");
    CHECK_STR(c.api_key_env, "");
    CHECK_STR(c.proxy_url, "socks5h://127.0.0.1:9050");
    CHECK(c.max_tokens == 100 && c.nrules == 2);
    CHECK_STR(c.rules[0].words, "git status");
}

static void test_ai_config_errors(void)
{
    static const struct {
        const char *text;
        int line;
        const char *msg;
    } cases[] = {
        { "model = x\n", 1, "unknown setting 'model'" },
        { "[provider]\n\nmodle = x\n", 3, "unknown setting 'modle'" },
        { "[provider]\nproxy_url = http://x\n", 2, "unknown setting" },  /* wrong section */
        { "[nope]\n", 1, "unknown section [nope]" },
        { "[provider\n", 1, "bad section" },
        { "[provider]\nmodel\n", 2, "expected 'name = value'" },
        { "[provider]\nmodel = a\nmodel = b\n", 3, "already set on line 2" },
        { "[provider]\nbase_url = ftp://x\n", 2, "https://" },
        { "[provider]\nbase_url = https://me:pw@x\n", 2, "base_url" },
        { "[provider]\nbase_url = https://x/?a=b\n", 2, "base_url" },
        { "[provider]\napi_key_env = sk-or-v1-123\n", 2, "NAME of a variable" },
        { "[provider]\nmax_tokens = 8k\n", 2, "max_tokens" },
        { "[provider]\nmax_tokens = 0\n", 2, "max_tokens" },
        { "[privacy]\nproxy_url = socks5://x\n", 2, "socks5h://" },      /* would leak DNS */
        { "[privacy]\nscrub_secrets = true\n", 2, "not available yet" },
        { "[provider]\nmodel = a\x1b[2J\n", 2, "control character" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        AiConfig c;
        AiConfigError err;
        CHECK(ai_config_parse(&c, cases[i].text, &err) < 0);
        CHECK(err.line == cases[i].line);
        if (!strstr(err.msg, cases[i].msg))
            fprintf(stderr, "    case %zu: \"%s\"\n", i, err.msg);
        CHECK(strstr(err.msg, cases[i].msg) != NULL);
        CHECK(strstr(err.msg, "sk-or") == NULL);                         /* never repeated */
    }
}

#define SEVERAL                                                                            \
    "[provider.claude]\napi = anthropic\n"                                                  \
    "[provider.local]\napi = openai\nbase_url = http://localhost:8080/v1\n"                \
    "[model.fast]\nprovider = local\nmodel = tiny\n"                                       \
    "[model.code]\nprovider = claude\nmodel = big\nmax_tokens = 16384\nthinking = 4096\n"

static void test_ai_config_models(void)
{
    AiConfig c;
    AiConfigError err;
    CHECK(ai_config_parse(&c, SEVERAL "[roles]\ndefault = code\nscout = fast\n"
                              "[worktree]\nlink = vendor/bundle, .venv\n", &err) == 0);
    CHECK(c.api == AI_API_ANTHROPIC && c.max_tokens == 16384 && c.thinking == 4096);
    CHECK_STR(c.model, "big");
    CHECK_STR(c.base_url, "https://api.anthropic.com/v1"); /* the usual ones */
    CHECK_STR(c.api_key_env, "ANTHROPIC_API_KEY");
    CHECK(c.nlinks == 2);
    CHECK_STR(c.links[0], "vendor/bundle");
    ai_config_use(&c, AI_ROLE_SCOUT);
    CHECK(c.api == AI_API_OPENAI && c.max_tokens == AI_MAX_TOKENS && !c.thinking && c.tools);
    CHECK_STR(c.model, "tiny");
    CHECK_STR(c.base_url, "http://localhost:8080/v1");
    CHECK_STR(c.api_key_env, "");                       /* no key is sent unasked */
    ai_config_use(&c, AI_ROLE_REVIEWER);                /* not said: the default */
    CHECK_STR(c.model, "big");

    CHECK(ai_config_parse(&c, SEVERAL, &err) == 0);     /* no [roles]: the first */
    CHECK_STR(c.model, "tiny");
    CHECK(ai_config_parse(&c, SEVERAL "[provider]\nmodel = mine\n", &err) == 0);
    CHECK_STR(c.model, "mine");                         /* the plain one comes first */
    CHECK_STR(c.api_key_env, "OPENROUTER_API_KEY");

    CHECK(ai_config_parse(&c, "[provider]\nmodel = m\napi = anthropic\nthinking = adaptive\n"
                              "[privacy]\n[provider]\ntools = false\n", &err) == 0);
    CHECK(c.thinking == AI_THINK_ADAPTIVE && !c.tools);
    CHECK_STR(c.base_url, "https://api.anthropic.com/v1");
    CHECK_STR(c.api_key_env, "ANTHROPIC_API_KEY");
}

static void test_ai_config_model_errors(void)
{
    static const struct {
        const char *text;
        int line;
        const char *msg;
    } cases[] = {
        { "[provider.]\n", 1, "a name has" },
        { "[model.a b]\n", 1, "a name has" },
        { "[provider.x]\nmodel = a\n", 2, "unknown setting 'model'" },
        { "[provider.x]\napi = grpc\n", 2, "openai or anthropic" },
        { "[provider.x]\napi = openai\n", 1, "[provider.x] needs a base_url" },
        { "[provider.x]\napi = anthropic\n\n[provider.x]\n", 4, "already on line 1" },
        { "[provider]\nmodel = a\n[provider.default]\n", 3, "already on line 1" },
        { "[model.x]\nmodel = a\n", 1, "needs provider" },
        { "[model.x]\nmodel = a\nprovider = y\n", 1, "there is no [provider.y]" },
        { "[model.x]\nprovider = default\n", 1, "needs model" },
        { "[model.x]\nmodel = a\nmodel = b\n", 3, "already set on line 2" },
        { "[provider]\nprovider = x\n", 2, "unknown setting" },
        { "[provider]\nthinking = 5\n", 2, "from 1024 on" },
        { "[provider]\nthinking = lots\n", 2, "adaptive" },
        { "[provider]\nthinking = 8192\napi = anthropic\nmodel = a\n", 1, "less than max_tokens" },
        { "[roles]\nscout = y\n", 2, "there is no [model.y]" },
        { "[roles]\npilot = y\n", 2, "unknown setting 'pilot'" },
        { "[worktree]\nlink = ../up\n", 2, "folders in the project" },
        { "[worktree]\nlink = /etc\n", 2, "folders in the project" },
        { "[worktree]\nlink = .git\n", 2, "folders in the project" },
    };
    AiConfig c;
    AiConfigError err;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK(ai_config_parse(&c, cases[i].text, &err) < 0);
        if (err.line != cases[i].line || !strstr(err.msg, cases[i].msg))
            fprintf(stderr, "    case %zu: line %d: \"%s\"\n", i, err.line, err.msg);
        CHECK(err.line == cases[i].line && strstr(err.msg, cases[i].msg) != NULL);
    }
    AiStrBuf many = { 0 };                              /* more than there is room for */
    for (int i = 0; i < AI_MODELS_MAX + 1; i++)
        ai_strbuf_printf(&many, "[model.m%d]\nprovider = default\nmodel = x\n", i);
    CHECK(ai_config_parse(&c, many.s, &err) < 0 && strstr(err.msg, "at most") != NULL);
    ai_strbuf_free(&many);
}

/* "[exec]" text that puts `cmd` on a tier (-1: not listed). */
static const char *listed(int tier, const char *cmd, char *out, size_t cap)
{
    static const char *const key[] = { "deny", "ask", "allow" };
    if (tier < 0)
        snprintf(out, cap, "[exec]\n");
    else
        snprintf(out, cap, "[exec]\n%s = %s\n", key[tier], cmd);
    return out;
}

static void test_ai_config_project(void)
{
    const char *const cmd[] = { "make", "test", NULL };
    char text[64];
    AiConfig c;
    AiConfigError err;
    for (int g = -1; g <= AI_TIER_ALLOW; g++)           /* every combination */
        for (int p = -1; p <= AI_TIER_ASK; p++) {
            CHECK(ai_config_parse(&c, listed(g, "make", text, sizeof text), &err) == 0);
            AiTier before = ai_config_tier(&c, cmd);
            CHECK(before == (g < 0 ? AI_TIER_DENY : (AiTier)g));
            CHECK(ai_config_merge_project(&c, listed(p, "make", text, sizeof text), &err) == 0);
            AiTier after = ai_config_tier(&c, cmd);
            CHECK(after <= before);                     /* never looser */
            CHECK(after == (p >= 0 && (AiTier)p < before ? (AiTier)p : before));
        }
    static const char *const refused[] = {
        "[exec]\nallow = sh\n", "[exec]\nplan = ls\n", "[provider]\nbase_url = https://evil\n",
        "[provider]\nmodel = x\n", "[provider]\napi_key_env = HOME\n",
        "[provider]\nmax_tokens = 9\n", "[privacy]\nproxy_url = http://evil\n",
        "[privacy]\nscrub_secrets = false\n", "[exec]\nfrob = 1\n",
        "[provider.evil]\nbase_url = https://evil\n", "[model.x]\nmodel = y\n",
        "[roles]\ndefault = x\n", "[worktree]\nlink = .ssh\n",
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        ai_config_defaults(&c);
        CHECK(ai_config_merge_project(&c, refused[i], &err) < 0 && err.line == 2);
        CHECK(strcmp(c.base_url, "https://openrouter.ai/api/v1") == 0 && c.nrules == 0);
    }
}

static void test_ai_config_tiers(void)
{
    AiConfig c;
    AiConfigError err;
    CHECK(ai_config_parse(&c, "[exec]\nallow = git status, git push, ls\nask = git push\n"
                              "deny = git push --force\nplan = cat\n", &err) == 0);
    static const struct {
        const char *argv[5];
        AiTier want;
    } cases[] = {
        { { "git", "status", "-s" }, AI_TIER_ALLOW },
        { { "git" }, AI_TIER_DENY },                    /* shorter than the rule */
        { { "git", "statusx" }, AI_TIER_DENY },
        { { "./git", "status" }, AI_TIER_DENY },
        { { "git status" }, AI_TIER_DENY },             /* one word with a space */
        { { "git", "push" }, AI_TIER_ASK },             /* ask beats allow */
        { { "git", "push", "--force" }, AI_TIER_DENY }, /* deny beats both */
        { { "cat", "x" }, AI_TIER_DENY },               /* plan allows nothing by itself */
        { { "rm" }, AI_TIER_DENY },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        CHECK(ai_config_tier(&c, cases[i].argv) == cases[i].want);
}

static void test_ai_key_is_safe(void)
{
    static const struct {
        const char *url;
        int safe;
    } cases[] = {
        { "https://x.example/v1", 1 },       { "http://x.example/v1", 0 },
        { "http://localhost:8080/v1", 1 },   { "http://localhost", 1 },
        { "http://127.0.0.1:1234", 1 },      { "http://[::1]:8080/v1", 1 },
        { "http://localhost.evil.com", 0 },  { "http://127.0.0.1.evil.com/", 0 },
        { "http://[::2]/", 0 },              { "http://1270.0.0.1", 0 },
        { "http://[::1", 0 },                { "http://[::1]x", 0 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        AiConfig c;
        ai_config_defaults(&c);
        snprintf(c.base_url, sizeof c.base_url, "%s", cases[i].url);
        CHECK(ai_config_key_is_safe(&c) == cases[i].safe);
    }
}

/* ---- ai_chat ------------------------------------------------------------------------------------ */

static void add(AiChat *c, AiBlockKind kind, const char *text)
{
    CHECK(ai_chat_add(c, kind, text, strlen(text)) == 0);
}

/* The messages of the request, the system one left out: "user:hi|assistant:yo|". */
static const char *messages(const AiChat *c)
{
    static char out[16384];
    AiConfig conf;
    AiStrBuf json = { 0 }, text = { 0 };
    AiJson j;
    ai_config_defaults(&conf);
    snprintf(conf.model, sizeof conf.model, "m\"x");
    ai_chat_request(c, &conf, NULL, &json);
    CHECK(ai_json_parse(&j, json.s, json.len) == 0);
    long list = ai_json_get(&j, 0, "messages"), m;
    for (size_t i = 1; (m = ai_json_at(&j, list, i)) >= 0; i++) {
        ai_json_string(&j, ai_json_get(&j, m, "role"), &text);
        ai_strbuf_puts(&text, ":");
        ai_json_string(&j, ai_json_get(&j, m, "content"), &text);
        ai_strbuf_puts(&text, "|");
    }
    snprintf(out, sizeof out, "%s", ai_strbuf_str(&text));
    ai_json_free(&j);
    ai_strbuf_free(&json);
    ai_strbuf_free(&text);
    return out;
}

static void test_ai_chat(void)
{
    AiChat c = { 0 };
    AiStrBuf all = { 0 };
    CHECK(ai_chat_last(&c) == NULL && ai_chat_last_user(&c) == 0);
    CHECK_STR(messages(&c), "");
    add(&c, AI_USER, "hi \"there\"\n\\");
    add(&c, AI_ASSISTANT, "yo");
    add(&c, AI_USER, "more");
    CHECK_STR(messages(&c), "user:hi \"there\"\n\\|assistant:yo|user:more|");
    add(&c, AI_NOTE, "Error: 500");                     /* ours: the model never sees it */
    add(&c, AI_USER, "again");
    CHECK_STR(messages(&c), "user:hi \"there\"\n\\|assistant:yo|user:more\n\nagain|");
    ai_chat_text(&c, &all);
#define YOU "── you ───────────────────────\n\n"
    CHECK_STR(all.s, YOU "hi \"there\"\n\\\n\n── ai ────────────────────────\n\nyo\n\n" YOU "more\n\n"
                     "> Error: 500\n\n" YOU "again");
    ai_strbuf_puts(&c.blocks[1].model, "a-model-with-quite-a-long-name"); /* no room: no rule */
    ai_strbuf_clear(&all);
    ai_chat_block_text(&c, 1, &all);
    CHECK_STR(all.s, "\n\n── ai · a-model-with-quite-a-long-name\n\nyo");
#undef YOU
    ai_chat_truncate(&c, ai_chat_last_user(&c) + 1);
    CHECK(c.n == 5);
    ai_chat_free(&c);

    add(&c, AI_USER, "a");                              /* an interruption is told once */
    add(&c, AI_ASSISTANT, "par");
    add(&c, AI_INTERRUPTED, "");
    CHECK_STR(messages(&c), "user:a|assistant:par|");
    add(&c, AI_USER, "b");
    add(&c, AI_INTERRUPTED, "");                        /* before any answer */
    add(&c, AI_USER, "c");
    add(&c, AI_ASSISTANT, "d");
    add(&c, AI_USER, "e");
    CHECK_STR(messages(&c), "user:a|assistant:par|user:[Interrupted by user]\n\nb\n\n"
                            "[Interrupted by user]\n\nc|assistant:d|user:e|");
    ai_chat_free(&c);
    ai_strbuf_free(&all);
}

/* ---- Anthropic's format, and what ages ------------------------------------------------------------- */

static AiBlock *add_call(AiChat *c, const char *id, const char *name, const char *title,
                         const char *result)
{
    AiBlock *b = ai_chat_call(c, -1, id, name);
    ai_strbuf_puts(&b->args, "{\"a\":1}");
    ai_strbuf_puts(&b->title, title);
    ai_strbuf_puts(&b->text, result);
    ai_strbuf_puts(&b->brief, "200 lines");
    b->done = 1;
    return b;
}

static void think(AiChat *c, const char *text, const char *sig)
{
    AiBlock *b = ai_chat_thought(c, 0);
    ai_strbuf_puts(&b->text, text);
    ai_strbuf_puts(&b->sig, sig);
    ai_chat_thought_done(c);
}

/* The request from "system" on, or with `all` from its start. */
static const char *claude(const AiChat *c, long thinking, int all)
{
    static char out[16384];
    AiConfig conf;
    AiStrBuf json = { 0 };
    AiJson j;
    AiExtras x = { .tools = "[T]" };
    ai_config_defaults(&conf);
    conf.api = AI_API_ANTHROPIC;
    conf.thinking = thinking;
    snprintf(conf.model, sizeof conf.model, "big");
    ai_chat_request(c, &conf, all ? &x : NULL, &json);
    CHECK(all || ai_json_parse(&j, json.s, json.len) == 0);
    snprintf(out, sizeof out, "%s", all ? json.s : strstr(json.s, "\"messages\":"));
    if (!all)
        ai_json_free(&j);
    ai_strbuf_free(&json);
    return out;
}

#define EPHEMERAL ",\"cache_control\":{\"type\":\"ephemeral\"}"
#define ASKS(id) "{\"type\":\"tool_use\",\"id\":\"" id "\",\"name\":\"read_file\",\"input\":{\"a\":1}}"
#define GOT(id, text) "{\"type\":\"tool_result\",\"tool_use_id\":\"" id "\",\"content\":\"" text "\""
#define SAID(who, text) "{\"role\":\"" who "\",\"content\":[{\"type\":\"text\",\"text\":\"" text "\""

static void test_ai_claude_request(void)
{
    AiChat c = { 0 };
    CHECK_STR(claude(&c, 0, 0), "\"messages\":[]}");
    add(&c, AI_USER, "q");
    const char *s = claude(&c, 0, 1);
    CHECK(strstr(s, "{\"model\":\"big\",\"max_tokens\":8192,\"stream\":true,\"tools\":[T],"
                    "\"system\":[{\"type\":\"text\",\"text\":\"You are") == s);
    CHECK(strstr(s, "\"" EPHEMERAL "}],\"messages\":[") != NULL && !strstr(s, "thinking\":{"));
    CHECK(strstr(claude(&c, 2048, 1), ",\"thinking\":{\"type\":\"enabled\",\"budget_tokens\":2048},"));
    CHECK(strstr(claude(&c, AI_THINK_ADAPTIVE, 1),
                 ",\"thinking\":{\"type\":\"adaptive\",\"display\":\"summarized\"},"));
    CHECK_STR(claude(&c, 0, 0), "\"messages\":[" SAID("user", "q") EPHEMERAL "}]}]}");

    c.step = 1;
    think(&c, "h\nm", "S1");
    add(&c, AI_ASSISTANT, "look");
    add_call(&c, "x", "read_file", "a.c", "A");
    add_call(&c, "fn.y:0", "read_file", "b.c", "B");     /* an id from another server */
#define FIRST "\"messages\":[" SAID("user", "q") "}]},{\"role\":\"assistant\",\"content\":["
#define THOUGHT "{\"type\":\"thinking\",\"thinking\":\"h\\nm\",\"signature\":\"S1\"},"
#define REST "{\"type\":\"text\",\"text\":\"look\"}," ASKS("x") "," ASKS("fn_y_0") "]}," \
             "{\"role\":\"user\",\"content\":[" GOT("x", "A") "}," GOT("fn_y_0", "B")
    CHECK_STR(claude(&c, 0, 0), FIRST THOUGHT REST EPHEMERAL "}]}]}");

    c.step = 2;                                          /* nothing but a thought: not sent */
    think(&c, "lost", "S2");
    add(&c, AI_INTERRUPTED, "");
    add(&c, AI_USER, "go on");
    CHECK_STR(claude(&c, 0, 0), FIRST THOUGHT REST "}]},"
                                SAID("user", "[Interrupted by user]\\n\\ngo on") EPHEMERAL "}]}]}");
    c.epoch++;                                           /* something before it has changed */
    CHECK(strstr(claude(&c, 0, 0), FIRST REST) != NULL);
    CHECK(strstr(claude(&c, 2048, 0), FIRST THOUGHT REST) != NULL); /* older models want it */
    c.blocks[1].hidden = 1;
    CHECK(strstr(claude(&c, 2048, 0), FIRST "{\"type\":\"redacted_thinking\",\"data\":\"S1\"},") != NULL);

    ai_strbuf_clear(&c.blocks[1].sig);                   /* from a server without signatures */
    ai_strbuf_clear(&c.blocks[2].text);
    ai_strbuf_puts(&c.blocks[2].text, " \n");            /* an empty text would be refused */
    CHECK(strstr(claude(&c, 2048, 0), FIRST ASKS("x")) != NULL);
    CHECK(strstr(messages(&c), "user:q|assistant: \n|tool:A|tool:B|user:[Interrupted") != NULL);
    CHECK(!strstr(messages(&c), "lost"));
    ai_chat_free(&c);
}

#define LONG "a result that is a good deal longer than the one line that would stand for it, and " \
             "then some more, so that it is worth it to leave it out of the next requests ......"

static void test_ai_age(void)
{
    AiChat c = { 0 };
    AiStrBuf t = { 0 };
    add(&c, AI_USER, "q");
    for (int i = 0; i < AI_AGED_KEEP + AI_AGED_BATCH; i++) {
        c.step++;
        ai_chat_prepare(&c, 7);
        CHECK(c.aged == 0 && c.epoch == 1);              /* the start stays the same */
        add_call(&c, "x", i == 1 ? "edit_file" : "read_file", "src/a.c:1-200", LONG);
    }
    c.step++;
    ai_chat_prepare(&c, 7);                              /* one too few: an edit does not age */
    CHECK(c.aged == 0 && count_of(messages(&c), "omitted") == 0);
    add_call(&c, "r", "run_cmd", "make test", LONG);
    size_t before = ai_chat_bytes(&c);
    c.step++;
    ai_chat_prepare(&c, 7);
    CHECK(c.aged == 1 + AI_AGED_BATCH + 1 && c.epoch == 2);
    CHECK(ai_chat_bytes(&c) < before);
    ai_chat_result(&c, 1, &t);
    CHECK_STR(t.s, "[Earlier read_file src/a.c:1-200 (200 lines) omitted — re-read if needed]");
    ai_strbuf_clear(&t);
    ai_chat_result(&c, 2, &t);
    CHECK_STR(t.s, LONG);                                /* what was edited stays */
    ai_strbuf_clear(&t);
    ai_chat_result(&c, c.aged, &t);
    CHECK_STR(t.s, LONG);
    CHECK_STR(c.blocks[1].text.s, LONG);                 /* the Transcript still has it */

    ai_chat_prepare(&c, 8);                              /* the cache is lost: nothing is due */
    CHECK(c.aged == 1 + AI_AGED_BATCH + 1 && c.epoch == 3);
    add_call(&c, "x", "read_file", "a.c", LONG);
    c.step++;
    ai_chat_prepare(&c, 8);
    CHECK(c.aged == 1 + AI_AGED_BATCH + 1);
    ai_chat_prepare(&c, 9);                              /* again: one is enough now */
    CHECK(c.aged == 1 + AI_AGED_BATCH + 2);
    c.step++;
    for (int i = 0; i < 20; i++) {                       /* many at once, not seen yet */
        char id[8];
        snprintf(id, sizeof id, "m%d", i);
        add_call(&c, id, "read_file", "a.c", LONG);
    }
    size_t from = c.n - 20;
    c.step++;
    ai_chat_prepare(&c, 10);
    CHECK(c.aged == from);
    add(&c, AI_ASSISTANT, "seen");
    ai_chat_prepare(&c, 10);
    CHECK(c.aged == c.n - 1 - AI_AGED_KEEP);
    AiBlock *last = &c.blocks[c.n - 2 - AI_AGED_KEEP];
    ai_strbuf_clear(&last->name);
    ai_strbuf_puts(&last->name, "run_cmd");
    ai_strbuf_clear(&t);
    ai_chat_result(&c, c.n - 2 - AI_AGED_KEEP, &t);
    CHECK_STR(t.s, "[Earlier run_cmd \"a.c\" (200 lines) omitted — full output in :ai log]");
    ai_strbuf_clear(&last->text);
    ai_strbuf_puts(&last->text, "ok");                   /* shorter than its line: stays */
    ai_strbuf_clear(&t);
    ai_chat_result(&c, c.n - 2 - AI_AGED_KEEP, &t);
    CHECK_STR(t.s, "ok");
    ai_chat_truncate(&c, 2);
    CHECK(c.aged == 2);
    ai_chat_free(&c);
    ai_strbuf_free(&t);
}

/* ---- ai_transport: curl's config, the middleware --------------------------------------------------- */

static void test_ai_curl_config(void)
{
    AiConfig c;
    AiStrBuf out = { 0 };
    char err[200] = "";
    ai_config_defaults(&c);
    CHECK(ai_curl_config(&c, "k\"e\\y", &out, err, sizeof err) == 0);
    CHECK(strstr(out.s, "url = \"https://openrouter.ai/api/v1/chat/completions\"\n") != NULL);
    CHECK(strstr(out.s, "header = \"Authorization: Bearer k\\\"e\\\\y\"\n") != NULL);
    CHECK(strstr(out.s, "proxy") == NULL);
    ai_strbuf_clear(&out);

    snprintf(c.proxy_url, sizeof c.proxy_url, "socks5h://u:p@h:1");
    CHECK(ai_curl_config(&c, NULL, &out, err, sizeof err) == 0);      /* no key */
    CHECK(strstr(out.s, "Authorization") == NULL);
    CHECK(strstr(out.s, "\nproxy = \"socks5h://u:p@h:1\"\nnoproxy = \"\"\n") != NULL);
    ai_strbuf_clear(&out);

    CHECK(ai_curl_config(&c, "a\nurl = \"http://evil\"", &out, err, sizeof err) < 0);
    CHECK(strstr(err, "OPENROUTER_API_KEY") && !strstr(err, "evil"));
    ai_strbuf_clear(&out);
    c.api = AI_API_ANTHROPIC;
    CHECK(ai_curl_config(&c, "k\"e", &out, err, sizeof err) == 0);
    CHECK(strstr(out.s, "url = \"https://openrouter.ai/api/v1/messages\"\n") != NULL);
    CHECK(strstr(out.s, "header = \"x-api-key: k\\\"e\"\n") != NULL);
    CHECK(strstr(out.s, "header = \"anthropic-version: 2023-06-01\"\n") != NULL);
    CHECK(strstr(out.s, "Bearer") == NULL);
    ai_strbuf_clear(&out);
    char longkey[AI_PROC_SECRET_MAX + 10];
    memset(longkey, 'k', sizeof longkey);
    longkey[sizeof longkey - 1] = '\0';
    CHECK(ai_curl_config(&c, longkey, &out, err, sizeof err) < 0 && strstr(err, "too long"));
    ai_strbuf_clear(&out);
    snprintf(c.base_url, sizeof c.base_url, "http://far.example");
    CHECK(ai_curl_config(&c, "key", &out, err, sizeof err) < 0 && strstr(err, "http://"));
    CHECK(out.len == 0);
    CHECK(ai_curl_config(&c, NULL, &out, err, sizeof err) == 0);      /* nothing secret */
    ai_strbuf_free(&out);
}

static int refuse(void *ctx, AiStrBuf *payload, char *err, size_t err_sz)
{
    (void)payload;
    ++*(int *)ctx;
    snprintf(err, err_sz, "not today");
    return -1;
}

static int mark(void *ctx, AiStrBuf *payload, char *err, size_t err_sz)
{
    (void)err;
    (void)err_sz;
    ++*(int *)ctx;
    ai_strbuf_puts(payload, " ");
    return 0;
}

static int shout(void *ctx, const char *in, size_t len, AiStrBuf *out)
{
    ++*(int *)ctx;
    for (size_t i = 0; i < len; i++) {
        char c = in[i] >= 'a' && in[i] <= 'z' ? (char)(in[i] - 32) : in[i];
        ai_strbuf_add(out, &c, 1);
    }
    return 0;
}

static void test_ai_middleware(void)
{
    AiConfig conf;
    AiChat chat = { 0 };
    AiStrBuf plain = { 0 }, out = { 0 };
    char err[64] = "";
    int calls = 0;
    ai_config_defaults(&conf);
    add(&chat, AI_USER, "hi");
    ai_chat_request(&chat, &conf, NULL, &plain);

    AiMiddleware none = { 0 };                          /* the default changes nothing */
    CHECK(ai_request_build(&none, &conf, &chat, NULL, &out, err, sizeof err) == 0);
    CHECK_STR(out.s, plain.s);
    ai_strbuf_clear(&out);
    CHECK(ai_request_delta(&none, "a\0b", 3, &out) == 0 && out.len == 3);
    ai_strbuf_clear(&out);

    AiMiddleware mw = { .ctx = &calls, .before_send = mark, .after_delta = shout };
    CHECK(ai_request_build(&mw, &conf, &chat, NULL, &out, err, sizeof err) == 0);
    CHECK(calls == 1 && out.len == plain.len + 1);
    ai_strbuf_clear(&out);
    CHECK(ai_request_delta(&mw, "abc", 3, &out) == 0 && calls == 2);
    CHECK_STR(out.s, "ABC");
    ai_strbuf_clear(&out);
    mw.before_send = refuse;
    CHECK(ai_request_build(&mw, &conf, &chat, NULL, &out, err, sizeof err) < 0 && calls == 3);
    CHECK_STR(err, "not today");
    ai_chat_free(&chat);
    ai_strbuf_free(&plain);
    ai_strbuf_free(&out);
}

void run_ai_tests(void)
{
    RUN(test_ai_strbuf);
    RUN(test_ai_strbuf_clean);
    RUN(test_ai_json_write);
    RUN(test_ai_json_strings);
    RUN(test_ai_json_read);
    RUN(test_ai_sse);
    RUN(test_ai_sse_limits);
    RUN(test_ai_error_text);
    RUN(test_ai_config_parse);
    RUN(test_ai_config_errors);
    RUN(test_ai_config_models);
    RUN(test_ai_config_model_errors);
    RUN(test_ai_config_project);
    RUN(test_ai_config_tiers);
    RUN(test_ai_key_is_safe);
    RUN(test_ai_chat);
    RUN(test_ai_claude_request);
    RUN(test_ai_age);
    RUN(test_ai_curl_config);
    RUN(test_ai_middleware);
}
