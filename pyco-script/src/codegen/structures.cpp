// codegen/structures.cpp - the program's structs in bytecode (plans/005-data 01 R6, R17): each IR struct type's record,
// made on demand with every record it holds by value before it, so the records come in containment order, but an
// array's record before its element's where the element has none yet (06 R25: a type that holds an array of itself
// closes its cycle through the array), the element set into it once made; its layout and its fields' offsets by the
// runtime's one layout routine, which the loader lays the records out with again; a struct
// constant's bytes, laid out by its record with its padding zero (AQ67); the signatures' bytecode forms (01-2 design
// §2); and a function's slots, declared in the order the verifier numbers them. Nothing recurses (K3): the records'
// containment and a constant's leaves are walked with explicit stacks.

#include "generator.h"

namespace pyco_script
{
    namespace codegen
    {
        // The bytecode's record kind of an IR structure's kind, every kind named, no default (AQ295): a kind added is a
        // compile error here, never a structure record. A payload is a struct's record (005/03 R9).
        static bytecode::record_kind_t _record_kind_of(ir::structure_kind_t kind)
        {
            switch (kind)
            {
            case ir::structure_kind_t::structure:
            case ir::structure_kind_t::payload:
                return bytecode::record_kind_t::structure;
            case ir::structure_kind_t::enumeration:
                return bytecode::record_kind_t::enumeration;
            case ir::structure_kind_t::optional:
                return bytecode::record_kind_t::optional;
            case ir::structure_kind_t::string:
                return bytecode::record_kind_t::string;
            case ir::structure_kind_t::array:
                return bytecode::record_kind_t::array;
            case ir::structure_kind_t::fixed:
                return bytecode::record_kind_t::fixed;
            case ir::structure_kind_t::map:
                return bytecode::record_kind_t::map;
            case ir::structure_kind_t::span:
                return bytecode::record_kind_t::span;
            case ir::structure_kind_t::vector:
                return bytecode::record_kind_t::vector;
            case ir::structure_kind_t::quaternion:
                return bytecode::record_kind_t::quaternion;
            case ir::structure_kind_t::matrix:
                return bytecode::record_kind_t::matrix;
            case ir::structure_kind_t::function:
                return bytecode::record_kind_t::function;
            case ir::structure_kind_t::interface:
                return bytecode::record_kind_t::interface;
            }
            return bytecode::record_kind_t::structure;
        }

        static uint32_t _structure_index(ir::type_t type)
        {
            return type._value - ir::TYPE_COUNT;
        }

        static bytecode::layout_t _field_layout(const _function_state_t *state, ir::type_t type)
        {
            return ir::is_structure(type) ? state->structure_layouts.data[_structure_index(type)] : bytecode::scalar_layout(type_of(type));
        }

        // A fill's mark that its record is a map's, whose value it sets, not an array's element (07 R12).
        constexpr uint64_t _MAP_FILL = uint64_t{1} << 63;

