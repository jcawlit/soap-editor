/* wiki.h — the :wiki pages: text building, search and links. No I/O.
 *
 * Pages are docs/wiki/NAME.md, compiled in by tools/wikigen.c (Makefile) as
 * `wiki_pages`. A page's first line is "# Title — summary". A line that is
 * exactly "{{keys}}" or "{{commands}}" shows the live key / command tables.
 * Showing the text in a tab is commands_tools.c's job (wiki_show).
 */
#ifndef SOAP_WIKI_H
#define SOAP_WIKI_H

#include <stddef.h>

#include "soap.h"

typedef struct {
    const char *name;           /* file name without ".md" */
    const char *const *lines;   /* NULL-terminated */
} WikiPage;

extern const WikiPage wiki_pages[];  /* build/wiki_pages.c (generated) */
extern const size_t wiki_npages;

const WikiPage *wiki_find(const char *name);

/* Each returns a malloc'd string the caller frees, or NULL (out of memory). */
char *wiki_index_text(size_t *len);
char *wiki_page_text(const SoapEditor *ed, const WikiPage *p, size_t *len);
/* Pages and lines containing every word of `query` (any case). */
char *wiki_search_text(const SoapEditor *ed, const char *query, size_t *len, size_t *hits);

/* The link on a wiki line: in the index or search results the leading
 * "name" or "name:LINE", in a page a ":wiki name" mention. Returns the page
 * (and its 0-based row in *row) or NULL. */
const WikiPage *wiki_link(const char *line, size_t len, int is_list, size_t *row);

#endif
