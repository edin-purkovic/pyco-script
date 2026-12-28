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

        // A text being read, by the grammar `read_signature` has, against a function's forms.
        struct _asked_t
        {
            const bytecode::program_t *program;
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

        // The form of a part of `form`, where it is of `kind`; else nothing to hold what comes next to, and no match.
        static uint32_t _part(_asked_t *asked, uint32_t form, bytecode::text_kind_t kind, uint32_t part)
        {
            if (form == _NONE || bytecode::text_form(asked->program, form).kind != kind)
            {
                asked->same = false;
                return _NONE;
            }
            return bytecode::text_child(asked->program, bytecode::text_form(asked->program, form).first_child + part).form;
        }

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
            core::string_view_t root = bytecode::root_path(program);
            return _is_defined(own.kind) && name.length == root.length + 1 + written.length && core::equal(core::slice(name, 0, root.length), root) && name.data[root.length] == '.' &&
                   core::equal(core::slice(name, root.length + 1, name.length), written);
        }

        // The form of a result's one success value, or of its error; _NONE for what is no result, or one of several.
        static uint32_t _result_part(const _asked_t *asked, uint32_t form, uint32_t part)
        {
            if (form == _NONE || bytecode::text_form(asked->program, form).kind != bytecode::text_kind_t::result)
            {
                return _NONE;
            }
            const bytecode::text_form_t &payload = bytecode::text_form(asked->program, bytecode::text_child(asked->program, bytecode::text_form(asked->program, form).first_child + part).form);
            return payload.child_count == 1 ? bytecode::text_child(asked->program, payload.first_child).form : _NONE;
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
            uint32_t success = _result_part(asked, form, 0);
            uint32_t error = _result_part(asked, form, 1);
            asked->same = asked->same && success != _NONE;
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
                    asked->same = asked->same && bytecode::record(asked->program, bytecode::text_form(asked->program, form).operand).length == length;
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
            asked->same = asked->same && form != _NONE && _is_named(asked->program, form, name);
            return true;
        }

        // The parameters and the results of a signature from its first byte on; false for a text that is none.
        static bool _signature(_asked_t *asked, const bytecode::callable_t &entry)
        {
            const bytecode::function_t function = bytecode::function(asked->program, entry.function);
            uint32_t parameters = parameter_count(asked->program, entry);
            uint32_t results = entry.forms.count - parameters;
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
                bool own = taken < parameters;
                asked->same = asked->same && own && function.modes.data[taken] == mode;
                if (_word(asked, false).length == 0 || !_type(asked, own ? entry.forms.data[taken] : _NONE, 0) || (!_takes(asked, ',') && _next(asked) != ')'))
                {
                    return false;
                }
            }
            asked->same = asked->same && taken == parameters;
            if (_next(asked) == '\0')
            {
                asked->same = asked->same && results == 0;
                return asked->at == asked->text.length;
            }
            uint32_t from = asked->at;
            if (!_takes(asked, '(') || !_joined(asked, true)) // one, in parentheses of its own or in none
            {
                asked->at = from;
                asked->same = asked->same && results == 1;
                return _type(asked, results == 1 ? entry.forms.data[parameters] : _NONE, 0) && _next(asked) == '\0' && asked->at == asked->text.length;
            }
            bool result = results == 1 && bytecode::text_form(asked->program, entry.forms.data[parameters]).kind == bytecode::text_kind_t::result;
            uint32_t success = result ? bytecode::text_child(asked->program, bytecode::text_form(asked->program, entry.forms.data[parameters]).first_child).form : _NONE;
            // Where a result's success values stand, each a value of its payload, and any other's its own form.
            uint32_t values = result ? bytecode::text_form(asked->program, success).child_count : results;
            uint32_t given = 0;
            do
            {
                uint32_t form = given >= values ? _NONE : result ? bytecode::text_child(asked->program, bytecode::text_form(asked->program, success).first_child + given).form : entry.forms.data[parameters + given];
                if (!_type(asked, form, 0))
                {
                    return false;
                }
                given++;
            } while (_takes(asked, ',') && _next(asked) != ')');
            if (!_takes(asked, ')'))
            {
                return false;
            }
            asked->same = asked->same && given == values;
            bool fails = _takes_word(asked, "or");
            asked->same = asked->same && fails == result;
            if (fails)
            {
                if (!_operand(asked, result ? _result_part(asked, entry.forms.data[parameters], 1) : _NONE, 0, true))
                {
                    return false;
                }
            }
            return _next(asked) == '\0' && asked->at == asked->text.length;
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
                    core::append(why, takes ? "` takes a function value, which no host gives yet" : "` is not a function of the root module, whose own alone a host calls");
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

        bool find_entry(const bytecode::program_t *program, core::string_view_t name, core::string_view_t signature, char *reason, uint32_t *reason_length, uint32_t *index)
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
                _asked_t asked = {.program = program, .text = signature, .at = 0, .same = true};
                bool read = _signature(&asked, entry);
                found = read && asked.same;
                *index = found ? low : *index;
                if (!found)
                {
                    core::append(&why, "`");
                    core::append(&why, name);
                    core::append(&why, "` is ");
                    _say_signature(&why, program, entry);
                    core::append(&why, read ? ", and was asked for as `" : ", and what it was asked for as is no signature: `");
                    core::append_shown(&why, signature);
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
        static bool _hash_form(const bytecode::program_t *program, uint32_t form, core::string_view_t root, core::array_t<char> *name, uint64_t *hash)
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
            *hash = bytecode::name_hash({.data = written.bytes, .length = written.length});
            return true;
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
            for (uint32_t index = 0; index < functions + bytecode::callable_count(block) && kept; index++)
            {
                const core::view_t<const uint32_t> forms = index < functions ? bytecode::host_function(block, index).forms : bytecode::callable(block, index - functions).forms;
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
                        kept = _hash_form(block, form, which == 0 ? core::string_view_t{} : root, &name, &hash);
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
            core::destroy(&waiting);
            core::destroy(&met);
            core::destroy(&name);
            return kept;
        }

        // A type's text as `keep_types` names it, by the reader of a signature's; false for what is no type.
        static bool _spell_text(core::clipped_t *out, core::string_view_t text, bool operand, core::clipped_t *said)
        {
            _asked_t asked = {.program = nullptr, .text = text, .at = 0, .same = true, .out = out};
            bool read = _type(&asked, _NONE, 0, operand) && _next(&asked) == '\0' && asked.at == text.length;
            if (!read)
            {
                core::append(said, "`");
                core::append_shown(said, text);
                core::append(said, "` is no type");
            }
            return read;
        }

        // A type spelled whole from a host's row; false, and why, for a part of it the program knows by no name.
        static bool _spell(core::clipped_t *out, const bytecode::verified_program_t *program, const shared_type_t &type, uint32_t level, bool operand, core::clipped_t *said)
        {
            bool parted = type.form != shared_form_t::written && type.form != shared_form_t::declared;
            bool pair = type.form == shared_form_t::map || type.form == shared_form_t::result;
            if (level > bytecode::RECORD_DEPTH_MAXIMUM || (parted ? type.element == nullptr || (pair && type.value == nullptr) : type.text == nullptr))
            {
                core::append(said, "the type given is none");
                return false;
            }
            switch (type.form)
            {
            case shared_form_t::written:
                return _spell_text(out, core::text(type.text), operand, said);
            case shared_form_t::declared:
            {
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
            case shared_form_t::optional:
                core::append(out, "?");
                return _spell(out, program, *type.element, level + 1, true, said);
            case shared_form_t::fixed:
                core::append(out, "[");
                core::append_unsigned(out, type.length);
                core::append(out, "]");
                return _spell(out, program, *type.element, level + 1, true, said);
            case shared_form_t::array:
                core::append(out, "[]");
                return _spell(out, program, *type.element, level + 1, true, said);
            case shared_form_t::span:
            {
                core::append(out, "span[");
                bool spelled = _spell(out, program, *type.element, level + 1, false, said);
                core::append(out, "]");
                return spelled;
            }
            case shared_form_t::map:
            case shared_form_t::result:
            {
                bool map = type.form == shared_form_t::map;
                core::append(out, map ? "[" : operand ? "(" : "");
                bool spelled = _spell(out, program, *type.element, level + 1, !map, said);
                core::append(out, map ? ": " : " or ");
                spelled = spelled && _spell(out, program, *type.value, level + 1, !map, said);
                core::append(out, map ? "]" : operand ? ")" : "");
                return spelled;
            }
            }
            core::append(said, "the type given is none"); // a form that is none of them
            return false;
        }

        bool spell_type(core::clipped_t *out, const bytecode::verified_program_t *program, const shared_type_t &type, core::clipped_t *said)
        {
            return _spell(out, program, type, 0, false, said);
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
