#pragma once
// tests/semantic/conversion_matrix.h - every conversion `T(x)` by its target's kind and its operand's (AQ176, after
// AQ163: the same hole found twice by chance), each pair's outcome by the rules of 03 ("Conversions"), 07 (an enum's),
// 08 (nothing wrapped by a call; an optional's value taken out first) and 16 with R22 (a distinct type's), written
// here by hand, never from a run. The semantic suite holds each pair's diagnostics (conversion_tests.cpp), the IR
// suite each compiled pair's run (ir/conversion_tests.cpp). No pair may end faulted, on an assert, or compiled with an
// erroneous symbol.

#include <stdint.h>
#include <stdio.h>

namespace conversion_matrix
{
    // A target's or a typed operand's kind: the five numeric types the rules tell apart (signed and unsigned
    // integers, and the two floats), `bool`, an enum without and with payloads, a struct, `string`, an optional, a
    // result, a dynamic array and a fixed array, `[1]int` (06-2b), so the literal operand `[1]` is of its length.
    enum class kind_t : uint8_t
    {
        int8,
        int32,
        uint64,
        float32,
        float64,
        boolean,
        color,
        shape,
        point,
        string,
        optional,
        result,
        array,
        fixed,
        count,
    };

    constexpr uint32_t KIND_COUNT = static_cast<uint32_t>(kind_t::count);

    // How the target is written: its own name (the kinds that have one), an alias of it, or a distinct type over it.
    enum class form_t : uint8_t
    {
        direct,
        alias,
        distinct,
    };

    // The operands: untyped constants, `none`, an array literal of an untyped constant, a typed value of each kind,
    // and a value of `d_int32`, a distinct type over `int`.
    enum class operand_t : uint8_t
    {
        untyped_integer,
        untyped_float,
        none,
        literal,
        typed, // of `kind`
        distinct_int32,
    };

    struct target_t
    {
        kind_t kind;
        form_t form;
    };

    struct operand_value_t
    {
        operand_t operand;
        kind_t kind; // a typed operand's
    };

    inline const char *type_text(kind_t kind)
    {
        static const char *const TEXTS[KIND_COUNT] = {"int8", "int", "uint64", "float", "float64", "bool", "color", "shape", "point", "string", "?int", "int or problem", "[]int", "[1]int"};
        return TEXTS[static_cast<uint32_t>(kind)];
    }

    inline const char *kind_name(kind_t kind)
    {
        static const char *const NAMES[KIND_COUNT] = {"int8", "int32", "uint64", "float32", "float64", "bool", "color", "shape", "point", "string", "optional", "result", "array", "fixed"};
        return NAMES[static_cast<uint32_t>(kind)];
    }

    // A kind has a name of its own unless it is written with `?`, `or`, `[]` or `[N]`.
    inline bool named(kind_t kind)
    {
        return kind != kind_t::optional && kind != kind_t::result && kind != kind_t::array && kind != kind_t::fixed;
    }

    inline bool is_integer(kind_t kind)
    {
        return kind == kind_t::int8 || kind == kind_t::int32 || kind == kind_t::uint64;
    }

    inline bool is_number(kind_t kind)
    {
        return is_integer(kind) || kind == kind_t::float32 || kind == kind_t::float64;
    }

    // The target as the program writes it: `int8`, `a_optional`, `d_point`.
    inline void target_name(target_t target, char *out, size_t size)
    {
        switch (target.form)
        {
        case form_t::direct:
            snprintf(out, size, "%s", type_text(target.kind));
            break;
        case form_t::alias:
            snprintf(out, size, "a_%s", kind_name(target.kind));
            break;
        case form_t::distinct:
            snprintf(out, size, "d_%s", kind_name(target.kind));
            break;
        }
    }

    // A typed operand's declaration, a value made at run time where it can be: `v := int8(1)`.
    inline const char *typed_value(kind_t kind)
    {
        static const char *const VALUES[KIND_COUNT] = {"int8(1)", "1", "uint64(1)", "float(1.5)", "float64(1.5)", "true", "color.green", "shape.dot", "point { .x = 1 }", "\"s\"", "maybe()", "outcome()", "[1]", "[1]int{}"};
        return VALUES[static_cast<uint32_t>(kind)];
    }

