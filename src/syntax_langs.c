/* syntax_langs.c — the languages soap colours. See syntax.h.
 * To add one: write its word lists and one row in languages[] below. */
#include "syntax.h"

#include <string.h>

static const char *const c_match[] = { ".c", ".h", NULL };
static const char *const c_keywords[] = {
    "auto", "break", "case", "const", "continue", "default", "do", "else", "enum",
    "extern", "for", "goto", "if", "inline", "register", "restrict", "return", "sizeof",
    "static", "struct", "switch", "typedef", "union", "volatile", "while", "NULL",
    "true", "false", "_Static_assert", "_Noreturn", "_Alignof", NULL,
};
static const char *const c_types[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
    "bool", "_Bool", "FILE", "va_list", "DIR", NULL,
};

static const char *const cpp_match[] = { ".cpp", ".cc", ".cxx", ".hpp", ".hh", NULL };
static const char *const cpp_keywords[] = {
    "alignas", "alignof", "auto", "break", "case", "catch", "class", "const", "constexpr",
    "consteval", "continue", "co_await", "co_return", "co_yield", "decltype", "default",
    "delete", "do", "else", "enum", "explicit", "export", "extern", "false", "final", "for",
    "friend", "goto", "if", "inline", "mutable", "namespace", "new", "noexcept", "nullptr",
    "operator", "override", "private", "protected", "public", "return", "sizeof", "static",
    "static_assert", "struct", "switch", "template", "this", "throw", "true", "try",
    "typedef", "typename", "union", "using", "virtual", "volatile", "while", NULL,
};
static const char *const cpp_types[] = {
    "void", "bool", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
    "string", "string_view", "vector", "map", "unordered_map", "set", "optional", "variant",
    "unique_ptr", "shared_ptr", "span", "pair", "tuple", "size_t", NULL,
};

static const char *const rust_match[] = { ".rs", NULL };
static const char *const rust_keywords[] = {
    "as", "async", "await", "break", "const", "continue", "crate", "dyn", "else", "enum",
    "extern", "false", "fn", "for", "if", "impl", "in", "let", "loop", "match", "mod",
    "move", "mut", "pub", "ref", "return", "self", "Self", "static", "struct", "super",
    "trait", "true", "type", "unsafe", "use", "where", "while", NULL,
};
static const char *const rust_types[] = {
    "bool", "char", "str", "i8", "i16", "i32", "i64", "i128", "isize", "u8", "u16", "u32",
    "u64", "u128", "usize", "f32", "f64", "String", "Vec", "Option", "Result", "Box",
    "Rc", "Arc", "HashMap", "HashSet", "Some", "None", "Ok", "Err", NULL,
};

static const char *const go_match[] = { ".go", NULL };
static const char *const go_keywords[] = {
    "break", "case", "chan", "const", "continue", "default", "defer", "else", "fallthrough",
    "for", "func", "go", "goto", "if", "import", "interface", "map", "package", "range",
    "return", "select", "struct", "switch", "type", "var", "true", "false", "nil", "iota",
    NULL,
};
static const char *const go_types[] = {
    "any", "bool", "byte", "comparable", "complex64", "complex128", "error", "float32",
    "float64", "int", "int8", "int16", "int32", "int64", "rune", "string", "uint", "uint8",
    "uint16", "uint32", "uint64", "uintptr", "append", "cap", "close", "copy", "delete",
    "len", "make", "new", "panic", "recover", NULL,
};
static const char *const go_multi[] = { "`", NULL };

static const char *const make_match[] = { "Makefile", "makefile", "GNUmakefile", ".mk", NULL };
static const char *const make_keywords[] = {
    "ifeq", "ifneq", "ifdef", "ifndef", "else", "endif", "include", "define", "endef",
    "export", "override", ".PHONY", NULL,
};

static const char *const sh_match[] = { ".sh", ".bash", ".zsh", NULL };
static const char *const sh_keywords[] = {
    "if", "then", "else", "elif", "fi", "for", "while", "until", "do", "done", "case",
    "esac", "in", "function", "return", "local", "export", "exit", "set", NULL,
};

static const char *const py_match[] = { ".py", ".pyi", "SConstruct", NULL };
static const char *const py_keywords[] = {
    "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del",
    "elif", "else", "except", "finally", "for", "from", "global", "if", "import", "in",
    "is", "lambda", "match", "case", "nonlocal", "not", "or", "pass", "raise", "return",
    "try", "while", "with", "yield", "True", "False", "None", NULL,
};
static const char *const py_types[] = {
    "self", "cls", "int", "float", "str", "bytes", "bool", "list", "dict", "set", "tuple",
    "object", "type", "range", "print", "len", "super", "Exception", "ValueError",
    "TypeError", "KeyError", "RuntimeError", "Any", "Optional", "Union", NULL,
};
static const char *const py_multi[] = { "\"\"\"", "'''", NULL };

