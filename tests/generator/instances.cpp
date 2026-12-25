// generator/instances.cpp - programs of generic types that need each other, each beside its twin, the same program with
// every instance written out as a declaration of its own (006, 14: a program with generics ends as its twin does). The
// structs' defaults and lengths, the functions, the constants and the aliases, of instances and of the arrays and maps
// that hold them, name each other's instances, in a drawn order, so an instance is often asked for before what it holds
// is declared.

#include "generator.h"

#include <stdio.h>
#include <string.h>

namespace pyco_script
{
    namespace generator
    {
        namespace
        {
            // A program's text while it is drawn holds marks in the place of what its two forms write apart: `~` and a
            // generic's letter begin an instance, whose argument `;` ends; and in a generic's own declaration `$` is
            // its parameter, `@` its name and `^` a function's parameter list. No program holds one of them otherwise.
            struct _generic_t
            {
                const char *name;
                bool function;
                const char *declaration; // `#` a drawn expression, a number mostly; `%` a fixed array's field, or nothing
                const char *method;      // a method of its, or nullptr
            };

            const _generic_t _GENERICS[] = {
                {"ga", false, "@ :: struct { held $, m int = #% }", "@.many :: function() int {\n    return this.m + #\n}"},
                {"gb", false, "@ :: struct { row []$, m int = #% }", nullptr},
                {"gc", false, "@ :: struct { inner ~a$;, m int = #% }", nullptr},
                {"ea", false, "@ :: enum { none_of, some(held $) }", nullptr},
                {"eb", false, "@ :: enum { some(held $), none_of }", nullptr},
                {"fa", true, "@ :: function^() $ {\n    return ${}\n}", nullptr},
                {"fb", true, "@ :: function^(given $) int {\n    return [given].length() + #\n}", nullptr},
                {"fc", true, "@ :: function^(given []$) int {\n    return given.length() + #\n}", nullptr},
            };
            constexpr uint32_t _GENERIC_COUNT = PYCO_SCRIPT_COUNT_OF(_GENERICS);
            constexpr uint32_t _NO_GENERIC = _GENERIC_COUNT;
            constexpr uint32_t _DEPTH_MOST = 6; // an expression's or an argument's draws nested in each other

            // A declaration, its marks unwritten: `generic` whose own it is, a method's its type's, or _NO_GENERIC.
            struct _block_t
            {
                uint32_t first;
                uint32_t length;
                uint32_t generic;
            };

            struct _instance_t
            {
                uint32_t generic;
                uint32_t first; // its argument, into `arguments`
                uint32_t length;
            };

            struct _drawing_t
            {
                test::random_t *random;
                core::array_t<char> marked; // every block's text
                core::array_t<_block_t> blocks;
                core::array_t<char> arguments;
                core::array_t<_instance_t> instances;
                uint32_t structures;
                uint32_t functions;
                uint32_t constants;
                uint32_t aliases;
                uint32_t containers; // aliases of an array or a map
                uint32_t container;  // the first of them an argument may name: one's own names later ones (E1601)
                uint32_t at; // the struct being drawn, which mostly names later ones, so that most programs have no cycle
                bool refused;
            };
        } // namespace

        static void _put(_drawing_t *drawing, const char *text)
        {
            for (const char *at = text; *at != '\0'; at++)
            {
                drawing->refused = !core::push(&drawing->marked, *at) || drawing->refused;
            }
        }

        // What the text holds from `first` on, `length` bytes, again.
        static void _put_again(_drawing_t *drawing, uint32_t first, uint32_t length)
        {
            for (uint32_t at = first; at < first + length && !drawing->refused; at++)
            {
                char byte = drawing->marked.data[at];
                drawing->refused = !core::push(&drawing->marked, byte);
            }
        }

        static void _put_numbered(_drawing_t *drawing, const char *text, uint32_t number)
        {
            char written[16];
            snprintf(written, sizeof(written), "%u", number);
            _put(drawing, text);
            _put(drawing, written);
        }

        static bool _one_in(_drawing_t *drawing, uint32_t count)
        {
            return test::below(drawing->random, count) == 0;
        }

