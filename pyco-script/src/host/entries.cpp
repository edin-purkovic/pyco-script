// host/entries.cpp - the functions of a program a host finds (host.h, plans/007-boundary 03-2): by a name and a
// signature, a text as a script writes it or a function's rows, held to the program's own by what each type is made of;
// and the types of the values the two hand each other, known by their names. A search allocates nothing and writes
// nothing but the reason, in its caller's memory: a program is shared by threads, and any of them may ask at any time.

#include "host.h"

#include <string.h>

namespace pyco_script
{
    namespace host
    {
        // ---- the program's own, as a script writes it ---------------------------------------------------------------

        static core::string_view_t _name_of(const bytecode::program_t *program, const bytecode::text_form_t &form)
        {
            return bytecode::text_name(program, form.name_first, form.name_length);
        }

        // Whether a form's name is a type's own, which a type of the root module is given with no path before it.
        static bool _is_defined(bytecode::text_kind_t kind)
        {
            return kind == bytecode::text_kind_t::structure || kind == bytecode::text_kind_t::enumeration || kind == bytecode::text_kind_t::cases || kind == bytecode::text_kind_t::distinct || kind == bytecode::text_kind_t::interface;
        }

        // A type by its form, as a script of the root module's writes it; or whole, `[]main.mover`, with `root`, that
        // module's path, before each type of its own. An `operand` stands beside `?`, `[]`, `[N]` or `or`, where a
        // result is in parentheses: `[](int or fault)` is another type than `[]int or fault`.
        static void _say_form(core::clipped_t *why, const bytecode::program_t *program, uint32_t index, core::string_view_t root = {}, bool operand = false)
        {
            const bytecode::text_form_t &form = bytecode::text_form(program, index);
            uint32_t parts[2] = {};
            for (uint32_t part = 0; part < 2 && part < form.child_count; part++)
            {
                parts[part] = bytecode::text_child(program, form.first_child + part).form;
            }
            switch (form.kind)
            {
            case bytecode::text_kind_t::scalar:
            {
                bytecode::type_t type = static_cast<bytecode::type_t>(form.operand);
                core::append(why, type == bytecode::type_t::int32 ? core::text("int") : type == bytecode::type_t::float32 ? core::text("float") : bytecode::type_name(type));
                break;
            }
            case bytecode::text_kind_t::string:
                core::append(why, "string");
                break;
            case bytecode::text_kind_t::structure:
            case bytecode::text_kind_t::enumeration:
            case bytecode::text_kind_t::cases:
            case bytecode::text_kind_t::distinct:
            case bytecode::text_kind_t::interface:
            {
                // An instance's name has its arguments' in it, `stack[scene.node]`, whose dots are theirs.
                core::string_view_t name = _name_of(program, form);
                bool own = true;
                for (uint32_t at = 0; at < name.length && name.data[at] != '[' && own; at++)
                {
                    own = name.data[at] != '.';
                }
                if (own && root.length > 0)
                {
                    core::append(why, root);
                    core::append(why, ".");
                }
                core::append(why, name);
                break;
            }
            case bytecode::text_kind_t::vector:
            case bytecode::text_kind_t::handle:
                core::append(why, _name_of(program, form));
                break;
            case bytecode::text_kind_t::payload:
                core::append(why, form.child_count == 1 ? "" : "(");
                for (uint32_t value = 0; value < form.child_count; value++)
                {
                    core::append(why, value == 0 ? "" : ", ");
                    _say_form(why, program, bytecode::text_child(program, form.first_child + value).form, root, form.child_count == 1);
                }
                core::append(why, form.child_count == 1 ? "" : ")");
                break;
            case bytecode::text_kind_t::optional:
                core::append(why, "?");
                _say_form(why, program, parts[0], root, true);
                break;
            case bytecode::text_kind_t::result:
                core::append(why, operand ? "(" : "");
                _say_form(why, program, parts[0], root);
                core::append(why, " or ");
                _say_form(why, program, parts[1], root);
                core::append(why, operand ? ")" : "");
                break;
            case bytecode::text_kind_t::array:
                core::append(why, "[]");
                _say_form(why, program, parts[0], root, true);
                break;
            case bytecode::text_kind_t::fixed:
                core::append(why, "[");
                core::append_unsigned(why, bytecode::record(program, form.operand).length);
                core::append(why, "]");
                _say_form(why, program, parts[0], root, true);
                break;
            case bytecode::text_kind_t::map:
                core::append(why, "[");
                _say_form(why, program, parts[0], root);
                core::append(why, ": ");
                _say_form(why, program, parts[1], root);
                core::append(why, "]");
                break;
            case bytecode::text_kind_t::span:
                core::append(why, "span[");
                _say_form(why, program, parts[0], root);
                core::append(why, "]");
                break;
            case bytecode::text_kind_t::function:
            {
                uint32_t results = 0;
                core::append(why, "function(");
                for (uint32_t at = 0; at < form.child_count; at++)
                {
                    const bytecode::text_child_t &child = bytecode::text_child(program, form.first_child + at);
                    bool result = child.value_low == bytecode::FUNCTION_RESULT;
                    bool several = result && results == 0 && at + 1 < form.child_count;
                    core::append(why, result && results == 0 ? several ? ") (" : ") " : at == 0 ? "" : ", ");
                    core::append(why, child.value_low == static_cast<uint32_t>(bytecode::parameter_mode_t::reference) ? "&" : child.value_low == static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference) ? "&mutable " : "");
                    _say_form(why, program, child.form, root);
                    results += result ? 1 : 0;
                }
                core::append(why, results == 1 ? "" : ")");
                break;
            }
            }
        }

