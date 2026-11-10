#pragma once
// core/numbers.h - reading numbers from text and writing them as text, the one implementation the lexer, compile-time
// evaluation, `strings.parse_*` and interpolation call. Formatting is Pyco Script's own, the same on every machine
// (docs/language/03 "Formatting", 10 "Format specifiers"), and parsing rounds a decimal correctly and once, straight to
// the target type. internal.h includes this file after text.h; include internal.h, not this.
//
// One scanning core serves several front ends, which differ on purpose:
//
//   front end                        accepts                                      refuses, and why
//   scan_integer_literal (01)        decimal, 0x, 0b; `_` between digits;         a sign (`-5` is an operator);
//                                    up to 2^128 - 1                              leading zero (C's octal); `0X`, `0B`
//   scan_float_literal (01)          digits on both sides of `.`, `e[+-]digits`,  `.5`, `5.`, `E`, hex floats (01's
//                                    `_` between digits                           grammar); the decimal stays exact
//                                                                                 until the literal's type is known
//   parse_integer (22 parse_int)     an optional sign, ASCII digits, leading      `_`, prefixes, spaces: this is data,
//                                    zeros (dates, counters; no octal)            where `_` is more likely a mistake
//   parse_float32/64 (22)            an optional sign; digits, leading zeros,     `_`, prefixes, hex floats, spaces, as
//                                    a `.` with a digit on one side; `e` or `E`;  for parse_integer. `inf` and `nan`
//                                    `inf`, `nan`                                 are taken so 03's forms parse back
//
// Every function here is defined for every input: a refusal is a return value, never a trap.

namespace pyco_script
{
    namespace core
    {
        // ---- integers -----------------------------------------------------------------------------------------------

        enum class number_error_t : uint32_t
        {
            none = 0,
            empty,               // no digit at all
            leading_zero,        // a decimal literal starting with 0 (E0107)
            misplaced_separator, // `_` leading, trailing, doubled, after a prefix or touching `.` or `e` (E0108)
            bad_digit,           // a letter, digit or `_` the literal can't hold, or a prefix with no digit (E0109)
            upper_case,          // `0X`, `0B` or an `E` exponent (E0110)
            malformed,           // `.5`, `5.`, `1e`, a hex float (E0111)
            out_of_range,        // 2^128 or more (E9901)
        };

        // An integer literal as 01 writes it: decimal, `0x` hexadecimal or `0b` binary, `_` between digits, no sign.
        // `offset` is where the error is, for the lexer's diagnostic.
        number_error_t scan_integer_literal(string_view_t text, uint128_t *value, uint32_t *offset);

        // `strings.parse_int`: an optional sign, then one or more ASCII digits. The value must fit an integer of
        // `bit_width` bits (8, 16, 32 or 64), signed or not; it is returned as its two's-complement bits.
        bool parse_integer(string_view_t text, bool is_signed, uint32_t bit_width, uint64_t *value);

        // ---- decimals -----------------------------------------------------------------------------------------------

        // A decimal number as scanned: its value is the integer the digits spell, `_` skipped, times 10^exponent.
        // `significand` holds the first 19 significant digits; `truncated` says a nonzero digit follows them (zeros
        // after them only scale, so they go into `exponent`).
        struct decimal_number_t
        {
            uint64_t significand;
            int64_t exponent; // of `significand`: the value is about significand * 10^exponent
            bool truncated;
            bool negative;
            const char *digits; // the integer and fraction digits as written, `.` and `_` included
            uint32_t digits_length;
            int64_t written_exponent; // the exponent part, 0 when there is none
            uint32_t fraction_digits; // how many digits follow the `.`
        };

        enum class float_special_t : uint32_t
        {
            none = 0,
            infinity,
            nan,
        };

        // A float literal as 01 writes it. The decimal is not rounded: the lexer keeps it until its type is known.
        number_error_t scan_float_literal(string_view_t text, decimal_number_t *number, uint32_t *offset);

