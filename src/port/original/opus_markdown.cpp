#include "opus_markdown.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::size_t kMaxMarkdownBytes = 16u * 1024u * 1024u;

struct Run {
    long first = 0;
    long limit = 0;
    int bold = 0;
    int italic = 0;
    int underline = 0;
    int half_points = 20;
    int monospace = 0;
};

struct Paragraph {
    long first = 0;
    long limit = 0;
    int left_indent = 0;
    int first_line_indent = 0;
    int space_before = 0;
    int space_after = 0;
    int keep_with_next = 0;
};

std::vector<Run> pending_runs;
std::vector<Paragraph> pending_paragraphs;

bool read_file(const char* path, std::string& bytes) {
    bytes.clear();
    if (path == nullptr || *path == '\0') return false;
    FILE* file = std::fopen(path, "rb");
    if (file == nullptr) return false;
    char buffer[16384];
    while (!std::feof(file)) {
        const std::size_t count = std::fread(buffer, 1, sizeof(buffer), file);
        if (count != 0) {
            if (bytes.size() > kMaxMarkdownBytes - count) {
                std::fclose(file);
                return false;
            }
            bytes.append(buffer, count);
        }
        if (std::ferror(file)) {
            std::fclose(file);
            return false;
        }
    }
    std::fclose(file);
    return bytes.find('\0') == std::string::npos;
}

bool write_file(const char* path, std::string_view bytes) {
    if (path == nullptr || *path == '\0') return false;
    const std::string temporary = std::string(path) + ".word1-markdown.tmp";
    FILE* file = std::fopen(temporary.c_str(), "wb");
    if (file == nullptr) return false;
    const bool written = bytes.empty() ||
        std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    const bool closed = std::fclose(file) == 0;
    if (!written || !closed || std::rename(temporary.c_str(), path) != 0) {
        std::remove(temporary.c_str());
        return false;
    }
    return true;
}

bool ascii_extension(const char* path, const char* extension) {
    if (path == nullptr) return false;
    const std::size_t path_length = std::strlen(path);
    const std::size_t extension_length = std::strlen(extension);
    if (path_length < extension_length) return false;
    for (std::size_t i = 0; i < extension_length; ++i) {
        if (std::tolower(static_cast<unsigned char>(
                path[path_length - extension_length + i])) !=
            std::tolower(static_cast<unsigned char>(extension[i]))) return false;
    }
    return true;
}

void add_run(long first, long limit, int bold, int italic, int underline,
             int half_points, int monospace) {
    if (limit <= first) return;
    pending_runs.push_back(
        {first, limit, bold, italic, underline, half_points, monospace});
}

struct InlineStyle {
    int bold = 0;
    int italic = 0;
    int underline = 0;
    int half_points = 20;
    int monospace = 0;
};

void append_styled(std::string& output, std::string_view text,
                   const InlineStyle& style) {
    const long first = static_cast<long>(output.size());
    output.append(text.data(), text.size());
    if (style.bold || style.italic || style.underline || style.monospace ||
        style.half_points != 20) {
        add_run(first, static_cast<long>(output.size()), style.bold,
                style.italic, style.underline, style.half_points,
                style.monospace);
    }
}

