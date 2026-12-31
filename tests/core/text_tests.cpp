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
        const char *spelled; // each byte that is no part of valid UTF-8 as `\xFF` (AQ696)
    };
    const row_t rows[] = {
        {"abc", 3, 3, "abc"},
        {"a\xC3\xA9z", 4, 4, "a\xC3\xA9z"},                      // é
        {"ab\xC0\xAF", 4, 2, "ab\\xC0\\xAF"},                    // overlong '/'
        {"ab\xE0\x80\xAF", 5, 2, "ab\\xE0\\x80\\xAF"},          // overlong, 3 bytes
        {"a\xED\xA0\x80", 4, 1, "a\\xED\\xA0\\x80"},            // a surrogate, U+D800
        {"a\xF4\x90\x80\x80", 5, 1, "a\\xF4\\x90\\x80\\x80"}, // above U+10FFFF
        {"ab\xE2\x82", 4, 2, "ab\\xE2\\x82"},                    // cut short
        {"ab\x80", 3, 2, "ab\\x80"},                              // a stray continuation byte
        {"\xF0\x9F\x98\x80!", 5, 5, "\xF0\x9F\x98\x80!"},      // an emoji, 4 bytes
        {"x\xFF", 2, 1, "x\\xFF"},                                // never in UTF-8
        {"\xFF\xC3\xA9\x09z", 5, 0, "\\xFF\xC3\xA9\x09z"},     // one before what is valid
        {"", 0, 0, ""},
    };
    bool all = true;
    for (const row_t &row : rows)
    {
        all = all && core::valid_utf8_length(row.bytes, row.length) == row.valid;
        // The bytes it says it takes are the bytes it writes, and no more.
        char out[32] = {};
        uint64_t length = core::spell_utf8({.data = row.bytes, .length = row.length}, nullptr);
        all = all && length + 1 < sizeof(out) && core::spell_utf8({.data = row.bytes, .length = row.length}, out) == length && out[length] == 0 && strcmp(out, row.spelled) == 0;
    }
    PYCO_SCRIPT_CHECK(context, all);
    PYCO_SCRIPT_CHECK(context, core::count_code_points(core::text("aé€😀")) == 4);
}

// How many of the bytes are whole code points from the start on, by the test's own decoder.
static uint32_t _reference_valid_length(const uint8_t *bytes, uint32_t length)
{
    uint32_t at = 0;
    while (at < length)
    {
        uint32_t size = 1;
        uint32_t code_point = 0;
        while (size <= 4 && size <= length - at && !_reference_valid(bytes + at, size, &code_point))
        {
            size++;
        }
        if (size > 4 || size > length - at)
        {
            return at;
        }
        at += size;
    }
    return at;
}