        bool _record_of(_function_state_t *state, ir::type_t type, uint32_t *record)
        {
            const ir::program_t *ir = state->ir;
            uint32_t index = _structure_index(type);
            if (state->structure_records.data[index] != _NONE)
            {
                *record = state->structure_records.data[index];
                return true;
            }
            // The struct and every struct it holds by value without a record yet, each made once all its fields'
            // records are: a field's record always comes before its own (R6). A map's waits on its key alone and is
            // made as an array's is (07 R12). An array's record waits on nothing (06
            // R25): it is made as soon as it is reached, its element's word 0 when the element has no record yet, the
            // element then made next and set into it (`record_fills`); so the walk follows by-value edges alone, which
            // the checker holds acyclic, and a type that holds an array of itself, whatever stands between the array
            // and the struct (an optional, an enum, a fixed array), ends at the array, whose record comes first, as
            // the verifier allows an array's alone.
            core::clear(&state->record_stack);
            core::clear(&state->record_fills);
            if (!core::push(&state->record_stack, index))
            {
                return false;
            }
            while (state->record_stack.count > 0)
            {
                uint32_t top = state->record_stack.data[state->record_stack.count - 1];
                if (state->structure_records.data[top] != _NONE)
                {
                    state->record_stack.count--;
                    continue;
                }
                const ir::structure_t &row = ir->structures.data[top];
                if (row.kind == ir::structure_kind_t::array)
                {
                    // One word, a level deep whatever its element, as lay_out_records places an array (005/06 R1, R25);
                    // its one field, its element, no place in it.
                    ir::type_t element = ir->fields.data[row.first_field];
                    bool later = ir::is_structure(element) && state->structure_records.data[_structure_index(element)] == _NONE;
                    uint32_t word = later ? 0 : (ir::is_structure(element) ? bytecode::RECORD_BASE + state->structure_records.data[_structure_index(element)] : static_cast<uint32_t>(type_of(element)));
                    uint32_t added = 0;
                    bytecode::built_t built = bytecode::add_record(state->builder, bytecode::record_kind_t::array, {.data = &word, .count = 1}, &added);
                    if (built != bytecode::built_t::kept)
                    {
                        state->records_past = built == bytecode::built_t::limited;
                        return false;
                    }
                    state->structure_records.data[top] = added;
                    state->structure_layouts.data[top] = {.size = 8, .alignment = 8, .depth = 1};
                    state->field_offsets.data[row.first_field] = 0;
                    PYCO_SCRIPT_ASSERT(ir->structures.data[top].bytes == 8 && ir->structures.data[top].alignment == 8, "the IR's layout of an array, codegen's");
                    state->record_stack.count--;
                    if (later && (!core::push(&state->record_fills, uint64_t{added} << 32 | _structure_index(element)) || !core::push(&state->record_stack, _structure_index(element))))
                    {
                        return false;
                    }
                    continue;
                }
                if (row.kind == ir::structure_kind_t::function)
                {
                    // A function value's record (006/01 R1, R3): its signature's struct records first, then its
                    // signature, then the one record of that signature.
                    const ir::signature_t &signature = ir->signatures.data[row.signature];
                    bool pending = false;
                    for (uint32_t at = 0; at < signature.parameter_count + signature.result_count && !pending; at++)
                    {
                        ir::type_t held = ir->types.data[signature.first_type + at];
                        if (ir::is_structure(held) && state->structure_records.data[_structure_index(held)] == _NONE)
                        {
                            pending = true;
                            if (!core::push(&state->record_stack, _structure_index(held)))
                            {
                                return false;
                            }
                        }
                    }
                    if (pending)
                    {
                        continue;
                    }
                    uint32_t made = 0;
                    uint32_t added = 0;
                    if (!_bytecode_signature(state, row.signature, &made))
                    {
                        return false;
                    }
                    bytecode::built_t built = bytecode::add_function_record(state->builder, made, &added);
                    if (built != bytecode::built_t::kept)
                    {
                        state->records_past = built == bytecode::built_t::limited;
                        return false;
                    }
                    state->structure_records.data[top] = added;
                    state->structure_layouts.data[top] = {.size = 16, .alignment = 8, .depth = 1};
                    state->record_stack.count--;
                    continue;
                }
                if (row.kind == ir::structure_kind_t::map)
                {
                    // One word as an array is (005/07 R12, R25): its key's record first, since a key holds no map of
                    // its own type (R3) and the verifier asks an earlier key; its value's may come later, its word 0
                    // until it is made and set into it (`record_fills`, the map's mark the fill's top bit).
                    ir::type_t key = ir->fields.data[row.first_field];
                    ir::type_t value = ir->fields.data[row.first_field + 1];
                    if (ir::is_structure(key) && state->structure_records.data[_structure_index(key)] == _NONE)
                    {
                        if (!core::push(&state->record_stack, _structure_index(key)))
                        {
                            return false;
                        }
                        continue;
                    }
                    bool later = ir::is_structure(value) && state->structure_records.data[_structure_index(value)] == _NONE;
                    const uint32_t words[2] = {ir::is_structure(key) ? bytecode::RECORD_BASE + state->structure_records.data[_structure_index(key)] : static_cast<uint32_t>(type_of(key)),
                                               later ? 0 : (ir::is_structure(value) ? bytecode::RECORD_BASE + state->structure_records.data[_structure_index(value)] : static_cast<uint32_t>(type_of(value)))};
                    uint32_t added = 0;
                    bytecode::built_t built = bytecode::add_record(state->builder, bytecode::record_kind_t::map, {.data = words, .count = 2}, &added);
                    if (built != bytecode::built_t::kept)
                    {
                        state->records_past = built == bytecode::built_t::limited;
                        return false;
                    }
                    state->structure_records.data[top] = added;
                    state->structure_layouts.data[top] = {.size = 8, .alignment = 8, .depth = 1};
                    state->field_offsets.data[row.first_field] = 0;
                    state->field_offsets.data[row.first_field + 1] = 0;
                    state->record_stack.count--;
                    if (later && (!core::push(&state->record_fills, _MAP_FILL | uint64_t{added} << 32 | _structure_index(value)) || !core::push(&state->record_stack, _structure_index(value))))
                    {
                        return false;
                    }
                    continue;
                }
                bool pending = false;
                for (uint32_t &field = state->record_waited.data[top]; field < row.field_count && !pending; field += pending ? 0 : 1)
                {
                    ir::type_t field_type = ir->fields.data[row.first_field + field];
                    if (ir::is_structure(field_type) && state->structure_records.data[_structure_index(field_type)] == _NONE)
                    {
                        pending = true;
                        // A struct is pushed at most once by a field, since the edges followed are by value and
                        // acyclic, and at most once by each array made before it, so the stack never passes twice the
                        // table: a walk that does has gone round a cycle.
                        PYCO_SCRIPT_ASSERT(state->record_stack.count <= 2 * ir->structures.count + 1, "the records' walk within twice the table (06 R25: an array waits on no element)");
                        if (!core::push(&state->record_stack, _structure_index(field_type)))
                        {
                            return false;
                        }
                    }
                }
                if (pending)
                {
                    continue;
                }
                core::clear(&state->record_words);
                core::clear(&state->record_layouts);
                // An enum's record lists its cases' payloads, its tag the IR's field 0, which no record field holds
                // (005/03 R9, C6): each payload's own record, made once, so no other case or enum lists it. An
                // optional's lists its `some` payload alone, its presence the IR's field 1, which no record field
                // holds either (005/04 R5).
                bool enumeration = row.kind == ir::structure_kind_t::enumeration;
                bool optional = row.kind == ir::structure_kind_t::optional;
                for (uint32_t field = enumeration ? 1 : 0; field < (optional ? 1 : row.field_count); field++)
                {
                    ir::type_t field_type = ir->fields.data[row.first_field + field];
                    uint32_t word = ir::is_structure(field_type) ? bytecode::RECORD_BASE + state->structure_records.data[_structure_index(field_type)] : static_cast<uint32_t>(type_of(field_type));
                    if (!core::push(&state->record_words, word) || !core::push(&state->record_layouts, _field_layout(state, field_type)))
                    {
                        return false;
                    }
                }
                uint32_t added = 0;
                bool fixed = row.kind == ir::structure_kind_t::fixed;
                // A map's record (005/07 R1): its key's and its value's type words, both made before it. A span's
                // (R23): its element's type word, made before it.
                bytecode::record_kind_t kind = _record_kind_of(row.kind);
                // A fixed array's record (005/06 R2): its element's type word and its length.
                // A struct's whose layout is given with its words (plans/007-boundary 01 H5).
                core::view_t<const uint32_t> words = {.data = state->record_words.data, .count = state->record_words.count};
                core::view_t<const uint32_t> given = ir::given_layout(ir, row);
                bytecode::built_t built = fixed ? bytecode::add_fixed_record(state->builder, state->record_words.data[0], row.length, &added)
                                          : given.count > 0 ? bytecode::add_declared_record(state->builder, words, given, &added)
                                                            : bytecode::add_record(state->builder, kind, words, &added);
                if (built != bytecode::built_t::kept)
                {
                    state->records_past = built == bytecode::built_t::limited;
                    return false;
                }
                state->structure_records.data[top] = added;
                // Laid out as the loader's lay_out_records places each kind, every kind named, no default (AQ295).
                switch (kind)
                {
                case bytecode::record_kind_t::enumeration:
                {
                    // Its tag at 0 and every payload at the union's offset, as the loader's lay_out_records places
                    // them.
                    uint64_t offset = 0;
                    state->structure_layouts.data[top] = bytecode::lay_out_enumeration({.data = state->record_layouts.data, .count = state->record_layouts.count}, &offset);
                    state->field_offsets.data[row.first_field] = 0;
                    for (uint32_t field = 1; field < row.field_count; field++)
                    {
                        state->field_offsets.data[row.first_field + field] = offset;
                    }
                    break;
                }
                case bytecode::record_kind_t::string:
                case bytecode::record_kind_t::array:
                    // One word, as the loader's lay_out_records places a string (005/05 R1); an array's is made above.
                    state->structure_layouts.data[top] = {.size = 8, .alignment = 8, .depth = 1};
                    break;
                case bytecode::record_kind_t::map:
                    // One word, as lay_out_records places a map (005/07 R1); its key's and value's fields at 0, no
                    // place in it.
                    state->structure_layouts.data[top] = {.size = 8, .alignment = 8, .depth = 1};
                    state->field_offsets.data[row.first_field] = 0;
                    state->field_offsets.data[row.first_field + 1] = 0;
                    break;
                case bytecode::record_kind_t::span:
                    // Two words, its first element's address, then its length and its element's size, as
                    // lay_out_records places a span (R23, R28); its one field, its element, at 0, no place in it.
                    state->structure_layouts.data[top] = {.size = 16, .alignment = 8, .depth = 1};
                    state->field_offsets.data[row.first_field] = 0;
                    break;
                case bytecode::record_kind_t::function:
                    // Made above by its signature (006/01 R1), never here.
                    PYCO_SCRIPT_ASSERT(false, "a function value's record is its signature's");
                    state->structure_layouts.data[top] = {.size = 16, .alignment = 8, .depth = 1};
                    break;
                case bytecode::record_kind_t::interface:
                    // Made first by `_intern_interfaces` (006/02 R3), never here.
                    PYCO_SCRIPT_ASSERT(false, "an interface's record is made before any other");
                    state->structure_layouts.data[top] = {.size = 16, .alignment = 8, .depth = 1};
                    break;
                case bytecode::record_kind_t::fixed:
                    // Its elements from 0, as lay_out_records places a fixed array (005/06 R2); its one field, its
                    // element, at 0.
                    state->structure_layouts.data[top] = bytecode::lay_out_fixed(state->record_layouts.data[0], row.length);
                    state->field_offsets.data[row.first_field] = 0;
                    break;
                case bytecode::record_kind_t::optional:
                {
                    // Its payload at 0 and its presence byte after it, as the loader's lay_out_records places them.
                    uint64_t presence = 0;
                    state->structure_layouts.data[top] = bytecode::lay_out_optional(state->record_layouts.data[0], &presence);
                    state->field_offsets.data[row.first_field + ir::OPTIONAL_PAYLOAD] = 0;
                    state->field_offsets.data[row.first_field + ir::OPTIONAL_PRESENCE] = presence;
                    break;
                }
                case bytecode::record_kind_t::structure:
                case bytecode::record_kind_t::vector:
                case bytecode::record_kind_t::quaternion:
                case bytecode::record_kind_t::matrix:
                    state->structure_layouts.data[top] = bytecode::lay_out({.data = state->record_layouts.data, .count = state->record_layouts.count}, state->field_offsets.data + row.first_field);
                    if (given.count > 0)
                    {
                        state->structure_layouts.data[top].size = given.data[0];
                        state->structure_layouts.data[top].alignment = given.data[1];
                    }
                    for (uint32_t word = bytecode::DECLARED_LAYOUT_WORDS; word < given.count; word++)
                    {
                        state->field_offsets.data[row.first_field + word - bytecode::DECLARED_LAYOUT_WORDS] = given.data[word];
                    }
                    break;
                }
                // The IR lays its structures out by the same rules, which a constant's nodes are decided by (005/06
                // R36).
                PYCO_SCRIPT_ASSERT(state->structure_layouts.data[top].size == ir->structures.data[top].bytes && state->structure_layouts.data[top].alignment == ir->structures.data[top].alignment, "the IR's layout of a structure, codegen's");
                state->record_stack.count--;
            }
            // The arrays and maps made before their elements' and values' records, each filled with its own now (R25,
            // 07 R12).
            for (uint32_t fill = 0; fill < state->record_fills.count; fill++)
            {
                uint64_t entry = state->record_fills.data[fill];
                uint32_t held = state->structure_records.data[static_cast<uint32_t>(entry)];
                uint32_t made = static_cast<uint32_t>((entry & ~_MAP_FILL) >> 32);
                PYCO_SCRIPT_ASSERT(held != _NONE, "an array's element's or a map's value's record, made on the walk that made the array's or the map's");
                if ((entry & _MAP_FILL) != 0)
                {
                    bytecode::set_map_value(state->builder, made, bytecode::RECORD_BASE + held);
                }
                else
                {
                    bytecode::set_array_element(state->builder, made, bytecode::RECORD_BASE + held);
                }
            }
            *record = state->structure_records.data[index];
            return true;
        }

        bytecode::layout_t _layout_of(const _function_state_t *state, ir::type_t type)
        {
            return _field_layout(state, type);
        }

        uint64_t _path_offset(const _function_state_t *state, const ir::access_t &access)
        {
            const ir::program_t *ir = state->ir;
            ir::type_t type = state->function->slots.data[access.slot].type;
            uint64_t offset = 0;
            for (uint32_t index = 0; index < access.index_count; index++)
            {
                uint32_t field = ir->structures.data[_structure_index(type)].first_field + state->function->path.data[access.first_index + index];
                offset += state->field_offsets.data[field];
                type = ir->fields.data[field];
            }
            return offset;
        }

        uint32_t _payload_offset(const _function_state_t *state, ir::type_t enumeration, uint32_t which)
        {
            return static_cast<uint32_t>(state->field_offsets.data[state->ir->structures.data[_structure_index(enumeration)].first_field + 1 + which]);
        }

