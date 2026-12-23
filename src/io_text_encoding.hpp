#ifndef HTCW_IO_TEXT_ENCODING_HPP
#define HTCW_IO_TEXT_ENCODING_HPP
#include <stddef.h>
#include <stdint.h>
namespace io {
    /// @brief An opaque handle to encoded text (kept for compatibility with gfx)
    typedef void* text_handle;
    /// @brief The result of a text encoding operation
    enum struct text_result {
        /// @brief The operation completed successfully
        success = 0,
        /// @brief The input was not valid for the encoding (or the codepoint can't be represented)
        invalid_format,
        /// @brief The input ended in the middle of a sequence
        incomplete,
        /// @brief The output buffer was too small
        out_of_space,
        /// @brief An argument was invalid (such as a null pointer)
        invalid_argument
    };
    /// @brief Decodes and encodes text in a particular encoding to and from UTF-32 codepoints
    class text_encoder {
    public:
        /// @brief The Unicode replacement character, substituted for invalid input by the lenient helpers
        constexpr static const int32_t replacement_char = 0xFFFD;
        /// @brief Decodes a single codepoint
        /// @param in The encoded input
        /// @param out_codepoint The decoded codepoint
        /// @param in_out_length On input, the number of bytes available at in, or 0 to infer it from the lead code unit (assumes the whole sequence is present).
        /// On output, the number of bytes consumed. On invalid_format this is the number of bytes to skip before trying again (at least one code unit). On incomplete it is 0.
        /// @return The result of the operation
        virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const = 0;
        /// @brief Encodes a single codepoint
        /// @param codepoint The codepoint to encode
        /// @param out The output buffer
        /// @param in_out_length On input, the capacity of out in bytes. On output, the number of bytes written, or on out_of_space, the number of bytes required.
        /// @return The result of the operation
        virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const = 0;
        /// @brief Indicates the total length in bytes of the sequence that starts at in. Requires at least min_length() bytes at in.
        /// @param in The start of the sequence
        /// @return The length of the sequence in bytes. Invalid lead units report min_length().
        virtual size_t sequence_length(const void* in) const = 0;
        /// @brief The size of a single code unit in bytes
        /// @return The minimum number of bytes per codepoint
        virtual size_t min_length() const = 0;
        /// @brief The maximum number of bytes a single codepoint can occupy
        /// @return The maximum number of bytes per codepoint
        virtual size_t max_length() const = 0;
        /// @brief A short name for the encoding, such as "utf-8"
        /// @return The name
        virtual const char* name() const = 0;

