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

}  // namespace

/*
 * The full modern-format implementation uses Windows OPC/COM and is not
 * built on macOS.  Keep its platform-neutral path predicate available to the
 * shared SDM runtime instead of falling through to the weak failure shim.
 */
extern "C" int OpusModernPathIsDocx(const char* path) {
    static constexpr char extension[] = ".docx";
    static constexpr std::size_t extension_length = sizeof(extension) - 1;

    if (path == nullptr) {
        return 0;
    }
    const std::size_t path_length = std::strlen(path);
    return path_length >= extension_length &&
           ascii_case_equal(path + path_length - extension_length, extension,
                            extension_length);
}