        void append_type(core::clipped_t *out, const bytecode::program_t *program, uint32_t form)
        {
            _say_form(out, program, form);
        }

        // `function(&mutable mover, float) int`, whose parameters' names the program doesn't keep.
        static void _say_signature(core::clipped_t *why, const bytecode::program_t *program, const bytecode::callable_t &entry)
        {
            const bytecode::function_t function = bytecode::function(program, entry.function);
            uint32_t parameters = parameter_count(program, entry);
            uint32_t results = entry.forms.count - parameters;
            core::append(why, "`function(");
            for (uint32_t at = 0; at < entry.forms.count; at++)
            {
                core::append(why, at == parameters ? (results > 1 ? ") (" : ") ") : at == 0 ? "" : ", ");
                bytecode::parameter_mode_t mode = at < parameters ? function.modes.data[at] : bytecode::parameter_mode_t::value;
                core::append(why, mode == bytecode::parameter_mode_t::reference ? "&" : mode == bytecode::parameter_mode_t::mutable_reference ? "&mutable " : "");
                _say_form(why, program, entry.forms.data[at]);
            }
            core::append(why, results == 1 ? "`" : ")`");
        }

        uint32_t parameter_count(const bytecode::program_t *program, const bytecode::callable_t &entry)
        {
            const bytecode::function_t function = bytecode::function(program, entry.function);
            uint32_t records = 0;
            for (uint32_t slot = 0; slot < function.slots.count; slot++)
            {
                records += function.slots.data[slot].kind == bytecode::slot_kind_t::result ? 1 : 0;
            }
            return function.parameters.count - records;
        }

        // ---- a signature's text -------------------------------------------------------------------------------------

        // A text being read, by the grammar `read_signature` has, against a function's types, or none.
        struct _asked_t
        {
            const signed_types_t *types;
            core::string_view_t text;
            uint32_t at;
            bool same; // so far
            core::clipped_t *out = nullptr; // where each type is written as it is read, as the library says it
        };

        static void _writes(_asked_t *asked, core::string_view_t text)
        {
            if (asked->out != nullptr)
            {
                core::append(asked->out, text);
            }
        }

        // No form to hold what is read to: something before it differed already.
        constexpr uint32_t _NONE = UINT32_MAX;

        static char _next(_asked_t *asked)
        {
            while (asked->at < asked->text.length && (asked->text.data[asked->at] == ' ' || asked->text.data[asked->at] == '\t' || asked->text.data[asked->at] == '\n' || asked->text.data[asked->at] == '\r'))
            {
                asked->at++;
            }
            return asked->at < asked->text.length ? asked->text.data[asked->at] : '\0';
        }

        static bool _takes(_asked_t *asked, char wanted)
        {
            bool taken = _next(asked) == wanted;
            asked->at += taken ? 1 : 0;
            return taken;
        }

        static bool _is_digit(char byte)
        {
            return byte >= '0' && byte <= '9';
        }

        static bool _in_name(char byte)
        {
            return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_' || _is_digit(byte);
        }

        // The word that comes next, empty where none does: a keyword, a type's name or a parameter's, its dots with it
        // where `dotted`.
        static core::string_view_t _word(_asked_t *asked, bool dotted)
        {
            char first = _next(asked);
            uint32_t from = asked->at;
            while (_in_name(first) && !_is_digit(first) && asked->at < asked->text.length)
            {
                char byte = asked->text.data[asked->at];
                bool joined = dotted && byte == '.' && asked->at + 1 < asked->text.length && _in_name(asked->text.data[asked->at + 1]) && !_is_digit(asked->text.data[asked->at + 1]);
                if (!_in_name(byte) && !joined)
                {
                    break;
                }
                asked->at++;
            }
            return core::slice(asked->text, from, asked->at);
        }

        static bool _takes_word(_asked_t *asked, const char *wanted)
        {
            uint32_t at = asked->at;
            bool taken = core::equal(_word(asked, false), core::text(wanted));
            asked->at = taken ? asked->at : at;
            return taken;
        }