        static void _put_structure(_drawing_t *drawing)
        {
            bool any = drawing->at + 1 >= drawing->structures || _one_in(drawing, 12);
            uint32_t first = any ? 0 : drawing->at + 1;
            _put_numbered(drawing, "s", first + test::below(drawing->random, drawing->structures - first));
        }

        static void _put_argument(_drawing_t *drawing, uint32_t depth);

        // An instance of a generic from `first` to `first + count - 1`.
        static void _put_instance(_drawing_t *drawing, uint32_t first, uint32_t count, uint32_t depth)
        {
            const char mark[3] = {'~', static_cast<char>('a' + first + test::below(drawing->random, count)), '\0'};
            _put(drawing, mark);
            _put_argument(drawing, depth + 1);
            _put(drawing, ";");
        }

        static void _put_argument(_drawing_t *drawing, uint32_t depth)
        {
            uint32_t drawn = depth < _DEPTH_MOST ? test::below(drawing->random, 8) : 0;
            if (drawn == 7 && drawing->container < drawing->containers)
            {
                _put_numbered(drawing, "w", drawing->container + test::below(drawing->random, drawing->containers - drawing->container));
                return;
            }
            if (drawn == 3)
            {
                _put(drawing, "int");
                return;
            }
            if (drawn == 6)
            {
                _put_instance(drawing, 0, 3, depth);
                return;
            }
            _put(drawing, drawn == 4 ? "[]" : drawn == 5 ? "?" : "");
            _put_structure(drawing);
        }

        // An alias or a struct's instance.
        static void _put_record(_drawing_t *drawing, uint32_t depth)
        {
            if (drawing->aliases > 0 && test::below(drawing->random, 10) < 3)
            {
                _put_numbered(drawing, "r", test::below(drawing->random, drawing->aliases));
                return;
            }
            _put_instance(drawing, 0, 3, depth);
        }

        // An expression of type `int`.
        static void _put_expression(_drawing_t *drawing, uint32_t depth)
        {
            uint32_t drawn = depth < _DEPTH_MOST ? test::below(drawing->random, 21) : 0;
            if (drawn < 5)
            {
                _put_numbered(drawing, "", 1 + test::below(drawing->random, 4));
            }
            else if (drawn < 7)
            {
                _put_structure(drawing);
                _put(drawing, "{}.n");
            }
            else if (drawn < 9)
            {
                _put_record(drawing, depth);
                _put(drawing, "{}.m");
            }
            else if (drawn == 9)
            {
                bool method = _one_in(drawing, 2);
                _put(drawing, "~a");
                _put_structure(drawing);
                _put(drawing, method ? ";{}.many()" : ";{}.held.n");
            }
            else if (drawn == 10)
            {
                // A literal that gives the field: `ga[s1]{ .held = s1{} }.m`, its struct one draw.
                bool any = drawing->at + 1 >= drawing->structures;
                uint32_t first = any ? 0 : drawing->at + 1;
                uint32_t structure = first + test::below(drawing->random, drawing->structures - first);
                bool row = _one_in(drawing, 2);
                _put_numbered(drawing, row ? "~bs" : "~as", structure);
                _put_numbered(drawing, row ? ";{ .row = []s" : ";{ .held = s", structure);
                _put(drawing, "{} }.m");
            }
            else if (drawn < 13)
            {
                _put_numbered(drawing, "c", test::below(drawing->random, drawing->functions));
                _put(drawing, "()");
            }
            else if (drawn == 13 && drawing->constants > 0)
            {
                _put_numbered(drawing, "N", test::below(drawing->random, drawing->constants));
            }
            else if (drawn == 14)
            {
                bool one = _one_in(drawing, 2);
                _put(drawing, one ? "[" : "[]");
                _put_record(drawing, depth);
                _put(drawing, one ? "{}].length()" : "{}.length()");
            }
            else if (drawn == 15)
            {
                _put(drawing, "(if ?");
                _put_record(drawing, depth);
                _put(drawing, "{} == none then 2 else 3)");
            }
            else if (drawn == 16)
            {
                // A case of an enum's instance against that instance's default, both at one argument.
                char letter[3] = {'~', static_cast<char>('d' + test::below(drawing->random, 2)), '\0'};
                _put(drawing, "(if ");
                _put(drawing, letter);
                uint32_t first = drawing->marked.count;
                _put_argument(drawing, depth + 1);
                uint32_t length = drawing->marked.count - first;
                _put(drawing, ";{} == ");
                _put(drawing, letter);
                _put_again(drawing, first, length);
                _put(drawing, ";.none_of then 2 else 3)");
            }
            else if (drawn == 17)
            {
                _put(drawing, "~f");
                _put_structure(drawing);
                _put(drawing, ";().n");
            }
            else if (drawn == 18)
            {
                // A generic function given a value of its own argument's type, which another makes, or an array of it.
                bool row = _one_in(drawing, 2);
                _put(drawing, row ? "~h" : "~g");
                uint32_t first = drawing->marked.count;
                _put_argument(drawing, depth + 1);
                uint32_t length = drawing->marked.count - first;
                _put(drawing, row ? ";([]" : ";(~f");
                _put_again(drawing, first, length);
                _put(drawing, row ? "{})" : ";())");
            }
            else if (drawn == 19 && drawing->containers > 0)
            {
                _put_numbered(drawing, "w", test::below(drawing->random, drawing->containers));
                _put(drawing, "{}.length()");
            }
            else
            {
                _put_expression(drawing, depth + 1);
                _put_numbered(drawing, " + ", 1 + test::below(drawing->random, 3));
            }
        }