void utf8_matches_the_reference_for_every_two_bytes_and_two_edges(test::context_t *context)
{
    // plans/008-speed 06 V8: a code point's size is told by masks over its four bytes. The first two are every pair,
    // the other two a byte to either side of a continuation byte's ends; alone, where the text's last bytes are read,
    // and before eight more.
    static const uint8_t EDGES[] = {0x7F, 0x80, 0xBF, 0xC0};
    uint32_t apart = 0;
    uint8_t bytes[12] = {};
    memset(bytes, 'a', sizeof(bytes));
    for (uint32_t pattern = 0; pattern < 256 * 256 * 16; pattern++)
    {
        bytes[0] = static_cast<uint8_t>(pattern >> 12);
        bytes[1] = static_cast<uint8_t>(pattern >> 4);
        bytes[2] = EDGES[pattern >> 2 & 3];
        bytes[3] = EDGES[pattern & 3];
        uint32_t expected = 0;
        uint32_t size = 1;
        while (size <= 4 && !_reference_valid(bytes, size, &expected))
        {
            size++;
        }
        size = size <= 4 ? size : 0;
        uint32_t decoded = 0;
        const char *text = reinterpret_cast<const char *>(bytes);
        const bool same = core::decode_utf8(text, 4, &decoded) == size && (size == 0 || decoded == expected);
        const uint32_t valid = _reference_valid_length(bytes, 4);
        const uint32_t before_more = valid == 4 ? 12 : valid;
        apart += same && core::valid_utf8_length(text, 4) == valid && core::valid_utf8_length(text, 12) == before_more ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK(context, apart == 0);
}

void utf8_validation_matches_the_reference_over_drawn_texts(test::context_t *context)
{
    // The texts are of runs, each of one kind and up to 200 code points long, since ASCII is read by words, and end
    // where their array does. Half of them have a byte changed or are cut inside a code point.
    test::random_t random = {test::seed(context)};
    uint32_t apart = 0;
    uint32_t whole = 0;
    uint32_t broken = 0;
    const uint32_t texts = test::iterations(context, 20000);
    for (uint32_t text = 0; text < texts; text++)
    {
        uint8_t bytes[600] = {};
        uint32_t made = 0;
        while (made + 4 <= sizeof(bytes) && (made == 0 || test::below(&random, 4) != 0))
        {
            static const uint32_t SMALLEST[] = {0x20, 0x20, 0xA0, 0x800, 0x10000};
            static const uint32_t KINDS[] = {0x60, 0x60, 0x700, 0xD000, 0x100000};
            const uint32_t kind = test::below(&random, 5);
            const uint32_t run = 1 + test::below(&random, test::below(&random, 2) != 0 ? 200 : 20);
            for (uint32_t point = 0; point < run && made + 4 <= sizeof(bytes); point++)
            {
                made += core::encode_utf8(SMALLEST[kind] + test::below(&random, KINDS[kind]), reinterpret_cast<char *>(bytes + made));
            }
        }
        const uint32_t change = test::below(&random, 4);
        if (change == 0)
        {
            bytes[test::below(&random, made)] = static_cast<uint8_t>(test::next(&random));
        }
        made -= change == 1 ? test::below(&random, made < 4 ? made : 4) : 0;
        uint8_t *at = bytes + (sizeof(bytes) - made);
        memmove(at, bytes, made);
        const uint32_t expected = _reference_valid_length(at, made);
        apart += core::valid_utf8_length(reinterpret_cast<const char *>(at), made) == expected ? 0 : 1;
        whole += expected == made ? 1 : 0;
        broken += expected == made ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK(context, apart == 0);
    PYCO_SCRIPT_CHECK(context, whole > texts / 4 && broken > texts / 20);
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

// ---- cases: 22's `strings` module (plans/005-data 10 R4) ------------------------------------------------------------

static core::string_view_t _listed_part(const void *holder, uint32_t index)
{
    return static_cast<const core::string_view_t *>(holder)[index];
}

// Each routine's result for a text, as 22's table and R4 give it, into a buffer of the planned size.
static bool _cased(const char *text, bool upper, const char *wanted)
{
    char out[64] = {};
    core::string_view_t view = core::text(text);
    core::change_case(view, upper, out);
    return core::equal({.data = out, .length = view.length}, core::text(wanted)) && core::changes_case(view, upper) == !core::equal(view, core::text(wanted));
}

static bool _repeated(const char *text, int64_t count, const char *wanted)
{
    char out[64] = {};
    uint64_t size = 0;
    core::string_view_t view = core::text(text);
    if (core::plan_repeat(view.length, count, sizeof(out), &size) != core::text_trap_t::none)
    {
        return false;
    }
    core::write_repeat(view, static_cast<uint64_t>(count), out);
    return core::equal({.data = out, .length = static_cast<uint32_t>(size)}, core::text(wanted));
}

static bool _joined(const core::string_view_t *parts, uint32_t count, const char *separator, const char *wanted)
{
    char out[64] = {};
    uint64_t size = 0;
    core::text_parts_t listed = {.holder = parts, .part = _listed_part, .count = count};
    if (core::plan_join(listed, core::text(separator), sizeof(out), &size) != core::text_trap_t::none)
    {
        return false;
    }
    core::write_join(listed, core::text(separator), out);
    return core::equal({.data = out, .length = static_cast<uint32_t>(size)}, core::text(wanted));
}

static bool _padded(const char *text, int64_t width, int64_t fill, bool left, const char *wanted)
{
    char out[64] = {};
    uint64_t size = 0;
    core::text_pad_t pad = {};
    core::string_view_t view = core::text(text);
    if (core::plan_pad(view, width, fill, sizeof(out), &pad, &size) != core::text_trap_t::none)
    {
        return false;
    }
    core::write_pad(view, pad, left, out);
    return core::equal({.data = out, .length = static_cast<uint32_t>(size)}, core::text(wanted)) && (pad.copies == 0) == core::equal(view, core::text(wanted));
}

void strings_module_routines_give_22s_results(test::context_t *context)
{
    // Case: every byte but ASCII's letters as it is, `@ [ ` { ` and each byte of a multi-byte character among them.
    PYCO_SCRIPT_CHECK(context, _cased("h\xC3\xA9llo, Pyco", true, "H\xC3\xA9LLO, PYCO"));
    PYCO_SCRIPT_CHECK(context, _cased("\xC3\x80" "B", false, "\xC3\x80" "b"));
    PYCO_SCRIPT_CHECK(context, _cased("@[`{az", true, "@[`{AZ"));
    PYCO_SCRIPT_CHECK(context, _cased("@[`{AZ", false, "@[`{az"));
    PYCO_SCRIPT_CHECK(context, _cased("7 \xE2\x82\xAC", true, "7 \xE2\x82\xAC")); // nothing to change: `same`
    PYCO_SCRIPT_CHECK(context, _cased("", false, ""));
    bool every = true;
    for (uint32_t byte = 0; byte < 256; byte++)
    {
        char in = static_cast<char>(byte);
        char upper = 0;
        char lower = 0;
        core::change_case({.data = &in, .length = 1}, true, &upper);
        core::change_case({.data = &in, .length = 1}, false, &lower);
        every = every && upper == ((byte >= 'a' && byte <= 'z') ? static_cast<char>(byte - 32) : in) && lower == ((byte >= 'A' && byte <= 'Z') ? static_cast<char>(byte + 32) : in);
    }
    PYCO_SCRIPT_CHECK(context, every);
    // Repeating: 0 and 1, the empty text with a large count, and a negative count trapping before its size.
    PYCO_SCRIPT_CHECK(context, _repeated("ab", 3, "ababab") && _repeated("ab", 1, "ab") && _repeated("ab", 0, "") && _repeated("", INT64_MAX, ""));
    uint64_t size = 7;
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(1u << 30, -1, UINT32_MAX, &size) == core::text_trap_t::negative_count && size == 7);
    // Joining: none, one, empty parts, an empty separator, a part that is the separator.
    const core::string_view_t letters[] = {core::text("a"), core::text("b"), core::text("c")};
    const core::string_view_t empties[] = {core::text(""), core::text("")};
    const core::string_view_t commas[] = {core::text(","), core::text("x")};
    PYCO_SCRIPT_CHECK(context, _joined(letters, 3, ", ", "a, b, c") && _joined(letters, 0, ", ", "") && _joined(letters, 1, ", ", "a"));
    PYCO_SCRIPT_CHECK(context, _joined(empties, 2, ",", ",") && _joined(letters, 3, "", "abc") && _joined(commas, 2, ",", ",,x"));
    // Padding by code points: under, at and over the count, a multi-byte fill, combining marks counted, a negative
    // width the text itself.
    PYCO_SCRIPT_CHECK(context, _padded("7", 3, '0', true, "007") && _padded("n\xC3\xA9", 4, '.', false, "n\xC3\xA9..") && _padded("ab", 2, '-', true, "ab"));
    PYCO_SCRIPT_CHECK(context, _padded("ab", 1, '-', false, "ab") && _padded("ab", -5, '-', true, "ab") && _padded("x", 3, 0x20AC, true, "\xE2\x82\xAC\xE2\x82\xAC" "x"));
    PYCO_SCRIPT_CHECK(context, _padded("e\xCC\x81", 3, '*', false, "e\xCC\x81*")); // `e` and a combining acute: two code points
    // A fill that is no scalar value traps whether or not padding is needed (R4): a surrogate, past U+10FFFF, negative.
    const int64_t refused[] = {0xD800, 0xDFFF, 0x110000, -1, INT64_MIN, INT64_MAX};
    bool all = true;
    for (int64_t fill : refused)
    {
        core::text_pad_t pad = {};
        all = all && core::plan_pad(core::text("long enough"), 0, fill, UINT32_MAX, &pad, &size) == core::text_trap_t::conversion_out_of_range &&
              core::plan_pad(core::text("x"), 5, fill, UINT32_MAX, &pad, &size) == core::text_trap_t::conversion_out_of_range;
    }
    PYCO_SCRIPT_CHECK(context, all);
    core::text_pad_t nul = {}; // NUL is a scalar value
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text(""), 2, 0, UINT32_MAX, &nul, &size) == core::text_trap_t::none && size == 2 && nul.fill_bytes == 1 && nul.fill[0] == 0);
}

