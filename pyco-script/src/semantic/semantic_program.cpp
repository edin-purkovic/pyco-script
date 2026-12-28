// semantic/semantic_program.cpp - what the checker reads and what it gives (semantic.h): programs built by hand and
// their lifetime (resolver.cpp builds them from a source), the model's accessors and its lifetime, and the list of
// features beyond M3's subset (features.inc).

#include "semantic.h"

namespace pyco_script
{
    namespace semantic
    {
        // ---- features -----------------------------------------------------------------------------------------------

        struct _feature_row_t
        {
            const char *name;
            uint32_t chapter;
            const char *milestone;
        };

        static const _feature_row_t FEATURES[] = {
            {"none", 0, ""},
#define PYCO_SCRIPT_FEATURE(name, chapter, milestone) {#name, chapter, milestone},
#include "features.inc"
#undef PYCO_SCRIPT_FEATURE
        };

        uint32_t feature_count()
        {
            return PYCO_SCRIPT_COUNT_OF(FEATURES) - 1;
        }

        feature_t feature_at(uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < feature_count(), "a feature of the list");
            return static_cast<feature_t>(index + 1);
        }

        core::string_view_t feature_name(feature_t feature)
        {
            return core::text(FEATURES[static_cast<uint32_t>(feature)].name);
        }

        uint32_t feature_chapter(feature_t feature)
        {
            return FEATURES[static_cast<uint32_t>(feature)].chapter;
        }

        core::string_view_t feature_milestone(feature_t feature)
        {
            return core::text(FEATURES[static_cast<uint32_t>(feature)].milestone);
        }

        bool feature_from_name(core::string_view_t name, feature_t *feature)
        {
            for (uint32_t index = 1; index < PYCO_SCRIPT_COUNT_OF(FEATURES); index++)
            {
                if (core::equal(name, core::text(FEATURES[index].name)))
                {
                    *feature = static_cast<feature_t>(index);
                    return true;
                }
            }
            return false;
        }

        // ---- programs -----------------------------------------------------------------------------------------------

        bool add_module(program_t *program, core::string_view_t path, uint32_t *module)
        {
            program->modules.allocator = program->allocator;
            program->files.allocator = program->allocator;
            if (!core::push(&program->modules, {.path = path, .first_file = program->files.count, .file_count = 0, .siblings = 0}))
            {
                return false;
            }
            *module = program->modules.count - 1;
            return true;
        }

        bool add_file(program_t *program, const syntax::tree_t *tree)
        {
            PYCO_SCRIPT_ASSERT(program->modules.count > 0, "a file belongs to the module added before it");
            if (!core::push(&program->files, tree))
            {
                return false;
            }
            core::at(&program->modules, program->modules.count - 1).file_count++;
            program->annotated = program->annotated || tree->annotated;
            return true;
        }

        void destroy(program_t *program)
        {
            for (uint32_t tree = 0; tree < program->trees.count; tree++)
            {
                syntax::destroy(&core::at(&program->trees, tree));
            }
            core::destroy(&program->trees);
            core::destroy(&program->modules);
            core::destroy(&program->files);
            core::destroy(&program->imports);
            core::destroy(&program->sibling_directories);
            core::destroy(&program->sibling_files);
            core::destroy(&program->_paths);
        }

        // ---- the model ----------------------------------------------------------------------------------------------

        // The table `file` names: a file's own, or past the files an instance's (plans/006-abstraction 03 R3), and the
        // node's place in it; a node outside an instance's is its file's, at its own place.
        static const file_model_t &_table(const model_t *model, uint32_t file, uint32_t node, uint32_t *place)
        {
            const file_model_t &table = file < model->files.count ? core::at(&model->files, file) : instance_table(model, file - model->files.count);
            if (node >= table.first_node && node - table.first_node < table.symbols.count)
            {
                *place = node - table.first_node;
                return table;
            }
            *place = node;
            return core::at(&model->files, table.file);
        }

        const file_model_t &instance_table(const model_t *model, uint32_t index)
        {
            if (model->instance_boxes == nullptr)
            {
                return core::at(&model->instance_tables, index);
            }
            // Lent to a run: a box is null only for an instance asked for and not yet checked, and a run reads only
            // the instances its closure reached, each checked before it runs (`_closure_reached`).
            const file_model_t *box = core::at(model->instance_boxes, index);
            PYCO_SCRIPT_ASSERT(box != nullptr, "an instance a run reads is checked, its table made");
            return *box;
        }

