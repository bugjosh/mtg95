/* hlp.h - read a Windows Help file (.hlp, WinHelp 3.1/4) and write it as HTML pages. */
#ifndef HLP_H
#define HLP_H

typedef struct Hlp Hlp;

/* changes whenever the pages written change, so pages kept from an older version are made again */
#define HLP_HTML_VERSION 4

/* Load PATH. Returns NULL (and a reason through LOG, which may be NULL) if it cannot be read. */
Hlp *hlp_load(const char *path, void (*log)(const char *line));
void hlp_free(Hlp *h);

int hlp_topics(const Hlp *h);
const char *hlp_title(const Hlp *h);
/* topic number for a HELP_CONTEXT number (|CTXOMAP) or a context string (|CONTEXT); -1 if none */
int hlp_topic_by_id(const Hlp *h, long id);
int hlp_topic_by_name(const Hlp *h, const char *context);

/* Write DIR\index.html (contents, from the .CNT next to the .hlp if there is one), DIR\t<N>.html for
   each topic, DIR\bm<N>.bmp for its pictures and DIR\help.css. index.html is written last, so its
   presence means the set is complete. Returns the number of topic pages written, or -1. */
int hlp_write_html(const Hlp *h, const char *dir);

/* counts kept while writing, for testing: records whose formatting did not end exactly where
   expected, pictures that could not be decoded, and links whose target the file does not have */
void hlp_stats(const Hlp *h, int *bad_records, int *bad_pictures, int *dead_links);

#endif
