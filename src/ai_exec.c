/* ai_exec.c — run_cmd's check: is this a command that may run, and does the
 * user have to be asked first? See ai_tools.h. Running it is ai_run.c's job. */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "ai_tools.h"
#include "runner.h"

/* A file of the project that the AI may not read, or a link that leads out
 * of it? Then `cat` should not show it without a question either. Only asks
 * about what is there: "HEAD" or "-v" are no files. */
static int hidden_file(const AiToolEnv *env, AiFs *fs, const char *name)
{
    char path[2 * AI_PATH_MAX];
    struct stat st;
    AiPath p;
    AiStrBuf why = { 0 }; /* freed below */
    if (!*name || (size_t)snprintf(path, sizeof path, "%s/%s", env->root, name) >= sizeof path ||
        lstat(path, &st) < 0)
        return 0;
    int hidden = ai_fs_find(fs, name, &p, &why) < 0;
    ai_strbuf_free(&why);
    return hidden;
}

/* The argument, or a part of it after = : or , */
static int names_hidden(const AiToolEnv *env, AiFs *fs, const char *arg)
{
    for (const char *p = arg;; p++) {
        if (hidden_file(env, fs, p))
            return 1;
        p += strcspn(p, "=:,");
        if (!*p)
            return 0;
    }
}

int ai_exec_check(const AiToolEnv *env, AiFs *fs, const AiStrBuf *cmd, AiToolResult *r,
                  AiStrBuf *why)
{
    const char *bad;
    char **argv; /* r takes it, or it is freed here */
    if (ai_policy_split(ai_strbuf_str(cmd), cmd->len, &argv, &bad) < 0) {
        ai_strbuf_puts(why, bad);
        return -1;
    }
    AiExec e = ai_policy_exec(env->conf, (const char *const *)argv, !env->stage);
    if (e.tier == AI_TIER_DENY) {
        ai_strbuf_printf(why, "%s. These can run: ", e.why);
        ai_policy_commands(env->conf, !env->stage, why);
        runner_free_args(argv);
        return -1;
    }
    for (size_t i = 1; e.tier == AI_TIER_ALLOW && argv[i]; i++)
        if (names_hidden(env, fs, argv[i]))
            e = (AiExec){ AI_TIER_ASK, "names a file hidden from the AI" };
    r->argv = argv;
    r->asks = e.tier == AI_TIER_ASK ? e.why : NULL;
    return 0;
}
