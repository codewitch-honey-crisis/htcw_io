#ifndef HTCW_LEX_SOURCE_HPP
#define HTCW_LEX_SOURCE_HPP
#include <string.h>
#include "io_stream.hpp"
#include "io_text_encoding.hpp"
namespace io {
    /// @brief A location in text being read
    struct text_location {
        /// @brief The line, starting at 1
        unsigned long line;
        /// @brief The column, starting at 1, with tabs expanded to the tab width
        unsigned long column;
        /// @brief The codepoint offset, starting at 0
        unsigned long long position;
        /// @brief The byte offset into the stream, starting at 0
        unsigned long long byte_position;
        constexpr text_location() : line(1), column(1), position(0), byte_position(0) {}
        constexpr text_location(unsigned long line, unsigned long column, unsigned long long position, unsigned long long byte_position) :
            line(line), column(column), position(position), byte_position(byte_position) {}
    };
    /// @brief Reads codepoints from a stream in a given encoding, and captures them as UTF-8
    /// @tparam Capacity The size of the capture buffer in bytes, including the null terminator
    template<size_t Capacity> class lex_source {
        static_assert(Capacity>4,"The capacity must be at least 5.");
    public:
        constexpr static const int8_t io_error = -3;
        constexpr static const int8_t out_of_memory_error = -4;
    private:
        constexpr static const int8_t end_of_input = -1;
        constexpr static const int8_t closed = -2;
        constexpr static const int8_t initial = -5;
        // large enough for the longest sequence of any supported encoding
        constexpr static const size_t lookahead_capacity = 8;
        int m_state;
        int32_t m_current;
        unsigned long long m_position;
        unsigned long long m_byte_position;
        char m_capture[Capacity];
        size_t m_capture_size;
        bool (*m_capture_flush)(const char*,size_t,void*);
        void* m_capture_flush_state;
        stream* m_stream;
        const text_encoder* m_encoding;
        uint8_t m_lookahead[lookahead_capacity];
        size_t m_lookahead_size;
        // location of the current codepoint
        unsigned long m_line;
        unsigned long m_column;
        unsigned long long m_current_byte_position;
        uint16_t m_tab_width;
        bool m_has_current;

        lex_source(const lex_source& rhs) = delete;
        lex_source& operator=(const lex_source& rhs) = delete;

        inline int read_byte() {
            if(nullptr==m_stream) {
                return closed;
            }
            int result = m_stream->getch();
            if(0>result)
                return end_of_input;
            return result;
        }
        // makes sure at least count bytes are buffered. returns 0 or a negative state
        int fill(size_t count) {
            if(count>lookahead_capacity) count = lookahead_capacity;
            while(m_lookahead_size<count) {
                const int b = read_byte();
                if(0>b) {
                    return b;
                }
                m_lookahead[m_lookahead_size++]=(uint8_t)b;
            }
            return 0;
        }
        void consume(size_t count) {
            if(count>m_lookahead_size) count = m_lookahead_size;
            m_lookahead_size-=count;
            if(m_lookahead_size) {
                memmove(m_lookahead,m_lookahead+count,m_lookahead_size);
            }
            m_byte_position+=count;
        }
        // decodes the next codepoint. Invalid or truncated input yields U+FFFD.
        // returns 0 on success, or a negative state at the end of input.
        int decode(int32_t* out_codepoint) {
            const text_encoder& enc = *m_encoding;
            const size_t min_len = enc.min_length();
            int r = fill(min_len);
            if(0>r) {
                if(0==m_lookahead_size) {
                    return r;
                }
                // a partial code unit at the end of input
                consume(m_lookahead_size);
                *out_codepoint = text_encoder::replacement_char;
                return 0;
            }
            size_t n = enc.sequence_length(m_lookahead);
            if(n<min_len) n = min_len;
            fill(n);
            size_t len = m_lookahead_size;
            const text_result tr = enc.to_utf32(m_lookahead,out_codepoint,&len);
            if(tr==text_result::incomplete) {
                // the input ended mid sequence
                *out_codepoint = text_encoder::replacement_char;
                len = m_lookahead_size;
            } else if(tr!=text_result::success) {
                *out_codepoint = text_encoder::replacement_char;
                if(len==0) len = min_len;
            }
            consume(len);
            return 0;
        }
        // moves the line and column past the codepoint we're leaving, given the one we're
        // arriving at (or -1 at the end of input). \n, \r, \r\n, NEL, LS and PS each end a
        // line. In \r\n the \n is on the same line as the \r, and the \n ends the line.
        void track(int32_t leaving, int32_t arriving) {
            switch(leaving) {
                case '\r':
                    if(arriving=='\n') {
                        ++m_column;
                        break;
                    }
                    [[fallthrough]];
                case '\n':
                case 0x85: // NEL
                case 0x2028: // LINE SEPARATOR
                case 0x2029: // PARAGRAPH SEPARATOR
                    ++m_line;
                    m_column = 1;
                    break;
                case '\t': {
                    const unsigned long tw = m_tab_width==0?1:m_tab_width;
                    m_column = (((m_column-1)/tw)+1)*tw+1;
                    break;
                }
                default:
                    ++m_column;
                    break;
            }
        }
        bool advance_impl() {
            const unsigned long long start = m_byte_position;
            int32_t cp;
            const int r = decode(&cp);
            if(m_has_current) {
                // only codepoints we actually delivered move the location
                track(m_current,0>r?-1:cp);
            }
            m_current_byte_position = start;
            if(0>r) {
                // the location now sits just past the last codepoint
                m_has_current = false;
                m_state = r;
                m_current = 0;
                return false;
            }
            m_has_current = true;
            m_current = cp;
            m_state = 0;
            ++m_position;
            return true;
        }
        static bool is_in(int32_t codepoint, const char* characters7bit) {
            return codepoint>0 && codepoint<128 && nullptr!=strchr(characters7bit,(char)codepoint);
        }
        void append_capture(char ch) {
            char* sz = m_capture+(m_capture_size++);
            *(sz++)=ch;
            *sz=0;
        }
        void clear_error() {
            m_state = 0;
        }
        void move_from(lex_source& rhs) {
            m_state=rhs.m_state;
            m_current=rhs.m_current;
            m_position=rhs.m_position;
            m_byte_position=rhs.m_byte_position;
            m_capture_size=rhs.m_capture_size;
            memcpy(m_capture,rhs.m_capture,rhs.m_capture_size+1);
            m_capture_flush = rhs.m_capture_flush;
            m_capture_flush_state = rhs.m_capture_flush_state;
            m_stream=rhs.m_stream;
            m_encoding=rhs.m_encoding;
            m_lookahead_size=rhs.m_lookahead_size;
            memcpy(m_lookahead,rhs.m_lookahead,rhs.m_lookahead_size);
            m_line = rhs.m_line;
            m_column = rhs.m_column;
            m_current_byte_position = rhs.m_current_byte_position;
            m_tab_width = rhs.m_tab_width;
            m_has_current = rhs.m_has_current;
            rhs.m_stream = nullptr;
            rhs.m_lookahead_size = 0;
        }
    public:
        /// @brief Constructs a lex source over UTF-8 input
        /// @param input The input stream (may be null)
        /// @param tab_width The number of columns between tab stops
        inline lex_source(stream* input, uint16_t tab_width = 4) : lex_source(input,text_encoding::utf8,tab_width) {
        }
        /// @brief Constructs a lex source over input in the given encoding
        /// @param input The input stream (may be null)
        /// @param encoding The encoding of the input
        /// @param tab_width The number of columns between tab stops
        inline lex_source(stream* input, const text_encoder& encoding, uint16_t tab_width = 4) :
                m_capture_flush(nullptr),
                m_capture_flush_state(nullptr),
                m_stream(input),
                m_encoding(&encoding),
                m_tab_width(tab_width) {
            reset();
        }
        lex_source(lex_source&& rhs) {
            move_from(rhs);
        }
        lex_source& operator=(lex_source&& rhs) {
            if(this!=&rhs) {
                move_from(rhs);
            }
            return *this;
        }
        /// @brief The encoding of the input
        /// @return The encoder
        inline const text_encoder& encoding() const {
            return *m_encoding;
        }
        /// @brief Sets the encoding of the input. Bytes already read are not reinterpreted, including the current codepoint.
        /// @param value The new encoding
        inline void encoding(const text_encoder& value) {
            m_encoding = &value;
        }
        /// @brief The number of columns between tab stops
        inline uint16_t tab_width() const {
            return m_tab_width;
        }
        /// @brief Sets the number of columns between tab stops. 0 is treated as 1.
        inline void tab_width(uint16_t value) {
            m_tab_width = value;
        }
        /// @brief The line of the current codepoint, starting at 1
        inline unsigned long line() const {
            return m_line;
        }
        /// @brief The column of the current codepoint, starting at 1, with tabs expanded
        inline unsigned long column() const {
            return m_column;
        }
        /// @brief The location of the current codepoint. At the end of input, the location just past the last codepoint.
        inline text_location location() const {
            return text_location(m_line,m_column,m_has_current?m_position-1:m_position,m_current_byte_position);
        }
        inline static bool is_whitespace(uint32_t codepoint) {
            return ((codepoint>=9 && codepoint<=13) ||
                codepoint==32 ||
                codepoint==133 ||
                codepoint==160 ||
                codepoint==5760 ||
                (codepoint>=8192 && codepoint<=8202) ||
                codepoint==8232 ||
                codepoint==8233 ||
                codepoint==8239 ||
                codepoint==8287 ||
                codepoint==12288);
        }
        /// @brief The capture buffer, which is always UTF-8 regardless of the input encoding
        inline char* capture_buffer() {
            return m_capture;
        }
        /// @brief The capture buffer, which is always UTF-8 regardless of the input encoding
        inline const char* const_capture_buffer() const {
            return m_capture;
        }
        inline size_t capture_capacity()  const {return Capacity - 1;}
        inline size_t capture_size() const {return m_capture_size;}
        /// @brief Indicates the number of codepoints captured
        inline size_t capture_length() const {
            return text_encoding::utf8.length(m_capture,m_capture_size);
        }
        /// @brief Appends a null terminated UTF-8 string to the capture
        /// @param utf8 The string to append
        /// @return True if it fit, otherwise false
        bool capture_fill(const char* utf8) {
            const size_t free_len = capture_capacity()-capture_size();
            const size_t len = strlen(utf8);
            if(free_len<len) return false;
            memcpy(m_capture+m_capture_size,utf8,len+1);
            m_capture_size+=len;
            return true;
        }
        void clear_capture() {
            m_capture_size=0;
            *m_capture=0;
            // clear out of memory errors
            if(out_of_memory_error==error())
                clear_error();
        }
        bool flush_capture() {
            if(m_capture_flush!=nullptr) {
                if(!m_capture_flush(m_capture,m_capture_size,m_capture_flush_state)) {
                    m_state = io_error;
                    return false;
                }
                clear_capture();
                return true;
            }
            return false;
        }
        void set_flush_capture(bool(*callback)(const char*,size_t,void*),void* state) {
            flush_capture();
            m_capture_flush= callback;
            m_capture_flush_state = state;
        }
        void reset() {
            m_state = initial;
            m_position = 0;
            m_byte_position = 0;
            m_current = 0;
            m_capture_size=0;
            *m_capture=0;
            m_lookahead_size = 0;
            m_line = 1;
            m_column = 1;
            m_current_byte_position = 0;
            m_has_current = false;
        }
        bool skip(bool(*fn)(uint32_t)) {
            if(!ensure_started()) return false;
            bool result = false;
            while(more() && fn(m_current)) {
                advance();
                result = true;
            }
            return result;
        }
        bool read(bool(*fn)(uint32_t)) {
            if(!ensure_started()) return false;
            bool result = false;
            while(more() && fn(m_current)) {
                if(!capture(m_current)) {
                    return false;
                }
                advance();
                result = true;
            }
            return result;
        }

        bool read_until_full(bool(*fn)(uint32_t)) {
            if(!ensure_started()) return false;
            bool result = false;
            while(more() && fn(m_current) && capture_capacity()-capture_size()>=4) {
                if(!capture(m_current)) {
                    return false;
                }
                advance();
                result = true;
            }
            return result;
        }
        /// @brief Advances until the current codepoint is one of the given 7-bit characters
        /// @param characters7bit The characters to look for
        /// @return The character found, or 0 if none was found before the end of input
        char skip_to_any(const char* characters7bit) {
            if(!ensure_started()) return 0;
            if(more() && is_in(m_current,characters7bit)) {
                return (char)m_current;
            }
            while(advance_impl()) {
                if(is_in(m_current,characters7bit)) {
                    return (char)m_current;
                }
            }
            return 0;
        }

        inline bool advance() {
            return advance_impl();
        }
        bool advance(bool capture) {
            if (end_of_input == m_state || io_error==m_state || closed==m_state) {
                m_current = 0;
                return false;
            }
            if(capture) {
                if(capture_size()>capture_capacity()-4) {
                    if(!flush_capture()) {
                        if(m_state!=io_error) {
                            m_state=out_of_memory_error;
                        }
                        m_current=0;
                        return false;
                    }
                }
                return advance_impl() && this->capture(m_current);
            }
            return advance_impl();
        }
        inline int32_t current() const {
            return m_current;
        }
        bool ensure_started() {
            if(m_state==initial) {
                return advance_impl();
            }
            return true;
        }
        /// @brief The number of codepoints read so far, including the current one
        inline unsigned long long position() const { return m_position; }
        /// @brief The number of bytes read from the stream so far, including the current codepoint
        inline unsigned long long byte_position() const { return m_byte_position; }
        inline bool more() const {
            return -1<m_state||initial==m_state;
        }
        inline bool eof() const {return end_of_input==m_state;};
        inline bool has_error() const {return -1> m_state && initial!=m_state;};
        inline int8_t error() const {if(has_error()) return m_state; return 0;}
        /// @brief Appends a codepoint to the capture buffer as UTF-8
        /// @param codepoint The codepoint. Invalid codepoints are captured as U+FFFD
        /// @return True if successful, otherwise false
        bool capture(int32_t codepoint) {
            size_t n = capture_capacity()-capture_size();
            if(n<4) {
                if(!flush_capture()) {
                    if(m_state!=io_error) {
                        m_state = out_of_memory_error;
                    }
                    return false;
                }
            }
            if(codepoint<0 || codepoint>0x10FFFF) {
                codepoint = text_encoder::replacement_char;
            }
            if (0 == (codepoint & ~0x7F)) {
                // 1-byte/7-bit ascii
                // (0b0xxxxxxx)
                append_capture((char)codepoint);
                return true;
            }
            if (0 == (codepoint & ~0x7FF)) {
                // 2-byte/11-bit utf8 code point
                // (0b110xxxxx 0b10xxxxxx)
                append_capture((char)(0xc0 | (codepoint >> 6)));
                append_capture((char)(0x80 | (codepoint & 0x3f)));
                return true;
            }
            if (0 == (codepoint & ~0xFFFF)) {
                // 3-byte/16-bit utf8 code point
                append_capture((char)(0xe0 | (codepoint >> 12)));
                append_capture((char)(0x80 | ((codepoint >> 6) & 0x3f)));
                append_capture((char)(0x80 | (codepoint & 0x3f)));
                return true;
            }
            // 4-byte/21-bit utf8 code point
            // (0b11110xxx 0b10xxxxxx 0b10xxxxxx 0b10xxxxxx)
            append_capture((char)(0xf0 | (codepoint >> 18)));
            append_capture((char)(0x80 | ((codepoint >> 12) & 0x3f)));
            append_capture((char)(0x80 | ((codepoint >> 6) & 0x3f)));
            append_capture((char)(0x80 | (codepoint & 0x3f)));
            return true;
        }
    };
}
#endif
