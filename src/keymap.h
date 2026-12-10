/* keymap.h — key dispatch, the remappable action table, and keys.conf loading.
 *
 * Adding a keybinding = one row in keymap.c's `actions` table, e.g.
 *     { "join", act_join, N, "J", "Join lines" },
 * The row's name and default keys show up in keys.conf (:keys) automatically.
 * Live bindings are stored in ed->keys; users override them in
 * ~/.config/trim/keys.conf.
 */
#ifndef TRIM_KEYMAP_H
#define TRIM_KEYMAP_H

#include "trim.h"

/* A fixed (non-remappable) binding: INSERT mode and the ':' '/' prompt. */
typedef struct {
    int keys[TRIM_KEYSEQ_MAX];  /* zero-terminated unless full */
    KeyAction fn;
    const char *help;
} KeyBinding;

int keymap_init(TrimEditor *ed);                 /* load the built-in keys */
void keymap_handle(TrimEditor *ed, int key);
KeyAction keymap_lookup(const TrimEditor *ed, Mode mode, const int *keys, size_t n);
const KeySchema *keymap_schema(void);
/* First key bound to `action` in mode km (KM_*), e.g. "C-\\". 0 or -1. */
int keymap_key_for(const TrimEditor *ed, int km, const char *action, char *out, size_t cap);

/* keys.conf */
int keymap_config_path(char *out, size_t cap);   /* $HOME/.config/trim/keys.conf */
int keymap_apply_text(TrimEditor *ed, const char *text, KeyConfError *err);
void keymap_report_error(TrimEditor *ed, const KeyConfError *err);
int keymap_load_user_config(TrimEditor *ed);     /* startup; -1 = bad file, msg set */
int keymap_write_defaults(const char *path, const KeyConfNote *notes, size_t nnotes);

#endif
