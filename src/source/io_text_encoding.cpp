#include <io_text_encoding.hpp>
#if defined(__AVR__) || defined(ESP8266) || defined(ARDUINO_ARCH_ESP8266)
// (for PROGMEM, and what reads it)
#include <io_stream.hpp>
#endif
namespace io {
// UTF-8 length of a sequence, given its lead byte. Invalid lead bytes report 1.
static size_t utf8_seq_len(uint8_t lead) {
    if (lead < 0x80) return 1;
    if (lead >= 0xC2 && lead <= 0xDF) return 2;
    if (lead >= 0xE0 && lead <= 0xEF) return 3;
    if (lead >= 0xF0 && lead <= 0xF4) return 4;
    return 1;
}
static bool is_valid_codepoint(int32_t cp) {
    return cp >= 0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
}
size_t text_encoding::utf8_encoder::sequence_length(const void* in) const {
    if (in == nullptr) return 1;
    return utf8_seq_len(*(const uint8_t*)in);
}
text_result text_encoding::utf8_encoder::to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const {
    if (in == nullptr || out_codepoint == nullptr || in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    const uint8_t* p = (const uint8_t*)in;
    size_t avail = *in_out_length;
    if (avail == 0) {
        avail = utf8_seq_len(*p);
    }
    const uint8_t lead = p[0];
    if (lead < 0x80) {
        *out_codepoint = lead;
        *in_out_length = 1;
        return text_result::success;
    }
    const size_t n = utf8_seq_len(lead);
    if (n == 1) {
        // stray continuation byte, overlong lead (C0/C1), or lead > F4
        *out_codepoint = replacement_char;
        *in_out_length = 1;
        return text_result::invalid_format;
    }
    // validate continuation bytes, including the restricted ranges for the
    // second byte that rule out overlongs, surrogates, and values > 0x10FFFF
    for (size_t i = 1; i < n; ++i) {
        if (i >= avail) {
            *out_codepoint = replacement_char;
            *in_out_length = 0;
            return text_result::incomplete;
        }
        const uint8_t b = p[i];
        uint8_t lo = 0x80, hi = 0xBF;
        if (i == 1) {
            switch (lead) {
                case 0xE0: lo = 0xA0; break;
                case 0xED: hi = 0x9F; break;
                case 0xF0: lo = 0x90; break;
                case 0xF4: hi = 0x8F; break;
                default: break;
            }
        }
        if (b < lo || b > hi) {
            // skip the maximal valid subpart, per Unicode's recommendation
            *out_codepoint = replacement_char;
            *in_out_length = i;
            return text_result::invalid_format;
        }
    }
    // (int32_t before shifting: int is 16 bits on AVR)
    int32_t cp;
    switch (n) {
        case 2:
            cp = ((lead & 0x1F) << 6) | (p[1] & 0x3F);
            break;
        case 3:
            cp = ((int32_t)(lead & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            break;
        default:  // 4
            cp = ((int32_t)(lead & 0x07) << 18) | ((int32_t)(p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
            break;
    }
    *out_codepoint = cp;
    *in_out_length = n;
    return text_result::success;
}
text_result text_encoding::utf8_encoder::from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const {
    if (in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    if (!is_valid_codepoint(codepoint)) {
        *in_out_length = 0;
        return text_result::invalid_format;
    }
    size_t n;
    if (codepoint < 0x80) n = 1;
    else if (codepoint < 0x800) n = 2;
    else if (codepoint < 0x10000) n = 3;
    else n = 4;
    if (*in_out_length < n) {
        *in_out_length = n;
        return text_result::out_of_space;
    }
    if (out == nullptr) {
        return text_result::invalid_argument;
    }
    uint8_t* p = (uint8_t*)out;
    switch (n) {
        case 1:
            p[0] = (uint8_t)codepoint;
            break;
        case 2:
            p[0] = (uint8_t)(0xC0 | (codepoint >> 6));
            p[1] = (uint8_t)(0x80 | (codepoint & 0x3F));
            break;
        case 3:
            p[0] = (uint8_t)(0xE0 | (codepoint >> 12));
            p[1] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
            p[2] = (uint8_t)(0x80 | (codepoint & 0x3F));
            break;
        default:
            p[0] = (uint8_t)(0xF0 | (codepoint >> 18));
            p[1] = (uint8_t)(0x80 | ((codepoint >> 12) & 0x3F));
            p[2] = (uint8_t)(0x80 | ((codepoint >> 6) & 0x3F));
            p[3] = (uint8_t)(0x80 | (codepoint & 0x3F));
            break;
    }
    *in_out_length = n;
    return text_result::success;
}

text_result text_encoding::latin1_encoder::to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const {
    if (in == nullptr || out_codepoint == nullptr || in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    *out_codepoint = *(const uint8_t*)in;
    *in_out_length = 1;
    return text_result::success;
}
text_result text_encoding::latin1_encoder::from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const {
    if (in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    if (codepoint < 0 || codepoint > 0xFF) {
        *in_out_length = 0;
        return text_result::invalid_format;
    }
    if (*in_out_length < 1) {
        *in_out_length = 1;
        return text_result::out_of_space;
    }
    if (out == nullptr) {
        return text_result::invalid_argument;
    }
    *(uint8_t*)out = (uint8_t)codepoint;
    *in_out_length = 1;
    return text_result::success;
}

text_result text_encoding::ascii_encoder::to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const {
    if (in == nullptr || out_codepoint == nullptr || in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    const uint8_t b = *(const uint8_t*)in;
    *in_out_length = 1;
    if (b > 0x7F) {
        *out_codepoint = replacement_char;
        return text_result::invalid_format;
    }
    *out_codepoint = b;
    return text_result::success;
}
text_result text_encoding::ascii_encoder::from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const {
    if (in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    if (codepoint < 0 || codepoint > 0x7F) {
        *in_out_length = 0;
        return text_result::invalid_format;
    }
    if (*in_out_length < 1) {
        *in_out_length = 1;
        return text_result::out_of_space;
    }
    if (out == nullptr) {
        return text_result::invalid_argument;
    }
    *(uint8_t*)out = (uint8_t)codepoint;
    *in_out_length = 1;
    return text_result::success;
}

static uint16_t utf16_unit(const uint8_t* p, bool big_endian) {
    return big_endian ? (uint16_t)((p[0] << 8) | p[1]) : (uint16_t)((p[1] << 8) | p[0]);
}
static void utf16_put(uint8_t* p, uint16_t unit, bool big_endian) {
    if (big_endian) {
        p[0] = (uint8_t)(unit >> 8);
        p[1] = (uint8_t)(unit & 0xFF);
    } else {
        p[0] = (uint8_t)(unit & 0xFF);
        p[1] = (uint8_t)(unit >> 8);
    }
}
size_t text_encoding::utf16_encoder::sequence_length(const void* in) const {
    if (in == nullptr) return 2;
    const uint16_t u = utf16_unit((const uint8_t*)in, m_big_endian);
    return (u >= 0xD800 && u <= 0xDBFF) ? 4 : 2;
}
text_result text_encoding::utf16_encoder::to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const {
    if (in == nullptr || out_codepoint == nullptr || in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    const uint8_t* p = (const uint8_t*)in;
    size_t avail = *in_out_length;
    if (avail == 0) {
        avail = sequence_length(in);
    }
    if (avail < 2) {
        *out_codepoint = replacement_char;
        *in_out_length = 0;
        return text_result::incomplete;
    }
    const uint16_t u = utf16_unit(p, m_big_endian);
    if (u >= 0xDC00 && u <= 0xDFFF) {
        // lone low surrogate
        *out_codepoint = replacement_char;
        *in_out_length = 2;
        return text_result::invalid_format;
    }
    if (u >= 0xD800 && u <= 0xDBFF) {
        if (avail < 4) {
            *out_codepoint = replacement_char;
            *in_out_length = 0;
            return text_result::incomplete;
        }
        const uint16_t u2 = utf16_unit(p + 2, m_big_endian);
        if (u2 < 0xDC00 || u2 > 0xDFFF) {
            // high surrogate not followed by a low surrogate
            *out_codepoint = replacement_char;
            *in_out_length = 2;
            return text_result::invalid_format;
        }
        *out_codepoint = 0x10000 + (((int32_t)(u - 0xD800) << 10) | (int32_t)(u2 - 0xDC00));
        *in_out_length = 4;
        return text_result::success;
    }
    *out_codepoint = u;
    *in_out_length = 2;
    return text_result::success;
}
text_result text_encoding::utf16_encoder::from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const {
    if (in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    if (!is_valid_codepoint(codepoint)) {
        *in_out_length = 0;
        return text_result::invalid_format;
    }
    const size_t n = codepoint < 0x10000 ? 2 : 4;
    if (*in_out_length < n) {
        *in_out_length = n;
        return text_result::out_of_space;
    }
    if (out == nullptr) {
        return text_result::invalid_argument;
    }
    uint8_t* p = (uint8_t*)out;
    if (n == 2) {
        utf16_put(p, (uint16_t)codepoint, m_big_endian);
    } else {
        const int32_t v = codepoint - 0x10000;
        utf16_put(p, (uint16_t)(0xD800 | (v >> 10)), m_big_endian);
        utf16_put(p + 2, (uint16_t)(0xDC00 | (v & 0x3FF)), m_big_endian);
    }
    *in_out_length = n;
    return text_result::success;
}

// The code pages' tables, in flash where that has to be asked for. IO_TABLE_AT
// takes a table's own name: a far AVR can't find one from a pointer to it.
#ifdef IO_HAS_PROGMEM
    #define IO_TABLE PROGMEM
    #ifdef IO_PROGMEM_FAR
        #define IO_TABLE_AT(table, i) ((uint16_t)pgm_read_word_far(pgm_get_far_address(table) + (uint32_t)(i) * 2))
    #else
        #define IO_TABLE_AT(table, i) ((uint16_t)pgm_read_word(&(table)[i]))
    #endif
#else
    #define IO_TABLE
    #define IO_TABLE_AT(table, i) ((table)[i])
#endif
// Unicode for bytes 128 to 255
static const uint16_t cp437_high[128] IO_TABLE = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF,
    0x00EE, 0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA,
    0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557,
    0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
    0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4,
    0x221E, 0x03C6, 0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};
// Unicode for the symbols at bytes 1 to 31
static const uint16_t cp437_low[31] IO_TABLE = {
    0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640,
    0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191,
    0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
};
// Unicode for bytes 128 to 159; the rest are Latin-1
static const uint16_t cp1252_high[32] IO_TABLE = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039,
    0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};
static uint16_t cp437_high_at(int i) { return IO_TABLE_AT(cp437_high, i); }
static uint16_t cp437_low_at(int i) { return IO_TABLE_AT(cp437_low, i); }
static uint16_t cp1252_high_at(int i) { return IO_TABLE_AT(cp1252_high, i); }
// the index of a codepoint in a table, or -1
static int code_page_find(uint16_t (*table)(int), int count, int32_t codepoint) {
    for (int i = 0; i < count; ++i) {
        if ((int32_t)table(i) == codepoint) return i;
    }
    return -1;
}
text_result text_encoding::code_page_encoder::to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const {
    if (in == nullptr || out_codepoint == nullptr || in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    const uint8_t b = *(const uint8_t*)in;
    *in_out_length = 1;
    if (m_oem && b >= 128) {
        *out_codepoint = cp437_high_at(b - 128);
    } else if (!m_oem && b >= 128 && b < 160) {
        *out_codepoint = cp1252_high_at(b - 128);
    } else {
        *out_codepoint = b;
    }
    return text_result::success;
}
text_result text_encoding::code_page_encoder::from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const {
    if (in_out_length == nullptr) {
        return text_result::invalid_argument;
    }
    int b = -1;
    if (codepoint >= 0 && codepoint < 128) {
        b = (int)codepoint;
    } else if (m_oem) {
        b = code_page_find(cp437_high_at, 128, codepoint);
        if (b >= 0) {
            b += 128;
        } else {
            b = code_page_find(cp437_low_at, 31, codepoint);
            if (b >= 0) ++b;
            if (codepoint == 0x2302) b = 127;
        }
    } else if (codepoint >= 160 && codepoint < 256) {
        b = (int)codepoint;
    } else {
        b = code_page_find(cp1252_high_at, 32, codepoint);
        if (b >= 0) b += 128;
    }
    if (b < 0) {
        *in_out_length = 0;
        return text_result::invalid_format;
    }
    if (*in_out_length < 1) {
        *in_out_length = 1;
        return text_result::out_of_space;
    }
    if (out == nullptr) {
        return text_result::invalid_argument;
    }
    *(uint8_t*)out = (uint8_t)b;
    *in_out_length = 1;
    return text_result::success;
}

// shared helpers
size_t text_encoder::next(const void* in, size_t length, int32_t* out_codepoint, text_result* out_result) const {
    int32_t cp = replacement_char;
    text_result r;
    size_t consumed;
    if (in == nullptr || length == 0) {
        r = (in == nullptr && length != 0) ? text_result::invalid_argument : text_result::success;
        consumed = 0;
    } else {
        consumed = length;
        r = to_utf32(in, &cp, &consumed);
        if (r == text_result::incomplete) {
            // truncated at the end of the run. Swallow the rest as one replacement
            consumed = length;
            cp = replacement_char;
        } else if (r != text_result::success) {
            cp = replacement_char;
            if (consumed == 0) consumed = min_length();
            if (consumed > length) consumed = length;
        }
    }
    if (out_codepoint != nullptr) *out_codepoint = cp;
    if (out_result != nullptr) *out_result = r;
    return consumed;
}
size_t text_encoder::length(const void* in, size_t length, text_result* out_result) const {
    text_result result = in == nullptr && length != 0 ? text_result::invalid_argument : text_result::success;
    size_t count = 0;
    const uint8_t* p = (const uint8_t*)in;
    while (in != nullptr && length > 0) {
        text_result r;
        int32_t cp;
        const size_t adv = next(p, length, &cp, &r);
        if (adv == 0) break;
        if (r != text_result::success && result == text_result::success) {
            result = r;
        }
        p += adv;
        length -= adv;
        ++count;
    }
    if (out_result != nullptr) *out_result = result;
    return count;
}
size_t text_encoder::length(const char* sz, text_result* out_result) const {
    if (sz == nullptr) {
        if (out_result != nullptr) *out_result = text_result::invalid_argument;
        return 0;
    }
    text_result result = text_result::success;
    size_t count = 0;
    const uint8_t* p = (const uint8_t*)sz;
    while (true) {
        // only look as far ahead as needed so we never read past the terminator
        size_t avail = sequence_length(p);
        int32_t cp;
        text_result r;
        const size_t adv = next(p, avail, &cp, &r);
        if (r == text_result::success && cp == 0) break;
        if (r != text_result::success && result == text_result::success) {
            result = r;
        }
        if (adv == 0) break;
        p += adv;
        ++count;
    }
    if (out_result != nullptr) *out_result = result;
    return count;
}
size_t text_encoder::byte_length(const char* sz) const {
    if (sz == nullptr) return 0;
    const uint8_t* p = (const uint8_t*)sz;
    while (true) {
        size_t avail = sequence_length(p);
        int32_t cp;
        text_result r;
        const size_t adv = next(p, avail, &cp, &r);
        if ((r == text_result::success && cp == 0) || adv == 0) break;
        p += adv;
    }
    return (size_t)(p - (const uint8_t*)sz);
}
size_t text_encoder::encoded_length(int32_t codepoint) const {
    size_t len = 0;
    if (text_result::out_of_space == from_utf32(codepoint, nullptr, &len)) {
        return len;
    }
    return 0;
}
// encodes a codepoint, falling back to U+FFFD then '?' if the target can't represent it
static text_result encode_substituting(const text_encoder& to, int32_t cp, void* out, size_t* in_out_length, bool* out_substituted = nullptr) {
    const size_t cap = *in_out_length;
    text_result r = to.from_utf32(cp, out, in_out_length);
    if (out_substituted != nullptr) *out_substituted = (r == text_result::invalid_format);
    if (r == text_result::invalid_format) {
        *in_out_length = cap;
        r = to.from_utf32(text_encoder::replacement_char, out, in_out_length);
        if (r == text_result::invalid_format) {
            *in_out_length = cap;
            r = to.from_utf32('?', out, in_out_length);
        }
    }
    return r;
}
size_t text_encoder::encoded_length(const text_encoder& from, const void* in, size_t length) const {
    if (in == nullptr) return 0;
    size_t total = 0;
    const uint8_t* p = (const uint8_t*)in;
    while (length > 0) {
        int32_t cp;
        const size_t adv = from.next(p, length, &cp);
        if (adv == 0) break;
        p += adv;
        length -= adv;
        size_t len = 0;
        if (text_result::out_of_space == encode_substituting(*this, cp, nullptr, &len)) {
            total += len;
        }
    }
    return total;
}
text_result text_encoding::convert(const text_encoder& from, const void* in, size_t* in_out_in_length, const text_encoder& to, void* out, size_t* in_out_out_length) {
    if (in_out_in_length == nullptr || in_out_out_length == nullptr ||
        (in == nullptr && *in_out_in_length != 0) ||
        (out == nullptr && *in_out_out_length != 0)) {
        return text_result::invalid_argument;
    }
    const uint8_t* pin = (const uint8_t*)in;
    uint8_t* pout = (uint8_t*)out;
    size_t in_left = *in_out_in_length;
    size_t out_left = *in_out_out_length;
    text_result result = text_result::success;
    while (in_left > 0) {
        int32_t cp;
        text_result r;
        const size_t adv = from.next(pin, in_left, &cp, &r);
        if (adv == 0) break;
        size_t written = out_left;
        bool substituted;
        const text_result wr = encode_substituting(to, cp, pout, &written, &substituted);
        if (wr != text_result::success) {
            if (wr == text_result::out_of_space) {
                result = text_result::out_of_space;
            } else if (result == text_result::success) {
                result = wr;
            }
            if (wr == text_result::out_of_space) break;
            written = 0;
        }
        if (r != text_result::success && result == text_result::success) {
            result = r;
        }
        if (substituted && result == text_result::success) {
            result = text_result::invalid_format;
        }
        pin += adv;
        in_left -= adv;
        pout += written;
        out_left -= written;
    }
    *in_out_in_length = (size_t)(pin - (const uint8_t*)in);
    *in_out_out_length = (size_t)(pout - (uint8_t*)out);
    return result;
}

const text_encoding::utf8_encoder text_encoding::s_utf8;
const text_encoding::latin1_encoder text_encoding::s_latin1;
const text_encoding::ascii_encoder text_encoding::s_ascii;
const text_encoding::utf16_encoder text_encoding::s_utf16le(false);
const text_encoding::utf16_encoder text_encoding::s_utf16be(true);
const text_encoding::code_page_encoder text_encoding::s_cp437(true);
const text_encoding::code_page_encoder text_encoding::s_cp1252(false);

const text_encoder& text_encoding::utf8 = text_encoding::s_utf8;
const text_encoder& text_encoding::latin1 = text_encoding::s_latin1;
const text_encoder& text_encoding::ascii = text_encoding::s_ascii;
const text_encoder& text_encoding::utf16le = text_encoding::s_utf16le;
const text_encoder& text_encoding::utf16be = text_encoding::s_utf16be;
const text_encoder& text_encoding::cp437 = text_encoding::s_cp437;
const text_encoder& text_encoding::cp1252 = text_encoding::s_cp1252;
}  // namespace io
