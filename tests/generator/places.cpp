// generator/places.cpp - the places family's functions, from places.inc's rows (plans/006-abstraction 05).

#include "generator/places.h"

#include <string.h>

namespace pyco_script
{
    namespace generator
    {
        // What a place is, and what a use needs one to be: a value no variable holds, a variable or a part of one, and
        // one a use may write. Each is also what the one before it is. And what a `?.` step gives, a value whose type
        // is an optional's, which goes on from the place it is read at (006/05, AQ626).
        enum class _holds_t : uint32_t
        {
            made = 0,
            kept,
            writable,
            stepped,
        };

        // The types the uses are of.
        enum class _type_t : uint32_t
        {
#define PYCO_SCRIPT_HELD(name, type, declarations, first, second) name,
#include "places.inc"
#undef PYCO_SCRIPT_HELD
        };

        struct _held_t
        {
            const char *type;
            const char *declarations;
            const char *first;
            const char *second;
        };

        struct _place_row_t
        {
            const char *name;
            _holds_t holds;
            const char *other; // `$O`
            const char *text;
        };

        struct _use_row_t
        {
            _type_t type;
            use_t kind;
            _holds_t needs;
            const char *declarations;
            const char *lines;
            const char *gives;
            const char *leaves;
        };

        static const _held_t _HELD[] = {
#define PYCO_SCRIPT_HELD(name, type, declarations, first, second) {type, declarations, first, second},
#include "places.inc"
#undef PYCO_SCRIPT_HELD
        };

        static const _place_row_t _PLACES[] = {
#define PYCO_SCRIPT_PLACE(name, holds, other, text) {#name, _holds_t::holds, other, text},
#include "places.inc"
#undef PYCO_SCRIPT_PLACE
        };

        static const _use_row_t _USES[] = {
#define PYCO_SCRIPT_USE(type, kind, needs, declarations, lines, gives, leaves) {_type_t::type, use_t::kind, _holds_t::needs, declarations, lines, gives, leaves},
#include "places.inc"
#undef PYCO_SCRIPT_USE
        };

        static const char *const _USE_NAMES[] = {
#define PYCO_SCRIPT_USE_KIND(name) #name,
#include "places.inc"
#undef PYCO_SCRIPT_USE_KIND
        };

        static const char *const _STEP_NAMES[] = {"array", "map", "optional", "fixed", "distinct", "struct", "enum", "holder"};
        static_assert(PYCO_SCRIPT_COUNT_OF(_STEP_NAMES) == CYCLE_STEP_COUNT, "a name for each step");

        core::string_view_t place_name(uint32_t place)
        {
            return core::text(_PLACES[place].name);
        }

        core::string_view_t use_name(uint32_t use)
        {
            return core::text(_USE_NAMES[use]);
        }

        core::string_view_t cycle_step_name(uint32_t step)
        {
            return core::text(_STEP_NAMES[step]);
        }

        uint32_t use_rows()
        {
            return PYCO_SCRIPT_COUNT_OF(_USES);
        }

        use_t use_of(uint32_t row)
        {
            return _USES[row].kind;
        }

        bool use_fits(uint32_t row, uint32_t place)
        {
            const _use_row_t &use = _USES[row];
            bool optional = _HELD[static_cast<uint32_t>(use.type)].type[0] == '?';
            return _PLACES[place].holds == _holds_t::stepped ? use.needs == _holds_t::made && optional : use.needs <= _PLACES[place].holds;
        }

        bool pair_exists(uint32_t place, uint32_t use)
        {
            bool exists = false;
            for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(_USES) && !exists; row++)
            {
                exists = _USES[row].kind == static_cast<use_t>(use) && use_fits(row, place);
            }
            return exists;
        }

        // One function being written: its rows, what `@` stands for, and the makers its text named, which are declared
        // after it.
        struct _written_t
        {
            core::string_builder_t *out;
            uint32_t number;
            const _held_t *held;
            const _use_row_t *use;
            const _place_row_t *row; // the place's
            core::string_view_t place;
            bool touched;
            bool first;
            bool second;
            bool some;
            bool kept;
        };

        static void _put(_written_t *written, core::string_view_t text)
        {
            written->kept = written->kept && core::append(written->out, text);
        }

        static void _put_name(_written_t *written, const char *prefix, const char *after)
        {
            _put(written, core::text(prefix));
            written->kept = written->kept && core::append_unsigned(written->out, written->number);
            _put(written, core::text(after));
        }

        static bool _begins(core::string_view_t text, uint32_t at, const char *mark)
        {
            size_t length = strlen(mark);
            return text.length - at >= length && memcmp(text.data + at, mark, length) == 0;
        }

