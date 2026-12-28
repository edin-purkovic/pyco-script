// semantic/resolver.cpp - the standard resolver (semantic.h, 17 "Modules and files", plans/003 04 R6, 03 R8): a program
// found from its root file's imports, each module read through the host's source, its files parsed, and the import
// graph checked. The walk keeps its own queue of files to read, so a long chain of imports costs no native stack (K3).
// Last, the files beside a directory's file module are listed for E0202's note (05 R11), which the checker reads them
// for only when it reports one.
//
// A path resolves once, whatever imports it, and each import names that resolution, so an answer that changes later is
// seen by every import of it: a file module whose file a directory module turns out to hold becomes E1704 at each of
// its imports. What the resolver reports, it reports after the walk, in the program's order (V13).

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        using code_t = diagnostics::code_t;

        // A module as the walk found it.
        struct _found_t
        {
            core::string_view_t path; // dotted
            bool directory;           // every `.pyco` file of a directory, rather than one file
        };

        // A file read, in the order read.
        struct _read_t
        {
            core::string_view_t path; // the source's
            uint32_t found;           // the module that holds it: the first to read it, or a directory module after
            uint32_t tree;            // in the program's trees
            uint32_t registered;      // the registry's file
        };

        // What a path resolved to, which every import of the path names.
        struct _answer_t
        {
            import_kind_t kind;
            module_kind_t made;       // a module's: whose names it holds
            uint32_t found;           // a script module's; a host's: its index in the host's declarations
            code_t code;              // why it names nothing: E1702, E1703, E1704 or E1712
            core::string_view_t path; // the file a file module reads, to find it again
        };

        // An import of a file read.
        struct _seen_import_t
        {
            uint32_t read;
            uint32_t node;
            uint32_t answer;
        };

        // What a directory lists, sorted: a range of `listed`.
        struct _listing_t
        {
            uint32_t first;
            uint32_t count;
        };

        struct _resolver_t
        {
            const resolver_source_t *source;
            source::registry_t *registry;
            core::interner_t *interner;
            diagnostics::list_t *diagnostics;
            program_t *program;
            const allocator_t *allocator;
            uint64_t map_seed; // each map's (V13)
            bool refused;
            core::array_t<_found_t> found; // the root first
            core::array_t<_read_t> reads;
            core::array_t<_answer_t> answers;
            core::array_t<_seen_import_t> imports;
            core::hash_map_t<core::string_view_t, uint32_t> by_path;    // a dotted path to its answer
            core::hash_map_t<core::string_view_t, uint32_t> by_file;    // a file's path to its read
            core::hash_map_t<core::string_view_t, _listing_t> listings; // a directory to what it lists
            core::array_t<core::string_view_t> listed;
            core::string_builder_t dotted; // scratch: an import's path
            core::string_builder_t text;   // scratch: a file's path
        };

        static void _refuse(_resolver_t *resolver)
        {
            resolver->refused = true;
        }

        // `text`, kept in the program's arena, which outlives the walk; the empty text is kept as the empty view.
        static core::string_view_t _keep(_resolver_t *resolver, core::string_view_t text)
        {
            if (text.length == 0)
            {
                return {};
            }
            char *bytes = static_cast<char *>(core::allocate(&resolver->program->_paths, text.length, 1));
            if (!bytes)
            {
                _refuse(resolver);
                return {};
            }
            for (uint32_t at = 0; at < text.length; at++)
            {
                bytes[at] = text.data[at];
            }
            return {.data = bytes, .length = text.length};
        }

        static bool _before(const core::string_view_t &first, const core::string_view_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // paths alone order paths
            return core::compare(first, second) < 0;
        }

        // What `directory` lists, sorted (V13), asked of the source once.
        static _listing_t _list(_resolver_t *resolver, core::string_view_t directory)
        {
            const _listing_t *known = core::find(&resolver->listings, directory);
            if (known)
            {
                return *known;
            }
            _listing_t listing = {.first = resolver->listed.count, .count = 0};
            if (!resolver->source->list(resolver->source->user_data, directory, &resolver->listed))
            {
                _refuse(resolver);
                return listing;
            }
            listing.count = resolver->listed.count - listing.first;
            core::view_t<core::string_view_t> paths = {.data = resolver->listed.data + listing.first, .count = listing.count};
            core::string_view_t kept = _keep(resolver, directory);
            if (!core::stable_sort(paths, _before, nullptr, resolver->allocator) || !core::insert(&resolver->listings, kept, listing))
            {
                _refuse(resolver);
            }
            return listing;
        }

        // The listed path equal to `path`, or the empty view: a binary search, since a listing is sorted, so finding a
        // file module's file costs no scan of its directory (003-05-2's AL2 sweep).
        static core::string_view_t _listed(const _resolver_t *resolver, _listing_t listing, core::string_view_t path)
        {
            uint32_t low = 0;
            uint32_t high = listing.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                core::string_view_t at = core::at(&resolver->listed, listing.first + middle);
                int32_t order = core::compare(at, path);
                if (order == 0)
                {
                    return at;
                }
                if (order < 0)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return {};
        }

        // Queues `path` to be read as a file of the module `found`; a file read already moves to it instead, which only
        // a directory module does, taking a file a file module read.
        static void _take_file(_resolver_t *resolver, core::string_view_t path, uint32_t found)
        {
            const uint32_t *read = core::find(&resolver->by_file, path);
            if (read)
            {
                core::at(&resolver->reads, *read).found = found;
                return;
            }
            if (!core::push(&resolver->reads, {.path = path, .found = found, .tree = 0, .registered = 0}) || !core::insert(&resolver->by_file, path, resolver->reads.count - 1))
            {
                _refuse(resolver);
            }
        }

        // `dotted` is kept already, and the map keeps the view.
        static uint32_t _answer(_resolver_t *resolver, core::string_view_t dotted, const _answer_t &answer)
        {
            if (!core::push(&resolver->answers, answer) || !core::insert(&resolver->by_path, dotted, resolver->answers.count - 1))
            {
                _refuse(resolver);
                return 0;
            }
            return resolver->answers.count - 1;
        }

        static uint32_t _found_module(_resolver_t *resolver, core::string_view_t dotted, bool directory)
        {
            if (!core::push(&resolver->found, {.path = dotted, .directory = directory}))
            {
                _refuse(resolver);
                return 0;
            }
            return resolver->found.count - 1;
        }

        // A dotted path's answer, by 17's standard rules; a new script module's files are queued.
        static uint32_t _resolve_path(_resolver_t *resolver, core::string_view_t written)
        {
            const uint32_t *known = core::find(&resolver->by_path, written);
            if (known)
            {
                return *known;
            }
            core::string_view_t dotted = _keep(resolver, written);
            // `a.b` is the file `a/b.pyco` in the directory `a`, or the directory `a/b`.
            core::string_builder_t *path = &resolver->text;
            core::clear(path);
            for (uint32_t at = 0; at < dotted.length; at++)
            {
                if (!core::append_byte(path, dotted.data[at] == '.' ? '/' : dotted.data[at]))
                {
                    _refuse(resolver);
                }
            }
            core::string_view_t directory = _keep(resolver, core::view(path));
            uint32_t slash = directory.length;
            while (slash > 0 && directory.data[slash - 1] != '/')
            {
                slash--;
            }
            core::string_view_t parent = core::slice(directory, 0, slash > 0 ? slash - 1 : 0);
            if (!core::append(path, core::text(".pyco")))
            {
                _refuse(resolver);
            }
            core::string_view_t file = _listed(resolver, _list(resolver, parent), core::view(path));
            _listing_t files = _list(resolver, directory);
            uint32_t declared = resolver->source->host == nullptr ? UINT32_MAX : host::find_module(resolver->source->host, dotted);
            module_kind_t made = core::equal(dotted, core::text("math")) ? module_kind_t::math : core::equal(dotted, core::text("strings")) ? module_kind_t::strings : declared != UINT32_MAX ? module_kind_t::host : module_kind_t::script;
            if (made != module_kind_t::script)
            {
                // A script module may not take a path the language or the host has (17 "The import graph"); a host's
                // module of the language's is refused where it is registered (20).
                if (file.length || files.count)
                {
                    return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1712});
                }
                return _answer(resolver, dotted, {.kind = import_kind_t::module, .made = made, .found = declared});
            }
            if (file.length && files.count)
            {
                return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1703});
            }
            if (!file.length && !files.count)
            {
                return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1702});
            }
            if (file.length)
            {
                // A file a directory module holds already belongs to it.
                const uint32_t *read = core::find(&resolver->by_file, file);
                if (read && core::at(&resolver->found, core::at(&resolver->reads, *read).found).directory)
                {
                    return _answer(resolver, dotted, {.kind = import_kind_t::none, .code = code_t::e1704});
                }
                uint32_t found = _found_module(resolver, dotted, false);
                _take_file(resolver, file, found);
                return _answer(resolver, dotted, {.kind = import_kind_t::module, .found = found, .path = file});
            }
            uint32_t found = _found_module(resolver, dotted, true);
            for (uint32_t index = 0; index < files.count; index++)
            {
                _take_file(resolver, core::at(&resolver->listed, files.first + index), found);
            }
            return _answer(resolver, dotted, {.kind = import_kind_t::module, .found = found});
        }

        // An import node's path, dotted, in the scratch `dotted`; false when the parser left it incomplete.
        static bool _dotted(_resolver_t *resolver, const syntax::tree_t *tree, uint32_t import)
        {
            uint32_t path = syntax::child(tree, import, 0);
            if (syntax::kind(core::at(&tree->nodes, path)) != syntax::node_kind_t::module_path)
            {
                return false;
            }
            core::clear(&resolver->dotted);
            uint32_t count = syntax::child_count(tree, path);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t name = syntax::child(tree, path, index);
                if (syntax::kind(core::at(&tree->nodes, name)) != syntax::node_kind_t::name)
                {
                    return false;
                }
                const syntax::node_t &node = core::at(&tree->nodes, name);
                core::string_view_t written = core::text_of(resolver->interner, {core::at(&tree->tokens.tokens, node.first_token).payload});
                if ((index > 0 && !core::append_byte(&resolver->dotted, '.')) || !core::append(&resolver->dotted, written))
                {
                    _refuse(resolver);
                    return false;
                }
            }
            return count > 0;
        }

        // Reads and parses the queued file `read`, and resolves each of its imports.
        static bool _read(_resolver_t *resolver, uint32_t read)
        {
            _read_t file = core::at(&resolver->reads, read);
            core::string_view_t text = {};
            if (!resolver->source->read(resolver->source->user_data, file.path, &text))
            {
                return false;
            }
            // Its module is the walk's until the program is assembled and numbers its modules (_assemble).
            uint32_t registered = 0;
            source::add_result_t added = source::add_file(resolver->registry, file.path, text, file.found, &registered);
            if (added == source::add_result_t::refused)
            {
                _refuse(resolver);
                return true;
            }
            syntax::tree_t empty = {.allocator = resolver->allocator};
            if (!core::push(&resolver->program->trees, empty))
            {
                _refuse(resolver);
                return true;
            }
            uint32_t tree_index = resolver->program->trees.count - 1;
            core::at(&resolver->reads, read).tree = tree_index;
            core::at(&resolver->reads, read).registered = registered;
            syntax::tree_t *tree = &core::at(&resolver->program->trees, tree_index);
            if (!syntax::parse(resolver->registry, registered, resolver->interner, resolver->diagnostics, tree))
            {
                _refuse(resolver);
                return true;
            }
            uint32_t count = syntax::child_count(tree, 0);
            for (uint32_t index = 0; index < count && !resolver->refused; index++)
            {
                uint32_t item = syntax::child(tree, 0, index);
                if (syntax::kind(core::at(&tree->nodes, item)) != syntax::node_kind_t::import || !_dotted(resolver, tree, item))
                {
                    continue;
                }
                uint32_t answer = _resolve_path(resolver, core::view(&resolver->dotted));
                if (!core::push(&resolver->imports, {.read = read, .node = item, .answer = answer}))
                {
                    _refuse(resolver);
                }
            }
            return true;
        }

        // ---- the program --------------------------------------------------------------------------------------------

        struct _ordering_t
        {
            const _resolver_t *resolver;
            const core::array_t<uint32_t> *file_of;   // each read's file in the program
            const core::array_t<uint32_t> *module_of; // each found module's in the program
        };

        static bool _module_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const _resolver_t *resolver = static_cast<const _ordering_t *>(user_data)->resolver;
            if (first == 0 || second == 0)
            {
                return first == 0 && second != 0; // the root first
            }
            return core::compare(core::at(&resolver->found, first).path, core::at(&resolver->found, second).path) < 0;
        }

        // By the program's module, then path.
        static bool _read_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const _ordering_t *ordering = static_cast<const _ordering_t *>(user_data);
            const _read_t &one = core::at(&ordering->resolver->reads, first);
            const _read_t &other = core::at(&ordering->resolver->reads, second);
            uint32_t one_module = core::at(ordering->module_of, one.found);
            uint32_t other_module = core::at(ordering->module_of, other.found);
            return one_module != other_module ? one_module < other_module : core::compare(one.path, other.path) < 0;
        }

        // The program's file order; within a file, the walk's order is already source order.
        static bool _seen_before(const _seen_import_t &first, const _seen_import_t &second, void *user_data)
        {
            const core::array_t<uint32_t> *file_of = static_cast<const _ordering_t *>(user_data)->file_of;
            return core::at(file_of, first.read) < core::at(file_of, second.read);
        }

        // The rows of the modules that are no script's, each once, after every script's: `math` and `strings` where an
        // import names one, then the host's in the order it registered them, each one imported and each whose types one
        // of those is made of, since a script that imports `scene` alone may meet a `physics.body` through it. `rows`
        // gives each one's row, `math`'s, `strings`' and then the host's; UINT32_MAX for one that has none.
        static bool _add_made_modules(_resolver_t *resolver, core::array_t<uint32_t> *rows)
        {
            const host::declarations_t *host = resolver->source->host;
            uint32_t declared = host == nullptr ? 0 : host->modules.count;
            if (!core::resize(rows, 2 + declared))
            {
                return false;
            }
            for (uint32_t row = 0; row < rows->count; row++)
            {
                rows->data[row] = UINT32_MAX;
            }
            for (uint32_t index = 0; index < resolver->imports.count; index++)
            {
                const _answer_t &answer = core::at(&resolver->answers, core::at(&resolver->imports, index).answer);
                if (answer.kind == import_kind_t::module && answer.made != module_kind_t::script)
                {
                    core::at(rows, answer.made == module_kind_t::math ? 0 : answer.made == module_kind_t::strings ? 1 : 2 + answer.found) = 0;
                }
            }
            for (bool met = true; met;)
            {
                met = false;
                for (uint32_t index = 0; host != nullptr && index < host->needs.count; index++)
                {
                    const host::need_t &need = host->needs.data[index];
                    bool needs = need.module == host::NO_MODULE ? resolver->program->annotated : core::at(rows, 2 + need.module) == 0;
                    if (needs && core::at(rows, 2 + need.needed) != 0)
                    {
                        core::at(rows, 2 + need.needed) = 0;
                        met = true;
                    }
                }
            }
            program_t *program = resolver->program;
            for (uint32_t row = 0; row < rows->count; row++)
            {
                if (rows->data[row] != UINT32_MAX)
                {
                    rows->data[row] = program->modules.count;
                    module_t made = {.path = row == 0 ? core::text("math") : row == 1 ? core::text("strings") : host->modules.data[row - 2].path,
                                     .first_file = program->files.count,
                                     .file_count = 0,
                                     .siblings = 0,
                                     .kind = row == 0 ? module_kind_t::math : row == 1 ? module_kind_t::strings : module_kind_t::host,
                                     .declared = row < 2 ? 0 : row - 2};
                    if (!core::push(&program->modules, made))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // The modules with files, the root first and the rest in path order, each with its files in path order, every
        // file given to its program module in the registry so the two agree; then every import in the program's terms
        // and order, `resolver->imports` sorted alike so each keeps its answer.
        static void _assemble(_resolver_t *resolver)
        {
            program_t *program = resolver->program;
            const allocator_t *allocator = resolver->allocator;
            core::array_t<uint32_t> order = {.allocator = allocator};     // the found modules with files, sorted
            core::array_t<uint32_t> files = {.allocator = allocator};     // every read, sorted
            core::array_t<uint32_t> module_of = {.allocator = allocator}; // each found module's in the program, or none
            core::array_t<uint32_t> file_of = {.allocator = allocator};   // each read's in the program
            core::array_t<uint32_t> file_count = {.allocator = allocator};
            _ordering_t ordering = {.resolver = resolver, .file_of = &file_of, .module_of = &module_of};
            bool kept = core::resize(&module_of, resolver->found.count) && core::resize(&file_of, resolver->reads.count) && core::resize(&file_count, resolver->found.count);
            for (uint32_t read = 0; read < resolver->reads.count && kept; read++)
            {
                core::at(&file_count, core::at(&resolver->reads, read).found)++;
                kept = core::push(&files, read);
            }
            for (uint32_t found = 0; found < resolver->found.count && kept; found++)
            {
                kept = core::at(&file_count, found) == 0 || core::push(&order, found);
            }
            kept = kept && core::stable_sort(core::view(&order), _module_before, &ordering, allocator);
            for (uint32_t found = 0; found < resolver->found.count && kept; found++)
            {
                core::at(&module_of, found) = UINT32_MAX;
            }
            for (uint32_t index = 0; index < order.count && kept; index++)
            {
                uint32_t found = core::at(&order, index);
                core::at(&module_of, found) = index;
                uint32_t first_file = index == 0 ? 0 : core::at(&program->modules, index - 1).first_file + core::at(&program->modules, index - 1).file_count;
                kept = core::push(&program->modules, {.path = core::at(&resolver->found, found).path, .first_file = first_file, .file_count = core::at(&file_count, found)});
            }
            kept = kept && core::stable_sort(core::view(&files), _read_before, &ordering, allocator);
            for (uint32_t index = 0; index < files.count && kept; index++)
            {
                uint32_t read = core::at(&files, index);
                const _read_t &placed = core::at(&resolver->reads, read);
                core::at(&file_of, read) = program->files.count;
                source::set_module(resolver->registry, placed.registered, core::at(&module_of, placed.found));
                kept = core::push(&program->files, static_cast<const syntax::tree_t *>(&core::at(&program->trees, placed.tree)));
                program->annotated = program->annotated || core::at(&program->trees, placed.tree).annotated;
            }
            core::array_t<uint32_t> made_rows = {.allocator = allocator};
            kept = kept && _add_made_modules(resolver, &made_rows) && core::stable_sort(core::view(&resolver->imports), _seen_before, &ordering, allocator);
            for (uint32_t index = 0; index < resolver->imports.count && kept; index++)
            {
                const _seen_import_t &seen = core::at(&resolver->imports, index);
                const _answer_t &answer = core::at(&resolver->answers, seen.answer);
                import_t import = {.file = core::at(&file_of, seen.read), .node = seen.node, .kind = answer.kind, .module = 0};
                if (answer.kind == import_kind_t::module && answer.made != module_kind_t::script)
                {
                    import.module = core::at(&made_rows, answer.made == module_kind_t::math ? 0 : answer.made == module_kind_t::strings ? 1 : 2 + answer.found);
                }
                else if (answer.kind == import_kind_t::module)
                {
                    // A file module whose file a directory module took names nothing (E1704).
                    uint32_t module = core::at(&module_of, answer.found);
                    import.kind = module == UINT32_MAX ? import_kind_t::none : import_kind_t::module;
                    import.module = module == UINT32_MAX ? 0 : module;
                }
                kept = core::push(&program->imports, import);
            }
            core::destroy(&order);
            core::destroy(&files);
            core::destroy(&module_of);
            core::destroy(&file_of);
            core::destroy(&file_count);
            core::destroy(&made_rows);
            if (!kept)
            {
                _refuse(resolver);
            }
        }

        static source::range_t _path_range(const program_t *program, const import_t &import)
        {
            const syntax::tree_t *tree = core::at(&program->files, import.file);
            return syntax::range(tree, syntax::child(tree, import.node, 0));
        }

        // Each import that names nothing, at its path, with the answer's reason.
        static void _report_answers(_resolver_t *resolver)
        {
            const program_t *program = resolver->program;
            for (uint32_t index = 0; index < program->imports.count; index++)
            {
                const import_t &import = core::at(&program->imports, index);
                if (import.kind != import_kind_t::none)
                {
                    continue;
                }
                const _answer_t &answer = core::at(&resolver->answers, core::at(&resolver->imports, index).answer);
                code_t code = answer.kind == import_kind_t::module ? code_t::e1704 : answer.code;
                source::range_t range = _path_range(program, import);
                diagnostics::report(resolver->diagnostics, code, range, source::text(resolver->registry, range));
            }
        }

        // ---- siblings ---------------------------------------------------------------------------------------------

        // For E0202's note (17, 05 R11): beside each module that is one file of a directory, `gfx.mesh`'s
        // gfx/mesh.pyco, the directory's other files that the program does not read, from the listing the walk made
        // already. None is read here: the checker reads a directory's files only at the first E0202 in one of its
        // modules, so a compilation that reports none reads no file it does not import, and a directory is kept once
        // however many of its files are modules (003-05-2's AL1). The root's directory is no module, so a module there
        // has none.
        static void _list_siblings(_resolver_t *resolver)
        {
            program_t *program = resolver->program;
            core::hash_map_t<core::string_view_t, uint32_t> directories = {.allocator = resolver->allocator, .seed = resolver->map_seed}; // to its module_t::siblings
            for (uint32_t module = 1; module < program->modules.count && !resolver->refused; module++)
            {
                module_t &described = core::at(&program->modules, module);
                if (described.kind != module_kind_t::script)
                {
                    break; // no file, nor has any after it
                }
                const syntax::tree_t *own = core::at(&program->files, described.first_file);
                core::string_view_t own_path = source::file(resolver->registry, own->file).path;
                core::string_builder_t *expected = &resolver->text;
                core::clear(expected);
                for (uint32_t at = 0; at < described.path.length; at++)
                {
                    if (!core::append_byte(expected, described.path.data[at] == '.' ? '/' : described.path.data[at]))
                    {
                        _refuse(resolver);
                    }
                }
                uint32_t slash = core::view(expected).length;
                while (slash > 0 && core::view(expected).data[slash - 1] != '/')
                {
                    slash--;
                }
                // A file module, `a/b.pyco` for `a.b`, of a directory; a directory module holds its directory whole.
                // The extension's append refused is the resolver's refusal, never a module with no siblings (AQ362).
                if (!core::append(expected, core::text(".pyco")))
                {
                    _refuse(resolver);
                    continue;
                }
                if (described.file_count != 1 || slash == 0 || !core::equal(core::view(expected), own_path))
                {
                    continue;
                }
                core::string_view_t directory = core::slice(own_path, 0, slash - 1);
                const uint32_t *known = core::find(&directories, directory);
                if (known)
                {
                    described.siblings = *known;
                    continue;
                }
                _listing_t listing = _list(resolver, directory);
                uint32_t first = program->sibling_files.count;
                for (uint32_t index = 0; index < listing.count; index++)
                {
                    core::string_view_t path = core::at(&resolver->listed, listing.first + index);
                    if (!core::find(&resolver->by_file, path) && !core::push(&program->sibling_files, path))
                    {
                        _refuse(resolver);
                    }
                }
                uint32_t siblings = 0;
                if (program->sibling_files.count > first)
                {
                    if (!core::push(&program->sibling_directories, {.path = _keep(resolver, directory), .first_file = first, .file_count = program->sibling_files.count - first}))
                    {
                        _refuse(resolver);
                    }
                    siblings = program->sibling_directories.count;
                }
                if (!core::insert(&directories, directory, siblings))
                {
                    _refuse(resolver);
                }
                described.siblings = siblings;
            }
            core::destroy(&directories);
        }

        // ---- the import graph ---------------------------------------------------------------------------------------

        struct _graph_frame_t
        {
            uint32_t module;
            uint32_t next; // the next of its imports to follow
        };

        // Tarjan's walk over the modules, on its own stack (K3). A module's imports are a range of the program's, as
        // its files are a range of its files.
        struct _graph_t
        {
            core::array_t<uint32_t> file_module;  // each program file's module
            core::array_t<uint32_t> first_import; // each module's
            core::array_t<uint32_t> import_count;
            core::array_t<uint32_t> index; // the order of visit, from 1; 0 unvisited
            core::array_t<uint32_t> lowlink;
            core::array_t<bool> on_stack;
            core::array_t<uint32_t> stack;
            core::array_t<_graph_frame_t> frames;
            core::array_t<bool> member;      // in the component being reported
            core::array_t<uint32_t> members; // scratch: its modules in the program's order
            uint32_t visits;
        };

        static bool _module_order(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data); // a module's index is its place in the program
            return first < second;
        }

        // Whether the program's import `index` is an edge of the graph, from a module to a script module.
        static bool _is_edge(const program_t *program, uint32_t index)
        {
            return core::at(&program->imports, index).kind == import_kind_t::module;
        }

        // E1711 for a component that holds a cycle: at the first import into it that its first module in path order
        // makes (the root ordered by its own path), with a label on each other import within it, in the program's
        // order.
        static void _report_cycle(_resolver_t *resolver, _graph_t *graph, uint32_t start)
        {
            const program_t *program = resolver->program;
            uint32_t first = UINT32_MAX;
            for (uint32_t at = start; at < graph->stack.count; at++)
            {
                uint32_t module = core::at(&graph->stack, at);
                core::at(&graph->member, module) = true;
                if (first == UINT32_MAX || core::compare(core::at(&program->modules, module).path, core::at(&program->modules, first).path) < 0)
                {
                    first = module;
                }
            }
            uint32_t closing = UINT32_MAX;
            uint32_t begin = core::at(&graph->first_import, first);
            for (uint32_t index = begin; index < begin + core::at(&graph->import_count, first) && closing == UINT32_MAX; index++)
            {
                closing = _is_edge(program, index) && core::at(&graph->member, core::at(&program->imports, index).module) ? index : UINT32_MAX;
            }
            PYCO_SCRIPT_ASSERT(closing != UINT32_MAX, "a component with a cycle has an import into it from each member");
            diagnostics::report(resolver->diagnostics, code_t::e1711, _path_range(program, core::at(&program->imports, closing)));
            // The members' own imports, each module's a range of the program's, in module order and so in the
            // program's: the component's imports alone, never every import once per component (003-05-2's AL2 sweep).
            core::clear(&graph->members);
            for (uint32_t at = start; at < graph->stack.count; at++)
            {
                if (!core::push(&graph->members, core::at(&graph->stack, at)))
                {
                    _refuse(resolver);
                    return;
                }
            }
            if (!core::stable_sort(core::view(&graph->members), _module_order, nullptr, resolver->allocator))
            {
                _refuse(resolver);
                return;
            }
            for (uint32_t at = 0; at < graph->members.count; at++)
            {
                uint32_t module = core::at(&graph->members, at);
                uint32_t begin_of = core::at(&graph->first_import, module);
                for (uint32_t index = begin_of; index < begin_of + core::at(&graph->import_count, module); index++)
                {
                    const import_t &import = core::at(&program->imports, index);
                    if (_is_edge(program, index) && core::at(&graph->member, import.module) && index != closing)
                    {
                        diagnostics::label(resolver->diagnostics, _path_range(program, import), core::text("in the cycle"));
                    }
                }
            }
            for (uint32_t at = start; at < graph->stack.count; at++)
            {
                core::at(&graph->member, core::at(&graph->stack, at)) = false;
            }
        }

        static void _visit_module(_resolver_t *resolver, _graph_t *graph, uint32_t module)
        {
            graph->visits++;
            core::at(&graph->index, module) = graph->visits;
            core::at(&graph->lowlink, module) = graph->visits;
            core::at(&graph->on_stack, module) = true;
            if (!core::push(&graph->stack, module) || !core::push(&graph->frames, {.module = module, .next = core::at(&graph->first_import, module)}))
            {
                _refuse(resolver);
            }
        }

        // One report per strongly connected component of the import graph that holds a cycle, a module that imports
        // itself included, as E0210's are for constants (04, 2026-10-24).
        static void _check_graph(_resolver_t *resolver)
        {
            const program_t *program = resolver->program;
            const allocator_t *allocator = resolver->allocator;
            uint32_t modules = program->modules.count;
            _graph_t graph = {
                .file_module = {.allocator = allocator},
                .first_import = {.allocator = allocator},
                .import_count = {.allocator = allocator},
                .index = {.allocator = allocator},
                .lowlink = {.allocator = allocator},
                .on_stack = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .frames = {.allocator = allocator},
                .member = {.allocator = allocator},
                .members = {.allocator = allocator},
                .visits = 0,
            };
            bool kept = core::resize(&graph.file_module, program->files.count) && core::resize(&graph.first_import, modules) && core::resize(&graph.import_count, modules) && core::resize(&graph.index, modules) &&
                        core::resize(&graph.lowlink, modules) && core::resize(&graph.on_stack, modules) && core::resize(&graph.member, modules);
            for (uint32_t module = 0; module < modules && kept; module++)
            {
                const module_t &described = core::at(&program->modules, module);
                for (uint32_t file = described.first_file; file < described.first_file + described.file_count; file++)
                {
                    core::at(&graph.file_module, file) = module;
                }
            }
            for (uint32_t index = program->imports.count; index > 0 && kept; index--)
            {
                uint32_t module = core::at(&graph.file_module, core::at(&program->imports, index - 1).file);
                core::at(&graph.first_import, module) = index - 1;
                core::at(&graph.import_count, module)++;
            }
            for (uint32_t root = 0; root < modules && kept && !resolver->refused; root++)
            {
                if (core::at(&graph.index, root) != 0)
                {
                    continue;
                }
                _visit_module(resolver, &graph, root);
                while (graph.frames.count > 0 && !resolver->refused)
                {
                    _graph_frame_t &frame = core::at(&graph.frames, graph.frames.count - 1);
                    uint32_t current = frame.module;
                    uint32_t end = core::at(&graph.first_import, current) + core::at(&graph.import_count, current);
                    if (frame.next < end)
                    {
                        uint32_t edge = frame.next;
                        frame.next++;
                        if (!_is_edge(program, edge))
                        {
                            continue;
                        }
                        uint32_t target = core::at(&program->imports, edge).module;
                        if (core::at(&graph.index, target) == 0)
                        {
                            _visit_module(resolver, &graph, target);
                        }
                        else if (core::at(&graph.on_stack, target))
                        {
                            uint32_t &lowlink = core::at(&graph.lowlink, current);
                            lowlink = core::at(&graph.index, target) < lowlink ? core::at(&graph.index, target) : lowlink;
                        }
                        continue;
                    }
                    graph.frames.count--;
                    uint32_t lowlink = core::at(&graph.lowlink, current);
                    if (lowlink == core::at(&graph.index, current))
                    {
                        uint32_t start = graph.stack.count;
                        while (start > 0 && core::at(&graph.stack, start - 1) != current)
                        {
                            start--;
                        }
                        start--;
                        bool cycle = graph.stack.count - start > 1;
                        for (uint32_t index = core::at(&graph.first_import, current); index < end && !cycle; index++)
                        {
                            cycle = _is_edge(program, index) && core::at(&program->imports, index).module == current;
                        }
                        if (cycle)
                        {
                            _report_cycle(resolver, &graph, start);
                        }
                        for (uint32_t at = start; at < graph.stack.count; at++)
                        {
                            core::at(&graph.on_stack, core::at(&graph.stack, at)) = false;
                        }
                        graph.stack.count = start;
                    }
                    if (graph.frames.count > 0)
                    {
                        uint32_t &parent = core::at(&graph.lowlink, core::at(&graph.frames, graph.frames.count - 1).module);
                        parent = lowlink < parent ? lowlink : parent;
                    }
                }
            }
            if (!kept)
            {
                _refuse(resolver);
            }
            core::destroy(&graph.file_module);
            core::destroy(&graph.first_import);
            core::destroy(&graph.import_count);
            core::destroy(&graph.index);
            core::destroy(&graph.lowlink);
            core::destroy(&graph.on_stack);
            core::destroy(&graph.stack);
            core::destroy(&graph.frames);
            core::destroy(&graph.member);
            core::destroy(&graph.members);
        }

        // ---- resolve() ----------------------------------------------------------------------------------------------

        bool resolve(const resolver_source_t &source, core::string_view_t root, source::registry_t *registry, core::interner_t *interner, diagnostics::list_t *diagnostics, program_t *program, const resolve_options_t &options)
        {
            const allocator_t *allocator = program->allocator;
            program->modules.allocator = allocator;
            program->files.allocator = allocator;
            program->imports.allocator = allocator;
            program->trees.allocator = allocator;
            program->sibling_directories.allocator = allocator;
            program->sibling_files.allocator = allocator;
            program->_paths.parent = allocator;
            program->source = source;
            _resolver_t resolver = {
                .source = &source,
                .registry = registry,
                .interner = interner,
                .diagnostics = diagnostics,
                .program = program,
                .allocator = allocator,
                .map_seed = options.map_seed,
                .refused = false,
                .found = {.allocator = allocator},
                .reads = {.allocator = allocator},
                .answers = {.allocator = allocator},
                .imports = {.allocator = allocator},
                .by_path = {.allocator = allocator, .seed = options.map_seed},
                .by_file = {.allocator = allocator, .seed = options.map_seed},
                .listings = {.allocator = allocator, .seed = options.map_seed},
                .listed = {.allocator = allocator},
                .dotted = {.bytes = {.allocator = allocator}},
                .text = {.bytes = {.allocator = allocator}},
            };
            // The root module is its file, named by the file's path: `main.pyco` is `main`, so an import of `main`
            // reaches it.
            core::string_builder_t *dotted = &resolver.dotted;
            core::string_view_t stem = core::ends_with(root, core::text(".pyco")) ? core::slice(root, 0, root.length - 5) : root;
            for (uint32_t at = 0; at < stem.length; at++)
            {
                if (!core::append_byte(dotted, stem.data[at] == '/' ? '.' : stem.data[at]))
                {
                    _refuse(&resolver);
                }
            }
            core::string_view_t root_path = _keep(&resolver, core::view(dotted));
            uint32_t root_module = _found_module(&resolver, root_path, false);
            _take_file(&resolver, root, root_module);
            _answer(&resolver, root_path, {.kind = import_kind_t::module, .found = root_module, .path = root});
            bool read = true;
            for (uint32_t next = 0; next < resolver.reads.count && read && !resolver.refused; next++)
            {
                read = _read(&resolver, next);
            }
            if (read && !resolver.refused)
            {
                _assemble(&resolver);
            }
            if (read && !resolver.refused)
            {
                _report_answers(&resolver);
                _check_graph(&resolver);
                _list_siblings(&resolver);
            }
            core::destroy(&resolver.found);
            core::destroy(&resolver.reads);
            core::destroy(&resolver.answers);
            core::destroy(&resolver.imports);
            core::destroy(&resolver.by_path);
            core::destroy(&resolver.by_file);
            core::destroy(&resolver.listings);
            core::destroy(&resolver.listed);
            core::destroy(&resolver.dotted);
            core::destroy(&resolver.text);
            return read && !resolver.refused;
        }
    } // namespace semantic
} // namespace pyco_script