        // A part of `type`, where it is of `kind`; else nothing to hold what comes next to, and no match.
        static uint32_t _part(_asked_t *asked, uint32_t type, bytecode::text_kind_t kind, uint32_t part)
        {
            if (type == _NONE || asked->types->kind(asked->types->of, type) != kind)
            {
                asked->same = false;
                return _NONE;
            }
            return asked->types->part(asked->types->of, type, part);
        }

        // How many success values a result has, its parts but the last, which is its error; 0 for what is no result.
        static uint32_t _successes(const _asked_t *asked, uint32_t type)
        {
            return type != _NONE && asked->types->kind(asked->types->of, type) == bytecode::text_kind_t::result ? asked->types->part_count(asked->types->of, type) - 1 : 0;
        }

        // Whether what comes next is joined before what holds it ends: by `or`, a result's halves; or with `comma` by
        // one, the values of a list whose parenthesis is behind.
        static bool _joined(const _asked_t *asked, bool comma)
        {
            _asked_t ahead = *asked;
            for (uint32_t open = 0;;)
            {
                char byte = _next(&ahead);
                bool closes = byte == ')' || byte == ']';
                if (byte == '\0' || (open == 0 && (closes || byte == ',' || byte == ':')))
                {
                    return comma && byte == ',';
                }
                core::string_view_t word = _word(&ahead, true);
                if (open == 0 && !comma && core::equal(word, core::text("or")))
                {
                    return true;
                }
                open += byte == '(' || byte == '[' ? 1 : 0;
                open -= closes ? 1 : 0;
                ahead.at += word.length == 0 ? 1 : 0;
            }
        }

        static bool _operand(_asked_t *asked, uint32_t form, uint32_t level, bool operand);

        // A type from the next byte on, held to `form`, a result by its two halves (grammar.md `type`); false for what
        // is none. Written where an `operand` stands, a result is in parentheses, and nothing else is.
        static bool _type(_asked_t *asked, uint32_t form, uint32_t level, bool operand = false)
        {
            if (!_joined(asked, false))
            {
                return _operand(asked, form, level, operand);
            }
            bool result = _successes(asked, form) == 1; // one of several values is a signature's alone
            uint32_t success = result ? asked->types->part(asked->types->of, form, 0) : _NONE;
            uint32_t error = result ? asked->types->part(asked->types->of, form, 1) : _NONE;
            asked->same = asked->same && result;
            _writes(asked, core::text(operand ? "(" : ""));
            bool read = _operand(asked, success, level, true) && _takes_word(asked, "or");
            _writes(asked, core::text(" or "));
            read = read && _operand(asked, error, level, true);
            _writes(asked, core::text(operand ? ")" : ""));
            return read;
        }

        // One that no `or` joins, any in parentheses among them (`type_operand`).
        static bool _operand(_asked_t *asked, uint32_t form, uint32_t level, bool operand)
        {
            if (level > bytecode::RECORD_DEPTH_MAXIMUM)
            {
                return false;
            }
            if (_takes(asked, '('))
            {
                return _type(asked, form, level + 1, operand) && _takes(asked, ')');
            }
            if (_takes(asked, '?'))
            {
                _writes(asked, core::text("?"));
                return _operand(asked, _part(asked, form, bytecode::text_kind_t::optional, 0), level + 1, true);
            }
            if (_takes(asked, '['))
            {
                _writes(asked, core::text("["));
                if (_takes(asked, ']'))
                {
                    _writes(asked, core::text("]"));
                    return _operand(asked, _part(asked, form, bytecode::text_kind_t::array, 0), level + 1, true);
                }
                if (_is_digit(_next(asked)))
                {
                    uint64_t length = 0;
                    while (asked->at < asked->text.length && (_is_digit(asked->text.data[asked->at]) || asked->text.data[asked->at] == '_') && length <= UINT32_MAX)
                    {
                        char digit = asked->text.data[asked->at++];
                        length = digit == '_' ? length : length * 10 + static_cast<uint64_t>(digit - '0');
                    }
                    uint32_t element = _part(asked, form, bytecode::text_kind_t::fixed, 0);
                    asked->same = asked->same && asked->types->length(asked->types->of, form) == length;
                    if (asked->out != nullptr)
                    {
                        core::append_unsigned(asked->out, length);
                    }
                    _writes(asked, core::text("]"));
                    return _takes(asked, ']') && _operand(asked, element, level + 1, true);
                }
                uint32_t key = _part(asked, form, bytecode::text_kind_t::map, 0);
                uint32_t value = _part(asked, form, bytecode::text_kind_t::map, 1);
                bool read = _type(asked, key, level + 1) && _takes(asked, ':');
                _writes(asked, core::text(": "));
                read = read && _type(asked, value, level + 1) && _takes(asked, ']');
                _writes(asked, core::text("]"));
                return read;
            }
            core::string_view_t name = _word(asked, true);
            if (name.length == 0)
            {
                return false;
            }
            if (_next(asked) == '[')
            {
                if (core::equal(name, core::text("span")))
                {
                    asked->at++;
                    _writes(asked, core::text("span["));
                    bool read = _type(asked, _part(asked, form, bytecode::text_kind_t::span, 0), level + 1) && _takes(asked, ']');
                    _writes(asked, core::text("]"));
                    return read;
                }
                // A generic type's instance, `stack[int]`, whose name a form holds whole.
                uint32_t open = 0;
                do
                {
                    char byte = asked->text.data[asked->at++];
                    open += byte == '[' ? 1 : 0;
                    open -= byte == ']' ? 1 : 0;
                } while (open > 0 && asked->at < asked->text.length);
                if (open > 0)
                {
                    return false;
                }
                name.length = static_cast<uint32_t>(asked->text.data + asked->at - name.data);
            }
            _writes(asked, core::equal(name, core::text("int32")) ? core::text("int") : core::equal(name, core::text("float32")) ? core::text("float") : name);
            asked->same = asked->same && form != _NONE && asked->types->is_named(asked->types->of, form, name);
            return true;
        }

