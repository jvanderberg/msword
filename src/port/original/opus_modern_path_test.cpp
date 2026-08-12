#include <cstdio>

extern "C" int OpusModernPathIsDocx(const char* path);

namespace {

bool expect(const char* label, const char* path, bool expected) {
    const bool actual = OpusModernPathIsDocx(path) != 0;
    if (actual == expected) {
        return true;
    }
    std::fprintf(stderr, "FAIL: %s (expected %d, got %d)\n", label,
                 expected ? 1 : 0, actual ? 1 : 0);
    return false;
}

}  // namespace

int main() {
    bool passed = true;
    passed &= expect("lowercase extension", "report.docx", true);
    passed &= expect("mixed-case extension", "Report.DoCx", true);
    passed &= expect("DOS path", "C:\\DOCS\\REPORT.DOCX", true);
    passed &= expect("extension only", ".docx", true);
    passed &= expect("legacy DOC", "report.doc", false);
    passed &= expect("trailing suffix", "report.docx.bak", false);
    passed &= expect("short path", "docx", false);
    passed &= expect("empty path", "", false);
    passed &= expect("null path", nullptr, false);
    if (!passed) {
        return 1;
    }
    std::puts("PASS: modern DOCX path detection");
    return 0;
}
