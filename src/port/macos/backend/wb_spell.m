#import <AppKit/AppKit.h>

#include "wb_spell.h"

enum {
    WB_SPC_NOT_FOUND = 0,
    WB_SPC_MAIN_DICT = 1,
    WB_SPC_IGNORE = 2,
    WB_SPC_REPLACE = 3,
    WB_SPC_REPLACE_XACT = 4
};

static NSInteger g_document_tag;
static NSMutableSet<NSString *> *g_ignored;
static NSMutableDictionary<NSString *, NSString *> *g_replacements;
static NSString *g_last_word;

static NSString *WBString(const char *text) {
    if (text == NULL) return @"";
    NSString *result = [NSString stringWithCString:text
                                          encoding:NSWindowsCP1252StringEncoding];
    if (result == nil)
        result = [NSString stringWithCString:text encoding:NSISOLatin1StringEncoding];
    return result != nil ? result : @"";
}

static void WBCopyString(NSString *value, char *out, size_t out_size) {
    if (out == NULL || out_size == 0) return;
    if (![value getCString:out maxLength:out_size
                  encoding:NSWindowsCP1252StringEncoding]) {
        NSData *data = [value dataUsingEncoding:NSWindowsCP1252StringEncoding
                           allowLossyConversion:YES];
        size_t count = MIN((size_t)data.length, out_size - 1);
        memcpy(out, data.bytes, count);
        out[count] = '\0';
    }
}

static void WBEnsureSession(void) {
    if (g_document_tag == 0)
        g_document_tag = [NSSpellChecker uniqueSpellDocumentTag];
    if (g_ignored == nil) g_ignored = [[NSMutableSet alloc] init];
    if (g_replacements == nil)
        g_replacements = [[NSMutableDictionary alloc] init];
}

void WBSpellSessionBegin(void) {
    @autoreleasepool {
        if (g_document_tag != 0)
            [[NSSpellChecker sharedSpellChecker]
                closeSpellDocumentWithTag:g_document_tag];
        g_document_tag = [NSSpellChecker uniqueSpellDocumentTag];
        g_ignored = [[NSMutableSet alloc] init];
        g_replacements = [[NSMutableDictionary alloc] init];
        g_last_word = nil;
    }
}

void WBSpellSessionEnd(void) {
    @autoreleasepool {
        if (g_document_tag != 0)
            [[NSSpellChecker sharedSpellChecker]
                closeSpellDocumentWithTag:g_document_tag];
        g_document_tag = 0;
        g_ignored = nil;
        g_replacements = nil;
        g_last_word = nil;
    }
}

int WBSpellLookup(const char *word, char *replacement, size_t replacement_size) {
    @autoreleasepool {
        WBEnsureSession();
        NSString *candidate = WBString(word);
        NSString *key = candidate.lowercaseString;
        g_last_word = candidate;
        if (replacement != NULL && replacement_size != 0) replacement[0] = '\0';

        NSString *cached = g_replacements[key];
        if (cached != nil) {
            WBCopyString(cached, replacement, replacement_size);
            return WB_SPC_REPLACE_XACT;
        }
        if ([g_ignored containsObject:key]) return WB_SPC_IGNORE;
        if (candidate.length == 0) return WB_SPC_MAIN_DICT;

        NSRange miss = [[NSSpellChecker sharedSpellChecker]
            checkSpellingOfString:candidate
                       startingAt:0
                         language:@"en_US"
                             wrap:NO
           inSpellDocumentWithTag:g_document_tag
                        wordCount:NULL];
        return miss.location == NSNotFound ? WB_SPC_MAIN_DICT : WB_SPC_NOT_FOUND;
    }
}

size_t WBSpellSuggestions(const char *word, char *packed, size_t packed_size) {
    @autoreleasepool {
        WBEnsureSession();
        if (packed == NULL || packed_size == 0) return 0;
        packed[0] = '\0';
        NSString *candidate = word != NULL ? WBString(word) : g_last_word;
        if (candidate.length == 0) return 1;
        NSArray<NSString *> *guesses = [[NSSpellChecker sharedSpellChecker]
            guessesForWordRange:NSMakeRange(0, candidate.length)
                       inString:candidate
                       language:@"en_US"
         inSpellDocumentWithTag:g_document_tag];
        size_t used = 0;
        for (NSString *guess in guesses) {
            char converted[256];
            WBCopyString(guess, converted, sizeof(converted));
            size_t length = strlen(converted);
            if (length == 0 || used + length + 2 > packed_size) continue;
            memcpy(packed + used, converted, length);
            used += length;
            packed[used++] = 1;
            if (used >= packed_size - 1 || used > 1024) break;
        }
        packed[used++] = '\0';
        return used;
    }
}

int WBSpellCache(int mode, const char *word, const char *replacement) {
    @autoreleasepool {
        WBEnsureSession();
        NSString *key = WBString(word).lowercaseString;
        if (key.length == 0) return 0;
        if (mode == WB_SPC_IGNORE) {
            [g_ignored addObject:key];
            return 1;
        }
        if (mode == WB_SPC_REPLACE || mode == WB_SPC_REPLACE_XACT) {
            NSString *value = WBString(replacement);
            if (value.length == 0) return 0;
            g_replacements[key] = value;
            return 1;
        }
        return 0;
    }
}

int WBSpellLearn(const char *word) {
    @autoreleasepool {
        NSString *value = WBString(word);
        if (value.length == 0) return 0;
        [[NSSpellChecker sharedSpellChecker] learnWord:value];
        return 1;
    }
}

int WBSpellUnlearn(const char *word) {
    @autoreleasepool {
        NSString *value = WBString(word);
        if (value.length == 0) return 0;
        [[NSSpellChecker sharedSpellChecker] unlearnWord:value];
        return 1;
    }
}