        // The parameters and the results of a signature from its first byte on; false for a text that is none.
        static bool _signature(_asked_t *asked, const signed_t &function)
        {
            if (!_takes_word(asked, "function") || !_takes(asked, '('))
            {
                return false;
            }
            uint32_t taken = 0;
            for (; !_takes(asked, ')'); taken++)
            {
                bytecode::parameter_mode_t mode = bytecode::parameter_mode_t::value;
                if (_takes(asked, '&'))
                {
                    mode = _takes_word(asked, "mutable") ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference;
                }
                bool own = taken < function.parameters.count;
                asked->same = asked->same && own && function.modes.data[taken] == mode;
                if (_word(asked, false).length == 0 || !_type(asked, own ? function.parameters.data[taken] : _NONE, 0) || (!_takes(asked, ',') && _next(asked) != ')'))
                {
                    return false;
                }
            }
            asked->same = asked->same && taken == function.parameters.count;
            if (_next(asked) == '\0')
            {
                asked->same = asked->same && function.results.count == 0;
                return asked->at == asked->text.length;
            }
            const uint32_t only = function.results.count == 1 ? function.results.data[0] : _NONE;
            uint32_t from = asked->at;
            if (!_takes(asked, '(') || !_joined(asked, true)) // one, in parentheses of its own or in none
            {
                asked->at = from;
                asked->same = asked->same && only != _NONE;
                return _type(asked, only, 0) && _next(asked) == '\0' && asked->at == asked->text.length;
            }
            // Where a result's success values stand, each a part of it, and any other's its own type.
            uint32_t successes = _successes(asked, only);
            uint32_t values = successes > 0 ? successes : function.results.count;
            uint32_t given = 0;
            do
            {
                uint32_t type = given >= values ? _NONE : successes > 0 ? asked->types->part(asked->types->of, only, given) : function.results.data[given];
                if (!_type(asked, type, 0))
                {
                    return false;
                }
                given++;
            } while (_takes(asked, ',') && _next(asked) != ')');
            if (!_takes(asked, ')'))
            {
                return false;
            }
            bool fails = _takes_word(asked, "or");
            asked->same = asked->same && given == values && fails == (successes > 0);
            if (fails && !_operand(asked, successes > 0 ? asked->types->part(asked->types->of, only, successes) : _NONE, 0, true))
            {
                return false;
            }
            return _next(asked) == '\0' && asked->at == asked->text.length;
        }

        signed_as_t held_to_signature(const signed_t &function, core::string_view_t text, bool any_results)
        {
            _asked_t asked = {.types = &function.types, .text = text, .at = 0, .same = true};
            // With any results the text is read against none, which it then gives none of.
            const signed_t held = {.types = function.types, .parameters = function.parameters, .modes = function.modes, .results = any_results ? core::view_t<const uint32_t>{} : function.results};
            bool read = _signature(&asked, held);
            return !read ? signed_as_t::none : asked.same ? signed_as_t::same : signed_as_t::another;
        }

        bool names_results(core::string_view_t signature)
        {
            _asked_t asked = {.types = nullptr, .text = signature, .at = 0, .same = true};
            PYCO_SCRIPT_UNUSED(_takes_word(&asked, "function"));
            uint32_t open = 0;
            do
            {
                char byte = _next(&asked);
                open += byte == '(' || byte == '[' ? 1 : 0;
                open -= byte == ')' || byte == ']' ? 1 : 0;
                asked.at++;
            } while (open > 0 && asked.at < signature.length);
            return _next(&asked) != '\0';
        }

        // ---- a program's types ----

