#ifndef WB_SPELL_H
#define WB_SPELL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void WBSpellSessionBegin(void);
void WBSpellSessionEnd(void);
int WBSpellLookup(const char *word, char *replacement, size_t replacement_size);
size_t WBSpellSuggestions(const char *word, char *packed, size_t packed_size);
int WBSpellCache(int mode, const char *word, const char *replacement);
int WBSpellLearn(const char *word);
int WBSpellUnlearn(const char *word);

#ifdef __cplusplus
}
#endif

#endif
