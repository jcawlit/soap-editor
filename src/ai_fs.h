/* ai_fs.h — the only way the AI's tools reach the disk.
 *
 * Paths are resolved with realpath(), so a link or a .. cannot lead out of
 * the project, and what is checked is what is opened. Which files inside are
 * blocked is ai_policy.h's decision; the .gitignore and .aiignore files it
 * needs are read here, from the git repository's top folder down, whether
 * or not there is a git. An AiFs is made for one tool call and then freed,
 * so edited ignore files count at once.
 *
 * In a worktree (ai_worktree.h) the files are the AI's copies, but the ignore
 * files are still the user's own: what the AI may see is not for a copy to say.
 */
#ifndef SOAP_AI_FS_H
#define SOAP_AI_FS_H

#include "ai_policy.h"

#define AI_FS_FILE_MAX (4u << 20) /* larger files are not read */

typedef struct {
    const char *root;  /* the project's real path; borrowed */
    char *top;         /* where the ignore files start: at or above root; owned */
    char *prefix;      /* root below top: "" or "sub/folder/"; owned */
    char *rules_top;   /* the ignore files are read here instead of in top; or NULL; owned */
    AiRules rules;
    AiStrBuf secrets;  /* a line per file that only a ! pattern allows */
} AiFs;

typedef struct {
    char full[AI_PATH_MAX]; /* its real path */
    char rel[AI_PATH_MAX];  /* the same below the root */
    int exists, is_dir;
} AiPath;

int ai_fs_init(AiFs *fs, const char *root, AiStrBuf *why); /* 0 or -1; free it either way */
/* `root` is a copy of the folder `rules` in a worktree. NULL = no copy. */
int ai_fs_init_copy(AiFs *fs, const char *root, const char *rules, AiStrBuf *why);
void ai_fs_free(AiFs *fs);

/* Look up a path from the model or the user. A file that does not exist yet
 * is fine (exists = 0) if its folder is inside. 0, or -1 with the reason. */
int ai_fs_find(AiFs *fs, const char *path, AiPath *out, AiStrBuf *why);
/* The text of a file that was found. 0, or -1: no regular file, binary... */
int ai_fs_read(const AiPath *p, AiStrBuf *out, AiStrBuf *why);

/* ai_write.c: change a file that was found. New folders on its way are made;
 * a link is never followed. 0, or -1 with the reason. */
int ai_fs_write(const AiFs *fs, const AiPath *p, const char *s, size_t len, AiStrBuf *why);
int ai_fs_remove(const AiPath *p, AiStrBuf *why);
int ai_fs_opened(int fd, const char *full); /* is this file open there, and no other? */

/* ai_walk.c: every allowed file, folder by folder in a fixed order; links
 * are not followed. `dir` and `name` are for ai_fs_read_at(). `fn` says
 * whether it used the file. 1 if the walk gave up: it took over a second. */
typedef enum { AI_WALK_USED, AI_WALK_UNUSED, AI_WALK_STOP } AiWalk;
typedef AiWalk (*AiWalkFn)(void *ctx, const char *rel, int dir, const char *name);
int ai_fs_walk(AiFs *fs, AiWalkFn fn, void *ctx);
int ai_fs_read_at(int dir, const char *name, AiStrBuf *out); /* 0 or -1 */


/* The ignore files of one folder; `base` is its path below fs->top, with a /
 * at its end. 0, or -1 with the reason: then nothing in it may be shown. */
int ai_fs_load_dir(AiFs *fs, int dir, const char *base, AiStrBuf *why);
#define AI_OPEN_DIR (O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_DIRECTORY)

#endif
