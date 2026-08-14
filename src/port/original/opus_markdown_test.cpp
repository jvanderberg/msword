#include "opus_markdown.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace {

bool write(const char* path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << bytes;
    return file.good();
}

std::string read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int fail(const char* message) {
    std::fprintf(stderr, "opus_markdown_test: FAIL: %s\n", message);
    return 1;
}

}  // namespace

int main() {
    const char* md = "/private/tmp/opus-markdown-test.md";
    const char* text = "/private/tmp/opus-markdown-test.txt";
    const char* rtf = "/private/tmp/opus-markdown-test.rtf";
    const char* output = "/private/tmp/opus-markdown-test-output.markdown";
    if (!OpusMarkdownPathIsMarkdown("README.MD") ||
        !OpusMarkdownPathIsMarkdown("notes.MarkDown") ||
        OpusMarkdownPathIsMarkdown("notes.md.bak"))
        return fail("extension classification");
    if (!write(md,
        "# Heading\n\nA **bold** and *italic* [link](https://example.com).\n"
        "\n- first\n- second with `code`\n") ||
        !OpusMarkdownToTextFile(md, text))
        return fail("Markdown import");
    const std::string imported = read(text);
    if (imported.find("Heading\r\n\r\nA bold and italic link "
                      "(https://example.com).") == std::string::npos ||
        imported.find("- second with code") == std::string::npos)
        return fail("imported text structure");
    if (OpusMarkdownPendingRunCount() < 5 ||
        OpusMarkdownPendingParagraphCount() < 6)
        return fail("pending import formatting");
    if (!write(rtf,
        "{\\rtf1\\ansi {\\fonttbl{\\f0 Times;}}"
        "\\fs32\\b Heading\\b0\\fs20\\par "
        "A \\b bold\\b0 and \\i italic\\i0.\\par}") ||
        !OpusMarkdownRtfFileToMarkdown(rtf, output))
        return fail("Markdown export");
    const std::string exported = read(output);
    if (exported.find("**Heading**") == std::string::npos ||
        exported.find("**bold**") == std::string::npos ||
        exported.find("*italic*") == std::string::npos)
        return fail("exported Markdown formatting");
    std::remove(md); std::remove(text); std::remove(rtf); std::remove(output);
    std::puts("opus_markdown_test: PASS");
    return 0;
}
