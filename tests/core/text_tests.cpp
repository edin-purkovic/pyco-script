// core/text_tests.cpp - pyco-script-core-tests' cases for text (pyco-script/src/core/text.h): string views, UTF-8
// against a reference decoder of the test's own, the builder, the interner against a model, and the byte hash's
// statistics.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

// ---- string views ---------------------------------------------------------------------------------------------------

void string_views_compare_and_search(test::context_t *context)
{
    core::string_view_t text = core::text("hello world");
    uint32_t offset = 99;
    PYCO_SCRIPT_CHECK(context, text.length == 11);
    PYCO_SCRIPT_CHECK(context, core::equal(core::slice(text, 6, 11), core::text("world")));
    PYCO_SCRIPT_CHECK(context, core::starts_with(text, core::text("hello")) && !core::starts_with(text, core::text("world")));
    PYCO_SCRIPT_CHECK(context, core::ends_with(text, core::text("world")) && core::ends_with(text, core::text("")));
    PYCO_SCRIPT_CHECK(context, core::find(text, core::text("o"), &offset) && offset == 4);
    PYCO_SCRIPT_CHECK(context, core::find(text, core::text(""), &offset) && offset == 0);
    PYCO_SCRIPT_CHECK(context, !core::find(text, core::text("xyz"), &offset));
    PYCO_SCRIPT_CHECK(context, core::compare(core::text("abc"), core::text("abd")) < 0);
    PYCO_SCRIPT_CHECK(context, core::compare(core::text("ab"), core::text("abc")) < 0);
    PYCO_SCRIPT_CHECK(context, core::compare(core::text("b"), core::text("abc")) > 0);
    PYCO_SCRIPT_CHECK(context, core::compare(core::text("é"), core::text("z")) > 0); // byte order is code-point order
    PYCO_SCRIPT_CHECK(context, core::compare(core::text("same"), core::text("same")) == 0);
    // Views compare by bytes, so a NUL inside is just a byte.
    const char with_nul[] = {'a', '\0', 'b'};
    PYCO_SCRIPT_CHECK(context, !core::equal({.data = with_nul, .length = 3}, core::text("a")));
}

// ---- UTF-8 ----------------------------------------------------------------------------------------------------------

// The test's own decoder: whether these bytes are one valid code point, by the definition written out longhand.
static bool _reference_valid(const uint8_t *bytes, uint32_t length, uint32_t *code_point)
{
    if (length == 1)
    {
        *code_point = bytes[0];
        return bytes[0] < 0x80;
    }
    uint32_t value = 0;
    uint32_t leading_ones = 0;
    for (uint8_t mask = 0x80; bytes[0] & mask; mask >>= 1)
    {
        leading_ones++;
    }
    if (leading_ones != length || length > 4)
    {
        return false;
    }
    value = bytes[0] & (0x7Fu >> length);
    for (uint32_t index = 1; index < length; index++)
    {
        if ((bytes[index] >> 6) != 2)
        {
            return false;
        }
        value = (value << 6) | (bytes[index] & 0x3Fu);
    }
    uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
    *code_point = value;
    return value >= smallest[length] && value <= 0x10FFFF && !(value >= 0xD800 && value <= 0xDFFF);
}

void utf8_matches_the_reference_for_every_short_sequence(test::context_t *context)
{
    // Every 1-, 2- and 3-byte sequence: decoded alike, or refused alike.
    bool same = true;
    uint8_t bytes[4] = {};
    for (uint32_t length = 1; length <= 3 && same; length++)
    {
        uint32_t total = uint32_t{1} << (8 * length);
        for (uint32_t pattern = 0; pattern < total && same; pattern++)
        {
            for (uint32_t index = 0; index < length; index++)
            {
                bytes[index] = static_cast<uint8_t>(pattern >> (8 * (length - 1 - index)));
            }
            uint32_t expected = 0;
            bool valid = _reference_valid(bytes, length, &expected);
            uint32_t decoded = 0;
            uint32_t size = core::decode_utf8(reinterpret_cast<const char *>(bytes), length, &decoded);
            // The library reads the first code point; for these the whole sequence is that code point or invalid.
            bool library_whole = size == length;
            same = valid ? (library_whole && decoded == expected) : !library_whole || core::valid_utf8_length(reinterpret_cast<const char *>(bytes), length) != length;
        }
    }
    PYCO_SCRIPT_CHECK(context, same);
}