        // `text` with its marks replaced (places.inc's head), into the function's.
        static void _expand(_written_t *written, core::string_view_t text)
        {
            uint32_t indent = 0; // the spaces its line began with
            for (uint32_t at = 0; at < text.length && written->kept;)
            {
                if (text.data[at] == '@')
                {
                    core::string_view_t place = written->place;
                    _expand(written, place);
                    at++;
                }
                else if (_begins(text, at, "$U("))
                {
                    // The use's lines, for the place between the parentheses, which end the line.
                    uint32_t end = at;
                    while (text.data[end] != '\n')
                    {
                        end++;
                    }
                    written->place = {.data = text.data + at + 3, .length = end - 1 - (at + 3)};
                    for (const char *line = written->use->lines; line != nullptr;)
                    {
                        const char *next = strchr(line, '\n');
                        _expand(written, {.data = line, .length = next != nullptr ? static_cast<uint32_t>(next - line) : static_cast<uint32_t>(strlen(line))});
                        for (uint32_t space = 0; next != nullptr && space < indent + 1; space++)
                        {
                            _put(written, core::text(space == 0 ? "\n" : " "));
                        }
                        line = next != nullptr ? next + 1 : nullptr;
                    }
                    at = end;
                }
                else if (_begins(text, at, "$some("))
                {
                    written->some = true;
                    _put_name(written, "u_", "_some(");
                    at += 6;
                }
                else if (_begins(text, at, "$touch("))
                {
                    written->touched = true;
                    _put_name(written, "u_", "_touch(&mutable ");
                    at += 7;
                }
                else if (_begins(text, at, "$a("))
                {
                    written->first = true;
                    _put_name(written, "u_", "_a(");
                    at += 3;
                }
                else if (text.data[at] == '$')
                {
                    PYCO_SCRIPT_ASSERT(at + 1 < text.length, "a mark's letter");
                    switch (text.data[at + 1])
                    {
                    case 'n':
                        _put_name(written, "u_", "");
                        break;
                    case 'N':
                        _put_name(written, "U_", "");
                        break;
                    case 'T':
                        _expand(written, core::text(written->held->type));
                        break;
                    case 'A':
                        _expand(written, core::text("$a(s)"));
                        break;
                    case 'B':
                        written->second = true;
                        _put_name(written, "u_", "_b()");
                        break;
                    case 'O':
                        _expand(written, core::text(written->row->other));
                        break;
                    case 'W':
                        _put(written, core::text("("));
                        _expand(written, core::text(written->use->gives));
                        _put(written, core::text(")"));
                        break;
                    case 'Z':
                    {
                        const char *leaves = written->use->leaves;
                        bool sum = leaves[0] == 's' && leaves[1] == ' ';
                        _put(written, core::text(sum ? "(" : ""));
                        _expand(written, core::text(leaves[0] == 0 ? "$A" : leaves));
                        _put(written, core::text(sum ? ")" : ""));
                        break;
                    }
                    default:
                        PYCO_SCRIPT_ASSERT(false, "a mark places.inc's head gives");
                        break;
                    }
                    at += 2;
                }
                else
                {
                    uint32_t end = at + 1;
                    while (end < text.length && text.data[end] != '$' && text.data[end] != '@' && text.data[end - 1] != '\n')
                    {
                        end++;
                    }
                    core::string_view_t plain = {.data = text.data + at, .length = end - at};
                    _put(written, plain);
                    if (at == 0 || text.data[at - 1] == '\n')
                    {
                        indent = 0;
                        while (indent < plain.length && plain.data[indent] == ' ')
                        {
                            indent++;
                        }
                    }
                    at = end;
                }
            }
        }

        bool write_pair(core::string_builder_t *out, uint32_t number, uint32_t place, uint32_t row)
        {
            PYCO_SCRIPT_ASSERT(use_fits(row, place), "a pair of a place and a use of it");
            const _use_row_t *use = &_USES[row];
            const _held_t *held = &_HELD[static_cast<uint32_t>(use->type)];
            _written_t written = {.out = out, .number = number, .held = held, .use = use, .row = &_PLACES[place], .place = {}, .touched = false, .first = false, .second = false, .some = false, .kept = true};
            _expand(&written, core::text(held->declarations));
            _expand(&written, core::text(use->declarations));
            _expand(&written, core::text(_PLACES[place].text));
            _put(&written, core::text("\n"));
            if (written.touched)
            {
                _expand(&written, core::text("$n_touch :: function(&mutable v int) int {\n    v += 0\n    return 0\n}\n\n"));
            }
            if (written.first)
            {
                _expand(&written, core::text("$n_a :: function(s int) $T {\n    return "));
                _expand(&written, core::text(held->first));
                _put(&written, core::text("\n}\n\n"));
            }
            if (written.second)
            {
                _expand(&written, core::text("$n_b :: function() $T {\n    return "));
                _expand(&written, core::text(held->second));
                _put(&written, core::text("\n}\n\n"));
            }
            if (written.some)
            {
                PYCO_SCRIPT_ASSERT(held->type[0] == '?', "a value of an optional type alone made by `$some`");
                _expand(&written, core::text("$n_some :: function(value "));
                _expand(&written, core::text(held->type + 1));
                _expand(&written, core::text(") $T {\n    return value\n}\n\n"));
            }
            return written.kept;
        }