        bytecode::case_load_t _case_load(const _function_state_t *state, uint32_t binding, const ir::access_t &loaded)
        {
            const ir::instruction_t &binds = state->function->instructions.data[binding];
            const ir::access_t &held = state->function->accesses.data[binds.first_access + 1];
            uint32_t leaf = 0;
            const uint64_t field = _payload_offset(state, ir::access_type(state->ir, state->function, held, &leaf), binds.immediate) + _path_offset(state, loaded);
            const uint64_t place = _path_offset(state, held);
            const uint64_t past = UINT32_MAX - 3; // further than any row's word reaches
            return {.which = binds.immediate, .place = static_cast<uint32_t>(place < past ? place : past), .field = static_cast<uint32_t>(field < past ? field : past)};
        }

        bool _field_step(const _function_state_t *state, const ir::access_t &access, ir::type_t from, uint32_t level, uint64_t *offset, uint32_t *reach, ir::type_t *reached)
        {
            const ir::program_t *ir = state->ir;
            *offset = 0;
            *reach = level;
            *reached = from;
            bool within = false; // the step's own answer, and `entered` the walk's, which may go on past the step
            bool entered = false;
            ir::type_t walked = from;
            for (uint32_t index = level; index < access.index_count; index++)
            {
                entered = entered || ir::is_optional(ir, walked);
                uint32_t field = ir->structures.data[_structure_index(walked)].first_field + state->function->path.data[access.first_index + index];
                *offset += state->field_offsets.data[field];
                walked = ir->fields.data[field];
                if (state->field_offsets.data[field] != 0 || index == level)
                {
                    *reach = index;
                    *reached = walked;
                    within = entered;
                }
            }
            return within;
        }

        ir::access_t _made_access(const _function_state_t *state, const ir::instruction_t &row, const ir::access_t &taken)
        {
            const ir::form_t form = ir::operation_info(row.opcode).form;
            // The rows that bytecode's verifier serves so: a string's comparisons are of the form of a struct's, and
            // aren't among them.
            const bool served = form == ir::form_t::vector_call || form == ir::form_t::copy || form == ir::form_t::copy_constant || form == ir::form_t::zero || form == ir::form_t::move || row.opcode == ir::opcode_t::equal_structures ||
                                row.opcode == ir::opcode_t::not_equal_structures;
            ir::access_t made = taken;
            if (!served || taken.index_count == 0)
            {
                return made;
            }
            const ir::program_t *ir = state->ir;
            ir::type_t type = state->function->slots.data[taken.slot].type;
            PYCO_SCRIPT_ASSERT(state->structure_records.data[_structure_index(type)] != _NONE, "a struct laid out before its fields' offsets are asked");
            made.index_count = 0;
            for (uint32_t step = 0; step < taken.index_count; step++)
            {
                const ir::structure_t &holder = ir->structures.data[_structure_index(type)];
                const uint32_t field = holder.first_field + state->function->path.data[taken.first_index + step];
                const bool begins = (holder.kind == ir::structure_kind_t::structure || holder.kind == ir::structure_kind_t::payload) && state->field_offsets.data[field] == 0;
                made.index_count = begins ? made.index_count : step + 1;
                type = ir->fields.data[field];
            }
            return made;
        }

        // A text type's form as bytecode holds it: its kind, its operand (a scalar's type, a record, or a distinct
        // type's base's form), its name and its children, each child's form one made before it. The two kinds are one
        // list (text_kinds.inc), so a kind's value is the same in both.
        static bytecode::text_kind_t _text_kind(ir::text_kind_t kind)
        {
            return static_cast<bytecode::text_kind_t>(static_cast<uint32_t>(kind));
        }

        static bool _form_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first < second;
        }

        static bool _default_before(const bytecode::type_default_t &first, const bytecode::type_default_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first.form < second.form || (first.form == second.form && first.field < second.field);
        }

        static bool _string_of(_function_state_t *state, uint32_t string, uint32_t *index);

        // A value the block holds for its host, of a text type, as the block names it: a string's and a struct
        // constant's by its place among the block's.
        static bool _host_value_of(_function_state_t *state, uint32_t text_type, uint64_t value, uint64_t *out)
        {
            const ir::text_type_t *text = &state->ir->text_types.data[text_type];
            while (text->kind == ir::text_kind_t::distinct)
            {
                text = &state->ir->text_types.data[text->base];
            }
            uint32_t index = 0;
            bool string = text->kind == ir::text_kind_t::string;
            bool named = string || ir::is_structure(text->type);
            bool kept = !named || (string ? _string_of(state, static_cast<uint32_t>(value), &index) : _constant_of(state, static_cast<uint32_t>(value), &index));
            *out = named ? index : value;
            return kept;
        }

        // A constant of the host's, its value as the block names it (`bytecode::host_constant_t`).
        static bool _add_host_constant(_function_state_t *state, const ir::host_constant_t &row)
        {
            const ir::program_t *ir = state->ir;
            bytecode::host_constant_t made = {.name = {.data = ir->host_names.data + row.name_first, .length = row.name_length}, .form = 0, .value = 0};
            return _text_form_of(state, row.text_type, &made.form) && _host_value_of(state, row.text_type, row.value, &made.value) && bytecode::add_host_constant(state->builder, made);
        }

        // The forms of a signature's values, a run of `texts` from `first`: a parameter's each, then a declared
        // result's.
        static bool _forms_of(_function_state_t *state, const core::array_t<uint32_t> &texts, uint32_t first, const ir::signature_t &signature, core::array_t<uint32_t> *forms)
        {
            bool kept = true;
            for (uint32_t at = 0; at < signature.parameter_count + signature.result_count - signature.write_back_count && kept; at++)
            {
                uint32_t form = 0;
                kept = _text_form_of(state, texts.data[first + at], &form) && core::push(forms, form);
            }
            return kept;
        }

        // The functions a host can call, each with its values' forms, and the root module's path (007-boundary 03-2).
        static bool _add_callables(_function_state_t *state)
        {
            const ir::program_t *ir = state->ir;
            core::array_t<uint32_t> forms = {.allocator = state->allocator};
            bool kept = bytecode::set_root_path(state->builder, {.data = ir->root_path.data, .length = ir->root_path.count});
            for (uint32_t index = 0; index < ir->functions.count && kept; index++)
            {
                const ir::function_t &function = ir->functions.data[index];
                // One with captures has a parameter more than a source gives it, and its caller's memory to read
                // (AQ384).
                if (function.callable && ir::captures_slot(&function) == 0 && !function.no_source)
                {
                    core::clear(&forms);
                    kept = _forms_of(state, ir->entry_texts, function.first_text, function.signature, &forms) && bytecode::add_callable(state->builder, index, {.data = forms.data, .count = forms.count});
                }
            }
            core::destroy(&forms);
            return kept;
        }

        // The defaults that structs give their own fields, by the structs' forms and then by the fields, rising (03-3).
        static bool _add_type_defaults(_function_state_t *state)
        {
            const ir::program_t *ir = state->ir;
            core::array_t<bytecode::type_default_t> rows = {.allocator = state->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < ir->type_defaults.count && kept; index++)
            {
                const ir::type_default_t &row = ir->type_defaults.data[index];
                bytecode::type_default_t made = {.form = 0, .field = row.field, .value = 0};
                uint32_t type = ir->text_children.data[ir->text_types.data[row.text_type].first_child + row.field].text_type;
                made.past = row.past;
                kept = _text_form_of(state, row.text_type, &made.form) && (row.past || _host_value_of(state, type, row.value, &made.value)) && core::push(&rows, made);
            }
            kept = kept && core::stable_sort<bytecode::type_default_t>({.data = rows.data, .count = rows.count}, _default_before, nullptr, state->allocator);
            for (uint32_t index = 0; index < rows.count && kept; index++)
            {
                kept = bytecode::add_type_default(state->builder, rows.data[index]);
            }
            core::destroy(&rows);
            return kept;
        }

        // A function of the host's, its signature and its forms as the block names them (`bytecode::host_function_t`).
        static bool _add_host_function(_function_state_t *state, const ir::host_function_t &row)
        {
            const ir::program_t *ir = state->ir;
            const char *names = ir->host_names.data + row.names_first;
            bytecode::host_function_t made = {.module = {.data = names, .length = row.module_length}, .type_form = bytecode::NO_TYPE_FORM, .name = {.data = names + row.module_length, .length = row.name_length},
                                              .signature = 0, .effect = row.effect, .forms = {}, .traps = {.data = ir->host_function_traps.data + row.first_trap, .count = row.trap_count}};
            core::array_t<uint32_t> forms = {.allocator = state->allocator};
            bool kept = _signature_made(state, row.signature, &made.signature) && (row.type_text == UINT32_MAX || _text_form_of(state, row.type_text, &made.type_form)) && _forms_of(state, ir->host_function_texts, row.first_text, row.signature, &forms);
            made.forms = {.data = forms.data, .count = forms.count};
            kept = kept && bytecode::add_host_function(state->builder, made);
            core::destroy(&forms);
            return kept;
        }

        bool _add_host_functions(_function_state_t *state, uint32_t first)
        {
            const ir::program_t *ir = state->ir;
            bool kept = true;
            for (uint32_t index = first; index < ir->host_functions.count && kept; index++)
            {
                kept = _add_host_function(state, ir->host_functions.data[index]);
            }
            for (uint32_t index = state->builder->host_traps.count / bytecode::HOST_TRAP_WORDS; index < ir->host_traps.count && kept; index++)
            {
                const ir::host_trap_t &trap = ir->host_traps.data[index];
                const char *names = ir->host_names.data + trap.names_first;
                kept = bytecode::add_host_trap(state->builder, {.module = {.data = names, .length = trap.module_length}, .name = {.data = names + trap.module_length, .length = trap.name_length}, .whole = {}});
            }
            return kept;
        }