void utf8_encodes_every_scalar_value(test::context_t *context)
{
    bool all = true;
    char bytes[4] = {};
    for (uint32_t code_point = 0; code_point <= 0x10FFFF + 16 && all; code_point++)
    {
        uint32_t size = core::encode_utf8(code_point, bytes);
        bool scalar = code_point <= 0x10FFFF && !(code_point >= 0xD800 && code_point <= 0xDFFF);
        if (!scalar)
        {
            all = size == 0;
            continue;
        }
        uint32_t decoded = 0;
        all = size >= 1 && core::decode_utf8(bytes, size, &decoded) == size && decoded == code_point && core::valid_utf8_length(bytes, size) == size;
    }
    PYCO_SCRIPT_CHECK(context, all);
}

void utf8_validation_names_the_first_bad_byte(test::context_t *context)
{
    // Each kind of invalid sequence, at a known offset after valid text.
    struct row_t
    {
        const char *bytes;
        uint32_t length;
        uint32_t valid;
    };
    const row_t rows[] = {
        {"abc", 3, 3},
        {"a\xC3\xA9z", 4, 4},        // é
        {"ab\xC0\xAF", 4, 2},        // overlong '/'
        {"ab\xE0\x80\xAF", 5, 2},    // overlong, 3 bytes
        {"a\xED\xA0\x80", 4, 1},     // a surrogate, U+D800
        {"a\xF4\x90\x80\x80", 5, 1}, // above U+10FFFF
        {"ab\xE2\x82", 4, 2},        // cut short
        {"ab\x80", 3, 2},            // a stray continuation byte
        {"\xF0\x9F\x98\x80!", 5, 5}, // an emoji, 4 bytes
        {"x\xFF", 2, 1},             // never in UTF-8
    };
    bool all = true;
    for (const row_t &row : rows)
    {
        all = all && core::valid_utf8_length(row.bytes, row.length) == row.valid;
    }
    PYCO_SCRIPT_CHECK(context, all);
    PYCO_SCRIPT_CHECK(context, core::count_code_points(core::text("aé€😀")) == 4);
}

// ---- the builder ----------------------------------------------------------------------------------------------------

void builder_appends_and_ends_with_a_nul(test::context_t *context)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text("value: ")));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, -42));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_code_point(&text, 0x20AC)); // €
    PYCO_SCRIPT_CHECK(context, !core::append_code_point(&text, 0xD800));  // a surrogate is refused
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), core::text("value: -42 €")));
    const char *c_string = core::c_string(&text);
    PYCO_SCRIPT_REQUIRE(context, c_string != nullptr);
    PYCO_SCRIPT_CHECK(context, strcmp(c_string, "value: -42 €") == 0 && core::view(&text).length == 14); // the NUL is not counted
    core::clear(&text);
    PYCO_SCRIPT_CHECK(context, core::view(&text).length == 0);
    core::destroy(&text);
}

void builder_refusal_changes_nothing(test::context_t *context)
{
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 30; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        core::string_builder_t text = {.bytes = {.allocator = core::allocator_of(&tracking)}};
        bool refused = false;
        for (uint32_t step = 0; step < 40; step++)
        {
            core::string_view_t before = core::view(&text);
            uint32_t length = before.length;
            // The padded forms append in pieces (padding, sign, digits, zeros), so a refusal can come after some of
            // them; a long precision's zeros are one of those pieces.
            bool done = false;
            switch (step % 4)
            {
            case 0:
                done = core::append_float(&text, -1.0 / 3.0, {.form = core::float_form_t::fixed, .precision = 20, .width = 40});
                break;
            case 1:
                done = core::append_integer(&text, -12345, {.width = 40, .zero_pad = true});
                break;
            case 2:
                done = core::append_float(&text, -1.0 / 3.0, {.form = core::float_form_t::fixed, .precision = 3000});
                break;
            default:
                done = core::append(&text, core::text("a longer piece of text "));
                break;
            }
            if (!done)
            {
                refused = true;
                clean = clean && core::view(&text).length == length;
            }
        }
        core::destroy(&text);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && fail_at > 3 && fail_at < 30);
}

