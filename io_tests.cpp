#include "io_stream.hpp"
#include "io_text_encoding.hpp"
#include "io_lex_source.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string>
#include <vector>

using namespace io;

static std::vector<int32_t> decode_all(const text_encoder& enc, const void* data, size_t len) {
    std::vector<int32_t> result;
    const uint8_t* p = (const uint8_t*)data;
    while (len) {
        int32_t cp;
        size_t adv = enc.next(p, len, &cp);
        REQUIRE(adv > 0);
        result.push_back(cp);
        p += adv;
        len -= adv;
    }
    return result;
}
template <size_t C>
static std::vector<int32_t> lex_all(lex_source<C>& ls) {
    std::vector<int32_t> result;
    while (ls.advance()) {
        result.push_back(ls.current());
    }
    return result;
}

TEST_CASE("utf8 decode") {
    const char* s = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";  // A é € 😀
    auto cps = decode_all(text_encoding::utf8, s, strlen(s));
    REQUIRE(cps == std::vector<int32_t>{0x41, 0xE9, 0x20AC, 0x1F600});
    REQUIRE(text_encoding::utf8.length(s, strlen(s)) == 4);
    REQUIRE(text_encoding::utf8.length(s) == 4);
    REQUIRE(text_encoding::utf8.byte_length(s) == strlen(s));
}

TEST_CASE("utf8 invalid input") {
    SECTION("overlong") {
        const char s[] = "\xC0\xAF";
        text_result r;
        REQUIRE(text_encoding::utf8.length(s, 2, &r) == 2);
        REQUIRE(r == text_result::invalid_format);
    }
    SECTION("surrogate") {
        const char s[] = "\xED\xA0\x80";
        int32_t cp;
        size_t len = 3;
        REQUIRE(text_encoding::utf8.to_utf32(s, &cp, &len) == text_result::invalid_format);
        REQUIRE(len == 1);
    }
    SECTION("truncated") {
        const char s[] = "\xE2\x82";
        int32_t cp;
        size_t len = 2;
        REQUIRE(text_encoding::utf8.to_utf32(s, &cp, &len) == text_result::incomplete);
        REQUIRE(len == 0);
    }
    SECTION("bad continuation keeps following char") {
        const char s[] = "\xE2" "AB";
        auto cps = decode_all(text_encoding::utf8, s, 3);
        REQUIRE(cps == std::vector<int32_t>{0xFFFD, 'A', 'B'});
    }
    SECTION("zero length means infer (gfx compat)") {
        const char s[] = "\xE2\x82\xAC";
        int32_t cp;
        size_t len = 0;
        REQUIRE(text_encoding::utf8.to_utf32(s, &cp, &len) == text_result::success);
        REQUIRE(cp == 0x20AC);
        REQUIRE(len == 3);
    }
}

TEST_CASE("utf8 encode") {
    uint8_t buf[4];
    size_t len = sizeof(buf);
    REQUIRE(text_encoding::utf8.from_utf32(0x1F600, buf, &len) == text_result::success);
    REQUIRE(len == 4);
    REQUIRE(memcmp(buf, "\xF0\x9F\x98\x80", 4) == 0);
    len = 2;
    REQUIRE(text_encoding::utf8.from_utf32(0x20AC, buf, &len) == text_result::out_of_space);
    REQUIRE(len == 3);
    REQUIRE(text_encoding::utf8.encoded_length(0x20AC) == 3);
    REQUIRE(text_encoding::utf8.encoded_length(0xD800) == 0);
}

TEST_CASE("latin1 and ascii") {
    const char s[] = "caf\xE9";
    REQUIRE(decode_all(text_encoding::latin1, s, 4) == std::vector<int32_t>{'c', 'a', 'f', 0xE9});
    // latin1 must never treat high bytes as utf8 leads
    int32_t cp;
    size_t len = 0;
    REQUIRE(text_encoding::latin1.to_utf32("\xF0", &cp, &len) == text_result::success);
    REQUIRE(len == 1);
    REQUIRE(cp == 0xF0);
    text_result r;
    REQUIRE(text_encoding::ascii.length(s, 4, &r) == 4);
    REQUIRE(r == text_result::invalid_format);
    REQUIRE(text_encoding::ascii.encoded_length(0xE9) == 0);
    REQUIRE(text_encoding::latin1.encoded_length(0xE9) == 1);
}

