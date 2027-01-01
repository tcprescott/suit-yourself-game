/* Ours, in place of a header of Apple's that may not be passed on: what POSIX says is in it. */
#pragma once
#include <sys/cdefs.h>
#include <_types.h>
#define NL_SETD 1
#define NL_CAT_LOCALE 1
typedef struct __nl_cat_d *nl_catd;
typedef __darwin_nl_item nl_item;
__BEGIN_DECLS
nl_catd catopen(const char *, int);
char *catgets(nl_catd, int, int, const char *);
int catclose(nl_catd);
__END_DECLS
