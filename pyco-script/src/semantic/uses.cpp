// semantic/uses.cpp - what needs every use, once every body is checked (plans/003 05 R5, R11): E0206's and E0207's
// renames, which edit the declaration and every use; E1706's fix for a second import of a module under a name of its
// own, which writes the first's name at each use; and the warnings, in symbol order (V13). A compilation that ended
// `unsupported` reports no warning (04 R5), and its fixes from uses are manual, since a use may stand unseen inside a
// construct M3 does not check. `finish` drops a module's warnings when it has an error.

#include "checker.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // ---- where a symbol is named --------------------------------------------------------------------------------

        // The token of `node` that writes `name`: a name's own, a selector's after its `.`, a label's before its `:`.
        // False when none does.
        static bool _name_token(const _context_t &context, uint32_t node, core::name_t name, source::range_t *range)
        {
            const syntax::node_t &shown = _node(context, node);
            for (uint32_t token = shown.first_token; token <= shown.last_token; token++)
            {
                const syntax::token_t &written = core::at(&context.tree->tokens.tokens, token);
                if (syntax::kind(written) == syntax::token_kind_t::identifier && written.payload == name._value)
                {
                    *range = syntax::range(written);
                    return true;
                }
            }
            return false;
        }

        static bool _starts_before(const source::range_t &first, const source::range_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // places alone order places
            return first.start._value < second.start._value;
        }

        // A node that names a symbol: one that records it, or one that records a selective import's name of it.
        struct _named_t
        {
            uint32_t file;
            uint32_t node;
        };

        // Every node that names each symbol, found in one pass over every file's recorded nodes and grouped by symbol
        // by counting, as `_reach` groups uses: symbol s's are `start[s]` to `start[s + 1]` of `named`, in file and
        // node order. The renames and E1706's fixes share it, so each costs only its own places (003-05-2's AL2).
        struct _naming_t
        {
            core::array_t<uint32_t> start;
            core::array_t<_named_t> named;
        };

        // The symbol that a selective import's name `at` names besides itself, or 0.
        static symbol_t _also_named(const model_t *model, symbol_t at)
        {
            const symbol_row_t &row = model->symbols.data[at._value];
            return row.kind == symbol_kind_t::imported_name ? row.target : symbol_t{0};
        }

        static void _index_naming(_checker_t *checker, _naming_t *naming)
        {
            const model_t *model = checker->model;
            uint32_t symbols = model->symbols.count;
            core::array_t<uint32_t> cursor = {.allocator = checker->allocator};
            bool kept = core::resize(&naming->start, symbols + 1) && core::resize(&cursor, symbols);
            for (uint32_t file = 0; file < model->files.count && kept; file++)
            {
                const core::array_t<symbol_t> &recorded = core::at(&model->files, file).symbols;
                for (uint32_t node = 1; node < recorded.count; node++)
                {
                    symbol_t at = recorded.data[node];
                    if (at._value != 0)
                    {
                        naming->start.data[at._value + 1]++;
                        symbol_t also = _also_named(model, at);
                        naming->start.data[also._value + 1] += also._value != 0 ? 1 : 0;
                    }
                }
            }
            for (uint32_t symbol = 0; symbol < symbols && kept; symbol++)
            {
                naming->start.data[symbol + 1] += naming->start.data[symbol];
                cursor.data[symbol] = naming->start.data[symbol];
            }
            kept = kept && core::resize(&naming->named, naming->start.data[symbols]);
            for (uint32_t file = 0; file < model->files.count && kept; file++)
            {
                const core::array_t<symbol_t> &recorded = core::at(&model->files, file).symbols;
                for (uint32_t node = 1; node < recorded.count; node++)
                {
                    symbol_t at = recorded.data[node];
                    if (at._value != 0)
                    {
                        naming->named.data[cursor.data[at._value]++] = {.file = file, .node = node};
                        symbol_t also = _also_named(model, at);
                        if (also._value != 0)
                        {
                            naming->named.data[cursor.data[also._value]++] = {.file = file, .node = node};
                        }
                    }
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&cursor);
        }

        // Every place that writes `symbol`'s name, in `places`, in order and each once: each node that records it, in
        // any file, its declaration included, since a use of an imported name records what it names; and each
        // selective import's entry that names it, which records the import's own symbol.
        //
        // False when a node names it but holds no token of its name, so the places found are not all of them and the
        // rename stays manual. No construct of M3 makes such a node: 17's selective imports list names alone, with no
        // `as`, so every node that records a symbol spells its name, which 003-05-2's AL4 checked over every example's
        // 2,711. A later construct that names a symbol in another spelling, a list's `{ area as surface }` if 17 gains
        // it, would, and the rename then stays manual rather than missing a use.
        static bool _places(_checker_t *checker, const _naming_t *naming, symbol_t symbol, core::array_t<source::range_t> *places)
        {
            core::name_t name = _row(checker, symbol).name;
            bool complete = true;
            for (uint32_t index = naming->start.data[symbol._value]; index < naming->start.data[symbol._value + 1] && !checker->refused; index++)
            {
                const _named_t &named = naming->named.data[index];
                source::range_t range = {};
                if (!_name_token(_context(checker, named.file), named.node, name, &range))
                {
                    complete = false;
                    continue;
                }
                if (!core::push(places, range))
                {
                    _refused(checker);
                }
            }
            if (!core::stable_sort(core::view(places), _starts_before, nullptr, checker->allocator))
            {
                _refused(checker);
            }
            // A node and its child may both record the symbol at one token.
            uint32_t kept = 0;
            for (uint32_t index = 0; index < places->count; index++)
            {
                if (kept == 0 || places->data[kept - 1].start._value != places->data[index].start._value)
                {
                    places->data[kept++] = places->data[index];
                }
            }
            places->count = kept;
            return complete;
        }

        // ---- renames ------------------------------------------------------------------------------------------------

        static bool _is_lower(char letter)
        {
            return letter >= 'a' && letter <= 'z';
        }

        static bool _is_upper(char letter)
        {
            return letter >= 'A' && letter <= 'Z';
        }

        static bool _is_digit(char letter)
        {
            return letter >= '0' && letter <= '9';
        }

        // 02's rename into snake_case, or a constant's UPPER_SNAKE: a word starts at a capital after a lower-case
        // letter or a digit, or at the last capital of a run before a lower-case letter, so `playerHealth` is
        // `player_health`, `HTTPServer` `http_server` and `maxHealth` `MAX_HEALTH`. `fixes` says whether what it makes
        // is in the case, which no rename fixes otherwise. False when the allocator refused, which is the compile's
        // refusal and never a name no rename fixes (plans/003 10 R7).
        static bool _renamed(core::string_view_t name, bool constant, core::string_builder_t *out, bool *fixes)
        {
            *fixes = false;
            for (uint32_t at = 0; at < name.length; at++)
            {
                char letter = name.data[at];
                if (_is_upper(letter) && at > 0)
                {
                    char before = name.data[at - 1];
                    bool after_word = _is_lower(before) || _is_digit(before);
                    bool ends_run = _is_upper(before) && at + 1 < name.length && _is_lower(name.data[at + 1]);
                    if ((after_word || ends_run) && !core::append_byte(out, '_'))
                    {
                        return false;
                    }
                }
                char shown = letter;
                if (constant && _is_lower(letter))
                {
                    shown = static_cast<char>(letter - 'a' + 'A');
                }
                else if (!constant && _is_upper(letter))
                {
                    shown = static_cast<char>(letter - 'A' + 'a');
                }
                if (!core::append_byte(out, shown))
                {
                    return false;
                }
            }
            core::string_view_t made = core::view(out);
            uint32_t doubled = 0;
            uint32_t first = constant && made.length > 0 && made.data[0] == '_' ? 1 : 0;
            bool starts = first < made.length && (constant ? _is_upper(made.data[first]) : (_is_lower(made.data[0]) || made.data[0] == '_'));
            *fixes = starts && !core::find(made, core::text("__"), &doubled);
            return true;
        }

        // Whether `text` is a keyword, which names nothing (E0119).
        static bool _is_keyword(core::string_view_t text)
        {
            for (uint32_t index = 0; index < syntax::token_kind_count(); index++)
            {
                syntax::token_kind_t kind = static_cast<syntax::token_kind_t>(index);
                core::string_view_t spelling = syntax::token_spelling(kind);
                bool quoted = spelling.length >= 2 && spelling.data[0] == '`' && spelling.data[spelling.length - 1] == '`';
                if ((syntax::token_flags(kind) & syntax::TOKEN_KEYWORD) && core::equal(quoted ? core::slice(spelling, 1, spelling.length - 1) : spelling, text))
                {
                    return true;
                }
            }
            return false;
        }

        // The names a rename's new name could collide with, read widely (02, R11): each name a declared symbol has in
        // each module, and each name any declared symbol has, for an exported definition's. Built once, so each rename
        // asks a map (003-05-2's AL2).
        struct _taken_t
        {
            core::hash_map_t<uint64_t, bool> in_module; // a module and a name
            core::hash_map_t<core::name_t, bool> anywhere;
        };

        static uint64_t _in_module(uint32_t module, core::name_t name)
        {
            return (static_cast<uint64_t>(module) << 32) | name._value;
        }

        static void _index_taken(_checker_t *checker, _taken_t *taken)
        {
            const model_t *model = checker->model;
            for (uint32_t index = model->first_declared; index < model->symbols.count && !checker->refused; index++)
            {
                const symbol_row_t &row = model->symbols.data[index];
                if (!core::insert(&taken->in_module, _in_module(row.module, row.name), true) || !core::insert(&taken->anywhere, row.name, true))
                {
                    _refused(checker);
                }
            }
        }

        // Whether the new name could collide where the old one's scope reaches: any symbol of its module, and of every
        // module for an exported one, the universe, or a keyword. A rename this calls a collision is manual, never
        // wrong.
        static bool _collides(_checker_t *checker, const _taken_t *taken, symbol_t symbol, core::name_t renamed, core::string_view_t text)
        {
            if (_is_keyword(text) || core::find(&checker->universe, renamed))
            {
                return true;
            }
            const symbol_row_t &row = checker->model->symbols.data[symbol._value];
            if (row.flags & SYMBOL_EXPORTED)
            {
                return core::find(&taken->anywhere, renamed) != nullptr;
            }
            return core::find(&taken->in_module, _in_module(row.module, renamed)) != nullptr;
        }

        // E0206 or E0207 with its rename (02 "Names"): the declaration and every use, other modules' included,
        // machine when the new name is free and every use was seen, manual otherwise. A name no rename can put in its
        // case gets none.
        static void _rename(_checker_t *checker, const _naming_t *naming, const _taken_t *taken, const _rename_t &rename)
        {
            _context_t context = _context(checker, rename.file);
            core::string_view_t written = _text(checker, rename.range);
            diagnostics::report(checker->diagnostics, rename.code, rename.range, written);
            symbol_t symbol = core::at(&context.side->symbols, _place(context, rename.node));
            core::string_builder_t *made = _scratch(checker);
            core::name_t renamed = {};
            bool fixes = false;
            if (symbol._value == 0)
            {
                return;
            }
            if (!_renamed(written, rename.code == code_t::e0206, made, &fixes))
            {
                _refused(checker);
                return;
            }
            if (!fixes)
            {
                return;
            }
            if (!core::intern(checker->interner, core::view(made), &renamed))
            {
                _refused(checker);
                return;
            }
            core::string_view_t text = core::text_of(checker->interner, renamed);
            core::array_t<source::range_t> places = {.allocator = checker->allocator};
            bool complete = _places(checker, naming, symbol, &places);
            bool certain = complete && checker->model->feature == feature_t::none && !_collides(checker, taken, symbol, renamed, text);
            core::string_builder_t *message = _scratch(checker);
            if (!core::append(message, core::text("rename it `")) || !core::append(message, text) || !core::append(message, core::text("` at every use")))
            {
                _refused(checker);
            }
            diagnostics::fix(checker->diagnostics, certain ? diagnostics::applicability_t::machine : diagnostics::applicability_t::manual, core::view(message));
            for (uint32_t index = 0; index < places.count; index++)
            {
                diagnostics::edit(checker->diagnostics, places.data[index], text);
            }
            core::destroy(&places);
        }

        // E1706 at a second qualified import under a name of its own (17 "Imports"): removed, the first's name written
        // at each use of its own. The shadowing ban keeps that correct, since nothing in the file can take the first's
        // name.
        static void _repeat(_checker_t *checker, const _naming_t *naming, const _repetition_t &repetition)
        {
            _context_t context = _context(checker, repetition.file);
            diagnostics::report(checker->diagnostics, code_t::e1706, _range(context, repetition.node));
            uint32_t first_alias = 0;
            uint32_t first_names = 0;
            _import_forms(context, repetition.first, &first_alias, &first_names);
            core::string_view_t first = _text(checker, _range(context, _bound_name(context, repetition.first, first_alias)));
            core::string_builder_t *message = _scratch(checker);
            if (!core::append(message, core::text("remove it, and write `")) || !core::append(message, first) || !core::append(message, core::text("` for `")) ||
                !core::append(message, _text(checker, _range(context, repetition.bound))) || !core::append(message, core::text("` at each use")))
            {
                _refused(checker);
            }
            source::range_t removed = _removal(checker, context, repetition.node);
            symbol_t second = core::at(&context.side->symbols, _place(context, repetition.bound));
            if (second._value == 0 || checker->model->feature != feature_t::none)
            {
                diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::manual, core::view(message));
                diagnostics::edit(checker->diagnostics, removed, {});
                return;
            }
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::view(message));
            diagnostics::edit(checker->diagnostics, removed, {});
            // The second's name is a module name, which only its own file names.
            core::name_t name = _row(checker, second).name;
            for (uint32_t index = naming->start.data[second._value]; index < naming->start.data[second._value + 1]; index++)
            {
                uint32_t node = naming->named.data[index].node;
                if (naming->named.data[index].file != repetition.file)
                {
                    continue;
                }
                source::range_t range = {};
                bool inside = _range(context, node).start._value >= removed.start._value && _range(context, node).start._value < removed.end._value;
                if (!inside && _name_token(context, node, name, &range))
                {
                    diagnostics::edit(checker->diagnostics, range, first);
                }
            }
        }

        // ---- warnings -----------------------------------------------------------------------------------------------

        // A name that starts with `_` says it is unused on purpose (02), except an import's (17).
        static bool _exempt(const _checker_t *checker, const symbol_row_t &row)
        {
            core::string_view_t name = core::text_of(checker->interner, row.name);
            return name.length > 0 && name.data[0] == '_';
        }

        static void _warn(_checker_t *checker, code_t code, const symbol_row_t &row, source::range_t range)
        {
            diagnostics::report(checker->diagnostics, code, range, core::text_of(checker->interner, row.name));
        }

        // W0203 by uses from the roots outward (05 R5): the registered entry point, every exported definition, and any
        // use outside every definition reach a definition; then whatever a reached one uses. A definition only unused
        // ones name, itself or each other, stays unreached. A flag per symbol.
        static void _reach(_checker_t *checker, core::array_t<bool> *reached)
        {
            const model_t *model = checker->model;
            const core::array_t<_use_t> &uses = checker->definition_uses;
            uint32_t symbols = model->symbols.count;
            // Each definition's uses as one range of `targets`, `start[s]` to `start[s + 1]`, grouped by counting.
            core::array_t<uint32_t> start = {.allocator = checker->allocator};
            core::array_t<uint32_t> cursor = {.allocator = checker->allocator};
            core::array_t<symbol_t> targets = {.allocator = checker->allocator};
            core::array_t<symbol_t> queue = {.allocator = checker->allocator};
            bool kept = core::resize(reached, symbols) && core::resize(&start, symbols + 1) && core::resize(&cursor, symbols) && core::resize(&targets, uses.count);
            for (uint32_t index = 0; index < uses.count && kept; index++)
            {
                core::at(&start, uses.data[index].from._value + 1)++;
            }
            for (uint32_t symbol = 0; symbol < symbols && kept; symbol++)
            {
                core::at(&start, symbol + 1) += core::at(&start, symbol);
                core::at(&cursor, symbol) = core::at(&start, symbol);
            }
            for (uint32_t index = 0; index < uses.count && kept; index++)
            {
                core::at(&targets, core::at(&cursor, uses.data[index].from._value)++) = uses.data[index].to;
            }
            // The roots, and what a use from no definition names, symbol 0's range.
            for (uint32_t symbol = model->first_declared; symbol < symbols && kept; symbol++)
            {
                const symbol_row_t &row = model->symbols.data[symbol];
                if ((row.flags & SYMBOL_EXPORTED) || symbol == checker->entry._value)
                {
                    core::at(reached, symbol) = true;
                    kept = core::push(&queue, {symbol});
                }
            }
            kept = kept && core::push(&queue, {0});
            while (queue.count > 0 && kept)
            {
                symbol_t from = core::at(&queue, queue.count - 1);
                queue.count--;
                for (uint32_t index = core::at(&start, from._value); index < core::at(&start, from._value + 1) && kept; index++)
                {
                    symbol_t target = core::at(&targets, index);
                    if (!core::at(reached, target._value))
                    {
                        core::at(reached, target._value) = true;
                        kept = core::push(&queue, target);
                    }
                }
            }
            if (!kept)
            {
                _refused(checker);
            }
            core::destroy(&start);
            core::destroy(&cursor);
            core::destroy(&targets);
            core::destroy(&queue);
        }

        // What W1702's fix asks of an import with a list: whether every name it lists is unused, and where each listed
        // name stands. Both are learned at the import's first unused name, once (003-05-2's AL2).
        struct _lists_t
        {
            core::hash_map_t<uint64_t, bool> all_unused; // a file's import node
            core::hash_map_t<uint64_t, uint32_t> place;  // a file's listed name node, to its place in its list
        };

        static uint64_t _in_file(uint32_t file, uint32_t node)
        {
            return (static_cast<uint64_t>(file) << 32) | node;
        }

        // W1702's fix: the name and its comma; the whole import when every name it lists is unused, so each fix is
        // right alone, and two would not leave E0121's `{ }` (05 R5).
        static void _unused_listed(_checker_t *checker, _lists_t *lists, const _context_t &context, const symbol_row_t &row)
        {
            uint32_t alias = 0;
            uint32_t names = 0;
            _import_forms(context, place_of(row).node, &alias, &names);
            uint32_t count = names != 0 ? syntax::child_count(context.tree, names) : 0;
            const bool *known = core::find(&lists->all_unused, _in_file(context.file, place_of(row).node));
            bool all = known ? *known : true;
            for (uint32_t listed = 0; listed < count && !known; listed++)
            {
                uint32_t name_node = syntax::child(context.tree, names, listed);
                symbol_t named = core::at(&context.side->symbols, _place(context, name_node));
                all = all && (named._value == 0 || _row(checker, named).uses == 0);
                if (!core::insert(&lists->place, _in_file(context.file, name_node), listed))
                {
                    _refused(checker);
                }
            }
            if (!known && !core::insert(&lists->all_unused, _in_file(context.file, place_of(row).node), all))
            {
                _refused(checker);
            }
            const uint32_t *found = core::find(&lists->place, _in_file(context.file, place_of(row).name_node));
            uint32_t at = found ? *found : count;
            diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove it"));
            if (all || at == count)
            {
                diagnostics::edit(checker->diagnostics, _removal(checker, context, place_of(row).node), {});
                return;
            }
            source::range_t own = _range(context, place_of(row).name_node);
            if (at + 1 < count)
            {
                // `sqrt, floor`: up to the next name.
                diagnostics::edit(checker->diagnostics, {.start = own.start, .end = _range(context, syntax::child(context.tree, names, at + 1)).start}, {});
                return;
            }
            // The last: from the name before it, its comma with it.
            diagnostics::edit(checker->diagnostics, {.start = _range(context, syntax::child(context.tree, names, at - 1)).end, .end = own.end}, {});
        }

        // Each warning a symbol has, in symbol order (V13), then W0401's in the order the walk met them.
        static void _warnings(_checker_t *checker)
        {
            const model_t *model = checker->model;
            core::array_t<bool> reached = {.allocator = checker->allocator};
            _lists_t lists = {.all_unused = {.allocator = checker->allocator, .seed = checker->options->map_seed}, .place = {.allocator = checker->allocator, .seed = checker->options->map_seed}};
            _reach(checker, &reached);
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && !checker->refused; symbol++)
            {
                const symbol_row_t row = model->symbols.data[symbol];
                // An instance's own symbols warn nothing: its generic's gave each warning once (03 R3).
                if ((row.flags & (SYMBOL_ERRONEOUS | SYMBOL_IN_INSTANCE | SYMBOL_INSTANCE)) || place_of(row).name_node == 0)
                {
                    continue;
                }
                _context_t context = _context(checker, place_of(row).file);
                source::range_t range = _range(context, place_of(row).name_node);
                switch (row.kind)
                {
                case symbol_kind_t::local:
                case symbol_kind_t::local_constant:
                case symbol_kind_t::loop_variable:
                    // A `&mutable` loop's element written is used: its writes change the collection (09, AQ229).
                    if (row.uses == 0 && !((row.flags & SYMBOL_ELEMENT) != 0 && row.writes > 0) && !_exempt(checker, row))
                    {
                        _warn(checker, row.writes == 0 ? code_t::w0201 : code_t::w0202, row, range);
                    }
                    break;
                case symbol_kind_t::binding:
                    // An unused binding is `_`, which binds nothing (005/03 R5): its machine fix writes it.
                    if (row.uses == 0 && !_exempt(checker, row))
                    {
                        _warn(checker, code_t::w0201, row, range);
                        diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("write `_` for a field the arm does not read"));
                        diagnostics::edit(checker->diagnostics, range, core::text("_"));
                    }
                    break;
                case symbol_kind_t::parameter:
                    // A `&mutable` parameter only assigned gives the caller its value (05).
                    // `this` is never reported (02 R8): no one declares it.
                    if (row.uses == 0 && !(row.mode == parameter_mode_t::mutable_reference && row.writes > 0) && !(row.flags & SYMBOL_RECEIVER) && !_exempt(checker, row))
                    {
                        _warn(checker, code_t::w0501, row, range);
                    }
                    break;
                case symbol_kind_t::label:
                    if (row.uses == 0 && !_exempt(checker, row))
                    {
                        _warn(checker, code_t::w0402, row, _token_range(context, _node(context, place_of(row).name_node).first_token));
                    }
                    break;
                case symbol_kind_t::function:
                    if ((row.flags & SYMBOL_INLINE) != 0)
                    {
                        break; // used where it is written, its enclosing definition's warning its own (006/01)
                    }
                    [[fallthrough]];
                case symbol_kind_t::constant:
                case symbol_kind_t::structure:
                case symbol_kind_t::method:
                case symbol_kind_t::alias:
                case symbol_kind_t::distinct_type:
                case symbol_kind_t::enumeration:
                case symbol_kind_t::interface_type:
                case symbol_kind_t::generic_type:
                    if (!core::at(&reached, symbol) && !(row.flags & SYMBOL_EXPORTED) && !_exempt(checker, row))
                    {
                        _warn(checker, code_t::w0203, row, range);
                    }
                    break;
                case symbol_kind_t::module_name:
                    if (row.uses == 0)
                    {
                        _warn(checker, code_t::w1701, row, range);
                        diagnostics::fix(checker->diagnostics, diagnostics::applicability_t::machine, core::text("remove it"));
                        diagnostics::edit(checker->diagnostics, _removal(checker, context, place_of(row).node), {});
                    }
                    break;
                case symbol_kind_t::imported_name:
                    if (row.uses == 0)
                    {
                        _warn(checker, code_t::w1702, row, range);
                        _unused_listed(checker, &lists, context, row);
                    }
                    break;
                default:
                    break;
                }
            }
            for (uint32_t index = 0; index < checker->unreachable.count; index++)
            {
                const _unreachable_t &unreachable = checker->unreachable.data[index];
                diagnostics::report(checker->diagnostics, code_t::w0401, _range(_context(checker, unreachable.file), unreachable.node));
            }
            core::destroy(&reached);
            core::destroy(&lists.all_unused);
            core::destroy(&lists.place);
        }

        // ---- the pass -----------------------------------------------------------------------------------------------

        void _check_uses(_checker_t *checker)
        {
            // What the renames and E1706's fixes read, built once when there are any (003-05-2's AL2).
            _naming_t naming = {.start = {.allocator = checker->allocator}, .named = {.allocator = checker->allocator}};
            _taken_t taken = {.in_module = {.allocator = checker->allocator, .seed = checker->options->map_seed}, .anywhere = {.allocator = checker->allocator, .seed = checker->options->map_seed}};
            if (checker->renames.count > 0 || checker->repetitions.count > 0)
            {
                _index_naming(checker, &naming);
            }
            if (checker->renames.count > 0)
            {
                _index_taken(checker, &taken);
            }
            for (uint32_t index = 0; index < checker->renames.count && !checker->refused; index++)
            {
                _rename(checker, &naming, &taken, checker->renames.data[index]);
            }
            for (uint32_t index = 0; index < checker->repetitions.count && !checker->refused; index++)
            {
                _repeat(checker, &naming, checker->repetitions.data[index]);
            }
            core::destroy(&naming.start);
            core::destroy(&naming.named);
            core::destroy(&taken.in_module);
            core::destroy(&taken.anywhere);
            if (checker->model->feature == feature_t::none && !checker->refused)
            {
                _warnings(checker);
            }
        }
    } // namespace semantic
} // namespace pyco_script