TEST_CASE("code pages") {
    const text_encoder* const pages[] = {&text_encoding::cp437, &text_encoding::cp1252};
    // every byte comes back from its codepoint
    for (const text_encoder* e : pages) {
        for (int i = 0; i < 256; ++i) {
            const uint8_t b = (uint8_t)i;
            uint8_t back = 0;
            int32_t cp;
            size_t len = 0;
            REQUIRE(e->to_utf32(&b, &cp, &len) == text_result::success);
            REQUIRE(len == 1);
            REQUIRE(e->from_utf32(cp, &back, &len) == text_result::success);
            REQUIRE(back == b);
        }
        REQUIRE(e->encoded_length(0xE9) == 1);
        REQUIRE(e->encoded_length(0x4E00) == 0);
    }
    REQUIRE(decode_all(text_encoding::cp437, "\x82\xDB", 2) == std::vector<int32_t>{0xE9, 0x2588});
    REQUIRE(decode_all(text_encoding::cp1252, "\x80\xE9", 2) == std::vector<int32_t>{0x20AC, 0xE9});
    // the symbols below 32 go one way
    uint8_t out = 0;
    size_t len = 1;
    REQUIRE(text_encoding::cp437.from_utf32(0x263A, &out, &len) == text_result::success);
    REQUIRE(out == 1);
}

TEST_CASE("utf16") {
    // "A€😀" little endian
    const uint8_t le[] = {0x41, 0, 0xAC, 0x20, 0x3D, 0xD8, 0x00, 0xDE};
    const uint8_t be[] = {0, 0x41, 0x20, 0xAC, 0xD8, 0x3D, 0xDE, 0x00};
    const std::vector<int32_t> expected{0x41, 0x20AC, 0x1F600};
    REQUIRE(decode_all(text_encoding::utf16le, le, sizeof(le)) == expected);
    REQUIRE(decode_all(text_encoding::utf16be, be, sizeof(be)) == expected);
    REQUIRE(text_encoding::utf16le.length(le, sizeof(le)) == 3);
    const uint8_t lez[] = {0x41, 0, 0x42, 0, 0, 0};
    REQUIRE(text_encoding::utf16le.length((const char*)lez) == 2);
    REQUIRE(text_encoding::utf16le.byte_length((const char*)lez) == 4);
    uint8_t out[4];
    size_t len = sizeof(out);
    REQUIRE(text_encoding::utf16be.from_utf32(0x1F600, out, &len) == text_result::success);
    REQUIRE(len == 4);
    REQUIRE(memcmp(out, be + 4, 4) == 0);
    SECTION("lone surrogates") {
        const uint8_t bad[] = {0x3D, 0xD8, 0x41, 0x00};
        REQUIRE(decode_all(text_encoding::utf16le, bad, 4) == std::vector<int32_t>{0xFFFD, 0x41});
    }
}

TEST_CASE("convert") {
    const char* s = "A\xC3\xA9\xE2\x82\xAC";  // Aé€
    uint8_t out[16];
    size_t in_len = strlen(s), out_len = sizeof(out);
    REQUIRE(text_encoding::convert(text_encoding::utf8, s, &in_len, text_encoding::utf16le, out, &out_len) == text_result::success);
    REQUIRE(out_len == 6);
    REQUIRE(text_encoding::utf16le.encoded_length(text_encoding::utf8, s, strlen(s)) == 6);
    // latin1 can't do €, and can't do U+FFFD either, so it becomes '?'
    in_len = strlen(s);
    out_len = sizeof(out);
    REQUIRE(text_encoding::convert(text_encoding::utf8, s, &in_len, text_encoding::latin1, out, &out_len) == text_result::invalid_format);
    REQUIRE(out_len == 3);
    REQUIRE(memcmp(out, "A\xE9?", 3) == 0);
    // out of space stops at a codepoint boundary
    in_len = strlen(s);
    out_len = 2;
    REQUIRE(text_encoding::convert(text_encoding::utf8, s, &in_len, text_encoding::utf8, out, &out_len) == text_result::out_of_space);
    REQUIRE(out_len == 1);
    REQUIRE(in_len == 1);
}