        // A field's type, and the default written beside it, or none.
        static void _put_field(_drawing_t *drawing)
        {
            uint32_t first = drawing->marked.count;
            uint32_t drawn = test::below(drawing->random, drawing->containers > 0 ? 7 : 6);
            _put(drawing, drawn == 3 ? "[]" : drawn == 4 ? "?" : "");
            if (drawn == 0)
            {
                _put_structure(drawing);
            }
            else if (drawn == 5)
            {
                _put_instance(drawing, 3, 2, 0);
            }
            else if (drawn == 6)
            {
                _put_numbered(drawing, "w", test::below(drawing->random, drawing->containers));
            }
            else
            {
                _put_record(drawing, 0);
            }
            uint32_t length = drawing->marked.count - first;
            uint32_t given = test::below(drawing->random, 10);
            if (given >= 4 && !(drawn == 3 && given < 7))
            {
                return;
            }
            // `[]T{}`, or an array of one: `[T{}]`.
            uint32_t skipped = given < 4 ? 0 : 2;
            _put(drawing, given < 4 ? " = " : " = [");
            _put_again(drawing, first + skipped, length - skipped);
            _put(drawing, given < 4 ? "{}" : "{}]");
        }

        static void _open_block(_drawing_t *drawing, uint32_t generic)
        {
            drawing->refused = !core::push(&drawing->blocks, _block_t{.first = drawing->marked.count, .length = 0, .generic = generic}) || drawing->refused;
        }

        static void _close_block(_drawing_t *drawing)
        {
            if (!drawing->refused)
            {
                _block_t &block = drawing->blocks.data[drawing->blocks.count - 1];
                block.length = drawing->marked.count - block.first;
            }
        }

        static void _put_generic(_drawing_t *drawing, uint32_t generic, const char *declaration)
        {
            _open_block(drawing, generic);
            drawing->at = test::below(drawing->random, drawing->structures);
            for (const char *at = declaration; *at != '\0'; at++)
            {
                const char one[2] = {*at, '\0'};
                uint32_t drawn = *at == '#' || *at == '%' ? test::below(drawing->random, 20) : 0;
                if (*at == '%' && drawn < 3)
                {
                    // Its length names instances of its own choosing, its own among them, never its parameter (14).
                    _put(drawing, ", cells [");
                    _put_expression(drawing, 0);
                    _put(drawing, "]int");
                }
                else if (*at != '#' && *at != '%')
                {
                    _put(drawing, one);
                }
                else if (*at == '#' && drawn < 13)
                {
                    _put_numbered(drawing, "", 1 + test::below(drawing->random, 5));
                }
                else if (*at == '#' && drawn < 18)
                {
                    _put_numbered(drawing, "c", test::below(drawing->random, drawing->functions));
                    _put(drawing, "()");
                }
                else if (*at == '#')
                {
                    _put_expression(drawing, 0);
                }
            }
            _close_block(drawing);
        }

