#pragma once

/* Compile-time CAB/control contract reconstructed from Opus/dlg/search.des. */
/* The shared Search/Replace controls occupy +0 through +3 (tmc.h).
   Both dialogs intentionally use +4 for the search edit so the common
   FDlgSearchRepl callback can address it by the same TMC. */
#define tmcSearch       (tmcUserMin + 4)
#define tmcSFmt         (tmcUserMin + 5)
#define sabSFmt         0

typedef struct _CABSEARCH
{
	CABH cabh;
	WORD sab;
	CHAR **hszSearch;
	BOOL fWholeWord;
	BOOL fMatchUpLow;
	int iDirection;
	BOOL fFormatted;
} CABSEARCH;

typedef CABSEARCH **HCABSEARCH;
#define cabiCABSEARCH Cabi((sizeof(CABSEARCH) + sizeof(WORD) - 1) / sizeof(WORD), 1)