        /// @brief Decodes the next codepoint leniently, substituting replacement_char for invalid or truncated data
        /// @param in The encoded input
        /// @param length The number of bytes available
        /// @param out_codepoint The decoded codepoint (replacement_char on error)
        /// @param out_result Optional. Receives the result from the underlying decode
        /// @return The number of bytes consumed, or 0 if length is 0
        size_t next(const void* in, size_t length, int32_t* out_codepoint, text_result* out_result = nullptr) const;
        /// @brief Counts the codepoints in a run of encoded bytes. Invalid sequences count as one replacement codepoint each, the same as lex_source would produce.
        /// @param in The encoded input
        /// @param length The length of the input in bytes
        /// @param out_result Optional. Receives success, or the first error encountered
        /// @return The number of codepoints
        size_t length(const void* in, size_t length, text_result* out_result = nullptr) const;
        /// @brief Counts the codepoints in null terminated text in this encoding (the terminator is a zero codepoint, so this works for UTF-16 too)
        /// @param sz The encoded, null terminated input
        /// @param out_result Optional. Receives success, or the first error encountered
        /// @return The number of codepoints, not including the terminator
        size_t length(const char* sz, text_result* out_result = nullptr) const;
        /// @brief Indicates the number of bytes in null terminated text in this encoding, not including the terminator
        /// @param sz The encoded, null terminated input
        /// @return The number of bytes
        size_t byte_length(const char* sz) const;
        /// @brief Indicates the number of bytes needed to encode a codepoint
        /// @param codepoint The codepoint
        /// @return The number of bytes, or 0 if the codepoint can't be encoded
        size_t encoded_length(int32_t codepoint) const;
        /// @brief Indicates the number of bytes needed to transcode a run of text from another encoding to this one
        /// @param from The source encoding
        /// @param in The input in the source encoding
        /// @param length The length of the input in bytes
        /// @return The number of bytes needed, not including any terminator. Unencodable or invalid codepoints are counted as their substitution.
        size_t encoded_length(const text_encoder& from, const void* in, size_t length) const;
    };
    /// @brief Provides the built in text encodings and transcoding
    class text_encoding final {
        text_encoding() = delete;
        class utf8_encoder final : public text_encoder {
        public:
            constexpr utf8_encoder() {}
            virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const override;
            virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const override;
            virtual size_t sequence_length(const void* in) const override;
            virtual size_t min_length() const override { return 1; }
            virtual size_t max_length() const override { return 4; }
            virtual const char* name() const override { return "utf-8"; }
        };
        class latin1_encoder final : public text_encoder {
        public:
            constexpr latin1_encoder() {}
            virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const override;
            virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const override;
            virtual size_t sequence_length(const void*) const override { return 1; }
            virtual size_t min_length() const override { return 1; }
            virtual size_t max_length() const override { return 1; }
            virtual const char* name() const override { return "iso-8859-1"; }
        };
        class ascii_encoder final : public text_encoder {
        public:
            constexpr ascii_encoder() {}
            virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const override;
            virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const override;
            virtual size_t sequence_length(const void*) const override { return 1; }
            virtual size_t min_length() const override { return 1; }
            virtual size_t max_length() const override { return 1; }
            virtual const char* name() const override { return "us-ascii"; }
        };
        class utf16_encoder final : public text_encoder {
            bool m_big_endian;
        public:
            constexpr utf16_encoder(bool big_endian) : m_big_endian(big_endian) {}
            virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const override;
            virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const override;
            virtual size_t sequence_length(const void* in) const override;
            virtual size_t min_length() const override { return 2; }
            virtual size_t max_length() const override { return 4; }
            virtual const char* name() const override { return m_big_endian ? "utf-16be" : "utf-16le"; }
        };
        // the PC's single byte code pages
        class code_page_encoder final : public text_encoder {
            bool m_oem;
        public:
            constexpr explicit code_page_encoder(bool oem) : m_oem(oem) {}
            virtual text_result to_utf32(const void* in, int32_t* out_codepoint, size_t* in_out_length) const override;
            virtual text_result from_utf32(int32_t codepoint, void* out, size_t* in_out_length) const override;
            virtual size_t sequence_length(const void*) const override { return 1; }
            virtual size_t min_length() const override { return 1; }
            virtual size_t max_length() const override { return 1; }
            virtual const char* name() const override { return m_oem ? "cp437" : "windows-1252"; }
        };
        static const utf8_encoder s_utf8;
        static const latin1_encoder s_latin1;
        static const ascii_encoder s_ascii;
        static const utf16_encoder s_utf16le;
        static const utf16_encoder s_utf16be;
        static const code_page_encoder s_cp437;
        static const code_page_encoder s_cp1252;
    public:
        /// @brief UTF-8
        static const text_encoder& utf8;
        /// @brief ISO-8859-1 (Latin-1). Every byte maps directly to the codepoint of the same value.
        static const text_encoder& latin1;
        /// @brief Strict 7-bit US-ASCII. Bytes above 0x7F are invalid.
        static const text_encoder& ascii;
        /// @brief UTF-16, little endian
        static const text_encoder& utf16le;
        /// @brief UTF-16, big endian
        static const text_encoder& utf16be;
        /// @brief The IBM PC's code page 437 (Windows' OEM character set). Its symbols below 32 are encoded from Unicode (U+263A is 1), while the bytes below 32 decode as control characters, so text can still hold newlines.
        static const text_encoder& cp437;
        /// @brief Windows-1252 (Windows' ANSI character set). Its five unassigned bytes map to the C1 control of the same value, as WHATWG says.
        static const text_encoder& cp1252;
        /// @brief Transcodes text from one encoding to another. Invalid input becomes U+FFFD, and codepoints the destination can't represent become U+FFFD or '?' if that can't be represented either.
        /// @param from The source encoding
        /// @param in The source text
        /// @param in_out_in_length On input, the length of the source in bytes. On output, the number of source bytes consumed.
        /// @param to The destination encoding
        /// @param out The destination buffer
        /// @param in_out_out_length On input, the capacity of out in bytes. On output, the number of bytes written. Only whole codepoints are written.
        /// @return success if all the input was converted exactly, out_of_space if the output filled first, otherwise invalid_format if any input was invalid or had to be substituted (conversion continues past it)
        static text_result convert(const text_encoder& from, const void* in, size_t* in_out_in_length, const text_encoder& to, void* out, size_t* in_out_out_length);
    };
}
#endif // HTCW_IO_TEXT_ENCODING_HPP