        cycle_step_t written_step(const cycle_t &cycle)
        {
            return cycle.at < cycle.count ? cycle.steps[cycle.at] : cycle_step_t::holder;
        }

        bool is_cycle(const cycle_t &cycle)
        {
            bool container = false;
            bool twice = false;
            for (uint32_t step = 0; step < cycle.count; step++)
            {
                container = container || cycle.steps[step] == cycle_step_t::array || cycle.steps[step] == cycle_step_t::map;
                twice = twice || (step > 0 && cycle.steps[step] == cycle_step_t::optional && cycle.steps[step - 1] == cycle_step_t::optional);
            }
            return cycle.count > 0 && cycle.at <= cycle.count && container && !twice;
        }

        // The type at `step` of a cycle, past the last its holder.
        static void _put_step_type(_written_t *written, const cycle_t &cycle, uint32_t step)
        {
            static const char *const OPENS[] = {"[]", "[string: ", "?", "[1]"};
            if (step == cycle.count)
            {
                _put_name(written, "u_", "_slot");
                return;
            }
            cycle_step_t kind = cycle.steps[step];
            if (kind >= cycle_step_t::distinct)
            {
                _put_name(written, "u_", "_t");
                written->kept = written->kept && core::append_unsigned(written->out, step);
                return;
            }
            _put(written, core::text(OPENS[static_cast<uint32_t>(kind)]));
            _put_step_type(written, cycle, step + 1);
            _put(written, core::text(kind == cycle_step_t::map ? "]" : ""));
        }

        // One value of the walk from the type written, down two holders to an empty container or `none`: the type's
        // step and the holders still to come.
        struct _node_t
        {
            uint32_t step;
            uint32_t deep;
        };

        constexpr uint32_t _CYCLE_DEPTH = 2;
        constexpr uint32_t _NODES_MOST = (_CYCLE_DEPTH + 1) * (CYCLE_STEPS_MOST + 1);

        // Whether a value ends the walk, holding nothing.
        static bool _ends(const cycle_t &cycle, const _node_t &node)
        {
            cycle_step_t kind = node.step < cycle.count ? cycle.steps[node.step] : cycle_step_t::holder;
            return node.deep == 0 && (kind == cycle_step_t::array || kind == cycle_step_t::map || kind == cycle_step_t::optional);
        }

        // What stands before the value a node holds, or after it, as the source writes it and as the text form does. In
        // a string literal, `quoted`, its braces are doubled and its quotes escaped.
        static void _put_side(_written_t *written, const cycle_t &cycle, const _node_t &node, bool before, bool quoted)
        {
            const char *open = quoted ? "{{" : "{";
            const char *close = quoted ? "}}" : "}";
            cycle_step_t kind = node.step < cycle.count ? cycle.steps[node.step] : cycle_step_t::holder;
            bool ends = _ends(cycle, node);
            if (ends && kind == cycle_step_t::optional)
            {
                _put(written, core::text(before ? "none" : ""));
                return;
            }
            if (ends)
            {
                if (before)
                {
                    _put_step_type(written, cycle, node.step);
                    _put(written, core::text(open));
                }
                _put(written, core::text(before ? "" : close));
                return;
            }
            switch (kind)
            {
            case cycle_step_t::array:
            case cycle_step_t::fixed:
                _put(written, core::text(before ? "[" : "]"));
                break;
            case cycle_step_t::map:
                _put(written, core::text(!before ? "]" : quoted ? "[\\\"a\\\": " : "[\"a\": "));
                break;
            case cycle_step_t::distinct:
            case cycle_step_t::structure:
            case cycle_step_t::enumeration:
                if (before)
                {
                    _put_step_type(written, cycle, node.step);
                    _put(written, core::text(kind == cycle_step_t::distinct ? "(" : kind == cycle_step_t::enumeration ? ".one(" : " "));
                    _put(written, core::text(kind == cycle_step_t::structure ? open : ""));
                    _put(written, core::text(kind == cycle_step_t::structure ? " .held = " : ""));
                }
                else
                {
                    _put(written, core::text(kind == cycle_step_t::structure ? " " : ")"));
                    _put(written, core::text(kind == cycle_step_t::structure ? close : ""));
                }
                break;
            case cycle_step_t::holder:
                if (before)
                {
                    _put_name(written, "u_", cycle.enumeration ? "_slot.node(" : "_slot ");
                    _put(written, core::text(cycle.enumeration ? "" : open));
                    _put(written, core::text(cycle.enumeration ? "" : " .value = "));
                    written->kept = written->kept && core::append_unsigned(written->out, node.deep);
                    _put(written, core::text(cycle.enumeration ? ", " : ", .next = "));
                }
                else
                {
                    _put(written, core::text(cycle.enumeration ? ")" : " "));
                    _put(written, core::text(cycle.enumeration ? "" : close));
                }
                break;
            case cycle_step_t::optional:
            case cycle_step_t::count:
                break; // an optional's value is written as itself
            }
        }