        // Whether `name` is how a script writes the type of `form`, one with a name: a number's two ways, and a type of
        // the root module's with the module's path before it or none, as the whole names of the others are.
        static bool _is_named(const bytecode::program_t *program, uint32_t form, core::string_view_t name)
        {
            const bytecode::text_form_t &own = bytecode::text_form(program, form);
            if (own.kind == bytecode::text_kind_t::scalar)
            {
                bytecode::type_t type = static_cast<bytecode::type_t>(own.operand);
                return core::equal(name, bytecode::type_name(type)) || (type == bytecode::type_t::int32 && core::equal(name, core::text("int"))) || (type == bytecode::type_t::float32 && core::equal(name, core::text("float")));
            }
            if (own.kind == bytecode::text_kind_t::string)
            {
                return core::equal(name, core::text("string"));
            }
            core::string_view_t written = _name_of(program, own);
            if (core::equal(name, written))
            {
                return _is_defined(own.kind) || own.kind == bytecode::text_kind_t::vector || own.kind == bytecode::text_kind_t::handle;
            }
            return _is_defined(own.kind) && is_type_name(written, bytecode::root_path(program), name);
        }

        bool is_type_name(core::string_view_t own, core::string_view_t root, core::string_view_t name)
        {
            // An instance's arguments, `stack[scene.node]`, may have paths of their own, which say nothing of it.
            bool rooted = true;
            for (uint32_t at = 0; at < own.length && own.data[at] != '[' && rooted; at++)
            {
                rooted = own.data[at] != '.';
            }
            return core::equal(name, own) || (rooted && name.length == root.length + 1 + own.length && core::equal(core::slice(name, 0, root.length), root) && name.data[root.length] == '.' &&
                                              core::equal(core::slice(name, root.length + 1, name.length), own));
        }

        static bytecode::text_kind_t _form_kind(const void *of, uint32_t form)
        {
            return bytecode::text_form(static_cast<const bytecode::program_t *>(of), form).kind;
        }

        static uint32_t _form_part_count(const void *of, uint32_t form)
        {
            const bytecode::program_t *program = static_cast<const bytecode::program_t *>(of);
            const bytecode::text_form_t &own = bytecode::text_form(program, form);
            return own.kind == bytecode::text_kind_t::result ? bytecode::text_form(program, bytecode::text_child(program, own.first_child).form).child_count + 1 : own.child_count;
        }

        // A form's part; a result's its success payload's values, then its error payload's one.
        static uint32_t _form_part(const void *of, uint32_t form, uint32_t part)
        {
            const bytecode::program_t *program = static_cast<const bytecode::program_t *>(of);
            const bytecode::text_form_t &own = bytecode::text_form(program, form);
            if (own.kind != bytecode::text_kind_t::result)
            {
                return bytecode::text_child(program, own.first_child + part).form;
            }
            const bytecode::text_form_t &success = bytecode::text_form(program, bytecode::text_child(program, own.first_child).form);
            const bytecode::text_form_t &error = bytecode::text_form(program, bytecode::text_child(program, own.first_child + 1).form);
            return bytecode::text_child(program, part < success.child_count ? success.first_child + part : error.first_child).form;
        }

        static uint64_t _form_length(const void *of, uint32_t form)
        {
            const bytecode::program_t *program = static_cast<const bytecode::program_t *>(of);
            return bytecode::record(program, bytecode::text_form(program, form).operand).length;
        }

        static bool _is_form_named(const void *of, uint32_t form, core::string_view_t name)
        {
            return _is_named(static_cast<const bytecode::program_t *>(of), form, name);
        }

        // A function of a program's by its forms.
        static signed_t _signed(const bytecode::program_t *program, const bytecode::callable_t &entry)
        {
            uint32_t parameters = parameter_count(program, entry);
            return {.types = {.of = program, .kind = _form_kind, .part_count = _form_part_count, .part = _form_part, .length = _form_length, .is_named = _is_form_named},
                    .parameters = {.data = entry.forms.data, .count = parameters},
                    .modes = bytecode::function(program, entry.function).modes,
                    .results = {.data = entry.forms.data + parameters, .count = entry.forms.count - parameters}};
        }

        // ---- a function by its name ---------------------------------------------------------------------------------

        // Why no function a host can call has this name: what the program has of it, if anything.
        static void _say_unfound(core::clipped_t *why, const bytecode::program_t *program, core::string_view_t name)
        {
            core::append(why, "`");
            core::append_shown(why, name);
            for (uint32_t index = 0; index < bytecode::function_count(program); index++)
            {
                const bytecode::function_t function = bytecode::function(program, index);
                if (core::equal(function.name, name) && !function.no_source)
                {
                    bool takes = false;
                    for (uint32_t slot = 0; slot < function.slots.count; slot++)
                    {
                        const bytecode::slot_t &held = function.slots.data[slot];
                        takes = takes || (held.kind == bytecode::slot_kind_t::parameter && bytecode::record(program, held.record).kind == bytecode::record_kind_t::function);
                    }
                    core::append(why, takes ? "` takes a function value, which no host gives: call one that takes none and passes its own" : "` is not a function of the root module, whose own alone a host calls");
                    return;
                }
                if (function.name.length > name.length && core::equal(core::slice(function.name, 0, name.length), name) && function.name.data[name.length] == '[')
                {
                    core::append(why, "` is generic, and a host calls no instance of one");
                    return;
                }
            }
            core::append(why, "` is no function of the program");
        }