TEST_CASE("lex_source") {
    SECTION("utf8 default, positions") {
        const char* s = "a\xE2\x82\xAC" "b";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(&ls.encoding() == &text_encoding::utf8);
        REQUIRE(ls.advance());
        REQUIRE(ls.position() == 1);
        REQUIRE(ls.byte_position() == 1);
        REQUIRE(ls.advance());
        REQUIRE(ls.current() == 0x20AC);
        REQUIRE(ls.position() == 2);
        REQUIRE(ls.byte_position() == 4);
        REQUIRE(ls.advance());
        REQUIRE(ls.current() == 'b');
        REQUIRE_FALSE(ls.advance());
        REQUIRE(ls.eof());
        REQUIRE_FALSE(ls.has_error());
    }
    SECTION("utf16le") {
        const uint8_t le[] = {0x41, 0, 0x3D, 0xD8, 0x00, 0xDE, 0x42, 0};
        const_buffer_stream st(le, sizeof(le));
        lex_source<16> ls(&st, text_encoding::utf16le);
        REQUIRE(lex_all(ls) == std::vector<int32_t>{0x41, 0x1F600, 0x42});
        REQUIRE(ls.byte_position() == sizeof(le));
    }
    SECTION("utf16 odd byte at end") {
        const uint8_t le[] = {0x41, 0, 0x42};
        const_buffer_stream st(le, sizeof(le));
        lex_source<16> ls(&st, text_encoding::utf16le);
        REQUIRE(lex_all(ls) == std::vector<int32_t>{0x41, 0xFFFD});
    }
    SECTION("invalid utf8 is replaced, not merged") {
        const char* s = "\x80" "A\xE2" "B";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(lex_all(ls) == std::vector<int32_t>{0xFFFD, 'A', 0xFFFD, 'B'});
    }
    SECTION("truncated utf8 at end") {
        const char* s = "A\xE2\x82";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(lex_all(ls) == std::vector<int32_t>{'A', 0xFFFD});
        REQUIRE(ls.eof());
    }
    SECTION("latin1") {
        const char* s = "caf\xE9";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st, text_encoding::latin1);
        REQUIRE(lex_all(ls) == std::vector<int32_t>{'c', 'a', 'f', 0xE9});
    }
    SECTION("capture is utf8") {
        const uint8_t le[] = {0xAC, 0x20, 0x3D, 0xD8, 0x00, 0xDE};
        const_buffer_stream st(le, sizeof(le));
        lex_source<16> ls(&st, text_encoding::utf16le);
        while (ls.advance()) {
            REQUIRE(ls.capture(ls.current()));
        }
        REQUIRE(std::string(ls.const_capture_buffer()) == "\xE2\x82\xAC\xF0\x9F\x98\x80");
        REQUIRE(ls.capture_length() == 2);
    }
    SECTION("skip_to_any decodes") {
        // U+043C has a 0x3C (<) low byte, which a byte scanner would wrongly match
        const uint8_t le[] = {0x3C, 0x04, 0x41, 0x00, 0x3C, 0x00};  // U+043C 'A' '<'
        const_buffer_stream st(le, sizeof(le));
        lex_source<16> ls(&st, text_encoding::utf16le);
        REQUIRE(ls.skip_to_any("<") == '<');
        REQUIRE(ls.position() == 3);
    }
    SECTION("skip_to_any not started, no match") {
        const char* s = "abc";
        const_buffer_stream st((const uint8_t*)s, 3);
        lex_source<16> ls(&st);
        REQUIRE(ls.skip_to_any("xyz") == 0);
        REQUIRE(ls.eof());
    }
    SECTION("advance with capture flushes instead of failing") {
        std::string flushed;
        const char* s = "abcdefghij";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<8> ls(&st);
        ls.set_flush_capture([](const char* data, size_t size, void* state) {
            ((std::string*)state)->append(data, size);
            return true;
        }, &flushed);
        REQUIRE(ls.advance());
        REQUIRE(ls.capture(ls.current()));
        while (ls.advance(true)) {
        }
        REQUIRE_FALSE(ls.has_error());
        flushed.append(ls.const_capture_buffer());
        REQUIRE(flushed == s);
    }
    SECTION("whitespace") {
        REQUIRE(lex_source<8>::is_whitespace(0x3000));
        REQUIRE_FALSE(lex_source<8>::is_whitespace(0x508));
    }
    SECTION("move") {
        const char* s = "xy";
        const_buffer_stream st((const uint8_t*)s, 2);
        lex_source<16> a(&st, text_encoding::latin1);
        REQUIRE(a.advance());
        lex_source<16> b(static_cast<lex_source<16>&&>(a));
        REQUIRE(&b.encoding() == &text_encoding::latin1);
        REQUIRE(b.current() == 'x');
        REQUIRE(b.advance());
        REQUIRE(b.current() == 'y');
    }
    SECTION("no stream") {
        lex_source<16> ls(nullptr);
        REQUIRE_FALSE(ls.has_error());
        REQUIRE_FALSE(ls.ensure_started());
        REQUIRE_FALSE(ls.more());
    }
}

template <size_t C>
static std::vector<std::pair<unsigned long, unsigned long>> line_cols(lex_source<C>& ls) {
    std::vector<std::pair<unsigned long, unsigned long>> result;
    while (ls.advance()) {
        result.push_back({ls.line(), ls.column()});
    }
    result.push_back({ls.line(), ls.column()});  // end of input
    return result;
}
typedef std::vector<std::pair<unsigned long, unsigned long>> lc;

