#pragma once
// core/text.h - text as Pyco Script's own code handles it: string views, a builder, an interner for names, UTF-8, and
// the byte hash. Text is bytes throughout; only the UTF-8 functions understand code points. internal.h includes this
// file after the containers; include internal.h, not this.

namespace pyco_script
{
    namespace core
    {
        // ---- the byte hash ------------------------------------------------------------------------------------------

        // rapidhash's three secrets: odd 64-bit constants with about half their bits set, which hash_bytes's multiplies
        // read (named here so the core suite holds what a map's seed rests on, below).
        constexpr uint64_t HASH_SECRETS[3] = {0x2D358DCCAA6C78A5ull, 0x8BB84B93962EACC9ull, 0x4B33A62ED433D4A3ull};

        // A 64-bit hash of `length` bytes, after rapidhash's construction: words read little-endian, mixed by a 128-bit
        // multiply and a fold. No hash is observable (maps in the language keep insertion order, and no compiler output
        // depends on a map's order), so the function may change in any version.
        // A map's seed rests on its keys being a string's bytes (005/07 AQ243). A multiply's operand is a word of the
        // key XOR a secret, with no seed in it, so a key holding a secret's bytes where a multiply reads them makes the
        // product 0 and hashes alike under every seed. None of the secrets' bytes there can lie in valid UTF-8, which
        // every string is (10); the core suite's `byte_hash_secrets_lie_in_no_string` finds every such place and holds
        // it, so a changed secret or a new read fails a case. Bytes that are not a string's, or a struct's fields
        // combined, take no product whose operand is the key's bits alone (M5's keys, the map's keyed chain).
        uint64_t hash_bytes(const void *bytes, size_t length, uint64_t seed);

        // ---- string views -------------------------------------------------------------------------------------------

        // Bytes someone else owns, never assumed to end in a NUL. A distinct type from view_t<const char>, so text has
        // its own hash and comparison.
        struct string_view_t
        {
            const char *data;
            uint32_t length;
        };

        // A view of a NUL-terminated string, such as a literal.
        constexpr string_view_t text(const char *c_string)
        {
            uint32_t length = 0;
            while (c_string[length])
            {
                length++;
            }
            return {.data = c_string, .length = length};
        }

        bool equal(const string_view_t &first, const string_view_t &second);
        // Negative, zero or positive, by bytes in order, which for UTF-8 is the order of the code points.
        int32_t compare(string_view_t first, string_view_t second);
        bool starts_with(string_view_t text, string_view_t prefix);
        bool ends_with(string_view_t text, string_view_t suffix);
        // The offset of the first occurrence of `needle`, or false when there is none; an empty needle is at 0.
        bool find(string_view_t text, string_view_t needle, uint32_t *offset);
        // Bytes `start` up to `end`, both within the view.
        string_view_t slice(string_view_t text, uint32_t start, uint32_t end);
        uint64_t hash(const string_view_t &text, uint64_t seed);

        // ---- UTF-8 --------------------------------------------------------------------------------------------------

        // The offset of the first byte that is not part of valid UTF-8, or `length` when all are. Valid means each code
        // point in its shortest form, no surrogates (U+D800 to U+DFFF), nothing above U+10FFFF, and no sequence cut
        // short or stray continuation byte. The lexer's E0101 and `strings.from_bytes` both use it.
        uint32_t valid_utf8_length(const char *bytes, uint32_t length);
        // The code point at the start of `bytes`, and how many bytes it takes; 0 when they don't start valid UTF-8.
        uint32_t decode_utf8(const char *bytes, uint32_t length, uint32_t *code_point);
        // The UTF-8 bytes of a Unicode scalar value, and how many; 0 for a surrogate or anything above U+10FFFF.
        uint32_t encode_utf8(uint32_t code_point, char bytes[4]);
        // `text` with each byte that is no part of valid UTF-8 spelled `\xFF`, its hex digits in capitals: how many
        // bytes that takes, and the bytes in `out` unless it is null. What the compiler writes of a source goes
        // through it, a name (AQ696) and a diagnostic's words (AQ697), so both spell such a byte alike and are valid
        // UTF-8.
        uint64_t spell_utf8(string_view_t text, char *out);
        // The code points of valid UTF-8, as 22's padding counts them.
        uint32_t count_code_points(string_view_t valid_utf8);