        symbol_t symbol_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            return core::at(&_table(model, file, node, &place).symbols, place);
        }

        type_t type_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            return core::at(&_table(model, file, node, &place).types, place);
        }

        value_t value_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            return core::at(&_table(model, file, node, &place).values, place);
        }

        resolution_t resolution_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            return core::at(&_table(model, file, node, &place).resolutions, place);
        }

        value_t prefix_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            const value_t *found = core::find(&_table(model, file, node, &place).prefixes, node);
            return found ? *found : value_t{0};
        }

        type_t wrapped_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            const type_t *found = core::find(&_table(model, file, node, &place).wraps, node);
            return found ? *found : TYPE_NONE;
        }

        converted_t converted_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            const converted_t *found = core::find(&_table(model, file, node, &place).conversions, node);
            return found ? *found : converted_t{.type = TYPE_NONE, .value = {0}, .interface = TYPE_NONE};
        }

        type_t cast_of(const model_t *model, uint32_t file, uint32_t node)
        {
            uint32_t place = 0;
            const type_t *found = core::find(&_table(model, file, node, &place).casts, node);
            return found ? *found : TYPE_NONE;
        }

        uint32_t run_expression(const syntax::tree_t *tree, const symbol_row_t &constant)
        {
            return is_nameless(constant.kind) ? place_of(constant).node : syntax::child(tree, place_of(constant).node, syntax::child_count(tree, place_of(constant).node) - 1);
        }

        const symbol_row_t &symbol(const model_t *model, symbol_t symbol)
        {
            return core::at(&model->symbols, symbol._value);
        }

        const constant_t &constant(const model_t *model, value_t value)
        {
            return core::at(&model->constants, value._value);
        }

        bool joined_string_fits(uint64_t first, uint64_t second)
        {
            return first + second < (uint64_t{1} << 31);
        }

        core::string_view_t string_constant(const model_t *model, value_t value)
        {
            uint64_t bits = constant(model, value).bits;
            return {.data = reinterpret_cast<const char *>(model->string_bytes.data) + (bits >> 32), .length = static_cast<uint32_t>(bits & 0xffffffffu)};
        }

        value_t member(const model_t *model, value_t value, uint32_t index)
        {
            return core::at(&model->members, static_cast<uint32_t>(constant(model, value).bits) + index);
        }

        uint32_t path_name(const syntax::tree_t *tree, uint32_t node, uint32_t end)
        {
            uint32_t name = node;
            if (syntax::kind(core::at(&tree->nodes, node)) == syntax::node_kind_t::postfix)
            {
                for (uint32_t index = 1; index < end; index++)
                {
                    const syntax::node_t &suffix = core::at(&tree->nodes, syntax::child(tree, node, index));
                    bool plain = syntax::kind(suffix) == syntax::node_kind_t::selector && syntax::kind(core::at(&tree->tokens.tokens, suffix.first_token)) == syntax::token_kind_t::dot;
                    if (!plain && syntax::kind(suffix) != syntax::node_kind_t::bracket)
                    {
                        return 0;
                    }
                }
                name = syntax::child(tree, node, 0);
            }
            syntax::node_kind_t kind = syntax::kind(core::at(&tree->nodes, name));
            return kind == syntax::node_kind_t::name || kind == syntax::node_kind_t::receiver ? name : 0;
        }

        uint32_t array_length(const model_t *model, value_t value)
        {
            return static_cast<uint32_t>(constant(model, value).bits >> 32);
        }

        uint32_t field_index(const model_t *model, symbol_t field)
        {
            const symbol_row_t &row = symbol(model, field);
            PYCO_SCRIPT_ASSERT(row.kind == symbol_kind_t::field, "a field");
            return field._value - row.target._value - 1;
        }

        void destroy(model_t *model)
        {
            core::destroy(&model->types.rows);
            core::destroy(&model->types.operands);
            core::destroy(&model->types._by_hash);
            core::destroy(&model->types._same_hash);
            core::destroy(&model->types.names);
            core::destroy(&model->symbols);
            core::destroy(&model->constants);
            core::destroy(&model->members);
            core::destroy(&model->captures);
            core::destroy(&model->built_in_values);
            core::destroy(&model->conversions);
            core::destroy(&model->conversion_methods);
            core::destroy(&model->constraint_interfaces);
            core::destroy(&model->string_bytes);
            core::destroy(&model->layout_words);
            core::destroy(&model->annotations);
            core::destroy(&model->annotation_types);
            for (uint32_t table = 0; table < model->files.count + model->instance_tables.count; table++)
            {
                file_model_t &side = table < model->files.count ? core::at(&model->files, table) : core::at(&model->instance_tables, table - model->files.count);
                core::destroy(&side.symbols);
                core::destroy(&side.types);
                core::destroy(&side.values);
                core::destroy(&side.resolutions);
                core::destroy(&side.prefixes);
                core::destroy(&side.wraps);
                core::destroy(&side.conversions);
                core::destroy(&side.casts);
            }
            core::destroy(&model->files);
            core::destroy(&model->instance_tables);
            core::destroy(&model->instance_names);
        }
    } // namespace semantic
} // namespace pyco_script