// ---- the interner ---------------------------------------------------------------------------------------------------

void interner_gives_dense_stable_names(test::context_t *context)
{
    core::interner_t interner = {.allocator = context->allocator};
    core::name_t empty = {._value = 99};
    PYCO_SCRIPT_REQUIRE(context, core::intern(&interner, core::text(""), &empty));
    PYCO_SCRIPT_CHECK(context, empty._value == 0 && core::name_count(&interner) == 0);
    // 10,000 names, interned twice over, against the model: name i is the i-th new text.
    char text[32];
    bool all = true;
    for (uint32_t round = 0; round < 2 && all; round++)
    {
        for (uint32_t index = 0; index < 10000 && all; index++)
        {
            int length = snprintf(text, sizeof(text), "name_%u", index);
            core::name_t name = {};
            all = core::intern(&interner, {.data = text, .length = static_cast<uint32_t>(length)}, &name) && name._value == index + 1;
        }
    }
    PYCO_SCRIPT_CHECK(context, all && core::name_count(&interner) == 10000);
    // The texts stayed where they were through the arena's growth, and carry their NUL.
    bool stable = true;
    for (uint32_t index = 0; index < 10000 && stable; index++)
    {
        int length = snprintf(text, sizeof(text), "name_%u", index);
        core::string_view_t stored = core::text_of(&interner, {._value = index + 1});
        stable = core::equal(stored, {.data = text, .length = static_cast<uint32_t>(length)}) && stored.data[stored.length] == '\0';
    }
    PYCO_SCRIPT_CHECK(context, stable);
    core::destroy(&interner);
}

void interner_refusal_changes_nothing(test::context_t *context)
{
    bool clean = true;
    uint64_t fail_at = 1;
    for (; fail_at < 60; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        core::interner_t interner = {.allocator = core::allocator_of(&tracking)};
        bool refused = false;
        char text[32];
        uint32_t expected = 0;
        for (uint32_t index = 0; index < 300; index++)
        {
            int length = snprintf(text, sizeof(text), "%u-th", index);
            core::name_t name = {};
            size_t arena_before = core::mark(&interner._bytes)._position;
            if (core::intern(&interner, {.data = text, .length = static_cast<uint32_t>(length)}, &name))
            {
                expected++;
                clean = clean && name._value == expected;
            }
            else
            {
                refused = true;
                // Nothing changed: no name, and no bytes kept in the arena for the text that was refused.
                clean = clean && core::name_count(&interner) == expected && core::mark(&interner._bytes)._position == arena_before;
            }
        }
        core::destroy(&interner);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && fail_at > 3 && fail_at < 60);
}

// ---- the byte hash --------------------------------------------------------------------------------------------------

