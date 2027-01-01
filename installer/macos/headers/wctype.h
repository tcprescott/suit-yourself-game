/* Ours, in place of a header of Apple's that may not be passed on: what the C standard says is in it. */
#pragma once
#include <sys/cdefs.h>
#include <_types.h>
#ifndef WEOF
#define WEOF ((__darwin_wint_t)-1)
#endif
typedef __darwin_wint_t wint_t;
typedef __darwin_wctype_t wctype_t;
typedef __darwin_wctrans_t wctrans_t;
__BEGIN_DECLS
int iswalnum(wint_t);
int iswalpha(wint_t);
int iswblank(wint_t);
int iswcntrl(wint_t);
int iswdigit(wint_t);
int iswgraph(wint_t);
int iswlower(wint_t);
int iswprint(wint_t);
int iswpunct(wint_t);
int iswspace(wint_t);
int iswupper(wint_t);
int iswxdigit(wint_t);
int iswctype(wint_t, wctype_t);
wint_t towlower(wint_t);
wint_t towupper(wint_t);
wint_t towctrans(wint_t, wctrans_t);
wctype_t wctype(const char *);
wctrans_t wctrans(const char *);
__END_DECLS
