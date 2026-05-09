#ifndef _3D_SHELL_UTF_H
#define _3D_SHELL_UTF_H

#include <string>

namespace UTF {
    inline std::u16string to_utf16(const std::string &s) {
        std::u16string out;
        out.reserve(s.size());
        size_t i = 0;
        while (i < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            char32_t cp;
            if (c < 0x80) {
                cp = c; i += 1;
            } else if (c < 0xE0) {
                cp = (c & 0x1F) << 6 | (static_cast<unsigned char>(s[i+1]) & 0x3F);
                i += 2;
            } else if (c < 0xF0) {
                cp = (c & 0x0F) << 12 | (static_cast<unsigned char>(s[i+1]) & 0x3F) << 6 | (static_cast<unsigned char>(s[i+2]) & 0x3F);
                i += 3;
            } else {
                cp = (c & 0x07) << 18 | (static_cast<unsigned char>(s[i+1]) & 0x3F) << 12 | (static_cast<unsigned char>(s[i+2]) & 0x3F) << 6 | (static_cast<unsigned char>(s[i+3]) & 0x3F);
                i += 4;
            }
            if (cp < 0x10000) {
                out += static_cast<char16_t>(cp);
            } else {
                cp -= 0x10000;
                out += static_cast<char16_t>(0xD800 | (cp >> 10));
                out += static_cast<char16_t>(0xDC00 | (cp & 0x3FF));
            }
        }
        return out;
    }

    inline std::string to_utf8(const char16_t *s) {
        std::string out;
        for (size_t i = 0; s[i]; ++i) {
            char32_t cp = s[i];
            if (cp >= 0xD800 && cp <= 0xDBFF && s[i+1]) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
            }
            if (cp < 0x80) {
                out += static_cast<char>(cp);
            } else if (cp < 0x800) {
                out += static_cast<char>(0xC0 | (cp >> 6));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += static_cast<char>(0xE0 | (cp >> 12));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | (cp >> 18));
                out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
        }
        return out;
    }

    inline std::string to_utf8(const std::u16string &s) {
        return to_utf8(s.c_str());
    }
}

#endif