void byte_hash_avalanches(test::context_t *context)
{
    // Flipping any input bit flips each output bit with probability 1/2, within 0.05, over random keys of 1 to 64
    // bytes.
    test::random_t random = {.state = test::seed(context)};
    uint32_t flips[64] = {};
    uint32_t trials = 0;
    uint8_t key[64] = {};
    for (uint32_t sample = 0; sample < 400; sample++)
    {
        uint32_t length = 1 + test::below(&random, 64);
        for (uint32_t index = 0; index < length; index++)
        {
            key[index] = static_cast<uint8_t>(test::next(&random));
        }
        uint64_t seed = test::next(&random);
        uint64_t original = core::hash_bytes(key, length, seed);
        for (uint32_t bit = 0; bit < length * 8; bit++)
        {
            key[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
            uint64_t changed = core::hash_bytes(key, length, seed) ^ original;
            key[bit / 8] ^= static_cast<uint8_t>(1u << (bit % 8));
            for (uint32_t output = 0; output < 64; output++)
            {
                flips[output] += (changed >> output) & 1;
            }
            trials++;
        }
    }
    bool balanced = true;
    for (uint32_t output = 0; output < 64; output++)
    {
        float64_t rate = static_cast<float64_t>(flips[output]) / trials;
        balanced = balanced && rate > 0.45 && rate < 0.55;
    }
    PYCO_SCRIPT_CHECK(context, balanced);
}

// Whether `count` bytes could lie somewhere in valid UTF-8, read generously, so a "no" is sure: up to three
// continuation bytes first, which a character begun before them could own; then valid UTF-8 from a character's start,
// whose last character the bytes' end may cut, as a lead byte and fewer continuation bytes than it needs.
static bool _could_lie_in_utf8(const uint8_t *bytes, uint32_t count)
{
    uint32_t at = 0;
    while (at < count && at < 3 && (bytes[at] & 0xC0) == 0x80)
    {
        at++;
    }
    if (at < count && (bytes[at] & 0xC0) == 0x80)
    {
        return false;
    }
    uint32_t valid = core::valid_utf8_length(reinterpret_cast<const char *>(bytes + at), count - at);
    if (valid == count - at)
    {
        return true;
    }
    uint32_t cut = at + valid;
    uint8_t lead = bytes[cut];
    uint32_t needs = lead >= 0xF0 && lead <= 0xF4 ? 4 : lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xC2 && lead <= 0xDF ? 2 : 0;
    if (needs == 0 || count - cut >= needs)
    {
        return false;
    }
    for (uint32_t index = cut + 1; index < count; index++)
    {
        if ((bytes[index] & 0xC0) != 0x80)
        {
            return false;
        }
    }
    return true;
}

// The key's hash under three seeds, 0, 1 and a random one, alike: a product its seed never reached was 0.
static bool _hashes_alike_under_seeds(const uint8_t *key, uint32_t length, uint64_t seed)
{
    uint64_t first = core::hash_bytes(key, length, 0);
    return core::hash_bytes(key, length, 1) == first && core::hash_bytes(key, length, seed) == first;
}

void byte_hash_secrets_lie_in_no_string(test::context_t *context)
{
    // AQ243: a key holding a secret's bytes where a multiply reads them hashes alike under every seed, so a map's
    // seed rests on no string holding them there. Each secret is put at every place in keys of 1 to 112 bytes, its
    // eight bytes at each offset and its halves at a short key's two ends, the rest random; every key that hashes
    // alike under three seeds holds the secret's bytes where they could lie in no valid UTF-8, and such keys are
    // found (the search sees the multiplies' reads: a new read or a changed secret fails here).
    test::random_t random = {.state = test::seed(context)};
    uint8_t key[112];
    uint32_t found = 0;
    bool held = true;
    for (uint32_t secret = 0; secret < 3; secret++)
    {
        uint8_t bytes[8];
        for (uint32_t index = 0; index < 8; index++)
        {
            bytes[index] = static_cast<uint8_t>(core::HASH_SECRETS[secret] >> (8 * index));
        }
        for (uint32_t length = 1; length <= sizeof(key); length++)
        {
            for (uint32_t offset = 0; offset <= length; offset++)
            {
                for (uint32_t index = 0; index < length; index++)
                {
                    key[index] = static_cast<uint8_t>(test::next(&random));
                }
                bool halves = offset == length;
                if (halves && length >= 4 && length <= 16)
                {
                    // The short form's first word: the secret's high half at the start, its low half at the end.
                    memcpy(key, bytes + 4, 4);
                    memcpy(key + length - 4, bytes, 4);
                }
                else if (!halves && offset + 8 <= length)
                {
                    memcpy(key + offset, bytes, 8);
                }
                else
                {
                    continue;
                }
                if (_hashes_alike_under_seeds(key, length, test::next(&random)))
                {
                    found++;
                    bool lies = halves ? _could_lie_in_utf8(bytes + 4, 4) && _could_lie_in_utf8(bytes, 4) : _could_lie_in_utf8(bytes, 8);
                    if (lies)
                    {
                        printf("secret %u at %u of %u bytes%s: a seed-free key that valid UTF-8 could hold\n", secret, offset, length, halves ? " (halves)" : "");
                        held = false;
                    }
                }
            }
        }
    }
    printf("pyco-script-core-tests: the secrets' seed-free keys: %u found, each where no string's bytes can be\n", found);
    PYCO_SCRIPT_CHECK(context, held && found > 0);
    // The reading is a sure "no": UTF-8 that is valid, cut, or begun before the bytes, could lie there.
    const uint8_t SOME[] = {0x61, 0xC3, 0xA9, 0xE2, 0x82};
    const uint8_t STRAY[] = {0x61, 0x80};
    PYCO_SCRIPT_CHECK(context, _could_lie_in_utf8(SOME, 5) && _could_lie_in_utf8(SOME + 2, 3) && !_could_lie_in_utf8(STRAY, 2));
}

void byte_hash_has_no_collisions_on_dense_keys(test::context_t *context)
{
    // Every 2-byte key, and a million identifier-shaped ones: no two 64-bit hashes alike. Each length from 0 to 64
    // is hashed, and the seed changes the hash.
    core::hash_map_t<uint64_t, uint32_t> seen = {.allocator = context->allocator};
    bool distinct = true;
    for (uint32_t key = 0; key < 65536 && distinct; key++)
    {
        uint8_t bytes[2] = {static_cast<uint8_t>(key), static_cast<uint8_t>(key >> 8)};
        uint64_t hashed = core::hash_bytes(bytes, 2, 0);
        distinct = !core::find(&seen, hashed) && core::insert(&seen, hashed, key);
    }
    PYCO_SCRIPT_CHECK(context, distinct);
    core::clear(&seen);
    char text[32];
    uint32_t count = test::iterations(context, 1000000);
    for (uint32_t index = 0; index < count && distinct; index++)
    {
        int length = snprintf(text, sizeof(text), "name%u", index);
        uint64_t hashed = core::hash_bytes(text, static_cast<size_t>(length), 0);
        distinct = !core::find(&seen, hashed) && core::insert(&seen, hashed, index);
    }
    PYCO_SCRIPT_CHECK(context, distinct);
    core::clear(&seen);
    uint8_t zeros[64] = {};
    for (uint32_t length = 0; length <= 64 && distinct; length++)
    {
        uint64_t hashed = core::hash_bytes(zeros, length, 0);
        distinct = !core::find(&seen, hashed) && core::insert(&seen, hashed, length);
    }
    PYCO_SCRIPT_CHECK(context, distinct);
    PYCO_SCRIPT_CHECK(context, core::hash_bytes("pyco", 4, 1) != core::hash_bytes("pyco", 4, 2));
    PYCO_SCRIPT_CHECK(context, core::hash(core::text("pyco"), 7) == core::hash_bytes("pyco", 4, 7));
    core::destroy(&seen);
}

void string_views_key_a_hash_map(test::context_t *context)
{
    core::hash_map_t<core::string_view_t, uint32_t> counts = {.allocator = context->allocator};
    const char *const words[] = {"ana", "bo", "ana", "cy", "bo", "ana"};
    for (const char *word : words)
    {
        uint32_t *count = core::find(&counts, core::text(word));
        if (count)
        {
            (*count)++;
        }
        else
        {
            PYCO_SCRIPT_REQUIRE(context, core::insert(&counts, core::text(word), 1u));
        }
    }
    char copy[] = "ana"; // other bytes, the same text
    PYCO_SCRIPT_CHECK(context, *core::find(&counts, core::string_view_t{.data = copy, .length = 3}) == 3);
    PYCO_SCRIPT_CHECK(context, *core::find(&counts, core::text("bo")) == 2 && counts.count == 3);
    core::destroy(&counts);
}

void string_methods_hold_to_their_definitions(test::context_t *context)
{
    // 10's methods on bytes (005/05-2): `find_bytes` against the first offset a scan finds, over strings of two and of
    // three letters, so periodic needles and near misses are common; `starts_with` and `ends_with` by it; `trim_range`
    // over every mix of blanks; and 10's edges: "" occurs everywhere, at 0.
    test::random_t random = {.state = test::seed(context)};
    static const char LETTERS[] = "abc";
    char text[48] = {};
    char needle[12] = {};
    bool held = true;
    for (uint32_t trial = 0; trial < 20000 && held; trial++)
    {
        uint32_t letters = 2 + test::below(&random, 2);
        uint32_t length = test::below(&random, sizeof(text));
        uint32_t sought = test::below(&random, sizeof(needle));
        for (uint32_t at = 0; at < length; at++)
        {
            text[at] = LETTERS[test::below(&random, letters)];
        }
        for (uint32_t at = 0; at < sought; at++)
        {
            needle[at] = LETTERS[test::below(&random, letters)];
        }
        core::string_view_t haystack = {.data = text, .length = length};
        core::string_view_t looked = {.data = needle, .length = sought};
        uint32_t expected = 0;
        uint32_t found = 0;
        bool scanned = core::find(haystack, looked, &expected);
        bool searched = core::find_bytes(haystack, looked, &found);
        held = scanned == searched && (!scanned || expected == found);
        if (!held)
        {
            printf("find_bytes(\"%.*s\", \"%.*s\"): %s %u, a scan %s %u\n", static_cast<int>(length), text, static_cast<int>(sought), needle, searched ? "found at" : "found nothing", found, scanned ? "found at" : "found nothing", expected);
        }
    }
    PYCO_SCRIPT_CHECK(context, held);
    uint32_t offset = 7;
    PYCO_SCRIPT_CHECK(context, core::find_bytes(core::text(""), core::text(""), &offset) && offset == 0 && core::find_bytes(core::text("abc"), core::text(""), &offset) && offset == 0);
    PYCO_SCRIPT_CHECK(context, !core::find_bytes(core::text(""), core::text("a"), &offset) && !core::find_bytes(core::text("ab"), core::text("abc"), &offset));
    PYCO_SCRIPT_CHECK(context, core::find_bytes(core::text("h\xc3\xa9llo"), core::text("llo"), &offset) && offset == 3);
    // Every string of up to four of " ", "\t", "\n", "\r" and "x", trimmed as a scan from both ends trims it.
    static const char BLANKS[] = " \t\n\rx";
    for (uint32_t code = 0; code < 625; code++)
    {
        char mixed[4] = {};
        uint32_t length = 0;
        for (uint32_t rest = code; length < 4; rest /= 5)
        {
            mixed[length++] = BLANKS[rest % 5];
        }
        uint32_t start = 0;
        while (start < length && mixed[start] != 'x')
        {
            start++;
        }
        uint32_t stop = length;
        while (stop > start && mixed[stop - 1] != 'x')
        {
            stop--;
        }
        uint32_t first = 1;
        uint32_t end = 1;
        core::trim_range({.data = mixed, .length = length}, &first, &end);
        bool trimmed = start == stop ? first == 0 && end == 0 : first == start && end == stop;
        held = held && trimmed;
    }
    PYCO_SCRIPT_CHECK(context, held);
}

// `length` bytes of `pattern` over and over into `out`, the byte at `broken` (none when it is `length` or more) made
// the next of "abc" after it, so the break differs from what the pattern holds there.
static void _repeat_broken(char *out, const char *pattern, uint32_t length, uint32_t broken)
{
    uint32_t period = static_cast<uint32_t>(strlen(pattern));
    for (uint32_t at = 0; at < length; at++)
    {
        out[at] = pattern[at % period];
    }
    if (broken < length)
    {
        out[broken] = out[broken] == 'c' ? 'a' : static_cast<char>(out[broken] + 1);
    }
}

void string_search_holds_on_periodic_needles(test::context_t *context)
{
    // Needles and texts built to defeat a wrong period, factorization or memory (005/05-2d, AQ144): every prefix of
    // a run of `a`, of `(ab)^n`, `(aab)^n`, `(abb)^n` and `(abc)^n` as the needle, whole and with a break at each
    // place (`a^n b`, `b a^n`, `(ab)^n` broken anywhere), in texts of every such pattern up to 39 bytes, whole and
    // broken at each place: `find_bytes` finds what a scan finds, where it finds it.
    static const char *PATTERNS[] = {"a", "ab", "aab", "abb", "abc"};
    const uint32_t pattern_count = sizeof(PATTERNS) / sizeof(PATTERNS[0]);
    char text[40] = {};
    char needle[13] = {};
    bool held = true;
    uint32_t searches = 0;
    for (uint32_t needle_pattern = 0; needle_pattern < pattern_count && held; needle_pattern++)
    {
        for (uint32_t sought = 1; sought <= sizeof(needle) && held; sought++)
        {
            for (uint32_t needle_break = 0; needle_break <= sought && held; needle_break++)
            {
                _repeat_broken(needle, PATTERNS[needle_pattern], sought, needle_break);
                for (uint32_t text_pattern = 0; text_pattern < pattern_count && held; text_pattern++)
                {
                    for (uint32_t length = 0; length <= sizeof(text) && held; length++)
                    {
                        for (uint32_t text_break = 0; text_break <= length && held; text_break++)
                        {
                            _repeat_broken(text, PATTERNS[text_pattern], length, text_break);
                            core::string_view_t haystack = {.data = text, .length = length};
                            core::string_view_t looked = {.data = needle, .length = sought};
                            uint32_t expected = 0;
                            uint32_t found = 0;
                            bool scanned = core::find(haystack, looked, &expected);
                            bool searched = core::find_bytes(haystack, looked, &found);
                            held = scanned == searched && (!scanned || expected == found);
                            searches++;
                            if (!held)
                            {
                                printf("find_bytes(\"%.*s\", \"%.*s\"): %s %u, a scan %s %u\n", static_cast<int>(length), text, static_cast<int>(sought), needle, searched ? "found at" : "found nothing", found, scanned ? "found at" : "found nothing", expected);
                            }
                        }
                    }
                }
            }
        }
    }
    PYCO_SCRIPT_CHECK(context, held);
    PYCO_SCRIPT_CHECK(context, searches > 1000000);
}

// `find_bytes` of a needle of `count` / 2 `a`s and a `b` in `count` `a`s: a scan's worst case, n * m byte comparisons.
static bool _measure_find(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    char *text = static_cast<char *>(core::allocate(context->allocator, count, 1));
    char *needle = static_cast<char *>(core::allocate(context->allocator, count / 2 + 1, 1));
    if (text == nullptr || needle == nullptr)
    {
        core::free(context->allocator, text, count, 1);
        core::free(context->allocator, needle, count / 2 + 1, 1);
        return false;
    }
    memset(text, 'a', count);
    memset(needle, 'a', count / 2);
    needle[count / 2] = 'b';
    clock_t start = clock();
    uint32_t offset = 0;
    bool found = core::find_bytes({.data = text, .length = count}, {.data = needle, .length = count / 2 + 1}, &offset);
    seconds[0] = static_cast<double>(clock() - start) / CLOCKS_PER_SEC;
    core::free(context->allocator, text, count, 1);
    core::free(context->allocator, needle, count / 2 + 1, 1);
    return !found;
}

void string_search_grows_linearly(test::context_t *context)
{
    // The two-way search (005/05-2): linear in the text and the needle whatever their bytes, where a scan would be
    // quadratic, so a script's `find` and `contains` cost what their inputs' sizes do.
    const char *name = "find_bytes of a near-miss needle";
    PYCO_SCRIPT_CHECK(context, test::grows_linearly(context, &name, 1, _measure_find, nullptr, 1u << 24));
}