void parse_inline(std::string_view input, std::string& output,
                  InlineStyle base) {
    std::size_t position = 0;
    while (position < input.size()) {
        if (input[position] == '\\' && position + 1 < input.size()) {
            append_styled(output, input.substr(position + 1, 1), base);
            position += 2;
            continue;
        }
        if (input[position] == '`') {
            const std::size_t close = input.find('`', position + 1);
            if (close != std::string_view::npos) {
                InlineStyle style = base;
                style.monospace = 1;
                append_styled(output,
                              input.substr(position + 1, close - position - 1),
                              style);
                position = close + 1;
                continue;
            }
        }
        if (position + 1 < input.size() &&
            ((input[position] == '*' && input[position + 1] == '*') ||
             (input[position] == '_' && input[position + 1] == '_'))) {
            const std::string_view marker = input.substr(position, 2);
            const std::size_t close = input.find(marker, position + 2);
            if (close != std::string_view::npos) {
                InlineStyle style = base;
                style.bold = 1;
                parse_inline(input.substr(position + 2, close - position - 2),
                             output, style);
                position = close + 2;
                continue;
            }
        }
        if (input[position] == '*' || input[position] == '_') {
            const char marker = input[position];
            const std::size_t close = input.find(marker, position + 1);
            if (close != std::string_view::npos) {
                InlineStyle style = base;
                style.italic = 1;
                parse_inline(input.substr(position + 1, close - position - 1),
                             output, style);
                position = close + 1;
                continue;
            }
        }
        if (input[position] == '[') {
            const std::size_t label_end = input.find(']', position + 1);
            if (label_end != std::string_view::npos &&
                label_end + 1 < input.size() && input[label_end + 1] == '(') {
                const std::size_t url_end = input.find(')', label_end + 2);
                if (url_end != std::string_view::npos) {
                    InlineStyle link = base;
                    link.underline = 1;
                    append_styled(output,
                        input.substr(position + 1, label_end - position - 1),
                        link);
                    append_styled(output, " (", base);
                    append_styled(output,
                        input.substr(label_end + 2, url_end - label_end - 2),
                        base);
                    append_styled(output, ")", base);
                    position = url_end + 1;
                    continue;
                }
            }
        }
        std::size_t next = position + 1;
        while (next < input.size() &&
               std::strchr("\\`*_[]", input[next]) == nullptr) ++next;
        append_styled(output, input.substr(position, next - position), base);
        position = next;
    }
}

bool parse_markdown(std::string_view source, std::string& text) {
    pending_runs.clear();
    pending_paragraphs.clear();
    text.clear();
    bool fenced = false;
    std::size_t position = 0;
    while (position <= source.size()) {
        const std::size_t end = source.find('\n', position);
        std::string_view line = source.substr(position,
            (end == std::string_view::npos ? source.size() : end) - position);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.substr(0, 3) == "```") {
            fenced = !fenced;
        } else {
            Paragraph paragraph;
            paragraph.first = static_cast<long>(text.size());
            InlineStyle base;
            if (fenced) {
                base.monospace = 1;
                parse_inline(line, text, base);
            } else {
                std::size_t content = 0;
                int heading = 0;
                while (heading < 6 && content < line.size() &&
                       line[content] == '#') {
                    ++heading;
                    ++content;
                }
                if (heading != 0 && content < line.size() &&
                    line[content] == ' ') {
                    ++content;
                    base.bold = 1;
                    static const int sizes[] = {32, 28, 26, 24, 22, 20};
                    base.half_points = sizes[heading - 1];
                    paragraph.space_before = heading <= 2 ? 240 : 120;
                    paragraph.space_after = 80;
                    paragraph.keep_with_next = 1;
                } else {
                    content = 0;
                    std::size_t spaces = 0;
                    while (spaces < line.size() && line[spaces] == ' ') ++spaces;
                    bool list = spaces + 1 < line.size() &&
                        std::strchr("-*+", line[spaces]) != nullptr &&
                        line[spaces + 1] == ' ';
                    std::size_t digit = spaces;
                    while (digit < line.size() &&
                           std::isdigit(static_cast<unsigned char>(line[digit])))
                        ++digit;
                    const bool ordered = digit > spaces && digit + 1 < line.size() &&
                        line[digit] == '.' && line[digit + 1] == ' ';
                    if (list || ordered) {
                        content = list ? spaces + 2 : digit + 2;
                        const std::string marker = list ? "- " :
                            std::string(line.substr(spaces, digit - spaces + 2));
                        append_styled(text, marker, base);
                        paragraph.left_indent = 360 + static_cast<int>(spaces) * 120;
                        paragraph.first_line_indent = -180;
                    } else if (line.size() >= 2 && line[0] == '>' &&
                               line[1] == ' ') {
                        content = 2;
                        paragraph.left_indent = 360;
                    }
                }
                parse_inline(line.substr(content), text, base);
            }
            paragraph.limit = static_cast<long>(text.size());
            pending_paragraphs.push_back(paragraph);
            if (end != std::string_view::npos) text += "\r\n";
        }
        if (end == std::string_view::npos) break;
        position = end + 1;
    }
    return true;
}

