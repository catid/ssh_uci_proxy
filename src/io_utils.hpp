#pragma once

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace bridge::io {

// Convert a raw byte sequence into a printable representation for logging.
inline std::string escape(const unsigned char* buf, std::size_t len) {
    std::string out;
    out.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        unsigned char c = buf[i];
        switch (c) {
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            default:
                if (c < 32 || c > 126) {
                    char tmp[5];
                    std::snprintf(tmp, sizeof(tmp), "\\x%02X", static_cast<unsigned>(c));
                    out += tmp;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

// Normalize CR/LF pairs in-place. Carriage returns are converted to a single newline.
// If a CR is the last byte of the chunk, pending_cr is set so that the caller can
// flush it once the next byte (if any) is known.
inline void normalize_crlf(const unsigned char* in,
                           std::size_t len,
                           std::vector<unsigned char>& out,
                           bool& pending_cr) {
    out.clear();
    out.reserve(len);
    for (std::size_t i = 0; i < len; ++i) {
        unsigned char c = in[i];
        if (pending_cr) {
            out.push_back('\n');
            pending_cr = false;
            if (c == '\n') {
                continue;  // swallow the LF partner
            }
        }
        if (c == '\r') {
            pending_cr = true;
            continue;
        }
        out.push_back(c);
    }
}

// Flush a pending carriage return at end-of-stream, emitting a newline if needed.
inline bool flush_pending_cr(std::vector<unsigned char>& out, bool& pending_cr) {
    if (!pending_cr) return false;
    out.push_back('\n');
    pending_cr = false;
    return true;
}

}  // namespace bridge::io