        static bool _array_of(_function_state_t *state, uint32_t array, uint32_t *index);

        bool _add_listing(_function_state_t *state)
        {
            const bytecode::listing_t &given = state->ir->listing;
            // The IR's own but for what names a type or an array, which the block has its own numbers for.
            bytecode::listing_t made = bytecode::listing(state->allocator);
            bool kept = true;
            for (uint32_t index = 0; index < given.declarations.count && kept; index++)
            {
                bytecode::declaration_t row = given.declarations.data[index];
                const bool valued = row.kind == bytecode::declared_kind_t::constant && row.held != bytecode::NOT_LISTED;
                kept = (row.form == bytecode::NOT_LISTED || _text_form_of(state, row.form, &row.form)) && (!valued || _array_of(state, row.held, &row.held)) && core::push(&made.declarations, row);
            }
            for (uint32_t index = 0; index < given.members.count && kept; index++)
            {
                bytecode::member_t row = given.members.data[index];
                kept = (row.form == bytecode::NOT_LISTED || _text_form_of(state, row.form, &row.form)) && core::push(&made.members, row);
            }
            for (uint32_t index = 0; index < given.annotations.count && kept; index++)
            {
                bytecode::annotation_t row = given.annotations.data[index];
                kept = (row.array == bytecode::NOT_LISTED || _array_of(state, row.array, &row.array)) && core::push(&made.annotations, row);
            }
            bytecode::listing_t whole = made;
            whole.modules = given.modules;
            whole.text = given.text;
            kept = kept && bytecode::set_listing(state->builder, whole);
            bytecode::destroy(&made);
            return kept;
        }

        bool _add_host_uses(_function_state_t *state)
        {
            const ir::program_t *ir = state->ir;
            core::array_t<uint32_t> forms = {.allocator = state->allocator};
            bool kept = true;
            for (uint32_t index = 0; index < ir->host_types.count && kept; index++)
            {
                uint32_t form = 0;
                kept = _text_form_of(state, ir->host_types.data[index], &form) && core::push(&forms, form);
            }
            kept = kept && core::stable_sort<uint32_t>({.data = forms.data, .count = forms.count}, _form_before, nullptr, state->allocator);
            for (uint32_t index = 0; index < forms.count && kept; index++)
            {
                kept = bytecode::add_host_type(state->builder, forms.data[index]);
            }
            for (uint32_t index = 0; index < ir->host_constants.count && kept; index++)
            {
                kept = _add_host_constant(state, ir->host_constants.data[index]);
            }
            core::destroy(&forms);
            return kept && _add_host_functions(state, 0) && _add_callables(state) && _add_type_defaults(state);
        }