static const char *const js_match[] = { ".js", ".mjs", ".cjs", ".jsx", NULL };
static const char *const ts_match[] = { ".ts", ".mts", ".cts", ".tsx", NULL };
static const char *const js_keywords[] = {
    "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger",
    "default", "delete", "do", "else", "export", "extends", "finally", "for", "from",
    "function", "get", "if", "import", "in", "instanceof", "let", "new", "of", "return",
    "set", "static", "super", "switch", "this", "throw", "try", "typeof", "var", "void",
    "while", "with", "yield", "true", "false", "null", "undefined", NULL,
};
static const char *const ts_keywords[] = {
    "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger",
    "default", "delete", "do", "else", "export", "extends", "finally", "for", "from",
    "function", "get", "if", "import", "in", "instanceof", "let", "new", "of", "return",
    "set", "static", "super", "switch", "this", "throw", "try", "typeof", "var", "void",
    "while", "with", "yield", "true", "false", "null", "undefined", "abstract", "as",
    "declare", "enum", "implements", "infer", "interface", "is", "keyof", "namespace",
    "override", "private", "protected", "public", "readonly", "satisfies", "type", NULL,
};
static const char *const js_types[] = {
    "Array", "Boolean", "Date", "Error", "JSON", "Map", "Math", "Number", "Object",
    "Promise", "RegExp", "Set", "String", "Symbol", "console", "document", "window",
    "module", "process", "require", NULL,
};
static const char *const ts_types[] = {
    "Array", "Boolean", "Date", "Error", "JSON", "Map", "Math", "Number", "Object",
    "Promise", "RegExp", "Set", "String", "Symbol", "console", "document", "window",
    "any", "bigint", "boolean", "never", "number", "object", "string", "symbol", "unknown",
    "Partial", "Pick", "Omit", "Record", "Required", "ReturnType", NULL,
};
static const char *const js_multi[] = { "`", NULL };

static const char *const json_match[] = { ".json", ".jsonc", ".jsonl", NULL };
static const char *const json_keywords[] = { "true", "false", "null", NULL };

static const char *const yaml_match[] = { ".yml", ".yaml", NULL };
static const char *const yaml_keywords[] = { "true", "false", "null", "yes", "no", "on", "off", NULL };

static const char *const toml_match[] = { ".toml", NULL };
static const char *const toml_keywords[] = { "true", "false", NULL };

static const char *const sql_match[] = { ".sql", NULL };
static const char *const sql_keywords[] = {
    "SELECT", "FROM", "WHERE", "INSERT", "INTO", "VALUES", "UPDATE", "SET", "DELETE",
    "CREATE", "TABLE", "INDEX", "DROP", "ALTER", "ADD", "JOIN", "LEFT", "RIGHT", "INNER",
    "OUTER", "ON", "AS", "AND", "OR", "NOT", "IN", "IS", "NULL", "ORDER", "BY", "GROUP",
    "HAVING", "LIMIT", "OFFSET", "DISTINCT", "UNION", "CASE", "WHEN", "THEN", "ELSE", "END",
    "PRIMARY", "KEY", "FOREIGN", "REFERENCES", "UNIQUE", "DEFAULT", "BEGIN", "COMMIT",
    "ROLLBACK", "select", "from", "where", "insert", "into", "values", "update", "set",
    "delete", "create", "table", "drop", "join", "on", "as", "and", "or", "not", "in",
    "is", "null", "order", "by", "group", "limit", NULL,
};
static const char *const sql_types[] = {
    "INT", "INTEGER", "BIGINT", "SMALLINT", "TEXT", "VARCHAR", "CHAR", "BOOLEAN", "BOOL",
    "REAL", "FLOAT", "DOUBLE", "NUMERIC", "DECIMAL", "DATE", "TIMESTAMP", "BLOB", "JSONB",
    "UUID", "int", "integer", "text", "varchar", "boolean", "timestamp", NULL,
};

static const char *const css_match[] = { ".css", ".scss", NULL };
static const char *const css_keywords[] = {
    "important", "inherit", "initial", "unset", "none", "auto", "block", "inline", "flex",
    "grid", "relative", "absolute", "fixed", "sticky", "solid", "dashed", "hidden", "visible",
    NULL,
};

static const char *const html_match[] = { ".html", ".htm", ".xml", ".svg", NULL };
static const char *const html_keywords[] = {
    "html", "head", "body", "div", "span", "section", "header", "footer", "main", "nav",
    "script", "style", "link", "meta", "title", "form", "input", "button", "a", "p", "ul",
    "ol", "li", "table", "tr", "td", "th", "img", "svg", "path", NULL,
};

static const char *const md_match[] = { ".md", ".markdown", NULL };
static const char *const diff_match[] = { ".diff", ".patch", NULL };
static const char *const none[] = { NULL };

