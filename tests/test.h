/* test.h — the shared test harness and helpers (defined in test_main.c). */
#ifndef SOAP_TEST_H
#define SOAP_TEST_H

#include <stdio.h>
#include <string.h>

#include "buffer.h"
#include "soap.h"

extern int g_checks, g_failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        g_checks++;                                                              \
        if (!(cond)) {                                                           \
            g_failures++;                                                        \
            fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                        \
    } while (0)

#define CHECK_STR(got, want)                                                     \
    do {                                                                         \
        const char *g_ = (got), *w_ = (want);                                    \
        g_checks++;                                                              \
        if (!g_ || strcmp(g_, w_) != 0) {                                        \
            g_failures++;                                                        \
            fprintf(stderr, "  FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, \
                    __LINE__, g_ ? g_ : "(null)", w_);                           \
        }                                                                        \
    } while (0)

#define RUN(test)                    \
    do {                             \
        printf("  %-34s", #test);    \
        int before_ = g_failures;    \
        test();                      \
        puts(g_failures == before_ ? "ok" : "FAILED"); \
    } while (0)

const char *tmp_path(const char *name);          /* under the test's temp dir */
void write_file(const char *path, const char *text);
char *read_file(const char *path);               /* static storage */
Buffer *buf_from(const char *text);
const char *text_of(const Buffer *b);            /* lines joined by '\n'; static */
SoapEditor *editor_in(const char *path);         /* a file or a directory */
void type(SoapEditor *ed, const char *keys);     /* plain characters as keys */
void command(SoapEditor *ed, const char *line);  /* ':' line Enter */
int no_children(void);                           /* 1 if every child was reaped */

void run_editing_tests(void);                    /* test_editing.c */
void run_mouse_tests(void);                      /* test_mouse.c */
void run_trust_tests(void);                      /* test_trust.c */
void run_review_tests(void);                     /* test_review.c */
void run_vibe_tests(void);                       /* test_vibe.c */
void run_tips_tests(void);                       /* test_tips.c */
void run_focus_tests(void);                      /* test_focus.c */
void run_grep_tests(void);                       /* test_grep.c */
void run_git_tests(void);                        /* test_git.c */
void run_feature_tests(void);                    /* test_features.c */
void rm_rf(const char *path);                    /* test_main.c */
void run_ai_tests(void);                         /* test_ai.c */
void run_ai_ui_tests(void);                      /* test_ai_ui.c */
void run_ai_agent_tests(void);                   /* test_ai_agent.c */
void run_ai_tools_tests(void);                   /* test_ai_tools.c */
void run_ai_diff_tests(void);                    /* test_ai_diff.c */
void run_ai_review_tests(void);                  /* test_ai_review.c */
void run_ai_exec_tests(void);                    /* test_ai_exec.c */
void run_ai_run_tests(void);                     /* test_ai_run.c */
void run_ai_orch_tests(void);                    /* test_ai_orch.c */
void run_ai_worktree_tests(void);                /* test_ai_worktree.c */
void run_ai_brief_tests(void);                   /* test_ai_brief.c */

#endif