        // Correct rounding, to nearest with ties to even, straight to the target type: a value too large is an
        // infinity, one too small a zero or a denormal, signed as the decimal is.
        float64_t round_to_float64(const decimal_number_t &number);
        float32_t round_to_float32(const decimal_number_t &number);

        // `strings.parse_float`: the data grammar above. False, with `value` untouched, for anything else.
        bool parse_float64(string_view_t text, float64_t *value);
        bool parse_float32(string_view_t text, float32_t *value);

        // ---- formatting ---------------------------------------------------------------------------------------------

        // The shortest digits of a positive, finite, nonzero float that read back to it, nearest the exact value, ties
        // to an even last digit (03's rule): value = digits * 10^exponent, `digits` without trailing zeros.
        struct shortest_t
        {
            uint64_t digits;
            int32_t exponent;
        };

        shortest_t shortest(float64_t value);
        shortest_t shortest(float32_t value);

        enum class float_form_t : uint32_t
        {
            shortest = 0, // 03's text form: positional or scientific by the exponent
            fixed,        // `{x:.p}`: `precision` digits after the point
            scientific,   // `{x:e}`, `{x:.pe}`: one digit, the point, then the shortest digits or `precision` of them
        };

        struct float_format_t
        {
            float_form_t form;
            uint32_t precision; // for `fixed`, and for `scientific` when `has_precision`
            bool has_precision;
            uint32_t width; // at least this many characters
            bool zero_pad;  // pad with zeros after the sign rather than with spaces before it; infinities and NaN pad with spaces
        };

        struct integer_format_t
        {
            uint32_t base; // 0 or 10, 16 (lower case), or 2
            uint32_t width;
            bool zero_pad;
        };

        // A format specifier, the text after an interpolation's `:` (10 "Format specifiers"):
        // `[0][width][.precision][x|b|e]`, each part optional, so an empty one asks for nothing. The checker reads it
        // once to fix its meaning and the IR's builder reads it again from the same text, so nothing reads one at run
        // time (005/05 R7). Each part's place is kept for E1003, which names the part that does not suit the value:
        // the `0` and the width run from 0 to `padding_end`, the `.precision` to `precision_end`, the letter to the
        // end.
        // A width or a precision is at most FORMAT_FIELD_MAXIMUM (E9921, AQ139); one past it is read as one more, for
        // the checker to report, so a piece an interpolation writes is never longer than that and its natural form.
        enum class specifier_letter_t : uint32_t
        {
            none = 0,
            hexadecimal, // `x`
            binary,      // `b`
            scientific,  // `e`
        };

        struct format_specifier_t
        {
            bool zero_pad;
            bool has_width;
            bool has_precision;
            specifier_letter_t letter;
            uint32_t width;
            uint32_t precision;
            uint32_t padding_end;
            uint32_t precision_end;
        };

        constexpr uint32_t FORMAT_FIELD_MAXIMUM = 65535;

        enum class specifier_error_t : uint32_t
        {
            none = 0,
            unknown,     // not of the form (E1002)
            python_form, // of the form but for a last `f` or `d`, Python's spelling (`.2f`): E1002, its fix the rest
        };

        specifier_error_t parse_format_specifier(string_view_t text, format_specifier_t *specifier);

        // What a specifier asks of a value it suits, the checker having held it to the value's type (E1003): an
        // integer's base, width and padding; a float's form, precision, width and padding. The one reading the three
        // writers of the text form share (005/05 R25).
        integer_format_t integer_format(const format_specifier_t &specifier);
        float_format_t float_format(const format_specifier_t &specifier);

        [[nodiscard]] bool append_float(string_builder_t *builder, float64_t value, const float_format_t &format = {});
        [[nodiscard]] bool append_float(string_builder_t *builder, float32_t value, const float_format_t &format = {});
        [[nodiscard]] bool append_integer(string_builder_t *builder, int64_t value, const integer_format_t &format = {});
        [[nodiscard]] bool append_unsigned(string_builder_t *builder, uint64_t value, const integer_format_t &format = {});
    } // namespace core
} // namespace pyco_script