        // ---- 22's `strings` module (plans/005-data 10 R4, R5) -------------------------------------------------------
        //
        // The one routine of each function, on bytes, which the VM, the evaluator and the IR interpreter all call
        // (N11). Each that makes a string is planned first, its trap and its size in bytes, so an engine allocates in
        // its own memory and then has core write the bytes. A size is formed in 64 bits, by division where a product
        // could wrap, and one past `limit` (a string's bound) is `out_of_memory` before anything is written. A result
        // equal to its text (changes_case false, a count of 1, no copies of a fill) may share the text's storage (R4).

        // The functions of 22 that make a value, as the IR's `strings_call` and bytecode's `string_call` name them
        // (R5).
        enum class strings_function_t : uint32_t
        {
            to_upper = 0,
            to_lower,
            repeat,
            join,
            pad_left,
            pad_right,
            from_bytes,
            to_bytes,
            parse_int,   // its `T` the result's `?T`'s (numbers.h's parse_integer)
            parse_float, // `float32` or `float64` (parse_float32, parse_float64)
        };

        constexpr uint32_t STRINGS_FUNCTION_COUNT = static_cast<uint32_t>(strings_function_t::parse_float) + 1;

        enum class text_trap_t : uint32_t
        {
            none = 0,
            negative_count,          // `repeat`'s count below zero
            conversion_out_of_range, // a padding's `fill` that is no Unicode scalar value
            out_of_memory,           // a result past `limit`
        };

        // `to_upper` and `to_lower`: whether any byte changes, and the text with the ASCII letters `a` to `z` (or `A`
        // to `Z`) changed into `out`, `text.length` bytes; every other byte, each of a multi-byte character's among
        // them, as it is.
        bool changes_case(string_view_t text, bool upper);
        void change_case(string_view_t text, bool upper, char *out);

        // `repeat(text, count)`: `negative_count` for a count below zero, checked before the size; then `count` copies.
        text_trap_t plan_repeat(uint64_t length, int64_t count, uint64_t limit, uint64_t *size);
        void write_repeat(string_view_t text, uint64_t count, char *out);

        // `join(parts, separator)`: the parts as an engine holds them, each read through `part`, by index.
        struct text_parts_t
        {
            const void *holder;
            string_view_t (*part)(const void *holder, uint32_t index);
            uint32_t count;
        };

        text_trap_t plan_join(const text_parts_t &parts, string_view_t separator, uint64_t limit, uint64_t *size);
        void write_join(const text_parts_t &parts, string_view_t separator, char *out);

        // `pad_left` and `pad_right(text, width, fill)`: the `fill` checked first, whether or not any padding is
        // needed (R4), then the copies a width past the text's code points asks for; a width it meets, a negative one
        // included, none (U4). `copies` and `fill_bytes` for write_pad.
        struct text_pad_t
        {
            uint64_t copies;
            char fill[4];
            uint32_t fill_bytes;
        };

        text_trap_t plan_pad(string_view_t text, int64_t width, int64_t fill, uint64_t limit, text_pad_t *pad, uint64_t *size);
        void write_pad(string_view_t text, const text_pad_t &pad, bool left, char *out);

        // ---- the builder --------------------------------------------------------------------------------------------

        // Text built piece by piece. Each append returns false when its allocator refuses, with the text as it was.
        struct string_builder_t
        {
            array_t<char> bytes; // set `bytes.allocator` to choose where the text lives (0 = the heap)
        };

