/* ai_outline.h — what a source file defines, and in which line.
 *
 * Line-based guesses, like those of lookup.h, for C and C++, Python,
 * JavaScript and TypeScript, Rust, Go, shell scripts and Markdown. Good
 * enough to find the part to read; no parser. Pure.
 */
#ifndef SOAP_AI_OUTLINE_H
#define SOAP_AI_OUTLINE_H

#include "ai_strbuf.h"

#define AI_OUTLINE_LANGUAGES "C, C++, Python, JavaScript, TypeScript, Rust, Go, shell, Markdown"

/* A line for each definition: "L22  static int find(const char *s)". The
 * language comes from the name, or from a #! line. Returns how many there
 * are, or -1 if it is none of the languages above. */
long ai_outline(const char *path, const char *text, size_t len, AiStrBuf *out);

#endif
