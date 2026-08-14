#ifndef OPUS_MARKDOWN_H
#define OPUS_MARKDOWN_H

#ifdef __cplusplus
extern "C" {
#endif

int OpusMarkdownPathIsMarkdown(const char *path);
int OpusMarkdownToTextFile(const char *markdown_path, const char *text_path);
int OpusMarkdownRtfFileToMarkdown(const char *rtf_path,
                                  const char *markdown_path);

int OpusMarkdownPendingRunCount(void);
int OpusMarkdownPendingParagraphCount(void);
int OpusMarkdownGetPendingRun(int index, long *cp_first, long *cp_lim,
                              int *bold, int *italic, int *underline,
                              int *half_points, int *monospace);
int OpusMarkdownGetPendingParagraph(int index, long *cp_first, long *cp_lim,
                                    int *left_indent, int *first_line_indent,
                                    int *space_before, int *space_after,
                                    int *keep_with_next);
void OpusMarkdownClearPendingFormatting(void);

#ifdef __cplusplus
}
#endif

#endif