void strings_module_sizes_never_wrap(test::context_t *context)
{
    // Every size formed in 64 bits, by division where a product could wrap, and refused past the bound before a
    // byte is written (R4): a string's bound, 2^31 - 1.
    const uint64_t bound = (1ull << 31) - 1;
    uint64_t size = 0;
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(1u << 30, int64_t{1} << 40, bound, &size) == core::text_trap_t::out_of_memory);
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(3, INT64_MAX, bound, &size) == core::text_trap_t::out_of_memory);
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(1, static_cast<int64_t>(bound), bound, &size) == core::text_trap_t::none && size == bound);
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(1, static_cast<int64_t>(bound) + 1, bound, &size) == core::text_trap_t::out_of_memory);
    PYCO_SCRIPT_CHECK(context, core::plan_repeat(2, static_cast<int64_t>(bound / 2), bound, &size) == core::text_trap_t::none && size == bound - 1);
    core::text_pad_t pad = {};
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), INT64_MAX, 0x10FFFF, bound, &pad, &size) == core::text_trap_t::out_of_memory);
    // 2^62 + 1 copies of a four-byte fill: their product's 2^64 + 4 bytes would wrap to 4.
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), (int64_t{1} << 62) + 2, 0x10000, bound, &pad, &size) == core::text_trap_t::out_of_memory);
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), static_cast<int64_t>(bound), 'a', bound, &pad, &size) == core::text_trap_t::none && size == bound);
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), static_cast<int64_t>(bound) + 1, 'a', bound, &pad, &size) == core::text_trap_t::out_of_memory);
    // A four-byte fill: 2^29 - 1 copies and the text's byte are 2^31 - 3 bytes; one copy more is past the bound.
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), static_cast<int64_t>(bound / 4) + 1, 0x10000, bound, &pad, &size) == core::text_trap_t::none && size == bound - 2);
    PYCO_SCRIPT_CHECK(context, core::plan_pad(core::text("x"), static_cast<int64_t>(bound / 4) + 2, 0x10000, bound, &pad, &size) == core::text_trap_t::out_of_memory);
    // Joining: the parts' and the separators' bytes summed, each part counted once, through the bound.
    const core::string_view_t parts[] = {core::text("abc"), core::text("de")};
    core::text_parts_t listed = {.holder = parts, .part = _listed_part, .count = 2};
    PYCO_SCRIPT_CHECK(context, core::plan_join(listed, core::text("--"), 7, &size) == core::text_trap_t::none && size == 7);
    PYCO_SCRIPT_CHECK(context, core::plan_join(listed, core::text("--"), 6, &size) == core::text_trap_t::out_of_memory);
}