        bool write_cycle(core::string_builder_t *out, uint32_t number, const cycle_t &cycle)
        {
            PYCO_SCRIPT_ASSERT(is_cycle(cycle), "a type that holds itself");
            _written_t written = {.out = out, .number = number, .held = nullptr, .use = nullptr, .row = nullptr, .place = {}, .touched = false, .first = false, .second = false, .some = false, .kept = true};
            for (uint32_t step = 0; step < cycle.count; step++)
            {
                cycle_step_t kind = cycle.steps[step];
                if (kind < cycle_step_t::distinct)
                {
                    continue;
                }
                _put_step_type(&written, cycle, step);
                _put(&written, core::text(kind == cycle_step_t::distinct ? " :: distinct " : kind == cycle_step_t::structure ? " :: struct { held " : " :: enum { one(held "));
                _put_step_type(&written, cycle, step + 1);
                _put(&written, core::text(kind == cycle_step_t::distinct ? "\n\n" : kind == cycle_step_t::structure ? " }\n\n" : ") }\n\n"));
            }
            _put_name(&written, "u_", cycle.enumeration ? "_slot :: enum { node(value int, next " : "_slot :: struct { value int, next ");
            _put_step_type(&written, cycle, 0);
            _put(&written, core::text(cycle.enumeration ? ") }\n\n" : " }\n\n"));
            // The walk: each value made by a function of its own, which says its type.
            _node_t nodes[_NODES_MOST] = {{.step = cycle.at, .deep = _CYCLE_DEPTH}};
            uint32_t count = 1;
            while (!_ends(cycle, nodes[count - 1]))
            {
                const _node_t &node = nodes[count - 1];
                PYCO_SCRIPT_ASSERT(count < _NODES_MOST && (node.step < cycle.count || node.deep > 0), "a walk that ends at the last holder's container");
                nodes[count] = node.step < cycle.count ? _node_t{.step = node.step + 1, .deep = node.deep} : _node_t{.step = 0, .deep = node.deep - 1};
                count++;
            }
            for (uint32_t at = 0; at < count; at++)
            {
                _put_name(&written, "u_", "_v");
                written.kept = written.kept && core::append_unsigned(out, at);
                _put(&written, core::text(" :: function() "));
                _put_step_type(&written, cycle, nodes[at].step);
                _put(&written, core::text(" {\n    return "));
                _put_side(&written, cycle, nodes[at], true, false);
                if (at + 1 < count)
                {
                    _put_name(&written, "u_", "_v");
                    written.kept = written.kept && core::append_unsigned(out, at + 1);
                    _put(&written, core::text("()"));
                }
                _put_side(&written, cycle, nodes[at], false, false);
                _put(&written, core::text("\n}\n\n"));
            }
            if (cycle.constant)
            {
                _put_name(&written, "U_", "_ROOT :: ");
                _put_name(&written, "u_", "_v0()\n\n");
                _put_name(&written, "U_", "_SAID :: \"{U_");
                _put_name(&written, "", "_ROOT}\"\n\n");
            }
            _put_name(&written, "u_", " :: function(seed int) int {\n    said := ");
            _put_name(&written, cycle.constant ? "U_" : "\"{u_", cycle.constant ? "_SAID\n" : "_v0()}\"\n");
            _put(&written, core::text("    return if said == \""));
            for (uint32_t at = 0; at < count; at++)
            {
                _put_side(&written, cycle, nodes[at], true, true);
            }
            for (uint32_t at = count; at > 0; at--)
            {
                _put_side(&written, cycle, nodes[at - 1], false, true);
            }
            _put(&written, core::text("\" then seed & 0 else 1\n}\n\n"));
            return written.kept;
        }
    } // namespace generator
} // namespace pyco_script