    // The outcome of `T(x)`: nullptr when it compiles, else its one error code.
    inline const char *expected(target_t target, operand_value_t operand)
    {
        kind_t k = target.kind;
        bool typed = operand.operand == operand_t::typed;
        if (target.form == form_t::distinct)
        {
            // 16, R22 and R30: to and from its base alone; an argument with no type of its own takes the base's type,
            // never converted through it: one the base can't hold is 03's error at it, one of a kind the base takes
            // none of E0310. Nothing is wrapped for a typed argument.
            if (typed)
            {
                return operand.kind == k ? nullptr : "E0310";
            }
            switch (operand.operand)
            {
            case operand_t::distinct_int32:
                return k == kind_t::int32 ? nullptr : "E0310"; // the same distinct type, `d_int32`
            case operand_t::untyped_integer:
                // An integer constant is taken by every number, by an optional of `int` (wrapped, 08) and a result of
                // `int`; not by `bool`, an enum (07: converted, never taken), a struct, `string` or an array.
                return is_number(k) || k == kind_t::optional || k == kind_t::result ? nullptr : "E0310";
            case operand_t::untyped_float:
                // R30: the constant takes the base's type, never converted through it: an integer can't hold 2.5
                // (03's E0305 at the constant), nor `?int` or `int or problem` by their `int`.
                if (k == kind_t::float32 || k == kind_t::float64)
                {
                    return nullptr;
                }
                return is_integer(k) || k == kind_t::optional || k == kind_t::result ? "E0305" : "E0310";
            case operand_t::none:
                // `none` is no constant: over an optional it is empty, and over anything else nothing gives it an
                // optional's type (08's E0801).
                return k == kind_t::optional ? nullptr : "E0801";
            case operand_t::literal:
                // `[1]` takes an array's base and a fixed array's of its one element (09, 06-2b).
                return k == kind_t::array || k == kind_t::fixed ? nullptr : "E0310";
            case operand_t::typed:
                break;
            }
            return "E0310";
        }
        // A type of its own, or its alias: the alias is its target (16).
        if (operand.operand == operand_t::none)
        {
            // `none` is an optional's, given its type by where it goes (08): an alias of `?int` gives it, then no
            // conversion covers an optional target; anything else gives it none (E0801).
            return k == kind_t::optional ? "E0310" : "E0801";
        }
        if (k == kind_t::point)
        {
            return "E0607"; // a struct is made by its literal (06): its name called is a type where a value goes
        }
        if (!is_number(k) && k != kind_t::boolean && k != kind_t::color && k != kind_t::shape)
        {
            // 03's conversions are to a scalar type, 07's to and from an enum; a struct, `string`, an optional, a
            // result or an array is no conversion's target, whatever the operand (AQ176).
            return "E0310";
        }
        if (operand.operand == operand_t::distinct_int32)
        {
            return k == kind_t::int32 ? nullptr : "E0310"; // 16: a distinct type converts to its base alone
        }
        if (typed && (operand.kind == kind_t::optional || operand.kind == kind_t::result))
        {
            return "E0802"; // 08: an optional's or a result's value is taken out first
        }
        if (operand.operand == operand_t::literal)
        {
            return "E0310";
        }
        bool number = operand.operand == operand_t::untyped_integer || operand.operand == operand_t::untyped_float || (typed && is_number(operand.kind));
        bool integer = operand.operand == operand_t::untyped_integer || (typed && is_integer(operand.kind));
        if (is_number(k))
        {
            // 03: a number from a number or `bool`; 07: an integer type from a payload-less enum.
            if (number || (typed && operand.kind == kind_t::boolean))
            {
                return nullptr;
            }
            return typed && operand.kind == kind_t::color && is_integer(k) ? nullptr : "E0310";
        }
        if (k == kind_t::boolean)
        {
            return typed && operand.kind == kind_t::boolean ? nullptr : "E0310"; // 03: a number is no truth value
        }
        if (k == kind_t::color)
        {
            // 07: an enum from an integer, the constant 1 being `green`'s value, or from itself.
            return integer || (typed && operand.kind == kind_t::color) ? nullptr : "E0310";
        }
        // An enum with payloads: no integer conversion (07); from itself, the value itself (03's first row).
        return typed && operand.kind == kind_t::shape ? nullptr : "E0310";
    }