        // `s<index>`: its `n` with a default, and often a field of another type and a fixed array, in a drawn order.
        static void _put_struct(_drawing_t *drawing, uint32_t index)
        {
            drawing->at = index;
            _open_block(drawing, _NO_GENERIC);
            _put_numbered(drawing, "s", index);
            _put(drawing, " :: struct {");
            const bool written[3] = {true, test::below(drawing->random, 10) < 6, _one_in(drawing, 4)};
            uint32_t turned = test::below(drawing->random, 3);
            bool back = _one_in(drawing, 2);
            const char *between = " ";
            for (uint32_t place = 0; place < 3; place++)
            {
                uint32_t part = (turned + (back ? 3 - place : place)) % 3;
                if (!written[part])
                {
                    continue;
                }
                _put(drawing, between);
                between = ", ";
                _put(drawing, part == 0 ? "n int = " : part == 1 ? "f " : "cells [");
                if (part == 1)
                {
                    _put_field(drawing);
                    continue;
                }
                _put_expression(drawing, 0);
                _put(drawing, part == 2 ? "]int" : "");
            }
            _put(drawing, " }");
            _close_block(drawing);
        }

        static void _put_program(_drawing_t *drawing)
        {
            for (uint32_t generic = 0; generic < _GENERIC_COUNT; generic++)
            {
                _put_generic(drawing, generic, _GENERICS[generic].declaration);
                if (_GENERICS[generic].method != nullptr)
                {
                    _put_generic(drawing, generic, _GENERICS[generic].method);
                }
            }
            for (uint32_t index = 0; index < drawing->structures; index++)
            {
                drawing->at = index;
                _put_struct(drawing, index);
            }
            drawing->at = drawing->structures / 2;
            for (uint32_t index = 0; index < drawing->functions; index++)
            {
                _open_block(drawing, _NO_GENERIC);
                _put_numbered(drawing, "c", index);
                _put(drawing, " :: function() int {\n    return ");
                _put_expression(drawing, 0);
                _put(drawing, "\n}");
                _close_block(drawing);
            }
            for (uint32_t index = 0; index < drawing->constants; index++)
            {
                _open_block(drawing, _NO_GENERIC);
                _put_numbered(drawing, "N", index);
                _put(drawing, " :: ");
                _put_expression(drawing, 0);
                _close_block(drawing);
            }
            for (uint32_t index = 0; index < drawing->aliases; index++)
            {
                _open_block(drawing, _NO_GENERIC);
                _put_numbered(drawing, "r", index);
                _put(drawing, " :: ");
                _put_instance(drawing, 0, 3, 0);
                _close_block(drawing);
            }
            for (uint32_t index = 0; index < drawing->containers; index++)
            {
                // `[K: V]` alone is a map's literal by its form, and a type by what it names (AQ571).
                const char *const forms[] = {"[]", "[string: ", "[int: []", "[string: [int: "};
                const char *const ends[] = {"", "]", "]", "]]"};
                uint32_t form = test::below(drawing->random, PYCO_SCRIPT_COUNT_OF(forms));
                drawing->container = index + 1;
                _open_block(drawing, _NO_GENERIC);
                _put_numbered(drawing, "w", index);
                _put(drawing, " :: ");
                _put(drawing, forms[form]);
                _put_argument(drawing, 0);
                _put(drawing, ends[form]);
                _close_block(drawing);
            }
            drawing->container = 0;
            _open_block(drawing, _NO_GENERIC);
            _put(drawing, "main :: function() int {\n    return ");
            _put_expression(drawing, 0);
            _put(drawing, "\n}");
            _close_block(drawing);
            for (uint32_t left = drawing->blocks.count; left > 1 && !drawing->refused; left--)
            {
                uint32_t other = test::below(drawing->random, left);
                _block_t moved = drawing->blocks.data[left - 1];
                drawing->blocks.data[left - 1] = drawing->blocks.data[other];
                drawing->blocks.data[other] = moved;
            }
        }

