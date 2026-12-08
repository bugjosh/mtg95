/* hlptest: convert a .hlp to HTML in a folder and report how well it parsed.
   Usage: hlptest FILE.HLP OUTDIR [context-number ...] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "hlp.h"

static void logline(const char *s) { printf("log: %s\n", s); }

int main(int argc, char **argv)
{
    Hlp *h; int n, br, bp, dl, i; DWORD t;
    if (argc < 3) { fprintf(stderr, "usage: hlptest FILE.HLP OUTDIR [id ...]\n"); return 2; }
    t = GetTickCount();
    if (!(h = hlp_load(argv[1], logline))) return 1;
    printf("'%s': %d topics, loaded in %lu ms\n", hlp_title(h), hlp_topics(h), GetTickCount() - t);
    CreateDirectoryA(argv[2], NULL);
    t = GetTickCount();
    n = hlp_write_html(h, argv[2]);
    hlp_stats(h, &br, &bp, &dl);
    printf("wrote %d topic pages in %lu ms; records not parsed exactly: %d; pictures not decoded: %d; links to topics the file lacks: %d\n",
           n, GetTickCount() - t, br, bp, dl);
    for (i = 3; i < argc; i++) printf("context %s -> topic %d\n", argv[i], hlp_topic_by_id(h, atol(argv[i])));
    hlp_free(h);
    return 0;
}