struct RtfState {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool skip = false;
    int half_points = 20;
};

std::string escape_markdown(std::string_view text) {
    std::string escaped;
    for (const char character : text) {
        if (std::strchr("\\`*_[]", character) != nullptr) escaped += '\\';
        escaped += character;
    }
    return escaped;
}

std::string styled_markdown(std::string_view text, const RtfState& state) {
    std::string value = escape_markdown(text);
    if (value.empty()) return value;
    if (state.underline) value = "<u>" + value + "</u>";
    if (state.italic) value = "*" + value + "*";
    if (state.bold) value = "**" + value + "**";
    return value;
}

bool rtf_to_markdown(std::string_view rtf, std::string& markdown) {
    markdown.clear();
    std::vector<RtfState> stack(1);
    std::string run;
    auto flush = [&] {
        if (!stack.back().skip && !run.empty())
            markdown += styled_markdown(run, stack.back());
        run.clear();
    };
    for (std::size_t i = 0; i < rtf.size();) {
        const char ch = rtf[i++];
        if (ch == '{') {
            flush();
            stack.push_back(stack.back());
            continue;
        }
        if (ch == '}') {
            flush();
            if (stack.size() > 1) stack.pop_back();
            continue;
        }
        if (ch != '\\') {
            if (!stack.back().skip && ch != '\r' && ch != '\n') run += ch;
            continue;
        }
        flush();
        if (i >= rtf.size()) break;
        const char escaped = rtf[i];
        if (escaped == '\\' || escaped == '{' || escaped == '}') {
            if (!stack.back().skip) run += escaped;
            ++i;
            continue;
        }
        if (escaped == '\'') {
            if (i + 2 < rtf.size()) {
                const auto hex = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    return -1;
                };
                const int high = hex(rtf[i + 1]);
                const int low = hex(rtf[i + 2]);
                if (!stack.back().skip && high >= 0 && low >= 0)
                    run += static_cast<char>((high << 4) | low);
                i += 3;
            } else ++i;
            continue;
        }
        if (!std::isalpha(static_cast<unsigned char>(escaped))) {
            if (escaped == '~' && !stack.back().skip) run += ' ';
            ++i;
            continue;
        }
        const std::size_t word_first = i;
        while (i < rtf.size() &&
               std::isalpha(static_cast<unsigned char>(rtf[i]))) ++i;
        const std::string word(rtf.substr(word_first, i - word_first));
        bool negative = false;
        if (i < rtf.size() && rtf[i] == '-') { negative = true; ++i; }
        int value = 0;
        bool has_value = false;
        while (i < rtf.size() &&
               std::isdigit(static_cast<unsigned char>(rtf[i]))) {
            has_value = true;
            value = value * 10 + (rtf[i++] - '0');
        }
        if (negative) value = -value;
        if (i < rtf.size() && rtf[i] == ' ') ++i;
        RtfState& state = stack.back();
        if (word == "fonttbl" || word == "colortbl" || word == "stylesheet" ||
            word == "info" || word == "pict" || word == "header" ||
            word == "footer") state.skip = true;
        else if (word == "b") state.bold = !has_value || value != 0;
        else if (word == "i") state.italic = !has_value || value != 0;
        else if (word == "ul") state.underline = !has_value || value != 0;
        else if (word == "ulnone") state.underline = false;
        else if (word == "fs" && has_value) state.half_points = value;
        else if (word == "plain") {
            state.bold = state.italic = state.underline = false;
            state.half_points = 20;
        } else if (word == "par") {
            while (!markdown.empty() && markdown.back() == ' ') markdown.pop_back();
            markdown += "\n\n";
        } else if (word == "line") markdown += "  \n";
        else if (word == "tab") run += '\t';
        else if (word == "emdash") run += "--";
        else if (word == "endash") run += '-';
        else if (word == "bullet") run += "-";
        else if (word == "u" && has_value && !state.skip) {
            const unsigned scalar = static_cast<unsigned short>(value);
            if (scalar < 0x80) run += static_cast<char>(scalar);
            else run += '?';
            if (i < rtf.size() && rtf[i] != '\\' && rtf[i] != '{' &&
                rtf[i] != '}') ++i;
        }
    }
    flush();
    while (!markdown.empty() &&
           (markdown.back() == '\n' || markdown.back() == '\r'))
        markdown.pop_back();
    markdown += '\n';
    return true;
}

}  // namespace