        // The number of the instance of `generic` at `argument`, found or made.
        static uint32_t _instance_of(_drawing_t *drawing, uint32_t generic, core::string_view_t argument)
        {
            for (uint32_t index = 0; index < drawing->instances.count; index++)
            {
                const _instance_t &held = drawing->instances.data[index];
                if (held.generic == generic && held.length == argument.length && memcmp(drawing->arguments.data + held.first, argument.data, argument.length) == 0)
                {
                    return index;
                }
            }
            drawing->refused = !core::push(&drawing->instances, _instance_t{.generic = generic, .first = drawing->arguments.count, .length = argument.length}) || drawing->refused;
            for (uint32_t at = 0; at < argument.length; at++)
            {
                drawing->refused = !core::push(&drawing->arguments, argument.data[at]) || drawing->refused;
            }
            return drawing->instances.count - 1;
        }

        static void _append(_drawing_t *drawing, core::array_t<char> *out, const char *text)
        {
            for (const char *at = text; *at != '\0' && out != nullptr; at++)
            {
                drawing->refused = !core::push(out, *at) || drawing->refused;
            }
        }

        // A block as the program with generics holds it.
        static void _write_generic(_drawing_t *drawing, const _block_t &block, core::array_t<char> *out)
        {
            for (uint32_t at = block.first; at < block.first + block.length; at++)
            {
                char mark = drawing->marked.data[at];
                const char one[2] = {mark, '\0'};
                if (mark == '~')
                {
                    at++;
                    _append(drawing, out, _GENERICS[drawing->marked.data[at] - 'a'].name);
                }
                bool function = block.generic != _NO_GENERIC && _GENERICS[block.generic].function;
                _append(drawing, out, mark == '~' ? "[" : mark == ';' ? "]" : mark == '$' ? "T" : mark == '@' ? _GENERICS[block.generic].name : mark == '^' ? "[T: defaulted]" : one);
                _append(drawing, out, mark == '@' && !function ? "[T]" : "");
            }
            _append(drawing, out, "\n\n");
        }

        // A block as the twin holds it: a generic's for its instance `own`, whose number its name carries. Each
        // instance it names is found or made, so a pass over what the program holds with no `out` makes them all.
        static void _write_out(_drawing_t *drawing, const _block_t &block, uint32_t own, core::array_t<char> *out)
        {
            core::array_t<char> text = {.allocator = drawing->marked.allocator};
            for (uint32_t at = block.first; at < block.first + block.length && !drawing->refused; at++)
            {
                char mark = drawing->marked.data[at];
                uint32_t count = mark == '$' ? drawing->instances.data[own].length : 1u;
                for (uint32_t index = 0; index < count && !drawing->refused; index++)
                {
                    drawing->refused = !core::push(&text, static_cast<char>(mark == '$' ? drawing->arguments.data[drawing->instances.data[own].first + index] : mark));
                }
            }
            for (uint32_t at = 0; at < text.count && !drawing->refused; at++)
            {
                char mark = text.data[at];
                const char one[2] = {mark, '\0'};
                uint32_t named = own;
                if (mark == '~')
                {
                    uint32_t generic = static_cast<uint32_t>(text.data[at + 1] - 'a');
                    uint32_t first = at + 2;
                    uint32_t open = 1;
                    for (at = first; at < text.count; at++)
                    {
                        open += text.data[at] == '~' ? 1 : 0;
                        open -= text.data[at] == ';' ? 1 : 0;
                        if (open == 0)
                        {
                            break;
                        }
                    }
                    named = _instance_of(drawing, generic, {.data = text.data + first, .length = at - first});
                }
                if ((mark == '~' || mark == '@') && !drawing->refused)
                {
                    char name[24];
                    snprintf(name, sizeof(name), "%s_%u", _GENERICS[drawing->instances.data[named].generic].name, named);
                    _append(drawing, out, name);
                }
                else if (mark != '^')
                {
                    _append(drawing, out, one);
                }
            }
            _append(drawing, out, "\n\n");
            core::destroy(&text);
        }

