/* keymap.h — key dispatch, the remappable action table, and keys.conf loading.
 *
 * Adding a keybinding = one row in keymap_table.c's `actions` table, e.g.
 *     { "toggle_case", act_toggle_case, N, "~", "Toggle case" },
 * The row's name and default keys show up in keys.conf (:keys) automatically.
 * Live bindings are stored in ed->keys; users override them in
 * ~/.config/soap/keys.conf.
 */
#ifndef SOAP_KEYMAP_H
#define SOAP_KEYMAP_H

#include "soap.h"

/* A fixed (non-remappable) binding: INSERT mode and the ':' '/' prompt. */
typedef struct {
    int keys[SOAP_KEYSEQ_MAX];  /* zero-terminated unless full */
    KeyAction fn;
    const char *help;
} KeyBinding;

int keymap_init(SoapEditor *ed);                 /* load the built-in keys */
void keymap_handle(SoapEditor *ed, int key);
/* Run an action as if its keys were typed (repeats it for a count). */
void keymap_run(SoapEditor *ed, KeyAction fn);
KeyAction keymap_lookup(const SoapEditor *ed, Mode mode, const int *keys, size_t n);
const KeySchema *keymap_schema(void);
/* First key bound to `action` in mode km (KM_*), e.g. "C-\\". 0 or -1. */
int keymap_key_for(const SoapEditor *ed, int km, const char *action, char *out, size_t cap);
/* The same for people: "Alt+e" instead of "M-e". */
int keymap_label(const SoapEditor *ed, int km, const char *action, char *out, size_t cap);
/* All keys bound to `action`, joined by `sep`, e.g. "Esc jj". 0 or -1. */
int keymap_keys_for(const SoapEditor *ed, int km, const char *action, const char *sep,
                    char *out, size_t cap);

/* keys.conf */
int keymap_config_path(char *out, size_t cap);   /* $HOME/.config/soap/keys.conf */
int keymap_apply_text(SoapEditor *ed, const char *text, KeyConfError *err);
void keymap_report_error(SoapEditor *ed, const KeyConfError *err);
int keymap_load_user_config(SoapEditor *ed);     /* startup; -1 = bad file, msg set */
int keymap_write_defaults(const char *path, const KeyConfNote *notes, size_t nnotes);
/* Add sections that are new since an existing keys.conf was written. */
int keymap_upgrade_file(const char *path, int *changed);

/* Small files under ~/.config/soap (keys.conf, ai.conf). */
char *conf_read_text(const char *path);          /* malloc'd, at most 1 MiB; NULL + errno */
int conf_make_parent_dirs(const char *path);     /* mkdir -p for its folder; 0 or -1 */

#endif