        [[nodiscard]] bool append(string_builder_t *builder, string_view_t text);
        [[nodiscard]] bool append_byte(string_builder_t *builder, char byte);
        [[nodiscard]] bool append_repeated(string_builder_t *builder, char byte, uint32_t count); // `count` copies of `byte`
        [[nodiscard]] bool append_code_point(string_builder_t *builder, uint32_t code_point);     // a scalar value, else false
        // A string's bytes as its quoted literal holds them, the quotes not written (10 "The text form of a value", the
        // README's expectations): `\\`, `\"`, `\n`, `\t`, `\r` and `\0` escaped, any other control byte (below 0x20,
        // and 0x7F) as `\xNN` in lower case, and every other byte as it is.
        [[nodiscard]] bool append_escaped(string_builder_t *builder, string_view_t text);

        // ---- a string's methods (10, plans/005-data 05) -------------------------------------------------------------
        //
        // The one routine of each, on bytes, which the VM, the evaluator and the IR interpreter all call (N11). The
        // empty string occurs in every string (10's edges).

        // The byte offset of `needle`'s first occurrence in `text`, or false: Crochemore and Perrin's two-way search,
        // linear in the two lengths in time and constant in space, whatever the bytes, as a script's input may be any;
        // `find` above is the compiler's own, on short texts it controls.
        bool find_bytes(string_view_t text, string_view_t needle, uint32_t *offset);
        // `starts_with` and `ends_with` are the ones above.
        // `trim()`'s range of `text`: from its first byte that is no space, tab, line feed or carriage return to just
        // past its last such; an empty range at 0 when every byte is one.
        void trim_range(string_view_t text, uint32_t *first, uint32_t *end);
        string_view_t view(const string_builder_t *builder);

        // ---- words in memory of a fixed size ------------------------------------------------------------------------

        // A text written into its caller's memory, for words said where nothing may be allocated: what doesn't fit is
        // cut at a whole character, and `...` ends it (`finish`). Null `bytes` take none.
        struct clipped_t
        {
            char *bytes;
            uint32_t capacity;
            uint32_t length;
            bool cut;
        };
        void append(clipped_t *out, string_view_t text);
        void append(clipped_t *out, const char *text);
        void append_unsigned(clipped_t *out, uint64_t number);
        // A text from outside, one line whatever it holds: a control byte and one of no character as `?`.
        void append_shown(clipped_t *out, string_view_t text);
        // Its length, once cut as said.
        uint32_t finish(clipped_t *out);
        // The text with a NUL after it, not counted, for C functions such as fprintf; 0 when the allocator refuses.
        const char *c_string(string_builder_t *builder);
        void clear(string_builder_t *builder);
        void destroy(string_builder_t *builder);

        // ---- the interner -------------------------------------------------------------------------------------------

        // A name: the same text always has the same id within one interner. Ids are dense, counting from 1 in the order
        // names were first interned, so a table keyed by name is an array indexed by `_value`; 0 is the empty name.
        struct name_t
        {
            uint32_t _value;
        };

        inline bool equal(const name_t &first, const name_t &second)
        {
            return first._value == second._value;
        }

        inline uint64_t hash(const name_t &name, uint64_t seed)
        {
            return mix64(name._value ^ seed);
        }

        // Interned bytes live in an arena, each followed by a NUL that is not counted, so a view of a name stays valid
        // for the interner's life. One interner belongs to one context: two interners' names don't mix.
        struct interner_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint64_t map_seed;            // its map's seed, taken when the map is first used (plan 003's V13, 10 R8)
            arena_t _bytes;
            hash_map_t<string_view_t, name_t> _ids;
            array_t<string_view_t> _texts; // [id - 1]
        };

        // The name of `text`, interning it if it is new. False when the allocator refuses, with nothing changed. The
        // empty text is name 0, and interning it allocates nothing.
        [[nodiscard]] bool intern(interner_t *interner, string_view_t text, name_t *name);
        // The text of a name this interner gave.
        string_view_t text_of(const interner_t *interner, name_t name);
        uint32_t name_count(const interner_t *interner); // not counting the empty name
        void destroy(interner_t *interner);
    } // namespace core
} // namespace pyco_script