        bool write_instances(test::random_t *random, const allocator_t *allocator, core::array_t<char> *generic, core::array_t<char> *written_out)
        {
            _drawing_t drawing = {.random = random, .marked = {.allocator = allocator}, .blocks = {.allocator = allocator}, .arguments = {.allocator = allocator}, .instances = {.allocator = allocator}, .structures = 2 + test::below(random, 4), .functions = 1 + test::below(random, 3), .constants = test::below(random, 3), .aliases = test::below(random, 3), .containers = test::below(random, 3), .container = 0, .at = 0, .refused = false};
            _put_program(&drawing);
            // The instances the program asks for, then those their own declarations do, until none is new.
            for (uint32_t index = 0; index < drawing.blocks.count && !drawing.refused; index++)
            {
                if (drawing.blocks.data[index].generic == _NO_GENERIC)
                {
                    _write_out(&drawing, drawing.blocks.data[index], 0, nullptr);
                }
            }
            bool made[_GENERIC_COUNT] = {};
            for (uint32_t own = 0; own < drawing.instances.count && !drawing.refused; own++)
            {
                made[drawing.instances.data[own].generic] = true;
                for (uint32_t index = 0; index < drawing.blocks.count && !drawing.refused; index++)
                {
                    if (drawing.blocks.data[index].generic == drawing.instances.data[own].generic)
                    {
                        _write_out(&drawing, drawing.blocks.data[index], own, nullptr);
                    }
                }
            }
            for (uint32_t index = 0; index < drawing.blocks.count && !drawing.refused; index++)
            {
                const _block_t block = drawing.blocks.data[index];
                if (block.generic == _NO_GENERIC)
                {
                    _write_generic(&drawing, block, generic);
                    _write_out(&drawing, block, 0, written_out);
                    continue;
                }
                // A generic nothing asks for is judged at its own code (14), and its twin holds nothing of it.
                if (made[block.generic])
                {
                    _write_generic(&drawing, block, generic);
                }
                for (uint32_t own = 0; own < drawing.instances.count && !drawing.refused; own++)
                {
                    if (drawing.instances.data[own].generic == block.generic)
                    {
                        _write_out(&drawing, block, own, written_out);
                    }
                }
            }
            core::destroy(&drawing.marked);
            core::destroy(&drawing.blocks);
            core::destroy(&drawing.arguments);
            core::destroy(&drawing.instances);
            return !drawing.refused;
        }

        bool write_in_order(test::random_t *random, core::string_view_t text, bool reversed, core::array_t<char> *out)
        {
            core::array_t<uint32_t> starts = {.allocator = out->allocator};
            bool kept = text.length == 0 || core::push(&starts, 0u);
            for (uint32_t at = 2; at < text.length && kept; at++)
            {
                kept = text.data[at - 1] != '\n' || text.data[at - 2] != '\n' || core::push(&starts, at);
            }
            uint32_t count = starts.count;
            kept = kept && core::push(&starts, text.length);
            core::array_t<uint32_t> order = {.allocator = out->allocator};
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = core::push(&order, reversed ? count - 1 - index : index);
            }
            for (uint32_t left = count; left > 1 && kept && !reversed; left--)
            {
                uint32_t taken = test::below(random, left);
                uint32_t held = order.data[left - 1];
                order.data[left - 1] = order.data[taken];
                order.data[taken] = held;
            }
            for (uint32_t index = 0; index < count && kept; index++)
            {
                for (uint32_t at = starts.data[order.data[index]]; at < starts.data[order.data[index] + 1] && kept; at++)
                {
                    kept = core::push(out, text.data[at]);
                }
            }
            core::destroy(&starts);
            core::destroy(&order);
            return kept;
        }
    } // namespace generator
} // namespace pyco_script