    // Every target the matrix writes: each named kind directly, every kind by an alias and by a distinct type.
    inline uint32_t targets(target_t *out)
    {
        uint32_t count = 0;
        for (uint32_t kind = 0; kind < KIND_COUNT; kind++)
        {
            if (named(static_cast<kind_t>(kind)))
            {
                out[count++] = {static_cast<kind_t>(kind), form_t::direct};
            }
            out[count++] = {static_cast<kind_t>(kind), form_t::alias};
            out[count++] = {static_cast<kind_t>(kind), form_t::distinct};
        }
        return count;
    }

    // Every operand the matrix writes.
    inline uint32_t operands(operand_value_t *out)
    {
        uint32_t count = 0;
        out[count++] = {operand_t::untyped_integer, kind_t::int32};
        out[count++] = {operand_t::untyped_float, kind_t::int32};
        out[count++] = {operand_t::none, kind_t::int32};
        out[count++] = {operand_t::literal, kind_t::int32};
        for (uint32_t kind = 0; kind < KIND_COUNT; kind++)
        {
            out[count++] = {operand_t::typed, static_cast<kind_t>(kind)};
        }
        out[count++] = {operand_t::distinct_int32, kind_t::int32};
        return count;
    }

    constexpr uint32_t TARGETS_MOST = 3 * KIND_COUNT;
    constexpr uint32_t OPERANDS_MOST = 5 + KIND_COUNT;

    // The program of one pair: every definition exported, so none is unused (W0203), and `T(x)` returned through `_`.
    // `with_result` returns the conversion itself instead, for the IR suite's run, as `main :: function() T`.
    inline bool program(target_t target, operand_value_t operand, bool with_result, char *out, size_t size)
    {
        char name[64];
        target_name(target, name, sizeof(name));
        int written = snprintf(out, size,
                               "export color :: enum { red, green }\nexport shape :: enum { dot, circle(radius float) }\nexport point :: struct { x int }\nexport problem :: enum { bad }\n"
                               "export a_%s :: %s\nexport d_%s :: distinct %s\n%s"
                               "export maybe :: function() ?int {\n    return 1\n}\n\nexport outcome :: function() int or problem {\n    return 1\n}\n\n",
                               kind_name(target.kind), type_text(target.kind), kind_name(target.kind), type_text(target.kind), target.kind == kind_t::int32 ? "" : "export d_int32 :: distinct int\n");
        if (written < 0 || static_cast<size_t>(written) >= size)
        {
            return false;
        }
        size_t at = static_cast<size_t>(written);
        const char *argument = "v";
        switch (operand.operand)
        {
        case operand_t::untyped_integer:
            argument = "1";
            break;
        case operand_t::untyped_float:
            argument = "2.5";
            break;
        case operand_t::none:
            argument = "none";
            break;
        case operand_t::literal:
            argument = "[1]";
            break;
        case operand_t::typed:
        case operand_t::distinct_int32:
            break;
        }
        const char *declared = operand.operand == operand_t::typed ? typed_value(operand.kind) : operand.operand == operand_t::distinct_int32 ? "d_int32(1)" : nullptr;
        if (with_result)
        {
            written = snprintf(out + at, size - at, "main :: function() %s {\n%s%s%s    return %s(%s)\n}\n", name, declared ? "    v := " : "", declared ? declared : "", declared ? "\n" : "", name, argument);
        }
        else
        {
            written = snprintf(out + at, size - at, "main :: function() int {\n%s%s%s    _ = %s(%s)\n    return 0\n}\n", declared ? "    v := " : "", declared ? declared : "", declared ? "\n" : "", name, argument);
        }
        return written >= 0 && static_cast<size_t>(written) < size - at;
    }
} // namespace conversion_matrix
