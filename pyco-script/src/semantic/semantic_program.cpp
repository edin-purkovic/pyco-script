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

        symbol_t symbol_of(const model_t *model, uint32_t file, uint32_t node)
        {
            return core::at(&core::at(&model->files, file).symbols, node);
        }

        type_t type_of(const model_t *model, uint32_t file, uint32_t node)
        {
            return core::at(&core::at(&model->files, file).types, node);
        }

        value_t value_of(const model_t *model, uint32_t file, uint32_t node)
        {
            return core::at(&core::at(&model->files, file).values, node);
        }

        resolution_t resolution_of(const model_t *model, uint32_t file, uint32_t node)
        {
            return core::at(&core::at(&model->files, file).resolutions, node);
        }

        value_t prefix_of(const model_t *model, uint32_t file, uint32_t node)
        {
            const value_t *found = core::find(&core::at(&model->files, file).prefixes, node);
            return found ? *found : value_t{0};
        }

        type_t wrapped_of(const model_t *model, uint32_t file, uint32_t node)
        {
            const type_t *found = core::find(&core::at(&model->files, file).wraps, node);
            return found ? *found : TYPE_NONE;
        }

        converted_t converted_of(const model_t *model, uint32_t file, uint32_t node)
        {
            const converted_t *found = core::find(&core::at(&model->files, file).conversions, node);
            return found ? *found : converted_t{.type = TYPE_NONE, .value = {0}, .interface = TYPE_NONE};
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
            core::destroy(&model->string_bytes);
            for (uint32_t file = 0; file < model->files.count; file++)
            {
                file_model_t &side = core::at(&model->files, file);
                core::destroy(&side.symbols);
                core::destroy(&side.types);
                core::destroy(&side.values);
                core::destroy(&side.resolutions);
                core::destroy(&side.prefixes);
                core::destroy(&side.wraps);
                core::destroy(&side.conversions);
            }
            core::destroy(&model->files);
        }
    } // namespace semantic
} // namespace pyco_script