static const SyntaxDef languages[] = {
    { .name = "c", .match = c_match, .keywords = c_keywords, .types = c_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .c_preproc = 1 },
    { .name = "cpp", .match = cpp_match, .keywords = cpp_keywords, .types = cpp_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .c_preproc = 1 },
    { .name = "rust", .match = rust_match, .keywords = rust_keywords, .types = rust_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/" },
    { .name = "go", .match = go_match, .keywords = go_keywords, .types = go_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .multi = go_multi },
    { .name = "make", .match = make_match, .keywords = make_keywords, .types = none,
      .line_comment = "#" },
    { .name = "sh", .match = sh_match, .keywords = sh_keywords, .types = none,
      .line_comment = "#" },
    { .name = "python", .match = py_match, .keywords = py_keywords, .types = py_types,
      .line_comment = "#", .multi = py_multi, .decorators = 1 },
    { .name = "javascript", .match = js_match, .keywords = js_keywords, .types = js_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .multi = js_multi },
    { .name = "typescript", .match = ts_match, .keywords = ts_keywords, .types = ts_types,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .multi = js_multi,
      .decorators = 1 },
    { .name = "json", .match = json_match, .keywords = json_keywords, .types = none,
      .line_comment = "//", .block_open = "/*", .block_close = "*/", .key_strings = 1 },
    { .name = "yaml", .match = yaml_match, .keywords = yaml_keywords, .types = none,
      .line_comment = "#" },
    { .name = "toml", .match = toml_match, .keywords = toml_keywords, .types = none,
      .line_comment = "#" },
    { .name = "sql", .match = sql_match, .keywords = sql_keywords, .types = sql_types,
      .line_comment = "--", .block_open = "/*", .block_close = "*/" },
    { .name = "css", .match = css_match, .keywords = css_keywords, .types = none,
      .block_open = "/*", .block_close = "*/", .decorators = 1 },
    { .name = "html", .match = html_match, .keywords = html_keywords, .types = none,
      .block_open = "<!--", .block_close = "-->" },
    { .name = "diff", .match = diff_match, .keywords = none, .types = none,
      .rules = SYN_DIFF },
    { .name = "markdown", .match = md_match, .keywords = none, .types = none,
      .rules = SYN_MD_FILE },
    { .name = "wiki", .match = none, .keywords = none, .types = none,
      .rules = SYN_MD_WIKI },
    { .name = "wiki-list", .match = none, .keywords = none, .types = none,
      .rules = SYN_MD_WIKI_LIST },
    { .name = "results", .match = none, .keywords = none, .types = none,
      .rules = SYN_RESULTS },
    { .name = "chat", .match = none, .keywords = none, .types = none,
      .rules = SYN_MD_CHAT },
};
#define NLANGS (sizeof languages / sizeof languages[0])

/* A Markdown fence keeps its language in Line.in_comment. */
_Static_assert(NLANGS <= SYNTAX_LANGS_MAX, "too many languages for syntax_md.c's line state");

const SyntaxDef *syntax_at(size_t i) { return i < NLANGS ? &languages[i] : NULL; }

const SyntaxDef *syntax_named(const char *name)
{
    for (size_t i = 0; i < NLANGS; i++)
        if (strcmp(languages[i].name, name) == 0)
            return &languages[i];
    return NULL;
}

const SyntaxDef *syntax_for_path(const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *ext = strrchr(base, '.');
    for (size_t i = 0; i < NLANGS; i++) {
        for (const char *const *m = languages[i].match; *m; m++) {
            if ((*m)[0] == '.' ? (ext && strcmp(ext, *m) == 0) : strcmp(base, *m) == 0)
                return &languages[i];
        }
    }
    return NULL;
}

/* Names people write after ``` that are neither a name nor an extension. */
static const struct {
    const char *says, *means;
} fence_names[] = {
    { "shell", "sh" },    { "zsh", "sh" },        { "console", "sh" }, { "python3", "python" },
    { "c++", "cpp" },     { "cxx", "cpp" },       { "makefile", "make" },
    { "node", "javascript" }, { "golang", "go" }, { "rs", "rust" },
};

long syntax_fence_language(const char *info, size_t len)
{
    char name[24], ext[26];
    size_t n = 0;
    while (n < len && n + 1 < sizeof name && info[n] != ' ' && info[n] != '{' && info[n] != ',') {
        char c = info[n];
        name[n++] = c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
    }
    name[n] = '\0';
    if (!n)
        return -1;
    for (size_t i = 0; i < sizeof fence_names / sizeof fence_names[0]; i++)
        if (strcmp(name, fence_names[i].says) == 0)
            memcpy(name, fence_names[i].means, strlen(fence_names[i].means) + 1);
    ext[0] = '.';
    memcpy(ext + 1, name, n + 1 < sizeof name ? strlen(name) + 1 : sizeof name);
    const SyntaxDef *d = syntax_named(name);
    d = d ? d : syntax_for_path(ext);
    return d && (!d->rules || d->rules == SYN_DIFF) ? (long)(d - languages) : -1;
}