        bool find_entry(const bytecode::program_t *program, core::string_view_t name, core::string_view_t signature, core::string_view_t shown, bool any_results, char *reason, uint32_t *reason_length, uint32_t *index)
        {
            core::clipped_t why = {.bytes = reason, .capacity = reason == nullptr ? 0 : *reason_length, .length = 0, .cut = false};
            bool found = false;
            uint32_t low = 0;
            if (program == nullptr)
            {
                core::append(&why, "there is no program: the compile gave none");
            }
            else if (!bytecode::find_callable(program, name, &low))
            {
                _say_unfound(&why, program, name);
            }
            else
            {
                const bytecode::callable_t entry = bytecode::callable(program, low);
                const signed_as_t held = held_to_signature(_signed(program, entry), signature, any_results);
                bool read = held != signed_as_t::none;
                found = held == signed_as_t::same;
                *index = found ? low : *index;
                if (!found)
                {
                    core::append(&why, "`");
                    core::append(&why, name);
                    core::append(&why, "` is ");
                    _say_signature(&why, program, entry);
                    core::append(&why, read ? ", and was asked for as `" : ", and what it was asked for as is no signature: `");
                    core::append_shown(&why, shown);
                    core::append(&why, read ? "`" : "`. One is written `function(count int, &near scene.node) int`, each parameter's name before its type");
                }
            }
            if (reason_length != nullptr)
            {
                *reason_length = core::finish(&why);
            }
            return found;
        }

        // ---- the types of the values a program and its host hand each other -----------------------------------------

        // The name of `form`, whole or as the root module writes it, its hash in `*hash`; false when `name`'s allocator
        // refuses.
        static bool _hash_form(const bytecode::program_t *program, uint32_t form, core::string_view_t root, core::array_t<char> *name, uint32_t *length, uint64_t *hash)
        {
            core::clipped_t written = {};
            do
            {
                if (!core::reserve(name, name->capacity == 0 ? 256 : written.cut ? 2 * name->capacity : name->capacity))
                {
                    return false;
                }
                written = {.bytes = name->data, .capacity = name->capacity, .length = 0, .cut = false};
                _say_form(&written, program, form, root);
            } while (written.cut);
            *length = written.length;
            *hash = bytecode::name_hash({.data = written.bytes, .length = written.length});
            return true;
        }

        // Whether a declaration of a type, a module's, is of the distinct one it names, and not another name of any:
        // the root's go by their own names, and another module's after its path, `lib.meters`.
        static bool _is_own_name(const bytecode::program_t *block, const bytecode::declaration_t &row, uint32_t module)
        {
            const bytecode::text_form_t &form = bytecode::text_form(block, row.form);
            const core::string_view_t whole = bytecode::text_name(block, form.name_first, form.name_length);
            const core::string_view_t own = bytecode::declared_text(block, row.name);
            const core::string_view_t path = module == 0 ? core::string_view_t{} : bytecode::declared_text(block, bytecode::declared_module(block, module).path);
            const uint32_t before = module == 0 ? 0 : path.length + 1;
            const bool held = whole.length == before + own.length && core::equal(core::slice(whole, before, whole.length), own) && core::equal(core::slice(whole, 0, path.length), path);
            return form.kind == bytecode::text_kind_t::distinct && held;
        }