TEST_CASE("lex_source line and column") {
    SECTION("before reading") {
        const_buffer_stream st((const uint8_t*)"a", 1);
        lex_source<16> ls(&st);
        REQUIRE(ls.line() == 1);
        REQUIRE(ls.column() == 1);
        REQUIRE(ls.tab_width() == 4);
    }
    SECTION("\\n, \\r, \\r\\n all count as one line break") {
        const char* s = "a\nb\rc\r\nd";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(line_cols(ls) == lc{{1, 1}, {1, 2}, {2, 1}, {2, 2}, {3, 1}, {3, 2}, {3, 3}, {4, 1}, {4, 2}});
    }
    SECTION("\\n\\r is two breaks, \\r\\r is two breaks") {
        const char* s = "a\n\rb\r\rc";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        auto v = line_cols(ls);
        REQUIRE(v[3] == std::make_pair(3ul, 1ul));  // b
        REQUIRE(v[6] == std::make_pair(5ul, 1ul));  // c
    }
    SECTION("unicode line breaks") {
        const char* s = "a\xE2\x80\xA8" "b\xC2\x85" "c";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(line_cols(ls) == lc{{1, 1}, {1, 2}, {2, 1}, {2, 2}, {3, 1}, {3, 2}});
    }
    SECTION("tabs go to the next tab stop") {
        const char* s = "\tx\ty ab\tz";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        auto v = line_cols(ls);
        REQUIRE(v[1].second == 5);   // x after a tab
        REQUIRE(v[3].second == 9);   // y: x at 5, tab from 6 -> 9
        REQUIRE(v[7].second == 13);  // the second tab: ' ' 10, a 11, b 12, tab 13
        REQUIRE(v[8].second == 17);  // z at the next stop
    }
    SECTION("custom tab width") {
        const char* s = "a\tb";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st, text_encoding::utf8, 8);
        REQUIRE(line_cols(ls)[2].second == 9);
        const_buffer_stream st2((const uint8_t*)s, strlen(s));
        lex_source<16> ls2(&st2, 2);
        REQUIRE(line_cols(ls2)[2].second == 3);
    }
    SECTION("multibyte and utf16 count one column per codepoint") {
        const uint8_t le[] = {0x3D, 0xD8, 0x00, 0xDE, 0x0A, 0x00, 0x41, 0x00};  // 😀 \n A
        const_buffer_stream st(le, sizeof(le));
        lex_source<16> ls(&st, text_encoding::utf16le);
        REQUIRE(ls.advance());
        REQUIRE(ls.location().byte_position == 0);
        REQUIRE(ls.advance());
        REQUIRE(ls.column() == 2);
        REQUIRE(ls.location().byte_position == 4);
        REQUIRE(ls.advance());
        text_location l = ls.location();
        REQUIRE(l.line == 2);
        REQUIRE(l.column == 1);
        REQUIRE(l.position == 2);
        REQUIRE(l.byte_position == 6);
        REQUIRE_FALSE(ls.advance());
        l = ls.location();
        REQUIRE(l.column == 2);
        REQUIRE(l.position == 3);
        REQUIRE(l.byte_position == 8);
        REQUIRE(ls.position() == 3);  // codepoints read, unchanged meaning
    }
    SECTION("skip_to_any tracks too") {
        const char* s = "ab\ncd<";
        const_buffer_stream st((const uint8_t*)s, strlen(s));
        lex_source<16> ls(&st);
        REQUIRE(ls.skip_to_any("<") == '<');
        REQUIRE(ls.line() == 2);
        REQUIRE(ls.column() == 3);
    }
}

TEST_CASE("const_buffer_stream and progmem_stream") {
    static const uint8_t data[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const_buffer_stream cb(data, sizeof(data));
    progmem_stream pm(IO_PROGMEM_ADDRESS(data), sizeof(data));
    stream* const streams[] = {&cb, &pm};
    for (stream* s : streams) {
        uint8_t buf[16];
        REQUIRE((s->caps().read && s->caps().seek && !s->caps().write));
        REQUIRE(s->getch() == 1);
        REQUIRE(s->read(buf, 3) == 3);
        REQUIRE((buf[0] == 2 && buf[2] == 4));
        REQUIRE(s->seek(0, seek_origin::current) == 4);
        REQUIRE(s->seek(-2, seek_origin::end) == 8);
        REQUIRE(s->read(buf, (size_t)-1) == 2);  // past the end, however much is asked for
        REQUIRE(buf[1] == 10);
        REQUIRE(s->getch() == -1);
        REQUIRE(s->read(buf, 1) == 0);
        REQUIRE(s->seek(-3, seek_origin::current) == 7);
        REQUIRE(s->seek(-20, seek_origin::current) == 7);
        REQUIRE(s->seek(-20) == 0);
        REQUIRE(s->seek(100) == 10);
    }
    progmem_stream moved((progmem_stream&&)pm);
    REQUIRE(moved.seek(0) == 0);
    REQUIRE(moved.getch() == 1);
    REQUIRE(pm.getch() == -1);
    REQUIRE(!progmem_stream().caps().read);
}
