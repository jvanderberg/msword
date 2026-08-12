#include <cctype>
#include <cstddef>
#include <cstring>

namespace {

bool ascii_case_equal(const char* left, const char* right,
                      std::size_t length) {
    for (std::size_t index = 0; index < length; ++index) {
        const unsigned char left_byte =
            static_cast<unsigned char>(left[index]);
        const unsigned char right_byte =
            static_cast<unsigned char>(right[index]);
        if (std::tolower(left_byte) != std::tolower(right_byte)) {
            return false;
        }
    }
    return true;
}

bool has_extension(const char* path, const char* extension,
                   const std::size_t extension_length) {
    if (path == nullptr) {
        return false;
    }
    const std::size_t path_length = std::strlen(path);
    return path_length >= extension_length &&
           ascii_case_equal(path + path_length - extension_length, extension,
                            extension_length);
}

}  // namespace

/*
 * The full modern-format implementation uses Windows OPC/COM and is not
 * built on macOS.  Keep its platform-neutral path predicates available to
 * shared code without implying that conversion is supported.
 */
extern "C" int OpusModernPathIsDocx(const char* path) {
    static constexpr char extension[] = ".docx";
    return has_extension(path, extension, sizeof(extension) - 1);
}

extern "C" int OpusModernPathIsOdt(const char* path) {
    static constexpr char extension[] = ".odt";
    return has_extension(path, extension, sizeof(extension) - 1);
}