        bool keep_types(bytecode::verified_program_t *program, const allocator_t *scratch)
        {
            const bytecode::program_t *block = bytecode::program(program);
            const core::string_view_t root = bytecode::root_path(block);
            core::array_t<uint32_t> waiting = {.allocator = scratch};
            core::array_t<bool> met = {.allocator = scratch};
            core::array_t<char> name = {.allocator = scratch};
            bool kept = core::resize(&met, bytecode::text_form_count(block));
            uint32_t functions = bytecode::host_function_count(block);
            const uint32_t called = functions + bytecode::callable_count(block);
            const uint32_t declared = called + bytecode::declaration_count(block); // whose types a host asks for too (05-3)
            for (uint32_t index = 0; index < declared + bytecode::member_count(block) && kept; index++)
            {
                const uint32_t listed = index < called ? 0 : index < declared ? bytecode::declaration(block, index - called).form : bytecode::member(block, index - declared).form;
                const core::view_t<const uint32_t> forms = index < functions ? bytecode::host_function(block, index).forms
                                                           : index < called  ? bytecode::callable(block, index - functions).forms
                                                                             : core::view_t<const uint32_t>{.data = &listed, .count = listed == bytecode::NOT_LISTED ? 0u : 1u};
                for (uint32_t at = 0; at < forms.count && kept; at++)
                {
                    kept = core::push(&waiting, forms.data[at]);
                }
                while (waiting.count > 0 && kept)
                {
                    uint32_t form = waiting.data[--waiting.count];
                    if (met.data[form])
                    {
                        continue;
                    }
                    met.data[form] = true;
                    const bytecode::text_form_t &own = bytecode::text_form(block, form);
                    // A payload is no type a script can name, and a payload-less enum's cases have no forms.
                    uint32_t names = own.kind == bytecode::text_kind_t::payload ? 0 : root.length == 0 ? 1 : 2;
                    for (uint32_t which = 0; which < names && kept; which++)
                    {
                        uint64_t hash = 0;
                        uint32_t length = 0;
                        kept = _hash_form(block, form, which == 0 ? core::string_view_t{} : root, &name, &length, &hash);
                        kept = kept && (which > 0 || bytecode::keep_form_type(program, form, hash, {.data = name.data, .length = length}));
                        // Two of one hash are neither's, whichever a script made up (AQ714).
                        uint32_t known = kept ? bytecode::host_type_form(program, hash) : form;
                        kept = kept && (known == form || bytecode::set_host_type_form(program, hash, known == bytecode::NO_TYPE_FORM ? form : bytecode::TWO_TYPE_FORMS));
                    }
                    for (uint32_t child = 0; child < own.child_count && own.kind != bytecode::text_kind_t::enumeration && kept; child++)
                    {
                        kept = core::push(&waiting, bytecode::text_child(block, own.first_child + child).form);
                    }
                    if (own.kind == bytecode::text_kind_t::distinct && kept)
                    {
                        kept = core::push(&waiting, own.operand);
                    }
                }
            }
            // Each type's own declaration, an alias's no more than the type it names.
            for (uint32_t index = 0, module = 0; index < bytecode::declaration_count(block) && kept; index++)
            {
                while (module + 1 < bytecode::declared_module_count(block) && bytecode::declared_module(block, module + 1).first <= index)
                {
                    module++;
                }
                const bytecode::declaration_t row = bytecode::declaration(block, index);
                const bool made = row.kind == bytecode::declared_kind_t::structure || row.kind == bytecode::declared_kind_t::enumeration || row.kind == bytecode::declared_kind_t::interface ||
                                  (row.kind == bytecode::declared_kind_t::type && _is_own_name(block, row, module));
                if (made && row.form != bytecode::NOT_LISTED)
                {
                    bytecode::set_form_declaration(program, row.form, index);
                }
            }
            core::destroy(&waiting);
            core::destroy(&met);
            core::destroy(&name);
            return kept;
        }

        // A type's text as `keep_types` names it, by the reader of a signature's; false for what is no type.
        static bool _spell_text(core::clipped_t *out, core::string_view_t text, bool operand, core::clipped_t *said)
        {
            _asked_t asked = {.types = nullptr, .text = text, .at = 0, .same = true, .out = out};
            bool read = _type(&asked, _NONE, 0, operand) && _next(&asked) == '\0' && asked.at == text.length;
            if (!read)
            {
                core::append(said, "`");
                core::append_shown(said, text);
                core::append(said, "` is no type");
            }
            return read;
        }

        // A type spelled whole from a host's row; false, and why, for a part of it known by no name.
        static bool _spell(core::clipped_t *out, const declared_types_t &declared, const shared_type_t &type, uint32_t level, bool operand, core::clipped_t *said)
        {
            bool whole = type.form == shared_form_t::written || type.form == shared_form_t::declared;
            bool parted = !whole && type.form != shared_form_t::function;
            bool pair = type.form == shared_form_t::map || type.form == shared_form_t::result;
            if (level > bytecode::RECORD_DEPTH_MAXIMUM || (parted && (type.element == nullptr || (pair && type.value == nullptr))) || (whole && type.text == nullptr))
            {
                core::append(said, "the type given is none");
                return false;
            }
            switch (type.form)
            {
            case shared_form_t::written:
                return _spell_text(out, core::text(type.text), operand, said);
            case shared_form_t::declared:
                return declared.say(declared.of, type, out, said);
            case shared_form_t::optional:
                core::append(out, "?");
                return _spell(out, declared, *type.element, level + 1, true, said);
            case shared_form_t::fixed:
                core::append(out, "[");
                core::append_unsigned(out, type.length);
                core::append(out, "]");
                return _spell(out, declared, *type.element, level + 1, true, said);
            case shared_form_t::array:
                core::append(out, "[]");
                return _spell(out, declared, *type.element, level + 1, true, said);
            case shared_form_t::span:
            {
                core::append(out, "span[");
                bool spelled = _spell(out, declared, *type.element, level + 1, false, said);
                core::append(out, "]");
                return spelled;
            }
            case shared_form_t::map:
            case shared_form_t::result:
            {
                bool map = type.form == shared_form_t::map;
                core::append(out, map ? "[" : operand ? "(" : "");
                bool spelled = _spell(out, declared, *type.element, level + 1, !map, said);
                core::append(out, map ? ": " : " or ");
                spelled = spelled && _spell(out, declared, *type.value, level + 1, !map, said);
                core::append(out, map ? "]" : operand ? ")" : "");
                return spelled;
            }
            case shared_form_t::function:
                core::append(said, "the type given is a function's, and a host gives a script's function none");
                return false;
            }
            core::append(said, "the type given is none"); // a form that is none of them
            return false;
        }

