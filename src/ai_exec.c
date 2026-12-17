/* ai_exec.c — run_cmd's check: is this a command line that may run, and does
 * the user have to be asked first? See ai_tools.h. Running it is ai_run.c's
 * job. */
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ai_tools.h"

#define MATCHES_MAX 2000 /* files a pattern may stand for, to be checked */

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

/* What sh would make of a pattern in the AI's folder: does it stand for a
 * hidden file? -1 = for too many to tell. */
static int pattern_hidden(const AiToolEnv *env, AiFs *fs, const char *word)
{
    AiStrBuf pat = { 0 }; /* freed below */
    glob_t g;
    for (const char *s = env->root; *s; s++) { /* the folder's name is no pattern */
        if (strchr("*?[\\", *s))
            ai_strbuf_add(&pat, "\\", 1);
        ai_strbuf_add(&pat, s, 1);
    }
    ai_strbuf_printf(&pat, "/%s", word);
    int oom = pat.oom;
    if (oom || glob(pat.s, GLOB_NOSORT, NULL, &g) != 0) {
        ai_strbuf_free(&pat);
        return oom ? -1 : 0; /* no match: sh passes it on as it is */
    }
    size_t skip = strlen(env->root) + 1;
    int hidden = g.gl_pathc > MATCHES_MAX ? -1 : 0;
    for (size_t i = 0; !hidden && i < g.gl_pathc; i++) {
        const char *rel = strlen(g.gl_pathv[i]) > skip ? g.gl_pathv[i] + skip : "";
        hidden = ai_policy_secret_name(rel) || names_hidden(env, fs, rel);
    }
    globfree(&g);
    ai_strbuf_free(&pat);
    return hidden;
}

/* What the policy cannot know: which files are there. */
static AiExec look(const AiToolEnv *env, AiFs *fs, const AiShell *sh, AiExec e)
{
    for (size_t i = 0; e.tier != AI_TIER_ASK && i < sh->n; i++) {
        const AiShellSeg *g = &sh->segs[i];
        for (size_t k = 0; e.tier != AI_TIER_ASK && k < g->nwords; k++) {
            int p = g->globbed[k] ? pattern_hidden(env, fs, g->words[k]) : 0;
            if (k && names_hidden(env, fs, g->words[k]))
                e = (AiExec){ AI_TIER_ASK, "it names a file hidden from the AI", 0 };
            else if (p)
                e = (AiExec){ AI_TIER_ASK, p < 0 ? "a pattern in it stands for too many files"
                                                 : "a pattern in it stands for a hidden file", 0 };
        }
        for (size_t k = 0; e.tier != AI_TIER_ASK && k < g->nredirs; k++)
            if (g->redirs[k].target && names_hidden(env, fs, g->redirs[k].target))
                e = (AiExec){ AI_TIER_ASK, "it names a file hidden from the AI", 0 };
    }
    return e;
}

int ai_exec_check(const AiToolEnv *env, AiFs *fs, const AiStrBuf *cmd, AiToolResult *r,
                  AiStrBuf *why)
{
    const char *bad;
    AiShell sh; /* freed below */
    if (ai_shell_parse(&sh, ai_strbuf_str(cmd), cmd->len, &bad) < 0) {
        ai_strbuf_puts(why, bad);
        return -1;
    }
    AiExec e = ai_policy_exec(env->conf, env->brief, &sh, !env->stage);
    if (e.tier == AI_TIER_DENY) {
        ai_strbuf_printf(why, "%s. These can run: ", e.why);
        ai_policy_commands(env->conf, !env->stage, why);
        ai_shell_free(&sh);
        return -1;
    }
    if (e.tier == AI_TIER_ALLOW || e.scopable) {
        AiExec seen = look(env, fs, &sh, (AiExec){ AI_TIER_ALLOW, NULL, 0 });
        e = seen.tier == AI_TIER_ASK ? seen : e;
    }
    ai_shell_free(&sh);
    r->cmd = malloc(cmd->len + 1);
    if (!r->cmd) {
        ai_strbuf_puts(why, "out of memory");
        return -1;
    }
    memcpy(r->cmd, ai_strbuf_str(cmd), cmd->len + 1);
    r->asks = e.tier == AI_TIER_ASK ? e.why : NULL;
    r->scopable = e.tier == AI_TIER_ASK && e.scopable;
    return 0;
}
