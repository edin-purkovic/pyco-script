#pragma once
// tests/semantic/fixed_matrix.h - 09's forms over a fixed array (005/06-2b-b, after AQ184 to AQ186: a slice, a loop
// over records and an alias each faulted, and no case reached them): each form by its element's kind (a scalar, a
// string, a struct) and by how its type is written (directly, an alias, a distinct type), a program returning an `int`
// whose value is written here by hand from 09, never from a run. The IR suite runs each to its value (ir/), codegen
// each on bytecode alike (codegen/). No program may end faulted, on an assert, or compiled with an erroneous symbol.
//
// Every program has `make`, which builds the base `[3]E` by index and returns it as the type, and `key`, an element's
// `int`: an `int` itself, a string's length, a point's `x`. The elements are those of keys 1, 2 and 3 (`1`, `"a"`,
// `point { .x = 1, .y = 10 }`...), and a store writes the one of key 5. A distinct type keeps none of its base's
// elements (R39): its column holds `==` and `!=`, the text form and each move, read back through the conversion to
// `base :: [3]E`, which it is defined over; its index, slice, loop and `length()` are E0914, E0907 and E0604, the
// semantic suite's (values_without_elements_are_e0914).

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace fixed_matrix
{
    enum class element_t : uint8_t
    {
        scalar,
        string,
        record,
        count,
    };

    enum class written_t : uint8_t
    {
        direct,
        alias,
        distinct,
        count,
    };

    enum class form_t : uint8_t
    {
        index,
        store,
        slice_exclusive, // `..<`, its first bound a run's
        slice_inclusive, // `..=`, constant bounds
        slice_empty,     // R8's empty ones, `[3 ..< 3]` and `[0 ..= -1]`
        loop,
        loop_indexed, // `for i, e in`
        length,
        equality,
        text_form,
        field,
        parameter,
        result,
        element_of_array, // an element of a `[]T`
        element_of_fixed, // an element of a `[2]T`
        count,
    };

    constexpr uint32_t ELEMENT_COUNT = static_cast<uint32_t>(element_t::count);
    constexpr uint32_t WRITTEN_COUNT = static_cast<uint32_t>(written_t::count);
    constexpr uint32_t FORM_COUNT = static_cast<uint32_t>(form_t::count);

    inline const char *element_name(element_t element)
    {
        static const char *const NAMES[] = {"int", "string", "point"};
        return NAMES[static_cast<uint32_t>(element)];
    }

    inline const char *written_name(written_t written)
    {
        static const char *const NAMES[] = {"directly", "by an alias", "by a distinct type"};
        return NAMES[static_cast<uint32_t>(written)];
    }

    inline const char *form_name(form_t form)
    {
        static const char *const NAMES[] = {"index", "store", "slice ..<", "slice ..=", "empty slices", "loop", "loop with its index", "length()", "==", "text form", "a field",
                                            "a parameter", "a result", "an element of []T", "an element of [2]T"};
        return NAMES[static_cast<uint32_t>(form)];
    }

    // The element of key `key` (1 to 9), as the source writes it.
    inline void element_text(element_t element, uint32_t key, char *out, size_t size)
    {
        switch (element)
        {
        case element_t::scalar:
            snprintf(out, size, "%u", key);
            break;
        case element_t::string:
        {
            char letters[16] = {};
            for (uint32_t index = 0; index < key && index < 15; index++)
            {
                letters[index] = static_cast<char>('a' + key - 1);
            }
            snprintf(out, size, "\"%s\"", letters);
            break;
        }
        default:
            snprintf(out, size, "point { .x = %u, .y = %u }", key, key * 10);
            break;
        }
    }

    // The value `main` returns, by 09: a slice holds the elements it keeps, a loop each element once, `==` element by
    // element, a field's, a parameter's, a result's and an element's array its own copy. Null where only the engines'
    // agreement is held (the text form, whose text the spec's own examples hold).
    inline const char *expected(form_t form)
    {
        static const char *const VALUES[] = {"returned 2", "returned 6", "returned 23", "returned 22", "returned 0", "returned 6", "returned 8", "returned 3", "returned 11", nullptr, "returned 3", "returned 6", "returned 3", "returned 5", "returned 2"};
        return VALUES[static_cast<uint32_t>(form)];
    }

    // Whether a cell is a program: a distinct type's only by `==`, its text form and its moves (R39).
    inline bool applies(form_t form, written_t written)
    {
        return written != written_t::distinct || form == form_t::equality || form == form_t::text_form || form == form_t::field || form == form_t::parameter || form == form_t::result ||
               form == form_t::element_of_array || form == form_t::element_of_fixed;
    }

    // The program of one cell into `out`; false when it does not fit.
    inline bool program(form_t form, element_t element, written_t written, char *out, size_t size)
    {
        const char *name = element_name(element);
        char base[32];
        snprintf(base, sizeof(base), "[3]%s", name);
        const char *type = written == written_t::direct ? base : "trio";
        char declarations[256] = {};
        size_t used = 0;
        if (element == element_t::record)
        {
            used += static_cast<size_t>(snprintf(declarations + used, sizeof(declarations) - used, "point :: struct { x int = 0, y int = 0 }\n\n"));
        }
        if (written == written_t::alias)
        {
            used += static_cast<size_t>(snprintf(declarations + used, sizeof(declarations) - used, "trio :: %s\n\n", base));
        }
        else if (written == written_t::distinct)
        {
            used += static_cast<size_t>(snprintf(declarations + used, sizeof(declarations) - used, "base :: %s\n\ntrio :: distinct base\n\n", base));
        }
        // A distinct value's elements are read through the conversion to its base.
        bool distinct = written == written_t::distinct;
        const char *open = distinct ? "base(" : "";
        const char *close = distinct ? ")" : "";
        char values[4][64];
        element_text(element, 1, values[0], sizeof(values[0]));
        element_text(element, 2, values[1], sizeof(values[1]));
        element_text(element, 3, values[2], sizeof(values[2]));
        element_text(element, 5, values[3], sizeof(values[3]));
        const char *key = element == element_t::scalar ? "e" : (element == element_t::string ? "e.length()" : "e.x");
        char made[96];
        snprintf(made, sizeof(made), written == written_t::distinct ? "trio(b)" : "b");
        char helpers[1024];
        int helpers_length = snprintf(helpers, sizeof(helpers),
                                      "make :: function() %s {\n    b := %s{}\n    b[0] = %s\n    b[1] = %s\n    b[2] = %s\n    return %s\n}\n\nkey :: function(e %s) int {\n    return %s\n}\n\n", type, base,
                                      values[0], values[1], values[2], made, name, key);
        if (helpers_length < 0 || static_cast<size_t>(helpers_length) >= sizeof(helpers))
        {
            return false;
        }
        char extra[512] = {};
        char body[1024] = {};
        switch (form)
        {
        case form_t::index:
            snprintf(body, sizeof(body), "    v := make()\n    return key(v[1])\n");
            break;
        case form_t::store:
            snprintf(body, sizeof(body), "    v := make()\n    v[2] = %s\n    return key(v[2]) + key(v[0])\n", values[3]);
            break;
        case form_t::slice_exclusive:
            snprintf(body, sizeof(body), "    v := make()\n    at := 1\n    s := v[at ..< 3]\n    return s.length() * 10 + key(s[1])\n");
            break;
        case form_t::slice_inclusive:
            snprintf(body, sizeof(body), "    v := make()\n    s := v[0 ..= 1]\n    return s.length() * 10 + key(s[1])\n");
            break;
        case form_t::slice_empty:
            snprintf(body, sizeof(body), "    v := make()\n    return v[3 ..< 3].length() + v[0 ..= -1].length()\n");
            break;
        case form_t::loop:
            snprintf(body, sizeof(body), "    v := make()\n    total := 0\n    for e in v {\n        total += key(e)\n    }\n    return total\n");
            break;
        case form_t::loop_indexed:
            snprintf(body, sizeof(body), "    v := make()\n    total := 0\n    for i, e in v {\n        total += i * key(e)\n    }\n    return total\n");
            break;
        case form_t::length:
            snprintf(body, sizeof(body), "    v := make()\n    return v.length()\n");
            break;
        case form_t::equality:
            snprintf(body, sizeof(body),
                     distinct ? "    v := make()\n    w := make()\n    a := 0\n    if v == w {\n        a += 1\n    }\n    changed := base(w)\n    changed[0] = %s\n    w = trio(changed)\n    if v != w {\n        a += 10\n    }\n    return a\n"
                              : "    v := make()\n    w := make()\n    a := 0\n    if v == w {\n        a += 1\n    }\n    w[0] = %s\n    if v != w {\n        a += 10\n    }\n    return a\n",
                     values[3]);
            break;
        case form_t::text_form:
            snprintf(body, sizeof(body), "    v := make()\n    return \"{v}\".length()\n");
            break;
        case form_t::field:
            snprintf(extra, sizeof(extra), "holder :: struct { cells %s, n int = 1 }\n\n", type);
            snprintf(body, sizeof(body), "    h := holder{}\n    h.cells = make()\n    return key(%sh.cells%s[1]) + h.n\n", open, close);
            break;
        case form_t::parameter:
            snprintf(extra, sizeof(extra), "sum :: function(values %s) int {\n    total := 0\n    for e in %svalues%s {\n        total += key(e)\n    }\n    return total\n}\n\n", type, open, close);
            snprintf(body, sizeof(body), "    return sum(make())\n");
            break;
        case form_t::result:
            snprintf(body, sizeof(body), "    return key(%smake()%s[2])\n", open, close);
            break;
        case form_t::element_of_array:
            snprintf(body, sizeof(body), "    list := [make(), make()]\n    return key(%slist[1]%s[2]) + list.length()\n", open, close);
            break;
        default:
            snprintf(body, sizeof(body), "    grid := [2]%s{}\n    grid[1] = make()\n    return key(%sgrid[1]%s[1]) + key(%sgrid[0]%s[1])\n", type, open, close, open, close);
            break;
        }
        int length = snprintf(out, size, "%s%s%smain :: function() int {\n%s}\n", declarations, extra, helpers, body);
        return length >= 0 && static_cast<size_t>(length) < size;
    }
} // namespace fixed_matrix