        // A declared type of a row by what its own language calls it, which the program keeps for its host's types.
        static bool _say_kept(const void *of, const shared_type_t &type, core::clipped_t *out, core::clipped_t *said)
        {
            const bytecode::verified_program_t *program = static_cast<const bytecode::verified_program_t *>(of);
            uint64_t called = bytecode::name_hash(core::text(type.text));
            uint32_t form = bytecode::host_type_form(program, called);
            if (form == bytecode::NO_TYPE_FORM || form == bytecode::TWO_TYPE_FORMS)
            {
                uint32_t at = bytecode::asked_type(program, called);
                core::append(said, "`");
                core::append_shown(said, core::text(type.text));
                core::append(said, form == bytecode::NO_TYPE_FORM ? "` names no type of the host's that the program has" : "` names two types of the program's host, `");
                if (form == bytecode::TWO_TYPE_FORMS)
                {
                    core::append(said, bytecode::asked_type_name(program, at));
                    core::append(said, "` and `");
                    core::append(said, bytecode::asked_type_name(program, at + 1));
                    core::append(said, "`");
                }
                return false;
            }
            _say_form(out, bytecode::program(program), form, bytecode::root_path(bytecode::program(program)));
            return true;
        }

        bool spell_type(core::clipped_t *out, const declared_types_t &declared, const shared_type_t &type, bool operand, core::clipped_t *said)
        {
            return _spell(out, declared, type, 0, operand, said);
        }

        bool spell_type(core::clipped_t *out, const bytecode::verified_program_t *program, const shared_type_t &type, core::clipped_t *said)
        {
            return _spell(out, kept_types(program), type, 0, false, said);
        }

        bool write_signature(core::clipped_t *out, const declared_types_t &declared, const entry_row_t &entry, bool shown, core::clipped_t *said)
        {
            core::append(out, "function(");
            for (uint32_t index = 0; index < entry.parameter_count; index++)
            {
                const parameter_row_t &given = entry.parameters[index];
                if (static_cast<uint32_t>(given.mode) >= bytecode::PARAMETER_MODE_COUNT)
                {
                    core::append(said, "the parameter `");
                    core::append_unsigned(said, index);
                    core::append(said, "` is passed in no way a parameter is");
                    return false;
                }
                core::append(out, index == 0 ? "" : ", ");
                core::append(out, given.mode == pyco_script::parameter_mode_t::reference ? "&" : given.mode == pyco_script::parameter_mode_t::mutable_reference ? "&mutable " : "");
                core::append(out, given.name != nullptr ? given.name : shown ? "" : "value");
                core::append(out, given.name != nullptr || !shown ? " " : "");
                if (!spell_type(out, declared, given.type, false, said))
                {
                    return false;
                }
            }
            core::append(out, entry.result_count == 0 ? ")" : entry.result_count == 1 ? ") " : ") (");
            for (uint32_t index = 0; index < entry.result_count; index++)
            {
                core::append(out, index == 0 ? "" : ", ");
                if (!spell_type(out, declared, entry.results[index], false, said))
                {
                    return false;
                }
            }
            core::append(out, entry.result_count > 1 ? ")" : "");
            return true;
        }

        declared_types_t kept_types(const bytecode::verified_program_t *program)
        {
            return {.of = program, .say = _say_kept};
        }

        uint32_t find_form(const bytecode::verified_program_t *program, const core::clipped_t &name, core::clipped_t *said, uint64_t *hash)
        {
            const core::string_view_t text = {.data = name.bytes, .length = name.length};
            *hash = bytecode::name_hash(text);
            uint32_t form = name.cut ? bytecode::NO_TYPE_FORM : bytecode::host_type_form(program, *hash);
            if (form == bytecode::NO_TYPE_FORM || form == bytecode::TWO_TYPE_FORMS)
            {
                core::append(said, name.cut ? "the type's name is longer than the library looks for" : "no function that the program calls, nor one a host can call, takes, gives or holds a `");
                core::append_shown(said, name.cut ? core::string_view_t{} : text);
                core::append(said, name.cut ? "" : "`");
                return bytecode::NO_TYPE_FORM;
            }
            return form;
        }
    } // namespace host
} // namespace pyco_script