extern "C" int OpusMarkdownPathIsMarkdown(const char* path) {
    return ascii_extension(path, ".md") || ascii_extension(path, ".markdown");
}

extern "C" int OpusMarkdownToTextFile(const char* markdown_path,
                                        const char* text_path) {
    std::string source;
    std::string text;
    if (!read_file(markdown_path, source) || !parse_markdown(source, text) ||
        !write_file(text_path, text)) {
        pending_runs.clear();
        pending_paragraphs.clear();
        return 0;
    }
    return 1;
}

extern "C" int OpusMarkdownRtfFileToMarkdown(const char* rtf_path,
                                               const char* markdown_path) {
    std::string rtf;
    std::string markdown;
    return read_file(rtf_path, rtf) && rtf_to_markdown(rtf, markdown) &&
           write_file(markdown_path, markdown);
}

extern "C" int OpusMarkdownPendingRunCount(void) {
    return static_cast<int>(pending_runs.size());
}

extern "C" int OpusMarkdownPendingParagraphCount(void) {
    return static_cast<int>(pending_paragraphs.size());
}

extern "C" int OpusMarkdownGetPendingRun(
    int index, long* cp_first, long* cp_lim, int* bold, int* italic,
    int* underline, int* half_points, int* monospace) {
    if (index < 0 || static_cast<std::size_t>(index) >= pending_runs.size() ||
        cp_first == nullptr || cp_lim == nullptr || bold == nullptr ||
        italic == nullptr || underline == nullptr || half_points == nullptr ||
        monospace == nullptr) return 0;
    const Run& run = pending_runs[static_cast<std::size_t>(index)];
    *cp_first = run.first; *cp_lim = run.limit;
    *bold = run.bold; *italic = run.italic; *underline = run.underline;
    *half_points = run.half_points; *monospace = run.monospace;
    return 1;
}

extern "C" int OpusMarkdownGetPendingParagraph(
    int index, long* cp_first, long* cp_lim, int* left_indent,
    int* first_line_indent, int* space_before, int* space_after,
    int* keep_with_next) {
    if (index < 0 ||
        static_cast<std::size_t>(index) >= pending_paragraphs.size() ||
        cp_first == nullptr || cp_lim == nullptr || left_indent == nullptr ||
        first_line_indent == nullptr || space_before == nullptr ||
        space_after == nullptr || keep_with_next == nullptr) return 0;
    const Paragraph& paragraph =
        pending_paragraphs[static_cast<std::size_t>(index)];
    *cp_first = paragraph.first; *cp_lim = paragraph.limit;
    *left_indent = paragraph.left_indent;
    *first_line_indent = paragraph.first_line_indent;
    *space_before = paragraph.space_before;
    *space_after = paragraph.space_after;
    *keep_with_next = paragraph.keep_with_next;
    return 1;
}

extern "C" void OpusMarkdownClearPendingFormatting(void) {
    pending_runs.clear();
    pending_paragraphs.clear();
}