        // `text` onto the forms' walk, waited on by the type below it, or an array's element or a map's value. The walk
        // holds a type at most once in its chain and once as such an element (AQ233), so past twice the table a type
        // waits on itself with no array or map between: no source's, so the compiler's own fault, said as one in every
        // build, where the walk would never end (AQ625). False then, and when the walk's memory is refused.
        static bool _wait_on(_function_state_t *state, uint32_t text)
        {
            if (state->text_stack.count > 2 * state->ir->text_types.count)
            {
                PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("text type ")) && core::append_unsigned(state->message, text) &&
                                   core::append(state->message, core::text(" holds itself through no array's element and no map's value (AQ625)")));
                state->faulted = true;
                return false;
            }
            return core::push(&state->text_stack, text);
        }

        bool _text_form_of(_function_state_t *state, uint32_t text, uint32_t *form)
        {
            const ir::program_t *ir = state->ir;
            if (state->text_forms.data[text] != _NONE)
            {
                *form = state->text_forms.data[text];
                return true;
            }
            // The type and every type it names without a form yet, each made once all its children's are; an array
            // type's form waits on nothing (06 R25): made as soon as it is reached, its child's form 0 when the element
            // has none yet, the element's made next and set into it (`text_fills`), since an array form's element may
            // be a later form, so a type that holds an array of itself ends at the array.
            core::clear(&state->text_stack);
            core::clear(&state->text_fills);
            if (!core::push(&state->text_stack, text))
            {
                return false;
            }
            while (state->text_stack.count > 0)
            {
                uint32_t top = state->text_stack.data[state->text_stack.count - 1];
                if (state->text_forms.data[top] != _NONE)
                {
                    state->text_stack.count--;
                    continue;
                }
                const ir::text_type_t &row = ir::text_type(ir, top);
                bool array = row.kind == ir::text_kind_t::array;
                // A map's form waits on its key's alone, its value's made later when it has none yet (07 R12), as an
                // array's element's is.
                bool map = row.kind == ir::text_kind_t::map;
                uint32_t held_child = map ? 1 : 0;
                uint32_t element = array || map ? ir::text_child(ir, row, held_child).text_type : 0;
                bool later = (array || map) && state->text_forms.data[element] == _NONE;
                bool pending = false;
                bool distinct = row.kind == ir::text_kind_t::distinct;
                if (distinct && state->text_forms.data[row.base] == _NONE)
                {
                    pending = true;
                    if (!_wait_on(state, row.base))
                    {
                        return false;
                    }
                }
                for (uint32_t &child = state->text_waited.data[top]; child < (map ? held_child : row.child_count) && row.kind != ir::text_kind_t::enumeration && !array && !pending; child += pending ? 0 : 1)
                {
                    uint32_t named = ir::text_child(ir, row, child).text_type;
                    if (state->text_forms.data[named] == _NONE)
                    {
                        pending = true;
                        // Its first child without a form alone, as the records' walk takes a field, so the stack is a
                        // chain, each type waiting on the one above it, which by-value children keep acyclic; an array
                        // made pushes its element, which is made before anything below it resumes. So a type is on
                        // the stack at most once in the chain and once as an array's element, never past twice the
                        // table (AQ233: pushing every such child at once let a struct of 16 fields of one type pass
                        // it with no cycle).
                        if (!_wait_on(state, named))
                        {
                            return false;
                        }
                    }
                }
                if (pending)
                {
                    continue;
                }
                uint32_t operand = 0;
                switch (row.kind)
                {
                case ir::text_kind_t::scalar:
                case ir::text_kind_t::enumeration:
                case ir::text_kind_t::handle: // its 64 bits
                    operand = static_cast<uint32_t>(type_of(row.type));
                    break;
                case ir::text_kind_t::distinct:
                    operand = state->text_forms.data[row.base];
                    break;
                case ir::text_kind_t::string:
                case ir::text_kind_t::structure:
                case ir::text_kind_t::cases:
                case ir::text_kind_t::optional:
                case ir::text_kind_t::result:
                case ir::text_kind_t::payload:
                case ir::text_kind_t::array:
                case ir::text_kind_t::fixed:
                case ir::text_kind_t::map:
                case ir::text_kind_t::span:
                case ir::text_kind_t::vector:
                case ir::text_kind_t::interface:
                case ir::text_kind_t::function: // the function value's, whose length names its signature
                    if (!_record_of(state, row.type, &operand))
                    {
                        return false;
                    }
                    break;
                }
                core::clear(&state->text_children);
                for (uint32_t child = 0; child < row.child_count; child++)
                {
                    const ir::text_child_t &held = ir::text_child(ir, row, child);
                    bytecode::text_child_input_t made = {.name = ir::text_name(ir, held.name_first, held.name_length), .form = 0, .value = held.value};
                    made.form = row.kind == ir::text_kind_t::enumeration || (later && child == held_child) ? 0 : state->text_forms.data[held.text_type];
                    if (!core::push(&state->text_children, made))
                    {
                        return false;
                    }
                }
                uint32_t added = 0;
                bytecode::built_t built = bytecode::add_text_form(state->builder, _text_kind(row.kind), ir::text_name(ir, row.name_first, row.name_length), operand, {.data = state->text_children.data, .count = state->text_children.count}, &added);
                if (built != bytecode::built_t::kept)
                {
                    state->records_past = built == bytecode::built_t::limited;
                    return false;
                }
                state->text_forms.data[top] = added;
                state->text_stack.count--;
                if (later && (!core::push(&state->text_fills, (map ? _MAP_FILL : 0) | uint64_t{added} << 32 | element) || !_wait_on(state, element)))
                {
                    return false;
                }
            }
            // The array and map forms made before their elements' or values' forms, each filled with its own now (R25,
            // 07 R12): an array's child 0, a map's child 1.
            for (uint32_t fill = 0; fill < state->text_fills.count; fill++)
            {
                uint64_t entry = state->text_fills.data[fill];
                uint32_t made = state->text_forms.data[static_cast<uint32_t>(entry)];
                PYCO_SCRIPT_ASSERT(made != _NONE, "an array's element's or a map's value's form, made on the walk that made the array's or the map's");
                bytecode::set_text_child_form(state->builder, static_cast<uint32_t>((entry & ~_MAP_FILL) >> 32), (entry & _MAP_FILL) != 0 ? 1 : 0, made);
            }
            *form = state->text_forms.data[text];
            return true;
        }

        static bool _array_of(_function_state_t *state, uint32_t array, uint32_t *index);
        static bool _map_of(_function_state_t *state, uint32_t map, uint32_t *index);
        static bool _held_bytes(_function_state_t *state, uint64_t leaf, core::array_t<uint8_t> *out, uint64_t base);

        // An IR string as one of the block's, its bytes given to the pool once (AQ252): a constant naming one long
        // string n times, or n constants naming it, cost its bytes once, not n times, as an array's and a map's do.
        static bool _string_of(_function_state_t *state, uint32_t string, uint32_t *index)
        {
            if (state->string_indices.data[string] != _NONE)
            {
                *index = state->string_indices.data[string];
                return true;
            }
            const ir::program_t *ir = state->ir;
            const ir::string_constant_t &row = ir->strings.data[string];
            bool kept = bytecode::add_string(state->builder, {.data = reinterpret_cast<const char *>(ir->string_bytes.data) + row.first, .length = row.length}, index);
            state->string_indices.data[string] = kept ? *index : _NONE;
            return kept;
        }

        // A string's, an array's or a map's word in a constant's bytes from its IR leaf (rule 1 of R35's ruling,
        // 06-2b): 0 for the empty one, as its run's word is, else its index among the block's strings, arrays or maps
        // plus 1, so a constant's zero bits are the empty string, array and map and "all zero" is one fact (AQ67's one
        // form).
        static bool _word_of(_function_state_t *state, ir::structure_kind_t kind, uint64_t leaf, uint32_t *word)
        {
            *word = 0;
            if (leaf == 0)
            {
                return true;
            }
            uint32_t index = 0;
            bool kept = kind == ir::structure_kind_t::string ? _string_of(state, static_cast<uint32_t>(leaf - 1), &index)
                        : kind == ir::structure_kind_t::array ? _array_of(state, static_cast<uint32_t>(leaf - 1), &index)
                                                              : _map_of(state, static_cast<uint32_t>(leaf - 1), &index);
            *word = index + 1;
            return kept;
        }

        // Whether a structure's value is a word of the block's: a string's, an array's or a map's.
        static bool _is_word(ir::structure_kind_t kind)
        {
            return kind == ir::structure_kind_t::string || kind == ir::structure_kind_t::array || kind == ir::structure_kind_t::map;
        }

        // A record of IR type `type`'s bytes, its leaves from `leaf` on, written into `out` at `base` (its bytes zero
        // there), each leaf at its field's offset, little-endian, its padding left zero: a stack of (struct, its
        // offset, its next field), so nesting takes no recursion but an array's, made first, a level an array. An
        // enum's tag, then its case's payload alone in its union: every other case's leaves are zero in the IR and
        // left out (005/03 U4). A string's leaf, an array's or a map's gives its word (`_word_of`). `*next` is the leaf
        // after the record's.
        static bool _record_bytes(_function_state_t *state, ir::type_t type, uint32_t leaf, core::array_t<uint8_t> *out, uint64_t base, uint32_t *next)
        {
            const ir::program_t *ir = state->ir;
            core::array_t<uint32_t> stack = {.allocator = state->allocator};
            bool kept = core::push(&stack, _structure_index(type)) && core::push(&stack, static_cast<uint32_t>(base)) && core::push(&stack, 0u);
            while (kept && stack.count > 0)
            {
                uint32_t *top = stack.data + stack.count - 3;
                const ir::structure_t &structure = ir->structures.data[top[0]];
                if (_is_word(structure.kind))
                {
                    uint32_t word = 0;
                    uint32_t at = top[1];
                    kept = _word_of(state, structure.kind, ir->leaves.data[leaf++], &word);
                    for (uint64_t byte = 0; byte < sizeof(uint64_t) && kept; byte++)
                    {
                        out->data[at + byte] = static_cast<uint8_t>(uint64_t{word} >> (8 * byte));
                    }
                    stack.count -= 3;
                    continue;
                }
                // A fixed array's fields are its elements, each its one field's type at its multiple of the element's
                // size (005/06 R2), its leaves theirs in order.
                bool fixed = structure.kind == ir::structure_kind_t::fixed;
                if (top[2] >= (fixed ? structure.length : structure.field_count))
                {
                    stack.count -= 3;
                    continue;
                }
                uint32_t ordinal = top[2]++;
                uint32_t field = structure.first_field + (fixed ? 0 : ordinal);
                ir::type_t field_type = ir->fields.data[field];
                uint64_t at = top[1] + (fixed ? uint64_t{ordinal} * _field_layout(state, field_type).size : state->field_offsets.data[field]);
                if (structure.kind == ir::structure_kind_t::enumeration && ordinal > 0)
                {
                    uint32_t tag = 0;
                    memcpy(&tag, out->data + top[1], sizeof(tag));
                    if (ordinal - 1 != tag)
                    {
                        leaf += ir::leaf_count(ir, field_type);
                        continue;
                    }
                }
                // An empty optional's value is all zero (005/04 R5), so its leaves are passed over, its presence after
                // them read first. An interface's are passed over here alone: its two leaves have no fields to walk
                // them by, and a constant holds one in no other place (AQ688).
                if (structure.kind == ir::structure_kind_t::optional && ordinal == 0 && ir->leaves.data[leaf + ir::leaf_count(ir, field_type)] == 0)
                {
                    leaf += ir::leaf_count(ir, field_type);
                    continue;
                }
                PYCO_SCRIPT_ASSERT(!ir::is_interface(ir, field_type), "a constant holds an interface's value in an empty optional alone");
                if (ir::is_structure(field_type))
                {
                    kept = core::push(&stack, _structure_index(field_type)) && core::push(&stack, static_cast<uint32_t>(at)) && core::push(&stack, 0u);
                    continue;
                }
                uint64_t bits = ir->leaves.data[leaf++];
                uint64_t size = bytecode::scalar_layout(type_of(field_type)).size;
                for (uint64_t byte = 0; byte < size; byte++)
                {
                    out->data[at + byte] = static_cast<uint8_t>(bits >> (8 * byte));
                }
            }
            core::destroy(&stack);
            *next = leaf;
            return kept;
        }

        // An IR array as one of the program's (005/06 R1), once: its element's record made first, then each element's
        // bytes, a record's by `_record_bytes`, a nested array made before it, so its index is earlier.
        static bool _array_of(_function_state_t *state, uint32_t array, uint32_t *index)
        {
            if (state->array_indices.data[array] != _NONE)
            {
                *index = state->array_indices.data[array];
                return true;
            }
            const ir::program_t *ir = state->ir;
            const ir::array_constant_t &row = ir->arrays.data[array];
            uint32_t record = 0;
            if (ir::is_structure(row.element) && !_record_of(state, row.element, &record))
            {
                return false;
            }
            uint64_t stride = _layout_of(state, row.element).size;
            uint64_t size = stride * row.length;
            core::array_t<uint8_t> bytes = {.allocator = state->allocator};
            bool kept = size <= bytecode::ARRAY_BYTES_MAXIMUM && _fill(&bytes, static_cast<uint32_t>(size), uint8_t{0});
            uint32_t leaf = row.first_leaf;
            for (uint32_t element = 0; element < row.length && kept; element++)
            {
                if (ir::held_apart(ir, row.element))
                {
                    kept = _held_bytes(state, ir->leaves.data[leaf++], &bytes, element * stride);
                    continue;
                }
                if (ir::is_structure(row.element))
                {
                    kept = _record_bytes(state, row.element, leaf, &bytes, element * stride, &leaf);
                    continue;
                }
                uint64_t bits = ir->leaves.data[leaf++];
                for (uint64_t byte = 0; byte < stride; byte++)
                {
                    bytes.data[element * stride + byte] = static_cast<uint8_t>(bits >> (8 * byte));
                }
            }
            uint32_t element_word = ir::is_structure(row.element) ? bytecode::RECORD_BASE + record : static_cast<uint32_t>(type_of(row.element));
            kept = kept && bytecode::add_array(state->builder, element_word, row.length, {.data = bytes.data, .count = bytes.count}, index);
            core::destroy(&bytes);
            if (kept)
            {
                state->array_indices.data[array] = *index;
            }
            return kept;
        }

        // An IR map as one of the program's (005/07 R15), once: its record made first, then its keys' bytes in
        // insertion order, then its values' from the next multiple of 8 (bytecode::map_constant_t), a record's by
        // `_record_bytes`, each a map or an array it names made before it, so its index is earlier. The IR's leaves are
        // each entry's key's then its value's. A map whose bytes, or the block the loader builds of them, would pass
        // MAP_BYTES_MAXIMUM, which a fixed array's value can reach from a short literal, is never made: the program is
        // marked past its limit (`limit_program`), so codegen reports E9913 at the entry, its word left 0.
        static bool _map_of(_function_state_t *state, uint32_t map, uint32_t *index)
        {
            if (state->map_indices.data[map] != _NONE)
            {
                *index = state->map_indices.data[map];
                return true;
            }
            const ir::program_t *ir = state->ir;
            const ir::map_constant_t &row = ir->maps.data[map];
            uint32_t record = 0;
            if (!_record_of(state, row.map, &record))
            {
                return false;
            }
            ir::type_t key = ir::map_key(ir, row.map);
            ir::type_t value = ir::map_value(ir, row.map);
            uint64_t key_size = _layout_of(state, key).size;
            uint64_t value_size = _layout_of(state, value).size;
            uint64_t values_at = bytecode::map_values_offset(row.length, key_size);
            uint64_t size = values_at + value_size * row.length;
            uint64_t entry_bytes = 0;
            uint64_t value_offset = 0;
            bytecode::map_entry_layout_of(_layout_of(state, key), _layout_of(state, value), &entry_bytes, &value_offset);
            if (size > bytecode::MAP_BYTES_MAXIMUM || bytecode::map_block_bytes(row.length, entry_bytes, bytecode::map_index_bits(row.length)) > bytecode::MAP_BYTES_MAXIMUM)
            {
                bytecode::limit_program(state->builder);
                *index = UINT32_MAX; // its word 0, the empty map's, in a program that is never finished
                return true;
            }
            core::array_t<uint8_t> bytes = {.allocator = state->allocator};
            bool kept = _fill(&bytes, static_cast<uint32_t>(size), uint8_t{0});
            uint32_t leaf = row.first_leaf;
            for (uint32_t entry = 0; entry < 2 * row.length && kept; entry++)
            {
                bool is_key = entry % 2 == 0;
                ir::type_t part = is_key ? key : value;
                uint64_t at = is_key ? (entry / 2) * key_size : values_at + (entry / 2) * value_size;
                if (ir::held_apart(ir, part))
                {
                    kept = _held_bytes(state, ir->leaves.data[leaf++], &bytes, at);
                    continue;
                }
                if (ir::is_structure(part))
                {
                    kept = _record_bytes(state, part, leaf, &bytes, at, &leaf);
                    continue;
                }
                uint64_t bits = ir->leaves.data[leaf++];
                uint64_t width = bytecode::scalar_layout(type_of(part)).size;
                for (uint64_t byte = 0; byte < width; byte++)
                {
                    bytes.data[at + byte] = static_cast<uint8_t>(bits >> (8 * byte));
                }
            }
            kept = kept && bytecode::add_map(state->builder, record, row.length, {.data = bytes.data, .count = bytes.count}, index);
            core::destroy(&bytes);
            if (kept)
            {
                state->map_indices.data[map] = *index;
            }
            return kept;
        }

        // A struct constant's node as the block holds it (plans/005-data 06 R36), walked as `_record_bytes` walks a
        // record: its own bytes compact, its record's in offset order with every referenced range left out, and its
        // references, three words each in offset order. The IR names a field held apart by its leaf in the constant's
        // leaves as a whole (`expanded`); its own leaves are those less every reference's. A node reference is the
        // field's node, made first (`_constant_of`, once a constant), the walk stepping over its field. An enum's other
        // cases are left out as in a record; the rest of its union past its case's payload, when past
        // CONSTANT_INLINE_BYTES, is a zero run the block never holds. Walked `flat` (plans/006-abstraction 05 R16),
        // for a constant or an element the block holds whole, the same walk writes every byte in its place from
        // `base` on in bytes that are zero already: a field held apart by its own node's walk, a zero run by nothing.
        struct _node_walk_t
        {
            bool flat;
            uint64_t base;
            const ir::program_t *ir;
            const ir::constant_reference_t *held; // the node's IR references
            uint32_t held_count;
            uint32_t next;       // the next IR reference
            uint32_t referenced; // the leaves of the IR references passed
            uint32_t first_leaf;
            uint64_t skipped; // the bytes of the block's references so far, which its own bytes leave out
            core::array_t<uint8_t> *out;
            core::array_t<uint32_t> *references;
        };

        // The own leaf at `expanded`, a leaf no reference holds.
        static uint32_t _own_leaf(const _node_walk_t &walk, uint32_t expanded)
        {
            uint32_t referenced = walk.referenced;
            for (uint32_t index = walk.next; index < walk.held_count && walk.held[index].leaf < expanded; index++)
            {
                referenced += ir::leaf_count(walk.ir, walk.held[index].type);
            }
            return walk.first_leaf + expanded - referenced;
        }

        // The own byte at the record's offset `at`, zero until written.
        static bool _put_byte(_node_walk_t *walk, uint64_t at, uint8_t byte)
        {
            uint64_t position = walk->base + at - walk->skipped;
            PYCO_SCRIPT_ASSERT(!walk->flat || position < walk->out->count, "a whole constant's bytes are all made before they are written");
            while (walk->out->count <= position)
            {
                if (!core::push(walk->out, uint8_t{0}))
                {
                    return false;
                }
            }
            walk->out->data[position] = byte;
            return true;
        }

        static uint8_t _get_byte(const _node_walk_t &walk, uint64_t at)
        {
            uint64_t position = walk.base + at - walk.skipped;
            return position < walk.out->count ? walk.out->data[position] : 0;
        }

        // A block reference at `at`: a node's index and record, or zeros and their count, which a flat walk leaves as
        // they are.
        static bool _add_reference(_node_walk_t *walk, uint64_t at, uint32_t node, uint32_t record_or_count, uint64_t bytes)
        {
            if (walk->flat)
            {
                PYCO_SCRIPT_ASSERT(node == bytecode::MEMORY_CONSTANT_ZERO, "a whole constant references nothing");
                return true;
            }
            bool kept = core::push(walk->references, static_cast<uint32_t>(at)) && core::push(walk->references, node) && core::push(walk->references, record_or_count);
            walk->skipped += bytes;
            return kept;
        }

        // A node's own bytes and its references, `*referenced` the bytes those cover; or, given no `references`, its
        // value whole at `base` of `out`, whose bytes there are zero. Whole, a repeated one is its element once and a
        // copy for each other, and its recursion through nodes held apart follows the type's nesting, E9918's 64.
        static bool _node_bytes(_function_state_t *state, const ir::structure_constant_t &node, core::array_t<uint8_t> *out, core::array_t<uint32_t> *references, uint64_t *referenced, uint64_t base = 0)
        {
            const ir::program_t *ir = state->ir;
            bool flat = references == nullptr;
            if (flat && (node.marks & ir::CONSTANT_ZEROS) != 0)
            {
                return true;
            }
            ir::type_t listed = ir::constant_listed(ir, node);
            if (flat && (node.marks & ir::CONSTANT_REPEATED) != 0)
            {
                uint64_t size = _field_layout(state, listed).size;
                bool written = true;
                if (node.reference_count > 0)
                {
                    written = _node_bytes(state, ir->constants.data[ir->constant_references.data[node.first_reference].constant], out, nullptr, referenced, base);
                }
                else if (ir::is_structure(listed))
                {
                    uint32_t leaf = node.first_leaf;
                    written = _record_bytes(state, listed, leaf, out, base, &leaf);
                }
                else
                {
                    for (uint64_t byte = 0; byte < size; byte++)
                    {
                        out->data[base + byte] = static_cast<uint8_t>(ir->leaves.data[node.first_leaf] >> (8 * byte));
                    }
                }
                for (uint32_t element = 1; written && element < ir->structures.data[_structure_index(node.type)].length; element++)
                {
                    memcpy(out->data + base + element * size, out->data + base, size);
                }
                return written;
            }
            PYCO_SCRIPT_ASSERT((node.marks & (ir::CONSTANT_FILLED | ir::CONSTANT_ZEROS)) == 0 || flat, "a filled constant is held whole");
            _node_walk_t walk = {.flat = flat, .base = base, .ir = ir, .held = ir->constant_references.data + node.first_reference, .held_count = node.reference_count, .next = 0, .referenced = 0, .first_leaf = node.first_leaf, .skipped = 0, .out = out, .references = references};
            uint32_t expanded = 0;
            // Each entry: the struct, its offset, its next field, and an enum's own payload's end (its union's tail).
            core::array_t<uint64_t> stack = {.allocator = state->allocator};
            bool kept = core::push(&stack, uint64_t{_structure_index(node.type)}) && core::push(&stack, uint64_t{0}) && core::push(&stack, uint64_t{0}) && core::push(&stack, uint64_t{0});
            while (kept && stack.count > 0)
            {
                uint64_t *top = stack.data + stack.count - 4;
                const ir::structure_t &structure = ir->structures.data[top[0]];
                if (_is_word(structure.kind))
                {
                    uint32_t word = 0;
                    uint64_t leaf = ir->leaves.data[_own_leaf(walk, expanded)];
                    expanded++;
                    kept = _word_of(state, structure.kind, leaf, &word);
                    for (uint64_t byte = 0; byte < sizeof(uint64_t) && kept; byte++)
                    {
                        kept = _put_byte(&walk, top[1] + byte, static_cast<uint8_t>(uint64_t{word} >> (8 * byte)));
                    }
                    stack.count -= 4;
                    continue;
                }
                bool fixed = structure.kind == ir::structure_kind_t::fixed;
                if (top[2] >= (fixed ? structure.length : structure.field_count))
                {
                    // An enum's union past its case's payload: zeros, a run of their own when past the inline bytes.
                    uint64_t layout_end = top[1] + structure.bytes;
                    if (structure.kind == ir::structure_kind_t::enumeration && layout_end - top[3] > ir::CONSTANT_INLINE_BYTES)
                    {
                        kept = _add_reference(&walk, top[3], bytecode::MEMORY_CONSTANT_ZERO, static_cast<uint32_t>(layout_end - top[3]), layout_end - top[3]);
                    }
                    stack.count -= 4;
                    continue;
                }
                // A fixed array's elements as _record_bytes walks them (005/06 R2).
                uint32_t ordinal = static_cast<uint32_t>(top[2]++);
                uint32_t field = structure.first_field + (fixed ? 0 : ordinal);
                ir::type_t field_type = ir->fields.data[field];
                uint64_t at = top[1] + (fixed ? uint64_t{ordinal} * _field_layout(state, field_type).size : state->field_offsets.data[field]);
                bool held_here = walk.next < walk.held_count && walk.held[walk.next].leaf == expanded && ir::same(walk.held[walk.next].type, field_type);
                if (structure.kind == ir::structure_kind_t::enumeration && ordinal > 0)
                {
                    uint32_t tag = 0;
                    for (uint32_t byte = 0; byte < sizeof(tag); byte++)
                    {
                        tag |= uint32_t{_get_byte(walk, top[1] + byte)} << (8 * byte);
                    }
                    if (ordinal - 1 != tag)
                    {
                        // Another case's zeros, its own leaves or an IR zero reference: left out.
                        walk.referenced += held_here ? ir::leaf_count(ir, field_type) : 0;
                        walk.next += held_here ? 1 : 0;
                        expanded += ir::leaf_count(ir, field_type);
                        continue;
                    }
                    top[3] = at + (ir::is_structure(field_type) ? ir->structures.data[_structure_index(field_type)].bytes : bytecode::scalar_layout(type_of(field_type)).size);
                }
                if (structure.kind == ir::structure_kind_t::enumeration && ordinal == 0)
                {
                    top[3] = top[1] + structure.bytes; // no payload until its case's is walked
                }
                // An empty optional's value is all zero (04 R5): its leaves left out, its presence after them read
                // first. Its bytes before the presence are own zero bytes, or, past CONSTANT_INLINE_BYTES, the zero run
                // its IR zero reference gives (R35's lowering, (c)); AQ181's own run for them, the same run by another
                // path, was taken out at 005-06-3d (ZS3 retired).
                if (structure.kind == ir::structure_kind_t::optional && ordinal == 0 && ir->leaves.data[_own_leaf(walk, expanded + ir::leaf_count(ir, field_type))] == 0)
                {
                    uint32_t leaves = ir::leaf_count(ir, field_type);
                    while (walk.next < walk.held_count && walk.held[walk.next].leaf < expanded + leaves)
                    {
                        walk.referenced += ir::leaf_count(ir, walk.held[walk.next].type);
                        walk.next++;
                    }
                    expanded += leaves;
                    continue;
                }
                if (held_here)
                {
                    // A field held apart: its node made first, the walk stepping over it; or, all zero past
                    // CONSTANT_INLINE_BYTES, a zero run covering it exactly, a node never all zero (R35's lowering,
                    // (c)). Other cases' payloads and empty optionals' zero references are left out above (AQ180 (b),
                    // AQ181).
                    uint32_t held_node = walk.held[walk.next].constant;
                    uint32_t leaves = ir::leaf_count(ir, field_type);
                    uint32_t record = 0;
                    uint32_t block_node = 0;
                    uint64_t bytes = ir->structures.data[_structure_index(field_type)].bytes;
                    kept = held_node == ir::CONSTANT_ZERO ? _add_reference(&walk, at, bytecode::MEMORY_CONSTANT_ZERO, static_cast<uint32_t>(bytes), bytes)
                           : flat                         ? _node_bytes(state, ir->constants.data[held_node], out, nullptr, referenced, base + at)
                                                          : _record_of(state, field_type, &record) && _constant_of(state, held_node, &block_node) && _add_reference(&walk, at, block_node, record, bytes);
                    walk.referenced += leaves;
                    walk.next++;
                    expanded += leaves;
                    continue;
                }
                if (ir::is_structure(field_type) && ir::leaf_count(ir, field_type) == 0 && ir->structures.data[_structure_index(field_type)].bytes > ir::CONSTANT_INLINE_BYTES)
                {
                    // A field of no leaves past CONSTANT_INLINE_BYTES, zeros the IR holds nothing for (AQ190: a
                    // reference to it shared its leaf with the next field's): a zero run covering it exactly, as an
                    // all-zero field's is (R35's lowering, (c)).
                    uint64_t bytes = ir->structures.data[_structure_index(field_type)].bytes;
                    kept = _add_reference(&walk, at, bytecode::MEMORY_CONSTANT_ZERO, static_cast<uint32_t>(bytes), bytes);
                    continue;
                }
                if (ir::is_structure(field_type))
                {
                    kept = core::push(&stack, uint64_t{_structure_index(field_type)}) && core::push(&stack, at) && core::push(&stack, uint64_t{0}) && core::push(&stack, uint64_t{0});
                    continue;
                }
                uint64_t bits = ir->leaves.data[_own_leaf(walk, expanded)];
                expanded++;
                uint64_t size = bytecode::scalar_layout(type_of(field_type)).size;
                for (uint64_t byte = 0; byte < size && kept; byte++)
                {
                    kept = _put_byte(&walk, at + byte, static_cast<uint8_t>(bits >> (8 * byte)));
                }
            }
            core::destroy(&stack);
            *referenced = walk.skipped;
            return kept;
        }

        // An element, a key or a value held apart, `leaf` its node or CONSTANT_ZERO, whole at `base` of its table's
        // bytes, which are zero.
        static bool _held_bytes(_function_state_t *state, uint64_t leaf, core::array_t<uint8_t> *out, uint64_t base)
        {
            uint64_t referenced = 0;
            return leaf == ir::CONSTANT_ZERO || _node_bytes(state, state->ir->constants.data[leaf], out, nullptr, &referenced, base);
        }

        bool _whole_of(_function_state_t *state, uint32_t constant, uint32_t *index)
        {
            const ir::program_t *ir = state->ir;
            const ir::structure_constant_t &row = ir->constants.data[constant];
            if (ir::node_is_whole(ir, row))
            {
                return _constant_of(state, constant, index);
            }
            PYCO_SCRIPT_ASSERT((row.marks & ir::CONSTANT_WHOLE) != 0, "the block holds whole only what the builder judged");
            if (state->whole_indices.data[constant] != _NONE)
            {
                *index = state->whole_indices.data[constant];
                return true;
            }
            uint32_t record = 0;
            if (!_record_of(state, row.type, &record))
            {
                return false;
            }
            core::array_t<uint8_t> bytes = {.allocator = state->allocator};
            uint64_t referenced = 0;
            bool kept = _fill(&bytes, static_cast<uint32_t>(_layout_of(state, row.type).size), uint8_t{0}) && _node_bytes(state, row, &bytes, nullptr, &referenced) &&
                        bytecode::add_memory_constant(state->builder, record, {.data = bytes.data, .count = bytes.count}, {}, index);
            core::destroy(&bytes);
            if (kept)
            {
                state->whole_indices.data[constant] = *index;
            }
            return kept;
        }

        uint64_t _whole_bytes_left(const _function_state_t *state)
        {
            const ir::program_t *ir = state->ir;
            uint64_t bytes = 0;
            for (uint32_t constant = 0; constant < ir->constants.count; constant++)
            {
                const ir::structure_constant_t &row = ir->constants.data[constant];
                if ((row.marks & ir::CONSTANT_WHOLE) != 0 && state->whole_indices.data[constant] == _NONE)
                {
                    bytes += _WHOLE_ROW_BYTES + ir->structures.data[_structure_index(row.type)].bytes;
                }
            }
            return bytes;
        }

        bool _constant_of(_function_state_t *state, uint32_t constant, uint32_t *index)
        {
            const ir::program_t *ir = state->ir;
            const ir::structure_constant_t &row = ir->constants.data[constant];
            if ((row.marks & (ir::CONSTANT_FILLED | ir::CONSTANT_ZEROS)) != 0)
            {
                return _whole_of(state, constant, index); // no node lists it (plans/006-abstraction 05 R16)
            }
            if (state->constant_indices.data[constant] != _NONE)
            {
                *index = state->constant_indices.data[constant];
                return true;
            }
            uint32_t record = 0;
            if (!_record_of(state, row.type, &record))
            {
                return false;
            }
            bytecode::layout_t layout = _layout_of(state, row.type);
            // Its node (06 R36): its own bytes compact and its references, each referenced node made first, and an
            // array it holds made first with a walk of its own. Its own bytes are its record's less its references',
            // their padding zero.
            core::array_t<uint8_t> bytes = {.allocator = state->allocator};
            core::array_t<uint32_t> references = {.allocator = state->allocator};
            uint64_t referenced = 0;
            bool kept = _node_bytes(state, row, &bytes, &references, &referenced);
            while (kept && bytes.count < layout.size - referenced)
            {
                kept = core::push(&bytes, uint8_t{0});
            }
            kept = kept && bytecode::add_memory_constant(state->builder, record, {.data = bytes.data, .count = bytes.count}, {.data = references.data, .count = references.count}, index);
            core::destroy(&bytes);
            core::destroy(&references);
            if (!kept)
            {
                return false;
            }
            state->constant_indices.data[constant] = *index;
            return true;
        }

        bool _signature_of(const ir::program_t *ir, const ir::signature_t &signature, core::array_t<bytecode::type_t> *parameters, core::array_t<bytecode::parameter_mode_t> *modes, core::array_t<bytecode::type_t> *results)
        {
            core::clear(parameters);
            core::clear(modes);
            core::clear(results);
            const ir::type_t *types = ir->types.data + signature.first_type;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                semantic::parameter_mode_t mode = ir->modes.data[signature.first_mode + index];
                bytecode::parameter_mode_t written = mode == semantic::parameter_mode_t::mutable_reference ? bytecode::parameter_mode_t::mutable_reference
                                                     : mode == semantic::parameter_mode_t::reference       ? bytecode::parameter_mode_t::reference
                                                                                                           : bytecode::parameter_mode_t::value;
                if (!core::push(parameters, ir::is_structure(types[index]) ? bytecode::type_t::address : type_of(types[index])) || !core::push(modes, written))
                {
                    return false;
                }
            }
            // A struct result is an address the caller passes after the declared parameters (R5); its slot is the
            // callee's to write whatever its mode.
            uint32_t declared = signature.result_count - signature.write_back_count;
            for (uint32_t index = 0; index < declared; index++)
            {
                if (ir::is_structure(types[signature.parameter_count + index]) && (!core::push(parameters, bytecode::type_t::address) || !core::push(modes, bytecode::parameter_mode_t::value)))
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < signature.result_count; index++)
            {
                ir::type_t type = types[signature.parameter_count + index];
                if (!ir::is_structure(type) && !core::push(results, type_of(type)))
                {
                    return false;
                }
            }
            return true;
        }

        bool _declare_slots(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            for (uint32_t frame = 0; frame < state->frame_slots.count; frame++)
            {
                if (!bytecode::add_slot(state->builder, {.kind = bytecode::slot_kind_t::memory, .record = state->frame_slots.data[frame], .place = state->frame_offsets.data[frame]}))
                {
                    return false;
                }
            }
            // The struct parameters' slots by their places, then the results', as the IR numbers them, then an inline
            // function's captures (006/01 R1, R6), last, as its address is its last parameter.
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                ir::slot_kind_t kind = pass == 0 ? ir::slot_kind_t::parameter : ir::slot_kind_t::result;
                for (uint32_t place = 0;; place++)
                {
                    uint32_t found = _NONE;
                    for (uint32_t slot = 1; slot < function->slots.count && found == _NONE; slot++)
                    {
                        found = function->slots.data[slot].kind == kind && function->slots.data[slot].index == place ? slot : _NONE;
                    }
                    if (found == _NONE)
                    {
                        break;
                    }
                    uint32_t record = 0;
                    if (!_record_of(state, function->slots.data[found].type, &record) ||
                        !bytecode::add_slot(state->builder, {.kind = pass == 0 ? bytecode::slot_kind_t::parameter : bytecode::slot_kind_t::result, .record = record, .place = place}))
                    {
                        return false;
                    }
                }
            }
            uint32_t captures = ir::captures_slot(function);
            uint32_t record = 0;
            return captures == 0 || (_record_of(state, function->slots.data[captures].type, &record) && bytecode::add_slot(state->builder, {.kind = bytecode::slot_kind_t::captures, .record = record, .place = 0}));
        }

        bool _intern_interfaces(_function_state_t *state, uint32_t first)
        {
            const ir::program_t *ir = state->ir;
            // The members' signatures are the table's first (AQ423), so the member call's 16 bits bound the distinct
            // member signatures alone: `_interfaces_first` calls this at each generation's start, the plain one's and
            // the optimized one's, before any function interns a signature; a growth's after the standing ones'.
            PYCO_SCRIPT_ASSERT(first > 0 || state->builder->signatures.count == 0, "the interfaces' members interned before any other signature (AQ423)");
            // Each interface's record, its member words zero, since a member's signature may name its own interface or
            // a later one, so every interface has its record before any signature is made.
            for (uint32_t index = first; index < ir->structures.count; index++)
            {
                const ir::structure_t &row = ir->structures.data[index];
                if (row.kind != ir::structure_kind_t::interface)
                {
                    continue;
                }
                core::clear(&state->record_words);
                if (!core::resize(&state->record_words, row.member_count))
                {
                    return false;
                }
                for (uint32_t member = 0; member < row.member_count; member++)
                {
                    state->record_words.data[member] = 0;
                }
                uint32_t added = 0;
                bytecode::built_t built = bytecode::add_interface_record(state->builder, {.data = state->record_words.data, .count = state->record_words.count}, &added);
                if (built != bytecode::built_t::kept)
                {
                    state->records_past = built == bytecode::built_t::limited;
                    return false;
                }
                state->structure_records.data[index] = added;
                state->structure_layouts.data[index] = {.size = 16, .alignment = 8, .depth = 1};
            }
            // Then each member's signature, set into its word with its `mutable` bit.
            for (uint32_t index = first; index < ir->structures.count; index++)
            {
                const ir::structure_t &row = ir->structures.data[index];
                for (uint32_t member = 0; row.kind == ir::structure_kind_t::interface && member < row.member_count; member++)
                {
                    const ir::interface_member_t &held = ir->members.data[row.first_member + member];
                    uint32_t signature = 0;
                    if (!_bytecode_signature(state, held.signature, &signature))
                    {
                        return false;
                    }
                    // The checker holds the distinct member signatures to the figure (R15), each interned first; a
                    // growth's after the standing program's signatures, past it a limit of the compile-time program's.
                    if (signature >= (first > 0 ? state->member_signatures_maximum : bytecode::MEMBER_SIGNATURES_MAXIMUM))
                    {
                        state->records_past = first > 0;
                        state->faulted = first == 0;
                        PYCO_SCRIPT_UNUSED(first > 0 || core::append(state->message, core::text("a member's signature past the member call's 65,536")));
                        return false;
                    }
                    bytecode::set_interface_member(state->builder, state->structure_records.data[index], member, signature | (held.is_mutable ? bytecode::MEMBER_MUTABLE : 0));
                }
            }
            return true;
        }

        bool _method_table(_function_state_t *state, uint32_t index, uint32_t *table)
        {
            if (state->method_tables.data[index] != _NONE)
            {
                *table = state->method_tables.data[index];
                return true;
            }
            const ir::program_t *ir = state->ir;
            const ir::method_table_t &row = ir->method_tables.data[index];
            uint32_t interface = 0;
            uint32_t held = ir::is_structure(row.held) ? 0 : static_cast<uint32_t>(type_of(row.held));
            if (!_record_of(state, row.interface, &interface) || (ir::is_structure(row.held) && !_record_of(state, row.held, &held)))
            {
                return false;
            }
            held += ir::is_structure(row.held) ? bytecode::RECORD_BASE : 0;
            // Each entry a function's index, the IR's and the bytecode's one (R1).
            uint32_t count = ir->structures.data[row.interface._value - ir::TYPE_COUNT].member_count;
            core::clear(&state->table_functions);
            if (!core::resize(&state->table_functions, count))
            {
                return false;
            }
            for (uint32_t member = 0; member < count; member++)
            {
                state->table_functions.data[member] = ir->method_table_functions.data[row.first_function + member];
            }
            bytecode::built_t built = bytecode::add_method_table(state->builder, interface, held, {.data = state->table_functions.data, .count = count}, table);
            if (built != bytecode::built_t::kept)
            {
                state->records_past = built == bytecode::built_t::limited;
                return false;
            }
            state->method_tables.data[index] = *table;
            return true;
        }

        bool _bytecode_signature(_function_state_t *state, uint32_t index, uint32_t *signature)
        {
            return _signature_made(state, state->ir->signatures.data[index], signature);
        }

        bool _signature_made(_function_state_t *state, const ir::signature_t &held, uint32_t *signature)
        {
            const ir::program_t *ir = state->ir;
            core::array_t<bytecode::type_t> parameters = {.allocator = state->allocator};
            core::array_t<bytecode::parameter_mode_t> modes = {.allocator = state->allocator};
            core::array_t<bytecode::type_t> results = {.allocator = state->allocator};
            core::array_t<bytecode::slot_t> slots = {.allocator = state->allocator};
            bool kept = _signature_of(ir, held, &parameters, &modes, &results);
            // A slot for each address, in parameter order: the struct parameters', then the struct results', each
            // numbered in its kind, as a function's are (`_declare_slots`).
            uint32_t declared = held.result_count - held.write_back_count;
            uint32_t place = 0;
            for (uint32_t at = 0; at < held.parameter_count + declared && kept; at++)
            {
                ir::type_t type = ir->types.data[held.first_type + at];
                if (at == held.parameter_count)
                {
                    place = 0;
                }
                uint32_t record = 0;
                if (ir::is_structure(type))
                {
                    kept = _record_of(state, type, &record) && core::push(&slots, bytecode::slot_t{.kind = at < held.parameter_count ? bytecode::slot_kind_t::parameter : bytecode::slot_kind_t::result, .record = record, .place = place++});
                }
            }
            bytecode::built_t built = bytecode::built_t::refused;
            if (kept)
            {
                built = bytecode::add_signature(state->builder, {.parameters = {.data = parameters.data, .count = parameters.count}, .modes = {.data = modes.data, .count = modes.count}, .results = {.data = results.data, .count = results.count},
                                                                 .write_back_count = held.write_back_count, .slots = {.data = slots.data, .count = slots.count}},
                                                signature);
                state->records_past = state->records_past || built == bytecode::built_t::limited;
            }
            core::destroy(&parameters);
            core::destroy(&modes);
            core::destroy(&results);
            core::destroy(&slots);
            return built == bytecode::built_t::kept;
        }
    } // namespace codegen
} // namespace pyco_script
