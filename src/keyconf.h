/* keyconf.h — the keys.conf format: key names, parsing, validation, writing.
 *
 * Pure logic only: strings in, structs/strings out. No files, no terminal,
 * no editor state. keymap_table.c supplies the action table (the
 * "schema"); keymap_conf.c does the file I/O.
 *
 *   [normal]
 *   workspace_next = Tab gt   # Next workspace
 *   left     = h Left     # several keys per action; empty value = unbound
 */
#ifndef SOAP_KEYCONF_H
#define SOAP_KEYCONF_H

#include <stddef.h>

#define KEYCONF_SEQ_MAX 3       /* longest key sequence, e.g. "gg" */
#define KEYCONF_MAX_BINDS 128   /* per mode */
#define KEYCONF_MAX_ACTIONS 128

/* The remappable modes, i.e. the sections of keys.conf. */
enum { KM_NORMAL, KM_INSERT, KM_VISUAL, KM_TREE, KM_TERM, KM_COUNT };
#define KM_BIT(m) (1u << (m))
/* In KeyActionDef.modes: an operator (d c y). Its key may start longer
 * sequences ("d" and "dd"): the operator itself handles what follows. */
#define KM_OPERATOR (1u << 15)
/* On actions added after the first release: their default keys give way to
 * keys an existing keys.conf already uses for something else. */
#define KM_LATER (1u << 14)

struct SoapEditor;
typedef void (*KeyAction)(struct SoapEditor *ed);

/* One row of keymap_table.c's action table. */
typedef struct {
    const char *name;   /* identifier used in keys.conf */
    KeyAction fn;
    unsigned modes;     /* KM_BIT(KM_NORMAL) | ... */
    const char *keys;   /* default keys, space-separated: "h Left" */
    const char *help;
} KeyActionDef;

/* Lockout protection: in `mode`, at least one of `any_of` must stay bound. */
typedef struct {
    int mode;
    const char *any_of[4];  /* NULL-terminated */
} KeyRequirement;

typedef struct {
    const KeyActionDef *actions;
    size_t nactions;
    const KeyRequirement *required;
    size_t nrequired;
} KeySchema;

typedef struct {
    int keys[KEYCONF_SEQ_MAX];  /* zero-terminated unless full */
    int action;                 /* index into the schema's actions */
    int line;                   /* keys.conf line that set it; 0 = default */
} KeyBind;

typedef struct {
    KeyBind binds[KM_COUNT][KEYCONF_MAX_BINDS];
    size_t nbinds[KM_COUNT];
} KeyConf;

typedef struct {
    int line;         /* 1-based line in keys.conf; 0 if not tied to a line */
    char msg[160];
} KeyConfError;

/* A "name  help" line for the read-only [commands] reference section. */
typedef struct {
    const char *name;
    const char *help;
} KeyConfNote;

/* "gT" / "C-r" / "C-\\" / "S-Tab" <-> key codes. Return 0 on success, -1 if invalid. */
int keyconf_parse_key(const char *token, int keys[KEYCONF_SEQ_MAX]);
int keyconf_format_key(const int keys[KEYCONF_SEQ_MAX], char *out, size_t cap);

const char *keyconf_mode_name(int mode);  /* "normal", "insert", "visual", "tree", "term" */

/* Build the built-in bindings, then apply `text` (may be NULL) on top and
 * validate. On failure `out` is unspecified and `err` says what and where. */
int keyconf_load(const KeySchema *s, const char *text, KeyConf *out, KeyConfError *err);

/* Render `kc` as keys.conf text, ending with a commented [commands] list.
 * Returns a malloc'd NUL-terminated string the caller frees, or NULL. */
char *keyconf_serialize(const KeySchema *s, const KeyConf *kc,
                        const KeyConfNote *notes, size_t nnotes);

/* Bring an older keys.conf up to date without touching the user's lines:
 * refresh the generated comment header and append any missing mode section
 * (e.g. [insert]) with its default keys. Returns malloc'd text (caller frees)
 * or NULL; *changed says whether it differs from `old`. */
char *keyconf_upgrade(const KeySchema *s, const KeyConf *defaults, const char *old, int *changed);

#endif
