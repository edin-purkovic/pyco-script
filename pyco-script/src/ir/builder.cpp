// ir/builder.cpp - the IR builder (ir.h, plans/003 06 R4): each function of a compiled model built from its tree and
// the model's side arrays alone (V2), never a name or a type's spelling (L3).
//
// **SSA by structured construction.** Pyco Script has no `goto`, so every join is known when it is built, and only a
// variable written inside a construct can differ where the construct joins. Before a function is built, one walk of its
// tree (the pre-walk) records each construct's written variables: each loop's, `if`'s, ternary's, `&&` or `||` chain's,
// and each block's that holds a `defer`. A variable is a local, a parameter or a loop variable, numbered in declaration
// order, or one of the pseudo-variables a defer chain carries: the selector, which says where the chain goes, and the
// values a `return` has in flight.
//
// While building, each variable's current value is one array entry, so a read is one lookup. A join is a block several
// edges reach: each edge records its construct's written variables' values when it is made, and when the join is built
// it takes a parameter for each variable whose edges disagree, and the agreed value for the rest. A loop's header takes
// a parameter for each variable the loop writes, since its back edges come after its body. A branch's other target is a
// join of one edge, which restores the values the branch saw. So the construction costs the source plus the IR it
// makes.
//
// **`defer`.** Each deferred block is built once, as a cleanup chain (R4). An exit after the j-th `defer` of a block
// sets the selector and enters the j-th cleanup; each cleanup runs its deferred block and enters the one before it; the
// first ends in a `switch` on the selector, to the block's continuation, a loop's merge or continue target, the return,
// or the enclosing block's chain at the place this block stands in it.
//
// Code that can't run is not built: after a `return`, `break` or `continue`, or a construct that ends every path, the
// builder has no current block and skips the rest of the block. The builder recurses over the tree's nesting alone, at
// most 256 levels (R11), its handlers keeping little in their frames.

#include "ir.h"

namespace pyco_script
{
    namespace ir
    {
        using code_t = diagnostics::code_t;
        using node_kind_t = syntax::node_kind_t;
        using token_kind_t = syntax::token_kind_t;

        // ---- declaring ----------------------------------------------------------------------------------------------

        // The IR's type of a checker's type: a distinct type lowered to its representation first (005/02 R6), and an
        // enum to its underlying integer (005/03 R9), so the IR, codegen and the VM see scalars and structs alone, and
        // a distinct struct uses its base's record.
        static type_t _lowered(const semantic::model_t *model, const program_t *ir, semantic::type_t type)
        {
            return type_in(ir, semantic::lowered(&model->types, type));
        }

        // Whether a signature takes a function value, which no host passes yet (plans/007-boundary 03): a parameter's
        // type alone, since a function gives none.
        static bool _takes_a_function(const semantic::type_table_t *types, semantic::type_t signature)
        {
            for (uint32_t index = 0; index < semantic::parameter_count(types, signature); index++)
            {
                if (semantic::is_signature(types, semantic::parameter_type(types, signature, index)))
                {
                    return true;
                }
            }
            return false;
        }

        // The types that are structures only in a program that uses them, so one with none keeps its records: the
        // string (005/05 R1) and, from TYPE_VEC2 on, the six vectors, `quat`, `mat3` and `mat4` (005/08 R2).
        struct _used_types_t
        {
            bool string;
            bool vectors[9];
        };

        // Marks in `used` what `type` itself is, a distinct type its base's; what it holds has a row of its own.
        static void _mark_used(const semantic::type_table_t *types, semantic::type_t type, _used_types_t *used)
        {
            type = semantic::representation(types, type);
            used->string = used->string || same(type, semantic::TYPE_STRING);
            if (semantic::is_math_type(types, type))
            {
                used->vectors[type._value - semantic::TYPE_VEC2._value] = true;
            }
            if (semantic::is_matrix(types, type))
            {
                used->vectors[semantic::matrix_column(types, type)._value - semantic::TYPE_VEC2._value] = true; // its columns', first
            }
        }

        // Which of those types the program uses: a symbol's type, an expression's, a constant's, which an expression
        // converted to an interface doesn't have (`sized("ab")`, whose type is the interface), and what each type of
        // the checker's table holds directly, a type nested deeper having its own row. One walk for the string and the
        // vectors, every kind of type named, no default (AQ295), so a kind added is a compile error here. (AQ652: the
        // string had a walk of its own, with no case for a fixed array or a span, so a program whose one string was a
        // `[0]string` or an uncalled `span[string]` had no string's structure, and what held it no type.)
        static _used_types_t _used_types(const semantic::model_t *model)
        {
            const semantic::type_table_t *types = &model->types;
            _used_types_t used = {};
            for (uint32_t symbol = model->first_host; symbol < model->symbols.count; symbol++) // its host's first
            {
                _mark_used(types, semantic::symbol(model, {symbol}).type, &used);
            }
            for (uint32_t file = 0; file < model->files.count + model->instance_tables.count; file++)
            {
                // The instances' tables too (plans/006-abstraction 03 R3): a vector named in an instance alone.
                const semantic::file_model_t &held = file < model->files.count ? model->files.data[file] : model->instance_tables.data[file - model->files.count];
                for (uint32_t node = 0; node < held.types.count; node++)
                {
                    _mark_used(types, held.types.data[node], &used);
                }
            }
            for (uint32_t constant = 1; constant < model->constants.count; constant++)
            {
                _mark_used(types, model->constants.data[constant].type, &used);
            }
            for (uint32_t type = semantic::BUILT_IN_TYPE_COUNT; type < types->rows.count; type++)
            {
                switch (semantic::kind_of(types, {type}))
                {
                case semantic::type_kind_t::array:
                    _mark_used(types, semantic::array_element(types, {type}), &used);
                    break;
                case semantic::type_kind_t::fixed:
                    _mark_used(types, semantic::fixed_element(types, {type}), &used);
                    break;
                case semantic::type_kind_t::map:
                    _mark_used(types, semantic::map_key(types, {type}), &used);
                    _mark_used(types, semantic::map_value(types, {type}), &used);
                    break;
                case semantic::type_kind_t::span:
                    _mark_used(types, semantic::span_element(types, {type}), &used);
                    break;
                case semantic::type_kind_t::optional:
                    _mark_used(types, semantic::optional_value(types, {type}), &used);
                    break;
                case semantic::type_kind_t::result:
                    _mark_used(types, semantic::result_error(types, {type}), &used);
                    _mark_used(types, semantic::result_success(types, {type}), &used);
                    used.string = true; // a failed result's `must` makes one, its message (005/05 R28)
                    break;
                case semantic::type_kind_t::results:
                    for (uint32_t index = 0; index < semantic::result_count(types, {type}); index++)
                    {
                        _mark_used(types, semantic::result_at(types, {type}, index), &used);
                    }
                    break;
                case semantic::type_kind_t::signature:
                    for (uint32_t index = 0; index < semantic::parameter_count(types, {type}); index++)
                    {
                        _mark_used(types, semantic::parameter_type(types, {type}, index), &used);
                    }
                    _mark_used(types, semantic::result_type(types, {type}), &used);
                    break;
                // A struct's fields, an enum's payloads and an interface's members are symbols, a distinct type's
                // symbol is of that type, and a generic's parameter is none until an instance names one.
                case semantic::type_kind_t::structure:
                case semantic::type_kind_t::distinct:
                case semantic::type_kind_t::enumeration:
                case semantic::type_kind_t::interface:
                case semantic::type_kind_t::parameter:
                case semantic::type_kind_t::handle: // a host's, 64 bits
                // Built in, each before BUILT_IN_TYPE_COUNT: they hold no string and no vector but a matrix's columns.
                case semantic::type_kind_t::none:
                case semantic::type_kind_t::error:
                case semantic::type_kind_t::boolean:
                case semantic::type_kind_t::int8:
                case semantic::type_kind_t::int16:
                case semantic::type_kind_t::int32:
                case semantic::type_kind_t::int64:
                case semantic::type_kind_t::uint8:
                case semantic::type_kind_t::uint16:
                case semantic::type_kind_t::uint32:
                case semantic::type_kind_t::uint64:
                case semantic::type_kind_t::float32:
                case semantic::type_kind_t::float64:
                case semantic::type_kind_t::untyped_integer:
                case semantic::type_kind_t::untyped_float:
                case semantic::type_kind_t::string:
                case semantic::type_kind_t::vector:
                case semantic::type_kind_t::quaternion:
                case semantic::type_kind_t::matrix:
                    break;
                }
            }
            return used;
        }

        // A checker's signature as the IR's (R4): its parameters' types and modes, then its declared results' types,
        // one or a `results` type's several, then a write-back's for each scalar `&mutable` parameter, in parameter
        // order, a struct's being the caller's slot itself (005/01 R5).
        static bool _signature_run(const semantic::model_t *model, program_t *ir, semantic::type_t signature, signature_t *run)
        {
            const semantic::type_table_t *types = &model->types;
            *run = {.first_type = ir->types.count, .first_mode = ir->modes.count};
            uint32_t parameters = semantic::parameter_count(types, signature);
            bool kept = true;
            for (uint32_t index = 0; index < parameters && kept; index++)
            {
                kept = core::push(&ir->types, _lowered(model, ir, semantic::parameter_type(types, signature, index))) && core::push(&ir->modes, semantic::parameter_mode(types, signature, index));
            }
            semantic::type_t result = semantic::result_type(types, signature);
            uint32_t declared = 0;
            if (semantic::kind_of(types, result) == semantic::type_kind_t::results)
            {
                declared = semantic::result_count(types, result);
                for (uint32_t index = 0; index < declared && kept; index++)
                {
                    kept = core::push(&ir->types, _lowered(model, ir, semantic::result_at(types, result, index)));
                }
            }
            else
            {
                declared = 1;
                kept = kept && core::push(&ir->types, _lowered(model, ir, result));
            }
            uint32_t write_backs = 0;
            for (uint32_t index = 0; index < parameters && kept; index++)
            {
                type_t type = _lowered(model, ir, semantic::parameter_type(types, signature, index));
                if (semantic::parameter_mode(types, signature, index) == semantic::parameter_mode_t::mutable_reference && !is_structure(type))
                {
                    kept = core::push(&ir->types, type);
                    write_backs++;
                }
            }
            run->parameter_count = parameters;
            run->result_count = declared + write_backs;
            run->write_back_count = write_backs;
            return kept;
        }

        // Whether each of a checker's signature types is a function value's: a parameter's type of another signature
        // (006/01 R19), or what a definition of a type names (05-3), the two places a function type is written. A
        // function's own signature is no value's.
        static bool _function_value_types(const semantic::model_t *model, core::array_t<bool> *values)
        {
            const semantic::type_table_t *types = &model->types;
            if (!core::resize(values, types->rows.count))
            {
                return false;
            }
            for (uint32_t type = 0; type < types->rows.count; type++)
            {
                values->data[type] = false;
            }
            for (uint32_t type = semantic::BUILT_IN_TYPE_COUNT; type < types->rows.count; type++)
            {
                if (semantic::kind_of(types, {type}) != semantic::type_kind_t::signature)
                {
                    continue;
                }
                for (uint32_t index = 0; index < semantic::parameter_count(types, {type}); index++)
                {
                    semantic::type_t parameter = semantic::parameter_type(types, {type}, index);
                    if (semantic::kind_of(types, parameter) == semantic::type_kind_t::signature)
                    {
                        values->data[parameter._value] = true;
                    }
                }
            }
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count; symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if (row.kind == semantic::symbol_kind_t::alias && semantic::kind_of(types, row.type) == semantic::type_kind_t::signature)
                {
                    values->data[row.type._value] = true;
                }
            }
            return true;
        }

        // Whether every part of a signature has a type in the IR.
        static bool _signature_lowers(const semantic::model_t *model, const program_t *ir, semantic::type_t signature)
        {
            const semantic::type_table_t *types = &model->types;
            for (uint32_t index = 0; index < semantic::parameter_count(types, signature); index++)
            {
                if (same(_lowered(model, ir, semantic::parameter_type(types, signature, index)), TYPE_NONE))
                {
                    return false;
                }
            }
            semantic::type_t result = semantic::result_type(types, signature);
            if (semantic::kind_of(types, result) != semantic::type_kind_t::results)
            {
                return !same(_lowered(model, ir, result), TYPE_NONE);
            }
            for (uint32_t index = 0; index < semantic::result_count(types, result); index++)
            {
                if (same(_lowered(model, ir, semantic::result_at(types, result, index)), TYPE_NONE))
                {
                    return false;
                }
            }
            return true;
        }

        // The function an inline function is written in, through any inline functions around it; any other function
        // itself.
        static semantic::symbol_t _outermost(const semantic::model_t *model, semantic::symbol_t function)
        {
            while ((semantic::symbol(model, function).flags & semantic::SYMBOL_INLINE) != 0)
            {
                function = semantic::symbol(model, function).target;
            }
            return function;
        }

        // Whether a function is a generic's code, built only as its instances (plans/006-abstraction 03 R11): the
        // generic, or an inline function in its body as the generic's check made it (AQ458), or a method's instance
        // in a generic's own code, its signature that code's parameters' (R8).
        static bool _generic_code(const semantic::model_t *model, semantic::symbol_t function)
        {
            const semantic::symbol_row_t &outer = semantic::symbol(model, _outermost(model, function));
            return (outer.flags & semantic::SYMBOL_GENERIC) != 0 || ((outer.flags & semantic::SYMBOL_INSTANCE) != 0 && semantic::mentions_parameter(&model->types, outer.type));
        }

        // The string's structure, so every record holding a string finds it: first, when the program uses one.
        static bool _string_row(program_t *ir)
        {
            ir->string_type = {TYPE_COUNT + ir->structures.count};
            return core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 0, .leaves = 1, .kind = structure_kind_t::string, .checker_type = semantic::TYPE_STRING}) &&
                   core::insert(&ir->_by_structure, semantic::TYPE_STRING._value, ir->string_type._value);
        }

        // A struct's row, or a payload enum's: each case's payload, a struct of its fields, then the enum, its tag and
        // their payloads (005/03 R9). An enum without payloads is its underlying integer, with no row.
        static bool _record_rows(const semantic::model_t *model, program_t *ir, uint32_t symbol)
        {
            const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
            bool kept = true;
            if (row.kind == semantic::symbol_kind_t::structure)
            {
                uint32_t index = ir->structures.count;
                uint32_t declared = row.declared == 0 ? 0 : ir->layout_words.count + 1;
                for (uint32_t word = 0; row.declared != 0 && word < bytecode::DECLARED_LAYOUT_WORDS + row.field_count && kept; word++)
                {
                    kept = core::push(&ir->layout_words, core::at(&model->layout_words, row.declared - 1 + word));
                }
                kept = kept && core::push(&ir->structures, structure_t{.symbol = {symbol}, .first_field = 0, .field_count = row.field_count, .leaves = 0, .kind = structure_kind_t::structure, .declared = declared}) &&
                       core::insert(&ir->_by_structure, row.type._value, TYPE_COUNT + index);
            }
            else if (row.kind == semantic::symbol_kind_t::enumeration && semantic::is_enumeration(&model->types, row.type) && semantic::has_payloads(&model->types, row.type))
            {
                // Each case's payload, a struct of its fields, then the enum, its tag and their payloads (005/03
                // R9).
                for (uint32_t index = 0; index < row.field_count && kept; index++)
                {
                    const semantic::symbol_row_t &member = semantic::symbol(model, {symbol + 1 + index});
                    kept = core::push(&ir->structures, structure_t{.symbol = {symbol + 1 + index}, .first_field = 0, .field_count = member.field_count, .leaves = 0, .kind = structure_kind_t::payload});
                }
                uint32_t index = ir->structures.count;
                kept = kept && core::push(&ir->structures, structure_t{.symbol = {symbol}, .first_field = 0, .field_count = 1 + row.field_count, .leaves = 0, .kind = structure_kind_t::enumeration}) &&
                       core::insert(&ir->_by_structure, row.type._value, TYPE_COUNT + index);
            }
            return kept;
        }

        // An inline function's captures (006/01 R6): a struct of the captured types, in the order of their first use,
        // named by the function's symbol.
        static bool _captures_row(const semantic::model_t *model, program_t *ir, uint32_t symbol)
        {
            uint32_t index = ir->structures.count;
            return core::push(&ir->structures, structure_t{.symbol = {symbol}, .first_field = 0, .field_count = semantic::symbol(model, {symbol}).field_count, .leaves = 0, .kind = structure_kind_t::structure}) &&
                   core::insert(&ir->_by_captures, symbol, TYPE_COUNT + index);
        }

        // A type's rows, of the checker's table, its operands' made before it: an optional's `some` payload, then
        // itself (R5); a result's `ok` payload, its success values as a struct, its `failed` payload, its error, then
        // itself, an enum of the two as R9 lays one out (R5). One whose value the IR has no type for is in no program
        // that compiled. A function value's only where `function_values` marks it, a vector, a `quat` or a matrix only
        // where `vectors` does; each null where every type given is one (a growth's, 04 R3 (b)).
        static bool _type_rows(const semantic::model_t *model, program_t *ir, uint32_t type, const core::array_t<bool> *function_values, const bool *vectors)
        {
            const semantic::type_table_t *types = &model->types;
            bool kept = true;
            // An interface value's (006/02 R1): no fields and two leaves, its block and its table, its members made
            // below.
            if (semantic::is_interface(types, {type}))
            {
                uint32_t index = ir->structures.count;
                kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 0, .leaves = 2, .kind = structure_kind_t::interface, .checker_type = {type}}) &&
                       core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                return kept;
            }
            // A function value's (006/01 R1): no fields and two leaves, its signature made below.
            if (semantic::kind_of(types, {type}) == semantic::type_kind_t::signature)
            {
                if ((function_values == nullptr || function_values->data[type]) && _signature_lowers(model, ir, {type}))
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 0, .leaves = 2, .kind = structure_kind_t::function, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A vector (005/08 R2), one the program uses: its components, each a field of its component's type.
            if (semantic::is_vector(types, {type}))
            {
                if (vectors == nullptr || vectors[type - semantic::TYPE_VEC2._value])
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = semantic::vector_count(types, {type}), .leaves = 0, .kind = structure_kind_t::vector, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A `quat` and a matrix (08-2), one the program uses: four `float` fields; a matrix's columns, each a
            // field of its column's vector, interned before it.
            if (semantic::is_quaternion(types, {type}) || semantic::is_matrix(types, {type}))
            {
                if (vectors == nullptr || vectors[type - semantic::TYPE_VEC2._value])
                {
                    bool quaternion = semantic::is_quaternion(types, {type});
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = quaternion ? 4 : semantic::matrix_count(types, {type}), .leaves = 0,
                                                                   .kind = quaternion ? structure_kind_t::quaternion : structure_kind_t::matrix, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A dynamic array (005/06 R1): one field, its element, interned before it, and one counted leaf.
            if (semantic::kind_of(types, {type}) == semantic::type_kind_t::array)
            {
                if (!same(_lowered(model, ir, semantic::array_element(types, {type})), TYPE_NONE))
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 1, .kind = structure_kind_t::array, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A map (005/07 R1): two fields, its key and its value, interned before it, and one counted leaf.
            if (semantic::is_map(types, {type}))
            {
                if (!same(_lowered(model, ir, semantic::map_key(types, {type})), TYPE_NONE) && !same(_lowered(model, ir, semantic::map_value(types, {type})), TYPE_NONE))
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 2, .leaves = 1, .kind = structure_kind_t::map, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A span (005/07 R11, R23): one field, its element, interned before it, two leaves, neither counted.
            if (semantic::is_span(types, {type}))
            {
                if (!same(_lowered(model, ir, semantic::span_element(types, {type})), TYPE_NONE))
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 2, .kind = structure_kind_t::span, .checker_type = {type}}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            // A fixed array (005/06 R2): one field, its element, interned before it, `length` of them inline.
            if (semantic::is_fixed(types, {type}))
            {
                if (!same(_lowered(model, ir, semantic::fixed_element(types, {type})), TYPE_NONE))
                {
                    uint32_t index = ir->structures.count;
                    kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 0, .kind = structure_kind_t::fixed, .checker_type = {type}, .length = semantic::fixed_length(types, {type})}) &&
                           core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                }
                return kept;
            }
            if (semantic::kind_of(types, {type}) == semantic::type_kind_t::result)
            {
                semantic::type_t success = semantic::result_success(types, {type});
                bool several = semantic::kind_of(types, success) == semantic::type_kind_t::results;
                uint32_t values = several ? semantic::result_count(types, success) : 1;
                bool known = !same(_lowered(model, ir, semantic::result_error(types, {type})), TYPE_NONE);
                for (uint32_t index = 0; index < values && known; index++)
                {
                    known = !same(_lowered(model, ir, several ? semantic::result_at(types, success, index) : success), TYPE_NONE);
                }
                if (!known)
                {
                    return kept;
                }
                uint32_t index = ir->structures.count + 2;
                kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = values, .leaves = 0, .kind = structure_kind_t::payload, .checker_type = {type}, .which = semantic::RESULT_OK}) &&
                       core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 0, .kind = structure_kind_t::payload, .checker_type = {type}, .which = semantic::RESULT_FAILED}) &&
                       core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 3, .leaves = 0, .kind = structure_kind_t::enumeration, .checker_type = {type}}) &&
                       core::insert(&ir->_by_structure, type, TYPE_COUNT + index);
                return kept;
            }
            if (semantic::kind_of(types, {type}) != semantic::type_kind_t::optional || same(_lowered(model, ir, semantic::optional_value(types, {type})), TYPE_NONE))
            {
                return kept;
            }
            uint32_t index = ir->structures.count + 1;
            kept = core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 0, .kind = structure_kind_t::payload, .checker_type = {type}}) &&
                   core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 2, .leaves = 0, .kind = structure_kind_t::optional, .checker_type = {type}}) &&
                   core::insert(&ir->_by_structure, type, TYPE_COUNT + index) && core::insert(&ir->_by_optional, semantic::optional_value(types, {type})._value, TYPE_COUNT + index);
            return kept;
        }

        // A held scalar's struct of it alone (006/02 R5), once a scalar type: the receiver a method table's function
        // takes when the value its block holds is no struct. A distinct type of an interface is held so too, since no
        // block holds an interface's record bare (R21).
        static bool _wrap_row(const semantic::model_t *model, program_t *ir, semantic::type_t held)
        {
            type_t lowered = _lowered(model, ir, held);
            if ((is_structure(lowered) && !is_interface(ir, lowered)) || same(lowered, TYPE_NONE) || core::find(&ir->_by_wrap, lowered._value) != nullptr)
            {
                return true;
            }
            uint32_t index = ir->structures.count;
            return core::push(&ir->structures, structure_t{.symbol = {0}, .first_field = 0, .field_count = 1, .leaves = 0, .kind = structure_kind_t::structure, .checker_type = held}) &&
                   core::insert(&ir->_by_wrap, lowered._value, TYPE_COUNT + index);
        }

        // The rows from `first` on completed, those before it standing (04 R3 (b)): their fields, then their leaves,
        // counts and layouts, each struct's after those of the structs it holds, a walk on an explicit stack (K3),
        // which ends since no struct holds itself (E0603) in a program that compiled; then each function value's
        // signature and each interface's members.
        static bool _structures_completed(const semantic::model_t *model, program_t *ir, uint32_t first)
        {
            const semantic::type_table_t *types = &model->types;
            bool kept = true;
            for (uint32_t index = first; index < ir->structures.count && kept; index++)
            {
                structure_t &row = ir->structures.data[index];
                row.first_field = ir->fields.count;
                for (uint32_t field = 0; field < row.field_count && kept; field++)
                {
                    type_t type = TYPE_NONE;
                    switch (row.kind)
                    {
                    case structure_kind_t::structure:
                    {
                        if (row.symbol._value == 0)
                        {
                            type = _lowered(model, ir, row.checker_type); // a held scalar's struct of it alone (006/02 R5)
                            break;
                        }
                        // A struct's field, or an inline function's capture (006/01 R6), its variable's type.
                        const semantic::symbol_row_t &named = semantic::symbol(model, row.symbol);
                        bool captures = named.kind == semantic::symbol_kind_t::function;
                        semantic::symbol_t field_symbol = captures ? core::at(&model->captures, named.first_field + field) : semantic::symbol_t{row.symbol._value + 1 + field};
                        type = _lowered(model, ir, semantic::symbol(model, field_symbol).type);
                        break;
                    }
                    case structure_kind_t::payload:
                        // A case's field, an optional's value, or a result's success value or error.
                        if (row.checker_type._value != 0 && semantic::is_result(types, row.checker_type))
                        {
                            semantic::type_t success = semantic::result_success(types, row.checker_type);
                            bool several = semantic::kind_of(types, success) == semantic::type_kind_t::results;
                            semantic::type_t held = row.which == semantic::RESULT_FAILED ? semantic::result_error(types, row.checker_type) : (several ? semantic::result_at(types, success, field) : success);
                            type = _lowered(model, ir, held);
                        }
                        else
                        {
                            type = row.checker_type._value != 0 ? _lowered(model, ir, semantic::optional_value(types, row.checker_type)) : _lowered(model, ir, semantic::symbol(model, {semantic::symbol(model, row.symbol).first_field + field}).type);
                        }
                        break;
                    case structure_kind_t::enumeration:
                        // The tag, then case k's payload, the structs just before the enum's own row.
                        type = field == 0 ? TYPE_UINT32 : type_t{TYPE_COUNT + index - (row.field_count - 1) + field - 1};
                        break;
                    case structure_kind_t::optional:
                        // Its `some` payload, the row before it, which holds its value, then its presence (20).
                        type = field == OPTIONAL_PAYLOAD ? type_t{TYPE_COUNT + index - 1} : TYPE_BOOL;
                        break;
                    case structure_kind_t::string:
                        break; // no fields
                    case structure_kind_t::array:
                        type = _lowered(model, ir, semantic::array_element(types, row.checker_type)); // its element
                        break;
                    case structure_kind_t::fixed:
                        type = _lowered(model, ir, semantic::fixed_element(types, row.checker_type)); // its element
                        break;
                    case structure_kind_t::map:
                        // Its key, then its value.
                        type = _lowered(model, ir, field == 0 ? semantic::map_key(types, row.checker_type) : semantic::map_value(types, row.checker_type));
                        break;
                    case structure_kind_t::span:
                        type = _lowered(model, ir, semantic::span_element(types, row.checker_type)); // its element
                        break;
                    case structure_kind_t::function:
                    case structure_kind_t::interface:
                        break; // no fields (006/01 R1, 006/02 R1)
                    case structure_kind_t::vector:
                        type = _lowered(model, ir, semantic::vector_component(types, row.checker_type)); // a component
                        break;
                    case structure_kind_t::quaternion:
                        type = TYPE_FLOAT32; // a component (08-2)
                        break;
                    case structure_kind_t::matrix:
                        type = _lowered(model, ir, semantic::matrix_column(types, row.checker_type)); // a column (08-2)
                        break;
                    }
                    kept = core::push(&ir->fields, type) && core::push(&ir->field_leaves, 0u);
                }
            }
            core::array_t<uint32_t> pending = {.allocator = ir->allocator};
            core::array_t<bool> counted = {.allocator = ir->allocator};
            core::array_t<bytecode::layout_t> laid = {.allocator = ir->allocator};
            // A mark for each structure from `first` alone, those before it standing, counted and laid out: a growth's
            // marks are its own structures', never the program's (a fill of every standing one at every growth made n
            // growths over n structures quadratic).
            kept = kept && core::resize(&counted, ir->structures.count - first);
            // The field each waits at, so a structure written before those it holds goes on from it and never reads its
            // fields again from the first (AQ522: a row of n fields, each a structure after it, cost n squared).
            core::array_t<uint32_t> waited = {.allocator = ir->allocator};
            kept = kept && core::resize(&waited, ir->structures.count - first);
            for (uint32_t start = first; start < ir->structures.count && kept; start++)
            {
                kept = counted.data[start - first] || core::push(&pending, start);
                while (kept && pending.count > 0)
                {
                    uint32_t current = pending.data[pending.count - 1];
                    structure_t &row = ir->structures.data[current];
                    uint32_t leaves = 0;
                    uint32_t waiting = UINT32_MAX;
                    // An interface's block is counted, as a string's bytes are, so its writes count (006/02 R2).
                    bool strings = row.kind == structure_kind_t::string || row.kind == structure_kind_t::array || row.kind == structure_kind_t::map || row.kind == structure_kind_t::interface;
                    bool arrays = row.kind == structure_kind_t::array;
                    bool maps = row.kind == structure_kind_t::map;
                    bool array_row = row.kind == structure_kind_t::array || row.kind == structure_kind_t::map || row.kind == structure_kind_t::span || row.kind == structure_kind_t::function ||
                                     row.kind == structure_kind_t::interface;
                    // An array's one field, its element, is elsewhere, as a map's key and value are (005/07): the row
                    // waits on nothing and reads nothing of them, so a type that holds an array of itself (06 R25) is
                    // counted and laid out in one pass, the array a word one level deep. (AQ170: waiting on the
                    // element ran round the cycle.)
                    for (uint32_t &field = waited.data[current - first]; field < row.field_count && !array_row; field++)
                    {
                        type_t type = ir->fields.data[row.first_field + field];
                        uint32_t held = is_structure(type) ? type._value - TYPE_COUNT : UINT32_MAX;
                        if (held != UINT32_MAX && held >= first && !counted.data[held - first])
                        {
                            waiting = held;
                            break;
                        }
                    }
                    for (uint32_t field = 0; field < row.field_count && waiting == UINT32_MAX && !array_row; field++)
                    {
                        type_t type = ir->fields.data[row.first_field + field];
                        uint32_t held = is_structure(type) ? type._value - TYPE_COUNT : UINT32_MAX;
                        ir->field_leaves.data[row.first_field + field] = leaves;
                        leaves += held == UINT32_MAX ? 1 : ir->structures.data[held].leaves;
                        strings = strings || (held != UINT32_MAX && ir->structures.data[held].strings);
                        arrays = arrays || (row.kind != structure_kind_t::array && held != UINT32_MAX && ir->structures.data[held].arrays);
                        maps = maps || (held != UINT32_MAX && ir->structures.data[held].maps);
                    }
                    if (waiting != UINT32_MAX)
                    {
                        // Each structure waits on a held one at most once a walk, so the stack never passes the table:
                        // a walk that does has gone round a cycle (AQ170), which R25's array row cannot.
                        PYCO_SCRIPT_ASSERT(pending.count <= ir->structures.count, "the structures' walk within the table (06 R25: an array waits on nothing)");
                        kept = core::push(&pending, waiting);
                        continue;
                    }
                    // A string's, an array's and a map's one word; a fixed array's its elements' leaves, `length` of
                    // its one field's.
                    // A span's two, its address and its length (R23); a function value's two, its function's index and
                    // its captures' place (006/01 R1); an interface value's two, its block and its table (006/02 R1).
                    row.leaves = row.kind == structure_kind_t::span || row.kind == structure_kind_t::function || row.kind == structure_kind_t::interface ? 2 : row.kind == structure_kind_t::string || array_row ? 1 : (row.kind == structure_kind_t::fixed ? leaves * row.length : leaves);
                    // A fixed array of no element holds nothing, whatever its element holds, so it is counted nowhere
                    // (AQ651), as both verifiers and the run read it.
                    row.strings = strings && !(row.kind == structure_kind_t::fixed && row.length == 0);
                    row.arrays = arrays;
                    row.maps = maps;
                    // Its layout by 20's rules, as codegen's records place it (codegen/structures.cpp): a struct's or
                    // a payload's its fields', an enum's its tag and the union of its payloads, an optional's its
                    // payload and presence, a string's and an array's one word, one level deep (R25).
                    core::clear(&laid);
                    bool parts_apart = false;
                    bool enumeration = row.kind == structure_kind_t::enumeration;
                    bool optional = row.kind == structure_kind_t::optional;
                    for (uint32_t field = enumeration ? 1 : 0; field < (optional ? 1 : row.field_count) && kept && !array_row; field++)
                    {
                        type_t type = ir->fields.data[row.first_field + field];
                        const structure_t *held = is_structure(type) ? &ir->structures.data[type._value - TYPE_COUNT] : nullptr;
                        parts_apart = parts_apart || held_apart(ir, type);
                        kept = core::push(&laid, held ? bytecode::layout_t{.size = held->bytes, .alignment = held->alignment, .depth = held->depth} : bytecode::scalar_layout(static_cast<bytecode::type_t>(type._value - TYPE_BOOL._value)));
                    }
                    if (!kept)
                    {
                        break; // a refused push leaves `laid` short, which an optional's and a fixed array's layout read
                    }
                    // Every kind named, no default (AQ295): a kind added is a compile error here, never a struct's.
                    bytecode::layout_t layout = {.size = 8, .alignment = 8, .depth = 1};
                    switch (row.kind)
                    {
                    case structure_kind_t::enumeration:
                        layout = bytecode::lay_out_enumeration({.data = laid.data, .count = laid.count}, nullptr);
                        break;
                    case structure_kind_t::optional:
                        layout = bytecode::lay_out_optional(laid.data[0], nullptr);
                        break;
                    case structure_kind_t::fixed:
                        layout = bytecode::lay_out_fixed(laid.data[0], row.length);
                        break;
                    case structure_kind_t::span:
                        layout = {.size = 16, .alignment = 8, .depth = 1}; // its address, then its length (R23)
                        break;
                    case structure_kind_t::function:
                        layout = {.size = 16, .alignment = 8, .depth = 1}; // its function's index, then its captures' address (006/01 R1)
                        break;
                    case structure_kind_t::interface:
                        layout = {.size = 16, .alignment = 8, .depth = 1}; // its block's address, then its table's (006/02 R1)
                        break;
                    case structure_kind_t::string:
                    case structure_kind_t::array:
                    case structure_kind_t::map:
                        break; // one word
                    case structure_kind_t::structure:
                    case structure_kind_t::payload:
                    case structure_kind_t::vector:
                    case structure_kind_t::quaternion:
                    case structure_kind_t::matrix:
                        layout = bytecode::lay_out({.data = laid.data, .count = laid.count}, nullptr);
                        break;
                    }
                    // A struct whose layout is given has it, its depth its fields' as any other's (007/01).
                    core::view_t<const uint32_t> given = given_layout(ir, row);
                    row.bytes = given.count > 0 ? given.data[0] : layout.size;
                    row.alignment = given.count > 0 ? given.data[1] : layout.alignment;
                    row.depth = layout.depth;
                    row.parts_apart = parts_apart && !(row.kind == structure_kind_t::fixed && row.length == 0);
                    counted.data[current - first] = true;
                    pending.count--;
                }
            }
            core::destroy(&counted);
            core::destroy(&waited);
            core::destroy(&pending);
            core::destroy(&laid);
            // Each function value's signature (006/01 R3, R14), one for each function type, as the checker interns
            // them: two the same type have one.
            for (uint32_t index = first; index < ir->structures.count && kept; index++)
            {
                if (ir->structures.data[index].kind != structure_kind_t::function)
                {
                    continue;
                }
                signature_t run = {};
                kept = _signature_run(model, ir, ir->structures.data[index].checker_type, &run) && core::push(&ir->signatures, run);
                ir->structures.data[index].signature = ir->signatures.count - 1;
            }
            // Each interface's members (006/02 R3), a run of the program's in the interfaces' order: each its
            // signature without the receiver, made here, and `mutable` where it is.
            for (uint32_t index = first; index < ir->structures.count && kept; index++)
            {
                structure_t &row = ir->structures.data[index];
                if (row.kind != structure_kind_t::interface)
                {
                    continue;
                }
                uint32_t definition = semantic::interface_symbol(types, row.checker_type);
                row.first_member = ir->members.count;
                row.member_count = semantic::symbol(model, {definition}).field_count;
                for (uint32_t member = 0; member < row.member_count && kept; member++)
                {
                    const semantic::symbol_row_t &named = semantic::symbol(model, {definition + 1 + member});
                    signature_t run = {};
                    kept = _signature_run(model, ir, named.type, &run) && core::push(&ir->signatures, run) &&
                           core::push(&ir->members, interface_member_t{.signature = ir->signatures.count - 1, .is_mutable = (named.flags & semantic::SYMBOL_MUTABLE) != 0});
                }
            }
            return kept;
        }

        // The program's structs (005/01 R3), each model struct in symbol order, its host's first, a type from
        // TYPE_COUNT on, then each record of the checker's table's types, then each held scalar's, completed.
        static bool _declare_structures(const semantic::model_t *model, program_t *ir)
        {
            bool kept = true;
            ir->string_type = TYPE_NONE;
            const _used_types_t used = _used_types(model);
            if (used.string)
            {
                kept = _string_row(ir);
            }
            for (uint32_t symbol = model->first_host; symbol < model->symbols.count && kept; symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                // A generic type's instance in its generic's own code, its arguments a parameter's, is no record: only
                // the instances a program runs are (plans/006-abstraction 03 R8).
                if ((row.kind == semantic::symbol_kind_t::structure || row.kind == semantic::symbol_kind_t::enumeration) && !semantic::mentions_parameter(&model->types, row.type))
                {
                    kept = _record_rows(model, ir, symbol);
                }
                else if (row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_INLINE) != 0 && row.field_count > 0 && !_generic_code(model, {symbol}))
                {
                    kept = _captures_row(model, ir, symbol);
                }
            }
            const semantic::type_table_t *types = &model->types;
            core::array_t<bool> function_values = {.allocator = ir->allocator};
            kept = kept && _function_value_types(model, &function_values);
            for (uint32_t type = semantic::BUILT_IN_TYPE_COUNT; type < types->rows.count && kept; type++)
            {
                // A literal's while it waited is no value's (AQ691).
                kept = semantic::mentions_untyped(types, {type}) || _type_rows(model, ir, type, &function_values, used.vectors);
            }
            core::destroy(&function_values);
            for (uint32_t at = 0; at < model->conversions.count && kept; at++)
            {
                kept = _wrap_row(model, ir, model->conversions.data[at].held);
            }
            return kept && _structures_completed(model, ir, 0);
        }

        // The type a method is of: its receiver's, the symbol after a script's method's own, and the first parameter of
        // a host's, which declares no symbol of its own (20).
        static semantic::type_t _receiver_type(const semantic::model_t *model, semantic::symbol_t method)
        {
            const semantic::symbol_row_t &row = semantic::symbol(model, method);
            return has_place(row) ? semantic::symbol(model, {method._value + 1}).type : semantic::parameter_type(&model->types, row.type, 0);
        }

        // What a function is named in bytecode but for its module's path, read from the model alone and appended to
        // `names`: an inline function by what holds it, then `.function@` and its `function` word's line and column,
        // `main.function@7:22` (12, 006/01 R7); a method by its receiver's type, `counter.next`; and an instance with
        // its arguments, `largest[int]` and `stack[int].push`, so two instances of one generic are two names
        // (plans/006-abstraction 03 R11). A constant, a field and a case, whose expressions hold inline functions, are
        // their own names, and a length, which has none, is the definition it is written in (04 R4, AQ480), a generic
        // one with its parameters, `box[T]`, since its instances share the length. It climbs out of one inline function
        // or length a call, as deep as the parser lets the source nest them.
        static bool _append_name(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, semantic::symbol_t symbol, core::string_builder_t *names)
        {
            const semantic::symbol_row_t &row = semantic::symbol(model, symbol);
            if (semantic::is_nameless(row.kind))
            {
                return _append_name(model, program, registry, row.target, names);
            }
            if ((row.flags & semantic::SYMBOL_INLINE) != 0)
            {
                const syntax::tree_t *tree = core::at(&program->files, place_of(row).file);
                source::range_t word = syntax::range(core::at(&tree->tokens.tokens, core::at(&tree->nodes, place_of(row).node).first_token));
                source::position_t position = source::position(registry, word.start);
                return _append_name(model, program, registry, row.target, names) && core::append(names, core::text(".function@")) && core::append_unsigned(names, position.line) && core::append_byte(names, ':') &&
                       core::append_unsigned(names, position.column);
            }
            if (row.kind == semantic::symbol_kind_t::method)
            {
                // The type's name whole, as the type keeps it (E9924's charge, AQ562).
                semantic::type_t receiver = _receiver_type(model, symbol);
                return core::append(names, core::at(&model->types.names, receiver._value)) && core::append_byte(names, '.') && core::append(names, core::text_of(model->interner, row.name));
            }
            if (row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_INSTANCE) != 0)
            {
                const semantic::file_model_t &table = semantic::instance_table(model, row.first_field - model->files.count);
                return core::append(names, {.data = model->instance_names.data + table.name_first, .length = table.name_length});
            }
            bool kept = core::append(names, core::text_of(model->interner, row.name));
            uint32_t parameters = row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_GENERIC) != 0 ? row.field_count : 0;
            for (uint32_t at = 0; at < parameters && kept; at++)
            {
                kept = core::append(names, core::text(at == 0 ? "[" : ", ")) && core::append(names, core::text_of(model->interner, semantic::symbol(model, {row.first_field + at}).name));
            }
            return kept && (parameters == 0 || core::append_byte(names, ']'));
        }

        // The same, made `function`'s own name, for one the source does not name so.
        static bool _own_name(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, const source::registry_t *registry, semantic::symbol_t symbol, function_t *function)
        {
            core::string_builder_t names = {.bytes = ir->names};
            function->own_name_first = names.bytes.count;
            bool kept = _append_name(model, program, registry, symbol, &names);
            function->own_name_length = names.bytes.count - function->own_name_first;
            ir->names = names.bytes;
            return kept;
        }

        static bool _table_declared(const semantic::model_t *model, const program_t *ir, const semantic::conversion_t &pair);
        static bool _declare_table(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const semantic::conversion_t &pair);

        // Every container of the program on its allocator, and every map on the options' seed (V13).
        static void _begin(program_t *ir, const build_options_t &options)
        {
            ir->entry = -1;
            ir->map_seed = options.map_seed;
            ir->_by_symbol.seed = ir->_by_symbol._capacity == 0 ? options.map_seed : ir->_by_symbol.seed;
            ir->structures.allocator = ir->allocator;
            ir->fields.allocator = ir->allocator;
            ir->field_leaves.allocator = ir->allocator;
            ir->constants.allocator = ir->allocator;
            ir->leaves.allocator = ir->allocator;
            ir->constant_references.allocator = ir->allocator;
            ir->strings.allocator = ir->allocator;
            ir->string_bytes.allocator = ir->allocator;
            ir->_by_structure = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_constant = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_array = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_map = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_past_tables = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_visited.allocator = ir->allocator;
            const whole_limits_t &limits = options.whole_limits;
            ir->whole_limits = {.alone = limits.alone > 0 ? limits.alone : WHOLE_ALONE_MAXIMUM,
                                .base = limits.base > 0 ? limits.base : WHOLE_BASE_MAXIMUM,
                                .total = limits.total > 0 ? limits.total : WHOLE_TOTAL_MAXIMUM,
                                .walk = limits.walk > 0 ? limits.walk : WHOLE_WALK_MAXIMUM};
            ir->_by_string = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->arrays.allocator = ir->allocator;
            ir->maps.allocator = ir->allocator;
            ir->_by_optional = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->text_types.allocator = ir->allocator;
            ir->text_children.allocator = ir->allocator;
            ir->text_names.allocator = ir->allocator;
            ir->_by_text = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_formats = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->signatures.allocator = ir->allocator;
            ir->members.allocator = ir->allocator;
            ir->layout_words.allocator = ir->allocator;
            ir->host_types.allocator = ir->allocator;
            ir->host_constants.allocator = ir->allocator;
            ir->host_names.allocator = ir->allocator;
            ir->entry_texts.allocator = ir->allocator;
            ir->type_defaults.allocator = ir->allocator;
            ir->listing = bytecode::listing(ir->allocator);
            ir->root_path.allocator = ir->allocator;
            ir->method_tables.allocator = ir->allocator;
            ir->method_table_functions.allocator = ir->allocator;
            ir->names.allocator = ir->allocator;
            ir->_by_captures = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_made = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_host = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_wrap = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_table = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->_by_built_in = {.allocator = ir->allocator, .seed = options.map_seed};
            ir->format_count = 0;
            ir->_separator = UINT32_MAX;
            ir->equatable.allocator = ir->allocator;
            ir->_file_modules.allocator = ir->allocator;
            ir->_path_firsts.allocator = ir->allocator;
        }

        // A function's declaration, its module's path at `path_first` in `module_paths`: its signature, its names, and
        // whether a host can call it, unbuilt. False when refused.
        static bool _declare_function(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, uint32_t symbol, uint32_t module, uint32_t path_first)
        {
            const semantic::type_table_t *types = &model->types;
            const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
            const allocator_t *allocator = ir->allocator;
            const syntax::tree_t *tree = core::at(&program->files, place_of(row).file);
            // A method is a function whose first parameter is its receiver (005/02 R2), named `type.name`: its
            // type's name to its own.
            bool method = row.kind == semantic::symbol_kind_t::method;
            source::range_t name = syntax::range(tree, place_of(row).name_node);
            if (method)
            {
                name.start = syntax::range(tree, syntax::child(tree, place_of(row).node, syntax::past_annotations(tree, place_of(row).node))).start;
            }
            function_t function = {
                .symbol = {symbol},
                .file = place_of(row).file,
                .name = name,
                .callable = module == 0 && !(row.flags & semantic::SYMBOL_INSTANCE) && !_takes_a_function(types, row.type), // a method too, `mover.update`; an instance is never a host's to call (14)
                .first_text = 0,
                .module_path_first = path_first,
                .module_path_length = module == 0 ? 0 : program->modules.data[module].path.length,
                .signature = {.first_type = ir->types.count, .first_mode = ir->modes.count},
                .built = false,
            };
            _empty_body(&function, allocator, ir->map_seed);
            bool kept = _signature_run(model, ir, row.type, &function.signature);
            if ((row.flags & semantic::SYMBOL_INLINE) != 0)
            {
                // An inline function (006/01 R7): no host's to call, its place its `function` word.
                function.callable = false;
                function.name = syntax::range(core::at(&tree->tokens.tokens, core::at(&tree->nodes, place_of(row).node).first_token));
            }
            if ((row.flags & (semantic::SYMBOL_INLINE | semantic::SYMBOL_INSTANCE)) != 0)
            {
                kept = kept && _own_name(model, program, ir, registry, {symbol}, &function);
            }
            // Its limits at its name; an instance's, an inline function's in one too, at the call or type that
            // asked for the instance, the note naming it (plans/006-abstraction 03 AQ453).
            function.limited_at = function.name;
            const semantic::symbol_row_t &outer = semantic::symbol(model, _outermost(model, {symbol}));
            if ((outer.flags & semantic::SYMBOL_INSTANCE) != 0 && kept)
            {
                const semantic::file_model_t &table = semantic::instance_table(model, outer.first_field - model->files.count);
                core::string_builder_t note = {.bytes = ir->names};
                function.limit_note_first = note.bytes.count;
                kept = core::append(&note, core::text("in its instance `")) && core::append(&note, {.data = model->instance_names.data + table.name_first, .length = table.name_length}) && core::append(&note, core::text("`"));
                function.limit_note_length = note.bytes.count - function.limit_note_first;
                ir->names = note.bytes;
                function.limited_at = table.asked;
            }
            uint32_t index = ir->functions.count;
            if (!kept || !core::push(&ir->functions, function))
            {
                _destroy_body(&function);
                return false;
            }
            return core::insert(&ir->_by_symbol, symbol, index); // the program's from its push, destroyed with it
        }

        // A host's function's whole name, `test.square`, or a method's, `test.object.doubled`.
        static bool _append_host_name(const semantic::program_t *program, core::string_builder_t *names, const host::function_t &function)
        {
            const host::declarations_t *host = program->source.host;
            return core::append(names, function.type == host::NO_TYPE ? host->modules.data[function.module].path : host->types.data[function.type].name) && core::append_byte(names, '.') && core::append(names, function.name);
        }

        // The host's function or method a symbol stands for, its row; null for one of the script's.
        static const host::function_t *_hosts_function(const semantic::program_t *program, const semantic::symbol_row_t &row)
        {
            bool function = row.kind == semantic::symbol_kind_t::function || row.kind == semantic::symbol_kind_t::method;
            return function && !has_place(row) ? &program->source.host->functions.data[row.first_field] : nullptr;
        }

        // A built-in, or a function of the host's (20), made a function value (006/01 R18, R22, R24): keyed by its
        // symbol and form; no source of its own and no host's to call, named as it is written, `math.sqrt`,
        // `strings.join`, `abs`, `test.square`.
        static bool _declare_built_in_value(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, const semantic::built_in_value_t &made)
        {
            const semantic::symbol_row_t &row = semantic::symbol(model, made.symbol);
            function_t function = {.symbol = made.symbol, .file = 0, .name = {}, .callable = false, .no_source = true, .built = false};
            function.made_form = made.form;
            _empty_body(&function, ir->allocator, ir->map_seed);
            core::string_builder_t names = {.bytes = ir->names};
            function.own_name_first = names.bytes.count;
            const char *module = semantic::is_math_function(row.built_in) ? "math." : semantic::is_strings_function(row.built_in) ? "strings." : "";
            const host::function_t *hosts = _hosts_function(program, row);
            bool kept = hosts != nullptr ? _append_host_name(program, &names, *hosts) : core::append(&names, core::text(module)) && core::append(&names, semantic::built_in_name(row.built_in));
            function.own_name_length = names.bytes.count - function.own_name_first;
            ir->names = names.bytes;
            kept = kept && _signature_run(model, ir, made.form, &function.signature);
            uint32_t index = ir->functions.count;
            if (!kept || !core::push(&ir->functions, function))
            {
                _destroy_body(&function);
                return false;
            }
            return core::insert(&ir->_by_made, uint64_t{made.symbol._value} << 32 | made.form._value, index);
        }

        static bool _declare_host_uses(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir);
        static bool _grow_host_functions(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, core::view_t<const semantic::symbol_t> functions);

        static bool _declare(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const build_options_t &options)
        {
            _begin(ir, options);
            // Each struct's equality mark, once the structs are all declared, which no function's build adds to
            // (AQ447).
            if (!_declare_structures(model, ir) || !equality_marks(ir, &ir->equatable))
            {
                return false;
            }
            // Each file's module, and each module's path but the root's in `module_paths`, once: the root is the
            // program's first module (the resolver's order), whose functions a host can call (20).
            core::array_t<uint32_t> module_of = {.allocator = ir->allocator};
            core::array_t<uint32_t> path_first = {.allocator = ir->allocator};
            bool declared_all = core::resize(&module_of, program->files.count) && core::resize(&path_first, program->modules.count);
            for (uint32_t module = 0; module < program->modules.count && declared_all; module++)
            {
                const semantic::module_t &row = program->modules.data[module];
                for (uint32_t file = row.first_file; file < row.first_file + row.file_count; file++)
                {
                    module_of.data[file] = module;
                }
                path_first.data[module] = ir->module_paths.count;
                for (uint32_t at = 0; module > 0 && at < row.path.length && declared_all; at++)
                {
                    declared_all = core::push(&ir->module_paths, row.path.data[at]);
                }
            }
            for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && declared_all; symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                // A generic is built only as its instances, each a function of its own after every collected symbol,
                // so in the order they were first asked for (plans/006-abstraction 03 R11).
                if ((row.kind != semantic::symbol_kind_t::function && row.kind != semantic::symbol_kind_t::method) || _generic_code(model, {symbol}))
                {
                    continue;
                }
                uint32_t module = module_of.data[place_of(row).file];
                declared_all = _declare_function(model, program, registry, ir, symbol, module, path_first.data[module]);
                if (declared_all && model->entry._value == symbol)
                {
                    ir->entry = static_cast<int32_t>(ir->functions.count - 1);
                }
            }
            core::destroy(&module_of);
            core::destroy(&path_first);
            // Each built-in made a function value: after the script's functions, in the order the checker first met
            // each.
            for (uint32_t at = 0; at < model->built_in_values.count && declared_all; at++)
            {
                declared_all = _declare_built_in_value(model, program, ir, model->built_in_values.data[at]);
            }
            // Each conversion's method table, in the order the checker first met each pair.
            for (uint32_t at = 0; at < model->conversions.count && declared_all; at++)
            {
                declared_all = _declare_table(model, program, registry, ir, model->conversions.data[at]);
            }
            return declared_all && _declare_host_uses(model, program, registry, ir);
        }

        bool declare(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const build_options_t &options)
        {
            return _declare(model, program, registry, ir, options);
        }

        bool begin_growth(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, const build_options_t &options)
        {
            _begin(ir, options);
            // Each file's module, and each module's path's first byte, kept for the growths.
            bool kept = core::resize(&ir->_file_modules, program->files.count) && core::resize(&ir->_path_firsts, program->modules.count);
            for (uint32_t module = 0; module < program->modules.count && kept; module++)
            {
                const semantic::module_t &row = program->modules.data[module];
                for (uint32_t file = row.first_file; file < row.first_file + row.file_count; file++)
                {
                    ir->_file_modules.data[file] = module;
                }
                ir->_path_firsts.data[module] = ir->module_paths.count;
                for (uint32_t at = 0; module > 0 && at < row.path.length && kept; at++)
                {
                    kept = core::push(&ir->module_paths, row.path.data[at]);
                }
            }
            // The string's structure, which any growth may use, completed.
            return kept && _string_row(ir) && _structures_completed(model, ir, 0) && equality_marks(ir, &ir->equatable);
        }

        bool grow(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const growth_t &growth)
        {
            const semantic::type_table_t *types = &model->types;
            uint32_t first = ir->structures.count;
            bool kept = true;
            // Its records: the structs and payload enums it names, then its inline functions' captures, then a record
            // for each of its types, then each held scalar's of its conversions; each completed after them.
            for (uint32_t at = 0; at < growth.records.count && kept; at++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, growth.records.data[at]);
                if ((row.kind == semantic::symbol_kind_t::structure || row.kind == semantic::symbol_kind_t::enumeration) && !semantic::mentions_parameter(types, row.type))
                {
                    kept = _record_rows(model, ir, growth.records.data[at]._value);
                }
            }
            for (uint32_t at = 0; at < growth.functions.count && kept; at++)
            {
                uint32_t symbol = growth.functions.data[at]._value;
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if (row.kind == semantic::symbol_kind_t::function && (row.flags & semantic::SYMBOL_INLINE) != 0 && row.field_count > 0 && !_generic_code(model, {symbol}))
                {
                    kept = _captures_row(model, ir, symbol);
                }
            }
            for (uint32_t at = 0; at < growth.types.count && kept; at++)
            {
                semantic::type_t type = growth.types.data[at];
                PYCO_SCRIPT_ASSERT(at == 0 || growth.types.data[at - 1]._value < type._value, "a growth's types ascending");
                // A matrix's columns' vector first, should no node have met it.
                semantic::type_t column = semantic::is_matrix(types, type) ? semantic::matrix_column(types, type) : semantic::type_t{0};
                if (column._value != 0 && core::find(&ir->_by_structure, column._value) == nullptr)
                {
                    kept = _type_rows(model, ir, column._value, nullptr, nullptr);
                }
                kept = kept && (core::find(&ir->_by_structure, type._value) != nullptr || _type_rows(model, ir, type._value, nullptr, nullptr));
            }
            for (uint32_t at = 0; at < growth.conversions.count && kept; at++)
            {
                kept = _wrap_row(model, ir, model->conversions.data[growth.conversions.data[at]].held);
            }
            kept = kept && _structures_completed(model, ir, first) && equality_marks(ir, &ir->equatable, first);
            // Its functions, its built-ins made values and its tables, after every standing one; and those of its
            // host's it would call, whose call ends its run (18).
            kept = kept && _grow_host_functions(model, program, registry, ir, growth.functions);
            for (uint32_t at = 0; at < growth.functions.count && kept; at++)
            {
                uint32_t symbol = growth.functions.data[at]._value;
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if ((row.kind == semantic::symbol_kind_t::function || row.kind == semantic::symbol_kind_t::method) && has_place(row) && !_generic_code(model, {symbol}))
                {
                    uint32_t module = ir->_file_modules.data[place_of(row).file];
                    kept = _declare_function(model, program, registry, ir, symbol, module, ir->_path_firsts.data[module]);
                    // No host calls the compile-time program, so its name index stays empty and a growth inserts into
                    // nothing sorted (R19).
                    if (kept)
                    {
                        ir->functions.data[ir->functions.count - 1].callable = false;
                    }
                }
            }
            for (uint32_t at = 0; at < growth.built_ins.count && kept; at++)
            {
                kept = _declare_built_in_value(model, program, ir, model->built_in_values.data[growth.built_ins.data[at]]);
            }
            for (uint32_t at = 0; at < growth.conversions.count && kept; at++)
            {
                const semantic::conversion_t &pair = model->conversions.data[growth.conversions.data[at]];
                kept = !_table_declared(model, ir, pair) || _declare_table(model, program, registry, ir, pair);
            }
            return kept;
        }

        bool declare_constant(const semantic::model_t *model, const semantic::program_t *program, program_t *ir, semantic::symbol_t constant, semantic::type_t signature, uint32_t *index)
        {
            const semantic::symbol_row_t &row = semantic::symbol(model, constant);
            const syntax::tree_t *tree = core::at(&program->files, place_of(row).file);
            function_t function = {.symbol = constant, .file = place_of(row).file, .name = syntax::range(tree, place_of(row).name_node), .callable = false, .no_source = false, .built = false};
            function.constant = constant;
            // Its limits at the constant's expression (`semantic::run_expression`), noting that the program that passed
            // them is the constant's compile-time program (R3 (b)'s ruling of 2026-12-01): a limit of the made
            // function's own, or of that program's whole.
            function.limited_at = syntax::range(tree, semantic::run_expression(tree, row));
            core::string_builder_t note = {.bytes = ir->names};
            function.limit_note_first = note.bytes.count;
            bool kept = core::append(&note, core::text("in the constant's compile-time program"));
            function.limit_note_length = note.bytes.count - function.limit_note_first;
            ir->names = note.bytes;
            _empty_body(&function, ir->allocator, ir->map_seed);
            kept = kept && _signature_run(model, ir, signature, &function.signature);
            *index = ir->functions.count;
            if (!kept || !core::push(&ir->functions, function))
            {
                _destroy_body(&function);
                return false;
            }
            return true;
        }

        // A held scalar's method made a table's function (006/02 R5, 01 R22, R24): the struct of the scalar alone its
        // receiver, by `&` or, for a `mutable` member, `&mutable`, then the member's parameters, its results the
        // member's; no source of its own and no host's to call, named as the method is, `meters.doubled`. Its index, or
        // UINT32_MAX when refused.
        static uint32_t _declare_adapter(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, semantic::symbol_t method, type_t wrap, const interface_member_t &member)
        {
            uint32_t own = 0;
            const host::function_t *hosts = _hosts_function(program, semantic::symbol(model, method));
            if (hosts == nullptr && !function_of(ir, method, &own))
            {
                return UINT32_MAX;
            }
            function_t function = {.symbol = method, .file = 0, .name = {}, .callable = false, .no_source = true, .built = false};
            function.adapted = wrap;
            bool kept = true;
            if (hosts != nullptr)
            {
                core::string_builder_t names = {.bytes = ir->names};
                function.own_name_first = names.bytes.count;
                kept = _append_host_name(program, &names, *hosts);
                function.own_name_length = names.bytes.count - function.own_name_first;
                ir->names = names.bytes;
            }
            kept = kept && (hosts != nullptr || _own_name(model, program, ir, registry, method, &function));
            const signature_t wanted = ir->signatures.data[member.signature];
            function.signature = {.first_type = ir->types.count, .first_mode = ir->modes.count, .parameter_count = wanted.parameter_count + 1, .result_count = wanted.result_count,
                                  .write_back_count = wanted.write_back_count};
            kept = kept && core::push(&ir->types, wrap) && core::push(&ir->modes, member.is_mutable ? semantic::parameter_mode_t::mutable_reference : semantic::parameter_mode_t::reference);
            for (uint32_t index = 0; index < wanted.parameter_count + wanted.result_count && kept; index++)
            {
                type_t type = ir->types.data[wanted.first_type + index]; // read before the push may move the array
                kept = core::push(&ir->types, type);
            }
            for (uint32_t index = 0; index < wanted.parameter_count && kept; index++)
            {
                semantic::parameter_mode_t mode = ir->modes.data[wanted.first_mode + index];
                kept = core::push(&ir->modes, mode);
            }
            _empty_body(&function, ir->allocator, ir->map_seed);
            uint32_t index = ir->functions.count;
            if (!kept || !core::push(&ir->functions, function) || !core::insert(&ir->_by_made, uint64_t{method._value} << 32 | UINT32_MAX, index))
            {
                _destroy_body(&function);
                return UINT32_MAX;
            }
            return index;
        }

        // A built-in type's method made a table's function (006/02 R16, U1, 01 R22, R24): the held record its receiver,
        // by `&` or, for a `mutable` member, `&mutable`, then the member's parameters and results; no source of its own
        // and no host's to call, named as the method is written, `[]int.push`, `string.length`; once a held type, a
        // method and a member's signature. Its index, or UINT32_MAX when refused.
        static uint32_t _declare_built_in_adapter(const semantic::model_t *model, program_t *ir, semantic::type_t held, type_t receiver, semantic::resolution_t resolution, const interface_member_t &member,
                                                  semantic::symbol_t member_symbol)
        {
            uint64_t key = uint64_t{held._value} << 32 | uint64_t{static_cast<uint32_t>(resolution) & 0xFFu} << 24 | (member.signature & 0xFFFFFFu);
            if (const uint32_t *found = core::find(&ir->_by_built_in, key))
            {
                return *found;
            }
            function_t function = {.symbol = {0}, .file = 0, .name = {}, .callable = false, .no_source = true, .built = false};
            function.adapted = receiver;
            function.built_in_method = resolution;
            if (resolution == semantic::resolution_t::array_sort_by)
            {
                // Its keys' array, `[]K`, which the checker interned where the member's key met the method (R16).
                semantic::type_t key_function = semantic::parameter_type(&model->types, semantic::symbol(model, member_symbol).type, 0);
                semantic::type_t keys = {0};
                function.made_form = semantic::find_array(&model->types, semantic::result_type(&model->types, key_function), &keys) ? keys : semantic::type_t{0};
            }
            core::string_builder_t names = {.bytes = ir->names};
            function.own_name_first = names.bytes.count;
            bool kept = semantic::append_type_name(&names, &model->types, held) && core::append(&names, core::text(".")) && core::append(&names, semantic::built_in_method_name(resolution));
            function.own_name_length = names.bytes.count - function.own_name_first;
            ir->names = names.bytes;
            const signature_t wanted = ir->signatures.data[member.signature];
            function.signature = {.first_type = ir->types.count, .first_mode = ir->modes.count, .parameter_count = wanted.parameter_count + 1, .result_count = wanted.result_count,
                                  .write_back_count = wanted.write_back_count};
            kept = kept && core::push(&ir->types, receiver) && core::push(&ir->modes, member.is_mutable ? semantic::parameter_mode_t::mutable_reference : semantic::parameter_mode_t::reference);
            for (uint32_t index = 0; index < wanted.parameter_count + wanted.result_count && kept; index++)
            {
                type_t type = ir->types.data[wanted.first_type + index]; // read before the push may move the array
                kept = core::push(&ir->types, type);
            }
            for (uint32_t index = 0; index < wanted.parameter_count && kept; index++)
            {
                semantic::parameter_mode_t mode = ir->modes.data[wanted.first_mode + index];
                kept = core::push(&ir->modes, mode);
            }
            _empty_body(&function, ir->allocator, ir->map_seed);
            uint32_t index = ir->functions.count;
            if (!kept || !core::push(&ir->functions, function) || !core::insert(&ir->_by_built_in, key, index))
            {
                _destroy_body(&function);
                return UINT32_MAX;
            }
            return index;
        }

        // Each conversion's method table (006/02 R3, R5), in the order the checker first met each pair: its functions
        // in its interface's members' order. A method that takes its receiver by address, a struct's or an enum's with
        // payloads, is its own function; one that takes it by value, a held scalar's, is a made function, once a method
        // (`_declare_adapter`), after the built-ins'.
        static bool _declare_table(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const semantic::conversion_t &pair)
        {
            type_t interface = _lowered(model, ir, pair.interface);
            type_t held = _lowered(model, ir, pair.held);
            // A scalar and an interface's record are held in their struct of them alone, which a record's table
            // holds (R5, R21); a struct is held as it is.
            bool wrapped = !is_structure(held) || is_interface(ir, held);
            const uint32_t *wrap = wrapped ? core::find(&ir->_by_wrap, held._value) : nullptr;
            bool kept = is_interface(ir, interface) && (!wrapped || wrap != nullptr);
            uint32_t members = kept ? structure(ir, interface).member_count : 0;
            type_t holding = kept && is_structure(held) && wrapped ? type_t{*wrap} : held;
            method_table_t table = {.interface = interface, .held = holding, .first_function = ir->method_table_functions.count};
            for (uint32_t member = 0; member < members && kept; member++)
            {
                const semantic::conversion_method_t entry = model->conversion_methods.data[pair.first_method + member];
                semantic::symbol_t method = entry.method;
                uint32_t function = UINT32_MAX;
                if (entry.built_in != semantic::resolution_t::none)
                {
                    // A built-in type's method (R16), its held record its receiver.
                    semantic::symbol_t member_symbol = {semantic::interface_symbol(&model->types, pair.interface) + 1 + member};
                    function = _declare_built_in_adapter(model, ir, pair.held, holding, entry.built_in, interface_member(ir, interface, member), member_symbol);
                    kept = function != UINT32_MAX;
                }
                else if (wrap == nullptr)
                {
                    // A method the checker gave that is no function of the program is the checker's defect, never
                    // a refusal: its entry is left past the functions, so the IR's verifier refuses the table and
                    // the compile ends `faulted` (AQ467: a generic type's method, not its instance, had ended it
                    // `refused`).
                    const semantic::symbol_row_t &row = semantic::symbol(model, method);
                    if (_hosts_function(program, row) != nullptr)
                    {
                        // The host's method of a value type (20), called by a function of the program's own.
                        kept = made_function_of(ir, method, row.type, &function) || (_declare_built_in_value(model, program, ir, {.symbol = method, .form = row.type}) && made_function_of(ir, method, row.type, &function));
                    }
                    else
                    {
                        function = function_of(ir, method, &function) ? function : UINT32_MAX;
                    }
                }
                else
                {
                    const uint32_t *made = core::find(&ir->_by_made, uint64_t{method._value} << 32 | UINT32_MAX);
                    function = made != nullptr ? *made : _declare_adapter(model, program, registry, ir, method, {*wrap}, interface_member(ir, interface, member));
                    kept = function != UINT32_MAX;
                }
                kept = kept && core::push(&ir->method_table_functions, function);
            }
            // Keyed by the checker's types, the pair's: two held types of one lowered type, two distinct scalars
            // of one base each with its own methods, are two tables (AQ442: the second took the first's).
            kept = kept && core::insert(&ir->_by_table, uint64_t{pair.interface._value} << 32 | pair.held._value, ir->method_tables.count) && core::push(&ir->method_tables, table);
            return kept;
        }

        // The compile-time program holds a pair's table only when each of its methods is a function of the program's
        // or a built-in's: a conversion the closure's code makes reaches its pair's methods (04 R14).
        static bool _table_declared(const semantic::model_t *model, const program_t *ir, const semantic::conversion_t &pair)
        {
            if (!is_interface(ir, _lowered(model, ir, pair.interface)) || same(_lowered(model, ir, pair.held), TYPE_NONE))
            {
                return false; // a pair of records the run does not reach
            }
            const semantic::symbol_row_t &definition = semantic::symbol(model, {semantic::interface_symbol(&model->types, pair.interface)});
            for (uint32_t member = 0; member < definition.field_count; member++)
            {
                const semantic::conversion_method_t entry = model->conversion_methods.data[pair.first_method + member];
                uint32_t function = 0;
                bool hosts = entry.built_in == semantic::resolution_t::none && !has_place(semantic::symbol(model, entry.method));
                if (hosts ? core::find(&ir->_by_host, entry.method._value) == nullptr : entry.built_in == semantic::resolution_t::none && !function_of(ir, entry.method, &function))
                {
                    return false;
                }
            }
            return true;
        }

        // ---- the builder's state ------------------------------------------------------------------------------------

        // A run of variables in the builder's `written_variables`.
        struct _range_t
        {
            uint32_t first;
            uint32_t count;
        };

        // The selector of a defer chain, and then the values a `return` takes through one.
        constexpr uint32_t _SELECTOR_VARIABLE = 0;
        constexpr uint32_t _FIRST_RETURN_VARIABLE = 1;
        constexpr uint32_t _NO_PENDING = UINT32_MAX;
        constexpr uint32_t _NO_JOIN = UINT32_MAX;
        constexpr uint32_t _NO_VARIABLE = UINT32_MAX;

        // Where a defer chain's selector sends it: the block's own continuation, the return, or a loop's `break` or
        // `continue`, by the loop's place among those open.
        constexpr uint32_t _CODE_FALLTHROUGH = 0;
        constexpr uint32_t _CODE_RETURN = 1;

        static uint32_t _code_break(uint32_t loop)
        {
            return 2 + 2 * loop;
        }

        static uint32_t _code_continue(uint32_t loop)
        {
            return 3 + 2 * loop;
        }

        // A block several edges may reach. It takes `extras` values of `extra_type` from each edge before its
        // variables': a `&&` chain's or a ternary's value.
        struct _join_t
        {
            uint32_t block;  // NO_BLOCK until an edge reaches it
            uint32_t region; // the region it is built in
            _range_t variables;
            uint32_t extras;
            type_t extra_type;
            uint32_t flags; // BLOCK_* for its block
            uint32_t first_pending;
        };

        // An edge made before its join was built, with the values it passes from `first_value` on in `snapshots`.
        struct _pending_t
        {
            uint32_t edge;
            uint32_t first_value;
            uint32_t next;
        };

        struct _loop_t
        {
            uint32_t node;
            uint32_t region;
            uint32_t merge;         // a join
            uint32_t continue_join; // a `for`'s continue target, a join; _NO_JOIN for a `while`
            uint32_t header;        // a `while`'s header, its continue target, a block of the header's variables
            _range_t header_variables;
        };

        // A block being built, and its `defer`s.
        struct _scope_t
        {
            uint32_t node;
            uint32_t region;
            uint32_t loops; // the loops open when it began, which its chain's exits may reach
            uint32_t first_defer;
            uint32_t defer_count;
            uint32_t first_mark;   // its chain's codes in `marks`, one byte each, once it has a `defer`
            uint32_t continuation; // the join after its chain
        };

        struct _defer_t
        {
            uint32_t node;
            uint32_t cleanup; // a join
        };

        // The pre-walk's open blocks and constructs.
        struct _walk_block_t
        {
            uint32_t defers; // `defer`s so far
            uint32_t loops;  // the loops open when it began
        };

        struct _open_t
        {
            uint32_t node;
            uint32_t first; // its writes in `collected`
            uint32_t first_variable;
            uint32_t depth;
            bool block;
        };

        // A call's declared results, or one value: its scalars' values consecutive from `first`, and its structs'
        // temporaries consecutive from `first_slot` (005/01 R5), each result's kind by its type in the signature.
        struct _values_t
        {
            value_t first; // consecutive values from it
            uint32_t count;
            uint32_t first_slot;
            const type_t *types; // the declared results' types, or null for one scalar value
        };

        // A struct's place while it is built (005/01 R3): a slot, and its path's field indices from `first` on in the
        // builder's `path`.
        struct _place_t
        {
            uint32_t slot;
            uint32_t first;
            uint32_t count;
        };

        struct _chain_t;

        // A method's receiver, its parameter 0 (005/02 R2): a struct's place by address, or a distinct scalar's value,
        // by M3's write-back into its variable or its field's place when the method is mutable.
        struct _receiver_t
        {
            _place_t place;
            value_t value;
            bool scalar;
            bool written_back;
            uint32_t variable; // the scalar's, or none
            _place_t field;    // the scalar field's place, or none
            // Through an element (06 R4, AQ207): found as a deferred argument is, its path's indexes before the
            // arguments and its binding, or a scalar's load, after every one; `node` and `end` its path.
            bool deferred;
            bool writable;
            uint32_t node;
            uint32_t end;
            // A `?.` step's (AQ617, AQ626): the chain whose step at `end` it is the receiver of; null for any other's.
            const _chain_t *chain;
            // A member's call (006/02 R12): the interface value's type, its receiver the value's slot, never a struct's
            // place by address; TYPE_NONE for a method's.
            type_t interface;
        };

        // A reference loop's scalar element (plans/005-data 06 R43's Q1): its variable, read as a value, and every
        // write of it stored into the element at the loop's index, where the array or the fixed array stands.
        struct _element_variable_t
        {
            uint32_t variable;
            _place_t items;
            value_t index; // an array's index, or a map's live position (005/07 R7)
            bool fixed;
            bool map;
            bool span; // a span's element, written back by span_store (005/07 R23)
        };

        // An assignment's target, its parts evaluated and nothing of it bound (04, AQ618): its path's indexes, from
        // `first` in `deferred_indexes`, and a map's key, a scalar's value or a record's place.
        struct _target_t
        {
            uint32_t first;
            value_t key;
            _place_t key_place;
            uint32_t property; // the suffix after the last property its path names (20), or 0
            value_t handle;    // and the handle that is of
        };

        // A call's argument through an element, made after every argument is evaluated (06 R4.4): its path, its index
        // values from `first_index` in `deferred_indexes`, and where its place or its value goes.
        struct _deferred_argument_t
        {
            uint32_t node;
            uint32_t end;
            uint32_t first_index;
            bool record;
            bool writable;
            const _chain_t *chain; // a `?.` step's receiver's, its step at `end` (AQ617, AQ626); null for any other's
            uint32_t at;         // in `places` for a record's, in `scratch` for a scalar's
            uint32_t write_back; // a scalar `&mutable` one's in `write_backs`, or UINT32_MAX
            type_t type;
            // A span's (005/07 R23): made last into a temporary from its source, its place when its path reaches no
            // element (else `node` to `end` with its indexes), a part of it when `sliced`, between its two bounds.
            bool span;
            bool sliced;
            bool through;
            _place_t source;
            value_t bounds[2];
            // A function value's (006/01 R5): the function `made`, made into a temporary after every other argument,
            // so the make and its call share a block; `source` its captures' place when it takes them.
            bool function_value;
            uint32_t made;
        };

        // A scalar element's write-back (R43's Q1): stored into its array at its index after the call.
        struct _element_store_t
        {
            _place_t array;
            value_t index;
            bool fixed;
            bool span; // a span's element, stored through the span (005/07 R23, AQ267)
        };

        // A property of the host's as a statement writes a part of its value (20): the target's node, the suffix after
        // the property's, and the slot its value was got into, where the target's path then starts.
        struct _held_property_t
        {
            uint32_t node;
            uint32_t from;
            uint32_t slot;
        };

        struct _builder_t
        {
            const semantic::model_t *model;
            const semantic::program_t *program;
            const source::registry_t *registry; // the sources, whose text gives a text type's names (005/05 R25)
            program_t *ir;
            function_t *function;
            const syntax::tree_t *tree;
            uint32_t file;
            const allocator_t *allocator;
            bool refused; // an allocator refused
            bool limited; // E9908: the function's IR passed its limit
            bool faulted; // a gap the checker left that no lowering takes (AQ469: never read as a refusal)
            uint64_t limit;
            // What E9908 counts: every operand, every argument of an edge to a loop header, and every value an edge to
            // a join records for the variables its construct writes, which is the IR as R4 constructs it, before a join
            // takes the values its edges agree on. So the builder's work, too, is bounded by the source's size.
            uint64_t counted;
            uint32_t current; // the block being built, NO_BLOCK where no code can run
            uint32_t region;
            uint32_t declared_results;
            uint32_t scalar_results; // the declared results a return carries as values: the scalars
            // A return passes a defer chain (the pre-walk's), so each struct result is zeroed at the entry (AQ80).
            bool returns_through_chain;
            // A declaration's slot, which the next call takes as its one struct result's address, and clears (AQ82).
            _place_t destination;
            // The node the checker wrapped (005/04 R2) whose value is being built as its own type's, inside its
            // wrapping, or 0.
            uint32_t unwrapped;
            // The node the checker converted to an interface (006/02 R19) whose value is being built as its own type's,
            // inside its conversion, or 0.
            uint32_t unconverted;
            uint32_t uncast; // the node whose number is being computed in its own type, before its conversion (AQ685)
            // Variables: by symbol, each one's type, the depth of the block that declares it, and its current value.
            core::hash_map_t<uint32_t, uint32_t> variables;
            core::array_t<type_t> variable_types;
            core::array_t<uint32_t> variable_depths;
            core::array_t<value_t> values;
            // The pre-walk's: each construct's written variables, by its node.
            core::hash_map_t<uint32_t, _range_t> written;
            core::array_t<uint32_t> written_variables;
            core::array_t<uint32_t> collected;
            core::array_t<_open_t> open;
            core::array_t<_walk_block_t> walk_blocks;
            core::array_t<uint32_t> walk_loops; // their nodes
            // Building's.
            core::array_t<_join_t> joins;
            core::array_t<_pending_t> pending;
            core::array_t<value_t> snapshots;
            core::array_t<_loop_t> loops;
            core::array_t<_scope_t> scopes;
            core::array_t<_defer_t> defers;
            core::array_t<uint8_t> marks;
            core::array_t<value_t> scratch;      // a call's or a return's operands, used as a stack
            core::array_t<uint32_t> write_backs; // a call's `&mutable` arguments' variables, used as a stack
            core::array_t<value_t> positions;    // a join's values while it is built
            _range_t return_variables;           // the return join's: the scalar return values, then `&mutable` parameters
            uint32_t return_join;
            value_t extra; // the extra value of the join last built
            // Structs (005/01 R3): each struct local's and parameter's slot by its symbol, each declared result's slot
            // (0 for a scalar's), each parameter's variable (_NO_VARIABLE for a struct's), and the places being built's
            // paths, used as a stack.
            core::hash_map_t<uint32_t, uint32_t> structure_slots;
            core::hash_map_t<uint32_t, uint32_t> zero_values; // a struct value's: 1 when all its bits are zero (R7)
            // A value's: 1 when it holds a repeated fixed array past CONSTANT_INLINE_BYTES of an element not all zero,
            // which code fills in its place when the value is written whole (005/06 R35), 2 when not.
            core::hash_map_t<uint32_t, uint32_t> filled_values;
            // The constants an outermost loop reads that the program may not hold whole (`whole_limits_t`), made once
            // before it: the pre-walk's, each such loop's run of them by its node; and, while one is built, the
            // temporary that holds each, by its value.
            core::hash_map_t<uint32_t, _range_t> loop_constants;
            core::array_t<uint32_t> made_values;
            core::hash_map_t<uint32_t, uint32_t> made_constants;
            uint32_t walk_outermost; // the outermost loop the pre-walk is in, its bounds and condition among it; 0 for none
            // Within one writing of such a value: each value of it built so far, the temporary that holds it, which
            // every further place naming it copies (a counted copy, O(1) for an array), so the code is linear in the
            // model's values.
            core::hash_map_t<uint32_t, uint32_t> built_values;
            uint32_t writing; // `_value_into`'s depth: `built_values` is cleared when the outermost ends
            core::array_t<uint32_t> result_slots;
            core::array_t<uint32_t> parameter_variables;
            core::array_t<uint32_t> path;
            core::array_t<_place_t> places;            // a call's or a statement's struct places, used as a stack
            core::array_t<_place_t> write_back_places; // a call's `&mutable` fields' places, beside `write_backs`
            core::array_t<_element_variable_t> element_variables; // the reference loops' scalar elements, innermost last
            core::array_t<_deferred_argument_t> deferred_arguments; // the open calls' element arguments, a stack
            core::array_t<value_t> deferred_indexes;
            _held_property_t held_property; // the one a statement is writing, or a node of 0
            core::array_t<_target_t> targets; // an assignment's, a stack
            // Each element slot's binding, its first `element_reference`, or UINT32_MAX: the chain meets_chain walks
            // when the builder decides a source's copy (AQ232), as the IR verifier's table is.
            core::array_t<uint32_t> element_bindings;
            // Each slot that holds a program constant's bytes, 1, else 0 (plans/006-abstraction 05 R16):
            // `_constant_place`'s temporary, and an element bound of one for reading. As long as the last such slot's
            // index, and one more.
            core::array_t<uint8_t> constant_slots;
            core::array_t<_element_store_t> write_back_elements; // beside `write_backs`, a scalar element's, else none
            core::array_t<type_t> call_types;          // a call's results' types, used as a stack
            // An inline function's (006/01 R6): its captures slot, 0 for none, and each struct capture's field in it,
            // by the capture's symbol; a scalar capture is a variable, its field loaded at the entry.
            uint32_t captures_slot;
            core::hash_map_t<uint32_t, uint32_t> captured;
        };

        static bool _stopped(const _builder_t *builder)
        {
            return builder->refused || builder->limited || builder->faulted;
        }

        static void _refused(_builder_t *builder)
        {
            builder->refused = true;
        }

        // A fault of ours (AQ469): the checker's model holds what no lowering takes; the build ends `faulted`, never
        // `refused`, which a host reads as its allocator's doing, and never by leaving out what it could not lower: a
        // call that gives nothing, or a value nothing uses, has no operand whose lack the verifier would see (AQ717).
        static void _faulted(_builder_t *builder)
        {
            builder->faulted = true;
        }

        template <typename T>
        static void _push(_builder_t *builder, core::array_t<T> *array, const T &value)
        {
            if (!core::push(array, value))
            {
                _refused(builder);
            }
        }

        // ---- the tree and the model ---------------------------------------------------------------------------------

        static const syntax::node_t &_node(const _builder_t *builder, uint32_t node)
        {
            return core::at(&builder->tree->nodes, node);
        }

        static node_kind_t _kind(const _builder_t *builder, uint32_t node)
        {
            return syntax::kind(_node(builder, node));
        }

        static uint32_t _count(const _builder_t *builder, uint32_t node)
        {
            return syntax::child_count(builder->tree, node);
        }

        static uint32_t _child(const _builder_t *builder, uint32_t node, uint32_t index)
        {
            return syntax::child(builder->tree, node, index);
        }

        static token_kind_t _token(const _builder_t *builder, uint32_t token)
        {
            return syntax::kind(core::at(&builder->tree->tokens.tokens, token));
        }

        static source::range_t _range(const _builder_t *builder, uint32_t node)
        {
            return syntax::range(builder->tree, node);
        }

        static source::range_t _token_range(const _builder_t *builder, uint32_t token)
        {
            return syntax::range(core::at(&builder->tree->tokens.tokens, token));
        }

        static semantic::symbol_t _symbol(const _builder_t *builder, uint32_t node)
        {
            return semantic::symbol_of(builder->model, builder->file, node);
        }

        // A node's IR type: its use type, after any adaptation (05 R7), but its own value's while the builder builds
        // the value a wrapping takes (005/04 R2), and the value a conversion takes, inside it (006/02 R19).
        static type_t _type(const _builder_t *builder, uint32_t node)
        {
            semantic::type_t type = node != 0 && node == builder->uncast        ? semantic::cast_of(builder->model, builder->file, node)
                                    : node != 0 && node == builder->unconverted ? semantic::converted_of(builder->model, builder->file, node).type
                                    : node != 0 && node == builder->unwrapped   ? semantic::wrapped_of(builder->model, builder->file, node)
                                                                                : semantic::type_of(builder->model, builder->file, node);
            // An instance's types are its arguments', never a parameter (plans/006-abstraction 03 R11).
            PYCO_SCRIPT_ASSERT(!semantic::mentions_parameter(&builder->model->types, type), "no type parameter reaches the builder");
            return _lowered(builder->model, builder->ir, type);
        }

        // A struct local's or parameter's slot, or 0.
        static uint32_t _structure_slot(const _builder_t *builder, semantic::symbol_t symbol)
        {
            const uint32_t *found = core::find(&builder->structure_slots, symbol._value);
            return found ? *found : 0;
        }

        static _place_t _no_place(const _builder_t *builder);
        static void _drop_destination(_builder_t *builder);
        static _place_t _field_of(_builder_t *builder, _place_t place, uint32_t index);
        static value_t _load(_builder_t *builder, _place_t place, type_t type, source::range_t range);

        // A struct name's place: a local's or a parameter's slot, or an inline function's capture, its field of the
        // captures slot (006/01 R6).
        static _place_t _name_place(_builder_t *builder, semantic::symbol_t symbol)
        {
            uint32_t slot = _structure_slot(builder, symbol);
            if (slot != 0)
            {
                return {.slot = slot, .first = builder->path.count, .count = 0};
            }
            const uint32_t *field = core::find(&builder->captured, symbol._value);
            if (field == nullptr)
            {
                return _no_place(builder);
            }
            return _field_of(builder, {.slot = builder->captures_slot, .first = builder->path.count, .count = 0}, *field);
        }

        static uint32_t _variable(const _builder_t *builder, semantic::symbol_t symbol)
        {
            const uint32_t *found = core::find(&builder->variables, symbol._value);
            return found ? *found : _NO_VARIABLE;
        }

        // Whether a postfix's suffix is a `?.` step's selector (08).
        static bool _is_optional_step(const _builder_t *builder, uint32_t suffix)
        {
            return _kind(builder, suffix) == node_kind_t::selector && _token(builder, _node(builder, suffix).first_token) == token_kind_t::question_dot;
        }

        static _range_t _written(const _builder_t *builder, uint32_t node)
        {
            const _range_t *found = core::find(&builder->written, node);
            return found ? *found : _range_t{0, 0};
        }

        // ---- the pre-walk -------------------------------------------------------------------------------------------

        // A new slot of the function (005/01 R3), or 0 once the builder has stopped.
        static uint32_t _new_slot(_builder_t *builder, slot_kind_t kind, type_t type, uint32_t index)
        {
            uint32_t slot = builder->function->slots.count;
            _push(builder, &builder->function->slots, slot_t{.kind = kind, .type = type, .index = index});
            return _stopped(builder) ? 0 : slot;
        }

        // A struct local's slot, by its symbol: no variable, since a struct never enters SSA.
        static void _declare_structure(_builder_t *builder, semantic::symbol_t symbol, type_t type, slot_kind_t kind, uint32_t index)
        {
            uint32_t slot = _new_slot(builder, kind, type, index);
            if (slot != 0 && !core::insert(&builder->structure_slots, symbol._value, slot))
            {
                _refused(builder);
            }
        }

        // A new variable, or _NO_VARIABLE once the builder has stopped, when its arrays may not hold it.
        static uint32_t _declare_variable(_builder_t *builder, semantic::symbol_t symbol, type_t type, uint32_t depth)
        {
            uint32_t variable = builder->variable_types.count;
            _push(builder, &builder->variable_types, type);
            _push(builder, &builder->variable_depths, depth);
            _push(builder, &builder->values, value_t{0});
            if (symbol._value != 0 && !core::insert(&builder->variables, symbol._value, variable))
            {
                _refused(builder);
            }
            return _stopped(builder) ? _NO_VARIABLE : variable;
        }

        static void _write(_builder_t *builder, uint32_t variable)
        {
            if (variable != _NO_VARIABLE)
            {
                _push(builder, &builder->collected, variable);
            }
        }

        static void _walk_open(_builder_t *builder, uint32_t node, bool block, uint32_t depth)
        {
            _push(builder, &builder->open, _open_t{.node = node, .first = builder->collected.count, .first_variable = builder->variable_types.count, .depth = depth, .block = block});
        }

        static bool _variable_less(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            PYCO_SCRIPT_UNUSED(user_data);
            return first < second;
        }

        // Closes the innermost construct. Kept, its written variables are what its writes name, once each, but those it
        // declares itself: a block holding a `defer` keeps its own locals, which its chain's deferred blocks read, and
        // drops its nested blocks'. The parent's writes then include what it kept.
        static void _walk_close(_builder_t *builder, bool kept)
        {
            if (builder->open.count == 0)
            {
                return; // its opening was refused
            }
            _open_t open = core::at(&builder->open, builder->open.count - 1);
            builder->open.count--;
            if (!kept || _stopped(builder))
            {
                return;
            }
            core::view_t<uint32_t> writes = {.data = builder->collected.data + open.first, .count = builder->collected.count - open.first};
            if (!core::stable_sort(writes, _variable_less, nullptr, builder->allocator))
            {
                _refused(builder);
                return;
            }
            _range_t range = {.first = builder->written_variables.count, .count = 0};
            for (uint32_t index = 0; index < writes.count; index++)
            {
                uint32_t variable = writes.data[index];
                bool repeated = index > 0 && writes.data[index - 1] == variable;
                bool own = variable >= open.first_variable && !(open.block && core::at(&builder->variable_depths, variable) <= open.depth);
                if (!repeated && !own)
                {
                    _push(builder, &builder->written_variables, variable);
                    range.count++;
                }
            }
            if (_stopped(builder))
            {
                return; // a push refused: the range counts variables `written_variables` may not hold
            }
            if (!core::insert(&builder->written, open.node, range))
            {
                _refused(builder);
            }
            builder->collected.count = open.first;
            for (uint32_t index = 0; index < range.count; index++)
            {
                _push(builder, &builder->collected, core::at(&builder->written_variables, range.first + index));
            }
        }

        // Whether an exit to the loop at `loop` among those open, or out of the function for UINT32_MAX, passes a
        // defer chain: a block between it and its destination holds a `defer` before it.
        static bool _walk_passes_chain(const _builder_t *builder, uint32_t loop)
        {
            for (uint32_t index = builder->walk_blocks.count; index > 0; index--)
            {
                const _walk_block_t &block = core::at(&builder->walk_blocks, index - 1);
                if (loop != UINT32_MAX && block.loops <= loop)
                {
                    return false;
                }
                if (block.defers > 0)
                {
                    return true;
                }
            }
            return false;
        }

        // The loop a `break` or `continue` names by its label, its node; 0 for the innermost.
        static uint32_t _labelled_loop(const _builder_t *builder, uint32_t node)
        {
            if (_count(builder, node) == 0)
            {
                return 0;
            }
            semantic::symbol_t label = _symbol(builder, _child(builder, node, 0));
            return label._value != 0 ? place_of(semantic::symbol(builder->model, label)).node : UINT32_MAX;
        }

        // The loop a `break` or `continue` leaves, by its place among the pre-walk's open loops; UINT32_MAX for none.
        static uint32_t _walk_jump_target(const _builder_t *builder, uint32_t node)
        {
            uint32_t loop = _labelled_loop(builder, node);
            for (uint32_t index = builder->walk_loops.count; index > 0; index--)
            {
                if (loop == 0 || core::at(&builder->walk_loops, index - 1) == loop)
                {
                    return index - 1;
                }
            }
            return UINT32_MAX;
        }

        static void _walk_block(_builder_t *builder, uint32_t block, uint32_t depth);

        // A case pattern's bindings (005/03 R5), each a variable of its field's type, or a struct slot for a record,
        // declared where its arm or its `if`'s block begins, which writes it.
        static void _walk_bindings(_builder_t *builder, uint32_t pattern, uint32_t depth)
        {
            if (_kind(builder, pattern) == node_kind_t::alternatives)
            {
                // The first alternative's names: every other's are the same symbols (005/04 R15), declared once.
                _walk_bindings(builder, _child(builder, pattern, 0), depth);
                return;
            }
            if (_kind(builder, pattern) != node_kind_t::case_pattern)
            {
                return;
            }
            for (uint32_t index = 0; index < _count(builder, pattern); index++)
            {
                uint32_t binding = _child(builder, pattern, index);
                if (_kind(builder, binding) != node_kind_t::name)
                {
                    continue;
                }
                semantic::symbol_t symbol = _symbol(builder, binding);
                type_t type = _lowered(builder->model, builder->ir, semantic::symbol(builder->model, symbol).type);
                if (is_structure(type))
                {
                    _declare_structure(builder, symbol, type, slot_kind_t::local, 0);
                    continue;
                }
                _write(builder, _declare_variable(builder, symbol, type, depth));
            }
        }

        // A declaration's names, each a variable of its type or a struct slot, declared at `depth`, which writes it; a
        // struct's slot of kind `structures`, an element slot for a reference binding's record value (07 R20).
        static void _walk_names(_builder_t *builder, uint32_t bindings, uint32_t depth, slot_kind_t structures = slot_kind_t::local)
        {
            for (uint32_t index = 0; index < _count(builder, bindings); index++)
            {
                uint32_t binding = _child(builder, bindings, index);
                if (_kind(builder, binding) == node_kind_t::name)
                {
                    semantic::symbol_t symbol = _symbol(builder, binding);
                    type_t type = _lowered(builder->model, builder->ir, semantic::symbol(builder->model, symbol).type);
                    if (is_structure(type))
                    {
                        _declare_structure(builder, symbol, type, structures, 0);
                        continue;
                    }
                    _write(builder, _declare_variable(builder, symbol, type, depth));
                }
            }
        }

        static bool _record_value(const semantic::model_t *model, semantic::value_t value);
        static bool _read_made(_builder_t *builder, type_t type, semantic::value_t value);
        static uint32_t _folded_to(const _builder_t *builder, uint32_t node, uint32_t end);
        static void _walk_expression(_builder_t *builder, uint32_t node, uint32_t depth);

        // The expression a statement runs: an `emit`'s call, which is a host's function's like any other (20).
        static uint32_t _stated(const _builder_t *builder, uint32_t statement)
        {
            uint32_t expression = _child(builder, statement, 0);
            return _kind(builder, expression) == node_kind_t::emit ? _child(builder, expression, 0) : expression;
        }

        // A constant the outermost loop the walk is in reads: when it has to be made (`_read_made`), it is made before
        // that loop.
        static void _walk_constant(_builder_t *builder, semantic::value_t value)
        {
            if (builder->walk_outermost == 0 || !_record_value(builder->model, value))
            {
                return;
            }
            type_t type = _lowered(builder->model, builder->ir, semantic::constant(builder->model, value).type);
            if (!is_structure(type) || !_read_made(builder, type, value) || _stopped(builder))
            {
                return;
            }
            _range_t *made = core::find(&builder->loop_constants, builder->walk_outermost);
            if (made == nullptr && !core::insert(&builder->loop_constants, builder->walk_outermost, _range_t{builder->made_values.count, 0}))
            {
                _refused(builder);
                return;
            }
            _push(builder, &builder->made_values, value._value);
            core::find(&builder->loop_constants, builder->walk_outermost)->count++;
        }

        // A value that is written whole where it is given, a declaration's or a returned one: a constant is written
        // into its place and read by nothing else, so no loop makes it before.
        static void _walk_written(_builder_t *builder, uint32_t node, uint32_t depth)
        {
            uint32_t outermost = builder->walk_outermost;
            bool constant = !_stopped(builder) && semantic::value_of(builder->model, builder->file, node)._value != 0;
            builder->walk_outermost = constant ? 0 : outermost;
            _walk_expression(builder, node, depth);
            builder->walk_outermost = outermost;
        }

        static void _walk_expression(_builder_t *builder, uint32_t node, uint32_t depth)
        {
            if (_stopped(builder))
            {
                return;
            }
            node_kind_t kind = _kind(builder, node);
            if (kind == node_kind_t::case_pattern || kind == node_kind_t::alternatives)
            {
                _walk_bindings(builder, node, depth); // its case's value is recorded at it, and its bindings still run
                return;
            }
            if (semantic::value_of(builder->model, builder->file, node)._value != 0)
            {
                if (kind == node_kind_t::is_test)
                {
                    _walk_bindings(builder, _child(builder, node, 1), depth); // a constant subject's, which its block unpacks
                }
                _walk_constant(builder, semantic::value_of(builder->model, builder->file, node));
                return; // a constant computes nothing when it runs, but one a loop reads may be made before it
            }
            // One converted to an interface is its conversion's (006/02 R19), read where it stands as the interface
            // value is made (`_converted_into`).
            semantic::value_t held = semantic::converted_of(builder->model, builder->file, node).value;
            if (held._value != 0)
            {
                _walk_constant(builder, held);
                return;
            }
            if (kind == node_kind_t::inline_function)
            {
                return; // a function of its own (006/01 R6), whose captures are read where it is made
            }
            if (kind == node_kind_t::mutable_argument)
            {
                // Its path written through: a name's variable written, any other path walked first as the expression it
                // is, its index's bindings and calls among it (AQ245, as an assignment's target is).
                uint32_t path = _child(builder, node, 0);
                if (_kind(builder, path) != node_kind_t::name)
                {
                    _walk_expression(builder, path, depth);
                }
                _write(builder, _variable(builder, _symbol(builder, path)));
                return;
            }
            if (kind == node_kind_t::binding_condition)
            {
                // `if value := maybe`: its value, then its names, its block's (005/04 R3); `if &value := scores[key]`'s
                // record value the value itself, an element slot bound in the block (07 R20).
                bool reference = (_node(builder, node).flags & syntax::NODE_REFERENCE) != 0;
                _walk_expression(builder, _child(builder, node, 1), depth);
                _walk_names(builder, _child(builder, node, 0), depth, reference ? slot_kind_t::element : slot_kind_t::local);
                return;
            }
            if (kind == node_kind_t::try_expression && _walk_passes_chain(builder, UINT32_MAX))
            {
                // A `try` that returns `none` passes a defer chain as a `return` does (005/04 R4).
                builder->returns_through_chain = true;
                _write(builder, _SELECTOR_VARIABLE);
            }
            if (kind == node_kind_t::postfix)
            {
                // A chain of `?.` steps one construct, from the first step's selector, its methods' arguments within it
                // (005/04 R3, 006/05 AQ626). A path's constant is the longest part the checker folded (`_folded_to`),
                // up to a chain's first step, which reads what stands before it: a loop that reads `WORLD.tiles[y]` has
                // `tiles` made before it when it must be, never `WORLD`.
                uint32_t count = _count(builder, node);
                uint32_t first = 1;
                while (first < count && !_is_optional_step(builder, _child(builder, node, first)))
                {
                    first++;
                }
                uint32_t folded = _folded_to(builder, node, first);
                uint32_t outermost = builder->walk_outermost;
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    uint32_t suffix = _child(builder, node, index);
                    // A part of what is read, or of a chain, which nothing reads by itself.
                    bool within = index + 1 < folded || (index > first && _kind(builder, suffix) == node_kind_t::selector);
                    builder->walk_outermost = within ? 0 : outermost;
                    if (index == first)
                    {
                        _walk_open(builder, suffix, false, depth);
                        continue;
                    }
                    _walk_expression(builder, suffix, depth);
                }
                if (first < count)
                {
                    _walk_close(builder, true);
                }
                builder->walk_outermost = outermost;
                return;
            }
            bool construct = kind == node_kind_t::ternary || kind == node_kind_t::logic_and || kind == node_kind_t::logic_or || kind == node_kind_t::match || kind == node_kind_t::fallback;
            if (construct)
            {
                _walk_open(builder, node, false, depth);
            }
            uint32_t count = syntax::node_layout(kind) == syntax::node_layout_t::leaf ? 0 : _count(builder, node);
            for (uint32_t index = 0; index < count; index++)
            {
                _walk_expression(builder, _child(builder, node, index), depth);
            }
            if (construct)
            {
                _walk_close(builder, true);
            }
        }

        // An assignment's target: a name's variable written; any other walked as the expression it is, its index's,
        // its prefix's and their bindings and calls among it, which the lowering builds (AQ245: a `match`'s binding in
        // an index was never declared, so its value was none; 005/07-1's generator found it on a map's key).
        static void _walk_target(_builder_t *builder, uint32_t target, uint32_t depth)
        {
            if (_kind(builder, target) == node_kind_t::name)
            {
                _write(builder, _variable(builder, _symbol(builder, target)));
                return;
            }
            if (_kind(builder, target) != node_kind_t::blank)
            {
                _walk_expression(builder, target, depth);
            }
        }

        PYCO_SCRIPT_NOINLINE static void _walk_statement(_builder_t *builder, uint32_t node, uint32_t depth)
        {
            switch (_kind(builder, node))
            {
            case node_kind_t::declaration:
            {
                uint32_t expressions = _child(builder, node, 1);
                _count(builder, expressions) == 1 ? _walk_written(builder, _child(builder, expressions, 0), depth) : _walk_expression(builder, expressions, depth);
                _walk_names(builder, _child(builder, node, 0), depth);
                break;
            }
            case node_kind_t::guard_declaration:
            {
                // Its value, then its block, a branch of its own, then its names, the enclosing block's (005/04 R3).
                uint32_t declaration = _child(builder, node, 0);
                _walk_expression(builder, _child(builder, _child(builder, declaration, 1), 0), depth);
                _walk_open(builder, node, false, depth);
                _walk_block(builder, _child(builder, node, 1), depth + 1);
                _walk_close(builder, true);
                _walk_names(builder, _child(builder, declaration, 0), depth);
                break;
            }
            case node_kind_t::assignment:
            {
                uint32_t targets = _child(builder, node, 0);
                _walk_expression(builder, _child(builder, node, 1), depth);
                for (uint32_t index = 0; index < _count(builder, targets); index++)
                {
                    _walk_target(builder, _child(builder, targets, index), depth);
                }
                break;
            }
            case node_kind_t::compound_assignment:
                _walk_expression(builder, _child(builder, node, 1), depth);
                _walk_target(builder, _child(builder, node, 0), depth);
                break;
            case node_kind_t::increment:
                _walk_target(builder, _child(builder, node, 0), depth);
                break;
            case node_kind_t::expression_statement:
                if (_kind(builder, _child(builder, node, 0)) == node_kind_t::match)
                {
                    // A `match` statement (07): its subject, then each arm's statement or block, a block's locals its
                    // own and an arm's statement's ending with it.
                    uint32_t match = _child(builder, node, 0);
                    _walk_open(builder, match, false, depth);
                    _walk_expression(builder, _child(builder, match, 0), depth);
                    for (uint32_t index = 1; index < _count(builder, match); index++)
                    {
                        uint32_t result = _child(builder, _child(builder, match, index), 1);
                        _walk_bindings(builder, _child(builder, _child(builder, match, index), 0), depth + 1);
                        if (_kind(builder, result) == node_kind_t::block)
                        {
                            _walk_block(builder, result, depth + 1);
                        }
                        else
                        {
                            _walk_statement(builder, result, depth + 1);
                        }
                    }
                    _walk_close(builder, true);
                    break;
                }
                _walk_expression(builder, _stated(builder, node), depth);
                break;
            case node_kind_t::if_statement:
                _walk_open(builder, node, false, depth);
                for (uint32_t index = 0; index < _count(builder, node); index++)
                {
                    uint32_t part = _child(builder, node, index);
                    if (_kind(builder, part) == node_kind_t::block)
                    {
                        _walk_block(builder, part, depth + 1);
                    }
                    else
                    {
                        _walk_expression(builder, part, depth);
                    }
                }
                _walk_close(builder, true);
                break;
            case node_kind_t::while_statement:
            {
                uint32_t count = _count(builder, node);
                uint32_t outermost = builder->walk_outermost;
                builder->walk_outermost = outermost != 0 ? outermost : node;
                _walk_open(builder, node, false, depth);
                for (uint32_t index = 0; index + 1 < count; index++)
                {
                    uint32_t part = _child(builder, node, index);
                    if (_kind(builder, part) != node_kind_t::label)
                    {
                        _walk_expression(builder, part, depth);
                    }
                }
                _push(builder, &builder->walk_loops, node);
                _walk_block(builder, _child(builder, node, count - 1), depth + 1);
                builder->walk_loops.count--;
                _walk_close(builder, true);
                builder->walk_outermost = outermost;
                break;
            }
            case node_kind_t::for_statement:
            {
                uint32_t count = _count(builder, node);
                uint32_t outermost = builder->walk_outermost;
                builder->walk_outermost = outermost != 0 ? outermost : node;
                uint32_t index = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
                uint32_t bindings = _child(builder, node, index);
                uint32_t range = _child(builder, node, index + 1);
                bool text = _kind(builder, range) != node_kind_t::range; // a string's characters (10, 005/05)
                for (uint32_t bound = 0; bound < _count(builder, range) && !text; bound++)
                {
                    _walk_expression(builder, _child(builder, range, bound), depth);
                }
                if (text)
                {
                    _walk_expression(builder, range, depth);
                }
                _walk_open(builder, node, false, depth);
                // The variables are the body's, new for each iteration: a string's offset and character, `int`s; an
                // array's or a fixed array's index, an `int`, and its element, a variable of a scalar's type or a slot
                // for a record's (005/06 R6, R2; AQ185: a fixed array's element was declared an `int`).
                type_t iterated = text ? _type(builder, range) : TYPE_NONE;
                bool fixed = is_fixed(builder->ir, iterated);
                bool span = is_span(builder->ir, iterated); // a span's as an array's (005/07 R23)
                bool array = is_array(builder->ir, iterated) || fixed || span;
                // A map's (005/07 R6): with two names its key, then its value; with one its value.
                bool map = is_map(builder->ir, iterated);
                // A reference loop's record element is the element itself, an element slot bound at each step (06 R4),
                // and a map's record value likewise (R7), its key a local copied at each step.
                bool reference = (array || map) && (_node(builder, node).flags & syntax::NODE_REFERENCE) != 0;
                for (uint32_t name = 0; name < _count(builder, bindings); name++)
                {
                    uint32_t binding = _child(builder, bindings, name);
                    bool value = name + 1 == _count(builder, bindings);
                    type_t type = !text ? _type(builder, range)
                                  : map    ? (value ? map_value(builder->ir, iterated) : map_key(builder->ir, iterated))
                                  : array && value ? (fixed ? fixed_element(builder->ir, iterated) : span ? span_element(builder->ir, iterated) : array_element(builder->ir, iterated))
                                                   : TYPE_INT32;
                    if (is_structure(type))
                    {
                        if (_kind(builder, binding) == node_kind_t::name)
                        {
                            _declare_structure(builder, _symbol(builder, binding), type, reference && value ? slot_kind_t::element : slot_kind_t::local, 0);
                        }
                        continue;
                    }
                    _declare_variable(builder, _symbol(builder, binding), type, depth + 1);
                }
                _push(builder, &builder->walk_loops, node);
                _walk_block(builder, _child(builder, node, count - 1), depth + 1);
                builder->walk_loops.count--;
                _walk_close(builder, true);
                builder->walk_outermost = outermost;
                break;
            }
            case node_kind_t::break_statement:
            case node_kind_t::continue_statement:
                if (_walk_passes_chain(builder, _walk_jump_target(builder, node)))
                {
                    _write(builder, _SELECTOR_VARIABLE);
                }
                break;
            case node_kind_t::return_statement:
            case node_kind_t::fail_statement:
                for (uint32_t index = 0; index < _count(builder, node); index++)
                {
                    _walk_written(builder, _child(builder, node, index), depth);
                }
                if (_walk_passes_chain(builder, UINT32_MAX))
                {
                    builder->returns_through_chain = true;
                    _write(builder, _SELECTOR_VARIABLE);
                    for (uint32_t index = 0; index < builder->scalar_results; index++)
                    {
                        _write(builder, _FIRST_RETURN_VARIABLE + index);
                    }
                }
                break;
            case node_kind_t::defer_statement:
                if (builder->walk_blocks.count > 0)
                {
                    core::at(&builder->walk_blocks, builder->walk_blocks.count - 1).defers++;
                }
                _walk_block(builder, _child(builder, node, 0), depth + 1);
                break;
            case node_kind_t::block:
                _walk_block(builder, node, depth + 1);
                break;
            default:
                break; // a local constant computes nothing when it runs
            }
        }

        static void _walk_block(_builder_t *builder, uint32_t block, uint32_t depth)
        {
            _push(builder, &builder->walk_blocks, _walk_block_t{.defers = 0, .loops = builder->walk_loops.count});
            _walk_open(builder, block, true, depth);
            for (uint32_t index = 0; index < _count(builder, block) && !_stopped(builder); index++)
            {
                _walk_statement(builder, _child(builder, block, index), depth);
            }
            if (builder->walk_blocks.count == 0)
            {
                return; // its push was refused
            }
            bool defers = core::at(&builder->walk_blocks, builder->walk_blocks.count - 1).defers > 0;
            if (defers)
            {
                _write(builder, _SELECTOR_VARIABLE); // its end, falling through its chain
            }
            _walk_close(builder, defers);
            builder->walk_blocks.count--;
        }

        // ---- values and instructions --------------------------------------------------------------------------------

        // Counts what E9908 limits, and stops the builder past the limit.
        static void _limit(_builder_t *builder, uint32_t count)
        {
            builder->counted += count;
            if (builder->counted > builder->limit)
            {
                builder->limited = true;
            }
        }

        // A new value, or none ({0}) when its push was refused: no helper hands out the index of a row not there.
        static value_t _new_value(_builder_t *builder, const value_row_t &row)
        {
            uint32_t value = builder->function->values.count;
            if (!core::push(&builder->function->values, row))
            {
                _refused(builder);
                return {0};
            }
            return {value};
        }

        static value_t _constant(_builder_t *builder, type_t type, uint64_t bits)
        {
            constant_key_t key = {.bits = bits, .type = type._value};
            if (const uint32_t *found = core::find(&builder->function->_constants, key))
            {
                return {*found};
            }
            value_t value = _new_value(builder, {.kind = value_kind_t::constant, .type = type, .owner = 0, .index = 0, .bits = bits});
            if (value._value != 0 && !core::insert(&builder->function->_constants, key, value._value))
            {
                _refused(builder);
            }
            return value;
        }

        // A new block, or NO_BLOCK when its push was refused.
        static uint32_t _new_block(_builder_t *builder, uint32_t region, uint32_t flags)
        {
            uint32_t block = builder->function->blocks.count;
            if (!core::push(&builder->function->blocks, block_t{.first_parameter = 0, .parameter_count = 0, .first_instruction = 0, .instruction_count = 0, .region = region, .flags = flags}))
            {
                _refused(builder);
                return NO_BLOCK;
            }
            return block;
        }

        static void _start(_builder_t *builder, uint32_t block)
        {
            if (_stopped(builder))
            {
                return;
            }
            core::at(&builder->function->blocks, block).first_instruction = builder->function->instructions.count;
            builder->current = block;
        }

        static value_t _parameter(_builder_t *builder, uint32_t block, type_t type)
        {
            block_t &row = core::at(&builder->function->blocks, block);
            if (row.parameter_count == 0)
            {
                row.first_parameter = builder->function->values.count;
            }
            uint32_t index = row.parameter_count++;
            return _new_value(builder, {.kind = value_kind_t::parameter, .type = type, .owner = block, .index = index, .bits = 0});
        }

        // An instruction at the end of the current block, with its operands, results and slot accesses, each place's
        // path copied into the function's (E9908 counts its indices as operands, 005/01 R3). UINT32_MAX when the
        // builder has stopped or no code can run here.
        static uint32_t _emit_places(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t operand_count, const type_t *result_types, uint32_t result_count, uint32_t immediate, source::range_t range,
                                     const _place_t *places, uint32_t place_count)
        {
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return UINT32_MAX;
            }
            function_t *function = builder->function;
            uint32_t instruction = function->instructions.count;
            instruction_t row = {
                .opcode = opcode,
                .block = builder->current,
                .first_operand = function->operands.count,
                .operand_count = operand_count,
                .first_result = function->values.count,
                .result_count = result_count,
                .first_edge = function->edges.count,
                .edge_count = 0,
                .immediate = immediate,
                .range = range,
                .first_access = function->accesses.count,
                .access_count = place_count,
            };
            for (uint32_t index = 0; index < operand_count; index++)
            {
                _push(builder, &function->operands, operands[index]);
            }
            uint32_t indices = 0;
            for (uint32_t index = 0; index < place_count; index++)
            {
                const _place_t &place = places[index];
                _push(builder, &function->accesses, access_t{.slot = place.slot, .first_index = function->path.count, .index_count = place.count});
                for (uint32_t at = 0; at < place.count; at++)
                {
                    _push(builder, &function->path, core::at(&builder->path, place.first + at));
                }
                indices += place.count;
            }
            for (uint32_t index = 0; index < result_count; index++)
            {
                _new_value(builder, {.kind = value_kind_t::result, .type = result_types[index], .owner = instruction, .index = index, .bits = 0});
            }
            if (result_count == 0)
            {
                row.first_result = 0;
            }
            _push(builder, &function->instructions, row);
            if (_stopped(builder))
            {
                // A push refused, here or before: the instruction may not be there for a caller to read.
                return UINT32_MAX;
            }
            core::at(&function->blocks, builder->current).instruction_count++;
            if (opcode == opcode_t::element_reference && place_count > 0)
            {
                uint32_t slot = places[0].slot;
                while (builder->element_bindings.count <= slot && !_stopped(builder))
                {
                    _push(builder, &builder->element_bindings, UINT32_MAX);
                }
                if (!_stopped(builder) && builder->element_bindings.data[slot] == UINT32_MAX)
                {
                    builder->element_bindings.data[slot] = instruction;
                }
            }
            _limit(builder, operand_count + indices);
            return instruction;
        }

        static uint32_t _emit(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t operand_count, const type_t *result_types, uint32_t result_count, uint32_t immediate, source::range_t range)
        {
            return _emit_places(builder, opcode, operands, operand_count, result_types, result_count, immediate, range, nullptr, 0);
        }

        static value_t _operation(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t count, type_t type, source::range_t range)
        {
            uint32_t instruction = _emit(builder, opcode, operands, count, &type, 1, 0, range);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        static value_t _unary_operation(_builder_t *builder, opcode_t opcode, value_t operand, type_t type, source::range_t range)
        {
            return _operation(builder, opcode, &operand, 1, type, range);
        }

        static value_t _binary_operation(_builder_t *builder, opcode_t opcode, value_t left, value_t right, type_t type, source::range_t range)
        {
            const value_t operands[2] = {left, right};
            return _operation(builder, opcode, operands, 2, type, range);
        }

        // A terminator with `edge_count` edges, each to be given its target: its first edge's index, or UINT32_MAX.
        // No code can run after it.
        static uint32_t _terminate(_builder_t *builder, opcode_t opcode, const value_t *operands, uint32_t operand_count, uint32_t edge_count, uint32_t immediate, source::range_t range)
        {
            uint32_t instruction = _emit(builder, opcode, operands, operand_count, nullptr, 0, immediate, range);
            builder->current = NO_BLOCK;
            if (instruction == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            function_t *function = builder->function;
            uint32_t first = function->edges.count;
            for (uint32_t index = 0; index < edge_count; index++)
            {
                _push(builder, &function->edges, edge_t{.target = NO_BLOCK, .first_argument = 0, .argument_count = 0});
            }
            core::at(&function->instructions, instruction).first_edge = first;
            core::at(&function->instructions, instruction).edge_count = edge_count;
            return _stopped(builder) ? UINT32_MAX : first;
        }

        // ---- joins --------------------------------------------------------------------------------------------------

        // A new join, or _NO_JOIN when its push was refused.
        static uint32_t _join(_builder_t *builder, uint32_t region, _range_t variables, uint32_t extras, type_t extra_type, uint32_t flags)
        {
            uint32_t join = builder->joins.count;
            if (!core::push(&builder->joins, _join_t{.block = NO_BLOCK, .region = region, .variables = variables, .extras = extras, .extra_type = extra_type, .flags = flags, .first_pending = _NO_PENDING}))
            {
                _refused(builder);
                return _NO_JOIN;
            }
            return join;
        }

        // A variable's value where an edge leaves: a variable that holds none yet, such as a local declared after a
        // `defer` that an earlier exit's chain passes, holds its type's zero, which nothing reads.
        static value_t _variable_value(_builder_t *builder, uint32_t variable)
        {
            value_t value = core::at(&builder->values, variable);
            return value._value != 0 ? value : _constant(builder, core::at(&builder->variable_types, variable), 0);
        }

        static void _edge_to_block(_builder_t *builder, uint32_t edge, uint32_t block, const value_t *arguments, uint32_t count)
        {
            if (edge == UINT32_MAX || _stopped(builder))
            {
                return;
            }
            function_t *function = builder->function;
            edge_t &row = core::at(&function->edges, edge);
            row.target = block;
            row.first_argument = function->arguments.count;
            row.argument_count = count;
            for (uint32_t index = 0; index < count; index++)
            {
                _push(builder, &function->arguments, arguments[index]);
            }
            _limit(builder, count);
        }

        // An edge to a loop header of `variables`, passing their current values.
        static void _edge_to_header(_builder_t *builder, uint32_t edge, uint32_t block, value_t first, _range_t variables)
        {
            uint32_t base = builder->scratch.count;
            if (first._value != 0)
            {
                _push(builder, &builder->scratch, first);
            }
            for (uint32_t index = 0; index < variables.count; index++)
            {
                _push(builder, &builder->scratch, _variable_value(builder, core::at(&builder->written_variables, variables.first + index)));
            }
            if (!_stopped(builder))
            {
                _edge_to_block(builder, edge, block, builder->scratch.data + base, builder->scratch.count - base);
            }
            builder->scratch.count = base;
        }

        static void _edge_to_join(_builder_t *builder, uint32_t edge, uint32_t join, value_t extra)
        {
            if (edge == UINT32_MAX || _stopped(builder))
            {
                return;
            }
            _join_t &row = core::at(&builder->joins, join);
            if (row.block == NO_BLOCK)
            {
                uint32_t block = _new_block(builder, row.region, row.flags);
                core::at(&builder->joins, join).block = block;
            }
            const _join_t joined = core::at(&builder->joins, join);
            core::at(&builder->function->edges, edge).target = joined.block;
            uint32_t first = builder->snapshots.count;
            if (joined.extras)
            {
                _push(builder, &builder->snapshots, extra);
            }
            for (uint32_t index = 0; index < joined.variables.count; index++)
            {
                _push(builder, &builder->snapshots, _variable_value(builder, core::at(&builder->written_variables, joined.variables.first + index)));
            }
            _limit(builder, builder->snapshots.count - first);
            uint32_t pending = builder->pending.count;
            _push(builder, &builder->pending, _pending_t{.edge = edge, .first_value = first, .next = joined.first_pending});
            if (!_stopped(builder))
            {
                core::at(&builder->joins, join).first_pending = pending;
            }
        }

        // Builds a join's block, if any edge reaches it, and makes it the current block: a parameter for each value its
        // edges disagree on, and the agreed value for the rest. Its extra value is then `builder->extra`.
        static bool _start_join(_builder_t *builder, uint32_t join)
        {
            if (_stopped(builder))
            {
                return false;
            }
            const _join_t row = core::at(&builder->joins, join);
            if (row.first_pending == _NO_PENDING)
            {
                builder->current = NO_BLOCK;
                return false;
            }
            uint32_t positions = row.extras + row.variables.count;
            builder->positions.count = 0;
            for (uint32_t position = 0; position < positions && !_stopped(builder); position++)
            {
                const _pending_t &head = core::at(&builder->pending, row.first_pending);
                value_t agreed = core::at(&builder->snapshots, head.first_value + position);
                for (uint32_t pending = head.next; pending != _NO_PENDING && agreed._value != 0;)
                {
                    const _pending_t &edge = core::at(&builder->pending, pending);
                    agreed = core::at(&builder->snapshots, edge.first_value + position)._value == agreed._value ? agreed : value_t{0};
                    pending = edge.next;
                }
                if (agreed._value == 0)
                {
                    type_t type = position < row.extras ? row.extra_type : core::at(&builder->variable_types, core::at(&builder->written_variables, row.variables.first + position - row.extras));
                    agreed = _parameter(builder, row.block, type);
                    // A parameter is marked by its kind, so the edges below pass it their own values.
                }
                _push(builder, &builder->positions, agreed);
            }
            if (_stopped(builder))
            {
                return false;
            }
            function_t *function = builder->function;
            for (uint32_t pending = row.first_pending; pending != _NO_PENDING;)
            {
                const _pending_t edge = core::at(&builder->pending, pending);
                edge_t &target = core::at(&function->edges, edge.edge);
                target.first_argument = function->arguments.count;
                target.argument_count = 0;
                for (uint32_t position = 0; position < positions; position++)
                {
                    value_t value = core::at(&builder->positions, position);
                    const value_row_t &kind = core::at(&function->values, value._value);
                    if (kind.kind == value_kind_t::parameter && kind.owner == row.block)
                    {
                        _push(builder, &function->arguments, core::at(&builder->snapshots, edge.first_value + position));
                        core::at(&function->edges, edge.edge).argument_count++;
                    }
                }
                pending = edge.next;
            }
            for (uint32_t index = 0; index < row.variables.count; index++)
            {
                core::at(&builder->values, core::at(&builder->written_variables, row.variables.first + index)) = core::at(&builder->positions, row.extras + index);
            }
            builder->extra = row.extras ? core::at(&builder->positions, 0) : value_t{0};
            _start(builder, row.block);
            return true;
        }

        // ---- regions ------------------------------------------------------------------------------------------------

        static uint32_t _open_region(_builder_t *builder, region_kind_t kind, uint32_t header)
        {
            uint32_t region = builder->function->regions.count;
            _push(builder, &builder->function->regions, region_t{.kind = kind, .parent = builder->region, .header = header, .merge = NO_BLOCK, .body = NO_BLOCK, .continue_target = NO_BLOCK, .exits = 0});
            if (!_stopped(builder))
            {
                builder->region = region;
            }
            return region;
        }

        static void _close_region(_builder_t *builder, uint32_t region, uint32_t merge)
        {
            if (_stopped(builder))
            {
                return;
            }
            region_t &row = core::at(&builder->function->regions, region);
            row.merge = merge;
            builder->region = row.parent;
        }

        static uint32_t _depth(const _builder_t *builder, uint32_t region)
        {
            uint32_t depth = 0;
            while (region != 0)
            {
                region = core::at(&builder->function->regions, region).parent;
                depth++;
            }
            return depth;
        }

        // Records `kind` on every region an edge from `from` to a block in `to` leaves: those below where the two meet.
        static void _mark_exits(_builder_t *builder, uint32_t from, uint32_t to, uint32_t kind)
        {
            if (_stopped(builder))
            {
                return;
            }
            core::array_t<region_t> *regions = &builder->function->regions;
            uint32_t from_depth = _depth(builder, from);
            uint32_t to_depth = _depth(builder, to);
            for (; from_depth > to_depth; from_depth--)
            {
                core::at(regions, from).exits |= kind;
                from = core::at(regions, from).parent;
            }
            for (; to_depth > from_depth; to_depth--)
            {
                to = core::at(regions, to).parent;
            }
            while (from != to)
            {
                core::at(regions, from).exits |= kind;
                from = core::at(regions, from).parent;
                to = core::at(regions, to).parent;
            }
        }

        // A `return` here leaves every region it is in but the function's.
        static void _mark_return(_builder_t *builder, uint32_t region)
        {
            while (region != 0 && !_stopped(builder))
            {
                core::at(&builder->function->regions, region).exits |= REGION_EXIT_RETURN;
                region = core::at(&builder->function->regions, region).parent;
            }
        }

        static uint32_t _join_region(const _builder_t *builder, uint32_t join)
        {
            return core::at(&builder->joins, join).region;
        }

        // ---- defer chains -------------------------------------------------------------------------------------------

        // The innermost block below `below` on the scope stack that holds a `defer`, inside the loop at `loop` among
        // those open (UINT32_MAX for any): the chain an exit passes first. UINT32_MAX for none.
        static uint32_t _chain_scope(const _builder_t *builder, uint32_t below, uint32_t loop)
        {
            for (uint32_t index = below; index > 0; index--)
            {
                const _scope_t &scope = core::at(&builder->scopes, index - 1);
                if (loop != UINT32_MAX && scope.loops <= loop)
                {
                    return UINT32_MAX;
                }
                if (scope.defer_count > 0)
                {
                    return index - 1;
                }
            }
            return UINT32_MAX;
        }

        // The last cleanup of a scope's chain so far, which an exit from where it stands enters.
        static uint32_t _last_cleanup(const _builder_t *builder, uint32_t scope)
        {
            const _scope_t &row = core::at(&builder->scopes, scope);
            return core::at(&builder->defers, row.first_defer + row.defer_count - 1).cleanup;
        }

        static void _mark_code(_builder_t *builder, uint32_t scope, uint32_t code)
        {
            const _scope_t &row = core::at(&builder->scopes, scope);
            core::at(&builder->marks, row.first_mark + code) = 1;
        }

        // An edge, already made, into a scope's chain with the selector set to `code`.
        static void _into_chain(_builder_t *builder, uint32_t edge, uint32_t scope, uint32_t code, uint32_t from)
        {
            _mark_code(builder, scope, code);
            uint32_t cleanup = _last_cleanup(builder, scope);
            _edge_to_join(builder, edge, cleanup, value_t{0});
            if (!_stopped(builder))
            {
                _mark_exits(builder, from, _join_region(builder, cleanup), REGION_EXIT_DEFER); // a refused join is not read
            }
        }

        // An exit through `scope`'s chain: the selector set, then a jump into its last cleanup.
        static void _enter_chain(_builder_t *builder, uint32_t scope, uint32_t code, source::range_t range)
        {
            core::at(&builder->values, _SELECTOR_VARIABLE) = _constant(builder, TYPE_UINT32, code);
            uint32_t from = builder->region;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _into_chain(builder, edge, scope, code, from);
        }

        static uint32_t _return_join(_builder_t *builder)
        {
            if (builder->return_join == _NO_JOIN)
            {
                builder->return_join = _join(builder, 0, builder->return_variables, 0, TYPE_NONE, 0);
            }
            return builder->return_join;
        }

        // Where an exit at a loop goes when no chain stands between: its merge, or its continue target.
        static void _to_loop(_builder_t *builder, uint32_t edge, uint32_t loop, bool continued, uint32_t kind, uint32_t from)
        {
            const _loop_t row = core::at(&builder->loops, loop);
            uint32_t to = row.region;
            if (!continued)
            {
                _edge_to_join(builder, edge, row.merge, value_t{0});
                to = _stopped(builder) ? to : _join_region(builder, row.merge);
            }
            else if (row.continue_join != _NO_JOIN)
            {
                _edge_to_join(builder, edge, row.continue_join, value_t{0});
            }
            else
            {
                _edge_to_header(builder, edge, row.header, value_t{0}, row.header_variables);
            }
            if (kind != 0)
            {
                _mark_exits(builder, from, to, kind);
            }
        }

        // One edge of a chain's dispatch, for `code`: the scope's continuation, the next chain out, or the exit itself.
        static void _route(_builder_t *builder, uint32_t scope, uint32_t code, uint32_t edge)
        {
            uint32_t from = builder->region;
            if (code == _CODE_FALLTHROUGH)
            {
                _scope_t &row = core::at(&builder->scopes, scope);
                if (row.continuation == _NO_JOIN)
                {
                    uint32_t continuation = _join(builder, row.region, _written(builder, row.node), 0, TYPE_NONE, 0);
                    core::at(&builder->scopes, scope).continuation = continuation;
                }
                _edge_to_join(builder, edge, core::at(&builder->scopes, scope).continuation, value_t{0});
                return;
            }
            uint32_t loop = code == _CODE_RETURN ? UINT32_MAX : (code - 2) / 2;
            uint32_t outer = _chain_scope(builder, scope, loop);
            if (outer != UINT32_MAX)
            {
                _into_chain(builder, edge, outer, code, from);
                return;
            }
            if (code == _CODE_RETURN)
            {
                uint32_t join = _return_join(builder);
                _edge_to_join(builder, edge, join, value_t{0});
                _mark_exits(builder, from, 0, REGION_EXIT_DEFER);
                return;
            }
            _to_loop(builder, edge, loop, (code - 2) % 2 == 1, REGION_EXIT_DEFER, from);
        }

        // The end of a chain: a jump when its exits all go one way, else a `switch` on the selector.
        static void _dispatch(_builder_t *builder, uint32_t scope)
        {
            const _scope_t row = core::at(&builder->scopes, scope);
            uint32_t codes = 2 + 2 * row.loops;
            uint32_t edges = 0;
            for (uint32_t code = 0; code < codes; code++)
            {
                edges += core::at(&builder->marks, row.first_mark + code);
            }
            if (_stopped(builder) || builder->current == NO_BLOCK || edges == 0)
            {
                return;
            }
            // The selector, then a case for each edge but the last, which takes every other code.
            uint32_t base = builder->scratch.count;
            _push(builder, &builder->scratch, _variable_value(builder, _SELECTOR_VARIABLE));
            for (uint32_t code = 0; code < codes && builder->scratch.count - base < edges; code++)
            {
                if (core::at(&builder->marks, row.first_mark + code))
                {
                    _push(builder, &builder->scratch, _constant(builder, TYPE_UINT32, code));
                }
            }
            core::at(&builder->function->blocks, builder->current).flags |= BLOCK_DISPATCH;
            source::range_t range = _token_range(builder, _node(builder, row.node).last_token);
            uint32_t first = edges == 1 ? _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range) : _terminate(builder, opcode_t::switch_branch, builder->scratch.data + base, edges, edges, 0, range);
            builder->scratch.count = base;
            uint32_t edge = 0;
            for (uint32_t code = 0; code < codes && first != UINT32_MAX; code++)
            {
                if (core::at(&builder->marks, row.first_mark + code))
                {
                    _route(builder, scope, code, first + edge++);
                }
            }
        }

        static void _block(_builder_t *builder, uint32_t block);

        // A scope's chain, built at its end: each cleanup that an edge reaches, its deferred block, then the next, the
        // first one's end the dispatch. The selector is put back after each block, since one with a `defer` of its own
        // sets it for its own chain (AQ821).
        static void _build_chain(_builder_t *builder, uint32_t scope)
        {
            const _scope_t row = core::at(&builder->scopes, scope);
            for (uint32_t index = row.defer_count; index > 0 && !_stopped(builder); index--)
            {
                const _defer_t defer = core::at(&builder->defers, row.first_defer + index - 1);
                if (!_start_join(builder, defer.cleanup))
                {
                    continue;
                }
                const value_t selector = core::at(&builder->values, _SELECTOR_VARIABLE);
                _block(builder, _child(builder, defer.node, 0));
                if (builder->current == NO_BLOCK)
                {
                    continue;
                }
                core::at(&builder->values, _SELECTOR_VARIABLE) = selector;
                if (index > 1)
                {
                    source::range_t range = _range(builder, defer.node);
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                    _edge_to_join(builder, edge, core::at(&builder->defers, row.first_defer + index - 2).cleanup, value_t{0});
                }
                else
                {
                    _dispatch(builder, scope);
                }
            }
        }

        // ---- expressions --------------------------------------------------------------------------------------------

        static value_t _value(_builder_t *builder, uint32_t node);

        // A node the model folded: that constant, in the node's use type.
        static value_t _model_constant(_builder_t *builder, semantic::value_t value)
        {
            const semantic::constant_t &constant = semantic::constant(builder->model, value);
            type_t type = type_of(constant.type);
            if (!is_scalar(type))
            {
                _faulted(builder); // an untyped value where a typed one is used
                return {0};
            }
            return _constant(builder, type, constant.bits);
        }

        // ---- structs (005/01 R3) ------------------------------------------------------------------------------------

        static _values_t _postfix_until(_builder_t *builder, uint32_t node, uint32_t end);
        static value_t _result_value(const _values_t &values, uint32_t index);
        static _place_t _place(_builder_t *builder, uint32_t node);
        static bool _through_element(const _builder_t *builder, uint32_t node, uint32_t end);
        static uint32_t _shared_writes(const _builder_t *builder, uint32_t first, const _deferred_argument_t &read);
        static _place_t _written_place(_builder_t *builder, uint32_t node, uint32_t end, const value_t *indexes = nullptr, bool writable = true, bool read = false, uint32_t outer = 0, bool whole = false);
        [[nodiscard]] static bool _path_indexes(_builder_t *builder, uint32_t node, uint32_t end, core::array_t<value_t> *values);
        static void _wide_bounds(_builder_t *builder, uint32_t suffix, source::range_t range, value_t (&bounds)[2]);
        static void _place_into(_builder_t *builder, uint32_t node, _place_t destination);
        static void _map_part(_builder_t *builder, uint32_t argument, type_t type, _place_t *places, uint32_t *place_count, value_t *operands, uint32_t *operand_count);
        static _place_t _match_into(_builder_t *builder, uint32_t node, _place_t result);
        static void _branch(_builder_t *builder, value_t condition, uint32_t otherwise, bool otherwise_on_true, value_t extra, source::range_t range);
        static _place_t _result_place(const _builder_t *builder, const _values_t &values, uint32_t index);
        // Optionals' (005/04), below.
        static bool _wraps(const _builder_t *builder, uint32_t node);
        static void _wrapped_into(_builder_t *builder, uint32_t node, _place_t destination);
        static value_t _fallback(_builder_t *builder, uint32_t node, const _place_t *into);
        static _place_t _try(_builder_t *builder, uint32_t node, bool *several);
        static type_t _place_type(const _builder_t *builder, _place_t place);
        static _place_t _optional_value(_builder_t *builder, _place_t optional);
        static _place_t _chain_receiver(_builder_t *builder, const _chain_t &chain, uint32_t selector, bool writes, uint32_t outer);
        static value_t _holds_value(_builder_t *builder, _place_t place, source::range_t range);
        static _place_t _taken_from(_builder_t *builder, _place_t place, source::range_t range, bool *fields);
        static _values_t _payload_values(_builder_t *builder, _place_t payload, source::range_t range);

        static _place_t _no_place(const _builder_t *builder)
        {
            return {.slot = 0, .first = builder->path.count, .count = 0};
        }

        // Whether a model's value is a record's: a struct's, an enum's with payloads (005/03 R9), an optional's or a
        // result's (005/04 R8).
        static bool _record_value(const semantic::model_t *model, semantic::value_t value)
        {
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            return semantic::is_structure(&model->types, type) || semantic::is_optional(&model->types, type) || semantic::is_result(&model->types, type) ||
                   semantic::is_string(&model->types, type) || semantic::is_array(&model->types, type) || semantic::is_fixed(&model->types, type) ||
                   semantic::is_map(&model->types, type) || semantic::is_math_type(&model->types, type) || (semantic::is_enumeration(&model->types, type) && semantic::has_payloads(&model->types, type)) ||
                   semantic::is_interface(&model->types, type); // its zero value, a zero slot (006/02 R2)
        }

        // A record value's members in the model: a struct's fields, an optional's value and then its presence, as the
        // IR holds it, or an enum's tag and then its case's payload fields, a result's too, `ok`'s its success values.
        static uint32_t _value_members(const semantic::model_t *model, semantic::value_t value)
        {
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            if (semantic::is_structure(&model->types, type))
            {
                return semantic::symbol(model, {semantic::structure_symbol(&model->types, type)}).field_count;
            }
            if (semantic::is_optional(&model->types, type))
            {
                return 2;
            }
            if (semantic::is_string(&model->types, type) || semantic::is_array(&model->types, type) || semantic::is_map(&model->types, type))
            {
                return 0; // its one leaf is its index among the program's strings, arrays or maps (005/05 R1, 06 R1, 07 R1)
            }
            if (semantic::is_interface(&model->types, type))
            {
                return 0; // its zero value, a zero slot's two leaves (006/02 R2)
            }
            if (semantic::is_fixed(&model->types, type))
            {
                return semantic::array_length(model, value); // its elements listed, or its repeated one (005/06 R35)
            }
            if (semantic::is_math_type(&model->types, type))
            {
                return semantic::math_members(&model->types, type); // its components, a matrix's columns (005/08 R2)
            }
            uint64_t tag = semantic::constant(model, semantic::member(model, value, 0)).bits;
            if (semantic::is_result(&model->types, type))
            {
                semantic::type_t success = semantic::result_success(&model->types, type);
                bool several = tag == semantic::RESULT_OK && semantic::kind_of(&model->types, success) == semantic::type_kind_t::results;
                return 1 + (several ? semantic::result_count(&model->types, success) : 1);
            }
            return 1 + semantic::symbol(model, {semantic::enumeration_symbol(&model->types, type) + 1 + static_cast<uint32_t>(tag)}).field_count;
        }

        // A string constant's bytes as one of the program's strings (005/05 R1, W5), the leaf a struct constant holds
        // its index plus 1, and "" leaf 0, no string of the program's: a constant's zero bits are the empty string, as
        // a run's are (rule 1 of R35's ruling, 06-2b), so "all zero" is one fact in the IR and the block. Once a
        // checker's value (AQ252): a constant named by n others is one string here, its bytes copied once.
        static uint32_t _string_leaf(_builder_t *builder, semantic::value_t value)
        {
            program_t *ir = builder->ir;
            if (const uint32_t *found = core::find(&ir->_by_string, value._value))
            {
                return *found;
            }
            core::string_view_t text = semantic::string_constant(builder->model, value);
            if (text.length == 0)
            {
                return 0;
            }
            uint32_t first = ir->string_bytes.count;
            if (!core::reserve_long(&ir->string_bytes, uint64_t{first} + text.length))
            {
                _refused(builder);
                return 0;
            }
            if (text.length > 0)
            {
                memcpy(ir->string_bytes.data + first, text.data, text.length);
            }
            ir->string_bytes.count = first + static_cast<uint32_t>(text.length);
            _push(builder, &ir->strings, string_constant_t{.first = first, .length = static_cast<uint32_t>(text.length)});
            if (!_stopped(builder) && !core::insert(&ir->_by_string, value._value, ir->strings.count))
            {
                _refused(builder);
            }
            return ir->strings.count;
        }

        static uint32_t _array_leaf(_builder_t *builder, semantic::value_t value);
        static uint32_t _map_leaf(_builder_t *builder, semantic::value_t value);

        // A model's record value's scalars in field order, appended to `out`, on a stack of the value and its next
        // field (K3), whatever the nesting's depth. An enum's with payloads is its tag, then every case's payload
        // leaves in case order, its own case's from its members and every other's zero, as the IR holds it (005/03 R9).
        // A string's leaf is its index among the program's strings (005/05 R1), an array's among the program's arrays,
        // each made first, so its own leaves lie together (005/06 R1).
        static uint32_t _structure_constant(_builder_t *builder, semantic::value_t value);

        // A case's payload of zeros at leaf `expanded` (005/06 R36): past CONSTANT_INLINE_BYTES a zero reference when
        // `references` takes them, else its zero leaves. One of no leaves is nothing (AQ190): a reference names its
        // field by its first leaf, which such a field shares with the next, so codegen writes its zeros from its type.
        static void _zero_leaves(_builder_t *builder, type_t payload, core::array_t<uint64_t> *out, core::array_t<constant_reference_t> *references, uint32_t *expanded)
        {
            program_t *ir = builder->ir;
            uint32_t leaves = leaf_count(ir, payload);
            if (references && leaves > 0 && is_structure(payload) && structure(ir, payload).bytes > CONSTANT_INLINE_BYTES)
            {
                _push(builder, references, constant_reference_t{.leaf = *expanded, .constant = CONSTANT_ZERO, .type = payload});
                *expanded += leaves;
                return;
            }
            for (uint32_t leaf = 0; leaf < leaves && !_stopped(builder); leaf++)
            {
                _push(builder, out, uint64_t{0});
            }
            *expanded += leaves;
        }

        static bool _is_zero_value(_builder_t *builder, semantic::value_t value);

        static void _value_leaves(_builder_t *builder, semantic::value_t value, core::array_t<uint64_t> *out, core::array_t<constant_reference_t> *references)
        {
            program_t *ir = builder->ir;
            const semantic::model_t *model = builder->model;
            struct open_t
            {
                semantic::value_t value;
                uint32_t next;
                uint64_t tag; // an enum's own case, whose later cases' zeros are written once it ends
                bool cased;
            };
            // Where the next leaf stands in the constant's leaves as a whole, a reference's counted (005/06 R36).
            uint32_t expanded = 0;
            core::array_t<open_t> open = {.allocator = builder->allocator};
            _push(builder, &open, open_t{.value = value, .next = 0, .tag = 0, .cased = false});
            while (open.count > 0 && !_stopped(builder))
            {
                open_t &top = open.data[open.count - 1];
                semantic::type_t held = semantic::representation(&model->types, semantic::constant(model, top.value).type);
                if (semantic::is_string(&model->types, held))
                {
                    _push(builder, out, uint64_t{_string_leaf(builder, top.value)}); // its index (005/05 R1)
                    expanded++;
                    open.count--;
                    continue;
                }
                if (semantic::is_array(&model->types, held))
                {
                    semantic::value_t array = top.value;
                    open.count--;
                    _push(builder, out, uint64_t{_array_leaf(builder, array)}); // its index (005/06 R1)
                    expanded++;
                    continue;
                }
                if (semantic::is_interface(&model->types, held))
                {
                    // An interface's zero value, a zero slot (006/02 R2): its block and its table, none, as an absent
                    // optional's payload holds it; never a value the checker made of a conversion (E1803).
                    open.count--;
                    _zero_leaves(builder, _lowered(model, ir, held), out, references, &expanded);
                    continue;
                }
                if (semantic::is_map(&model->types, held))
                {
                    semantic::value_t map = top.value;
                    open.count--;
                    _push(builder, out, uint64_t{_map_leaf(builder, map)}); // its index (005/07 R1)
                    expanded++;
                    continue;
                }
                bool enumeration = semantic::is_enumeration(&model->types, held) || semantic::is_result(&model->types, held);
                if (enumeration && top.next == 0)
                {
                    // The tag, and the cases before its own as zeros; its own case's members follow.
                    type_t cases_type = _lowered(model, ir, held);
                    uint64_t tag = semantic::constant(model, semantic::member(model, top.value, 0)).bits;
                    _push(builder, out, tag);
                    expanded++;
                    for (uint32_t which = 0; which + 1 < structure(ir, cases_type).field_count && which < tag && !_stopped(builder); which++)
                    {
                        _zero_leaves(builder, ir->fields.data[structure(ir, cases_type).first_field + 1 + which], out, references, &expanded);
                    }
                    open.data[open.count - 1].tag = tag;
                    open.data[open.count - 1].cased = true;
                    open.data[open.count - 1].next = 1;
                }
                open_t &current = open.data[open.count - 1];
                // A fixed array's repeated element (005/06 R35), its one member each of its length's elements: within
                // CONSTANT_INLINE_BYTES alone, since one past them is a node of one element (CONSTANT_REPEATED) or a
                // zero run, never listed.
                bool repeated = semantic::is_fixed(&model->types, held) && semantic::fixed_length(&model->types, held) > 1 && semantic::array_length(model, current.value) == 1;
                PYCO_SCRIPT_ASSERT(!repeated || structure(ir, _lowered(model, ir, held)).bytes <= CONSTANT_INLINE_BYTES, "a repeated fixed array listed only within the inline bytes");
                if (current.next == (repeated ? semantic::fixed_length(&model->types, held) : _value_members(model, current.value)))
                {
                    if (current.cased)
                    {
                        // The cases after its own, as zeros.
                        type_t cases_type = _lowered(model, ir, held);
                        for (uint32_t which = static_cast<uint32_t>(current.tag) + 1; which + 1 < structure(ir, cases_type).field_count && !_stopped(builder); which++)
                        {
                            _zero_leaves(builder, ir->fields.data[structure(ir, cases_type).first_field + 1 + which], out, references, &expanded);
                        }
                    }
                    open.count--;
                    continue;
                }
                // An empty optional's payload past CONSTANT_INLINE_BYTES is its zero value, a record value all zero,
                // which the branch below makes a zero reference (R35's lowering, (c)); AQ181's own branch for it was
                // the same reference by another path, taken out at 005-06-3d (ZS2 retired).
                semantic::value_t field = semantic::member(model, current.value, repeated ? 0 : current.next);
                current.next++;
                if (_record_value(model, field))
                {
                    // A struct field past CONSTANT_INLINE_BYTES is its value's node, made first, so it is an earlier
                    // constant (005/06 R36): once a model value, however many fields hold it.
                    type_t field_type = _lowered(model, ir, semantic::constant(model, field).type);
                    if (references && is_structure(field_type) && structure(ir, field_type).bytes > CONSTANT_INLINE_BYTES)
                    {
                        // An all-zero one is a zero reference, a run the block never holds (R35's lowering, (c)): a
                        // node is never all zero, so `world { cells [268435456]int, n int = 1 }` holds no gigabyte.
                        if (_is_zero_value(builder, field))
                        {
                            _zero_leaves(builder, field_type, out, references, &expanded);
                            continue;
                        }
                        uint32_t node = _structure_constant(builder, field);
                        _push(builder, references, constant_reference_t{.leaf = expanded, .constant = node, .type = field_type});
                        expanded += leaf_count(ir, field_type);
                        continue;
                    }
                    _push(builder, &open, open_t{.value = field, .next = 0, .tag = 0, .cased = false});
                }
                else
                {
                    _push(builder, out, semantic::constant(model, field).bits);
                    expanded++;
                }
            }
            core::destroy(&open);
        }

        // What a constant's node holds of its own, by its own leaves, each at most eight bytes: a repeated one's are
        // one element's, and an enum's case's zeros are none.
        static uint64_t _node_bytes(const program_t *ir, type_t type, uint64_t leaves)
        {
            uint64_t bytes = is_structure(type) ? structure(ir, type).bytes : sizeof(uint64_t);
            return leaves * sizeof(uint64_t) < bytes ? leaves * sizeof(uint64_t) : bytes;
        }

        // Whether the nodes named in `roots`, and those they reference, each once, hold at least `needed` bytes
        // (`whole_limits_t`), counted no further. False too once the program's walks have visited what they may.
        static bool _nodes_hold(_builder_t *builder, core::view_t<const uint64_t> roots, uint64_t needed)
        {
            program_t *ir = builder->ir;
            uint64_t held = uint64_t{ir->constants.count} + ir->constant_references.count;
            uint64_t walk = held > ir->whole_limits.walk / WALK_PER_NODE ? held * WALK_PER_NODE : ir->whole_limits.walk;
            core::array_t<uint32_t> open = {.allocator = builder->allocator};
            if (!core::resize(&ir->_visited, ir->constants.count))
            {
                _refused(builder);
                return false;
            }
            ir->_walks++;
            uint64_t bytes = 0;
            for (uint32_t root = 0; root < roots.count && bytes < needed && ir->_walked < walk && !_stopped(builder); root++)
            {
                ir->_walked++;
                uint32_t node = static_cast<uint32_t>(roots.data[root]);
                if (node != CONSTANT_ZERO && core::at(&ir->_visited, node) != ir->_walks)
                {
                    core::at(&ir->_visited, node) = ir->_walks;
                    _push(builder, &open, node);
                }
                while (open.count > 0 && bytes < needed && ir->_walked < walk && !_stopped(builder))
                {
                    const structure_constant_t &row = core::at(&ir->constants, open.data[--open.count]);
                    bytes += _node_bytes(ir, row.type, own_leaves(ir, row));
                    ir->_walked += row.reference_count;
                    for (uint32_t reference = 0; reference < row.reference_count; reference++)
                    {
                        uint32_t next = core::at(&ir->constant_references, row.first_reference + reference).constant;
                        if (next != CONSTANT_ZERO && core::at(&ir->_visited, next) != ir->_walks)
                        {
                            core::at(&ir->_visited, next) = ir->_walks;
                            _push(builder, &open, next);
                        }
                    }
                }
            }
            core::destroy(&open);
            return bytes >= needed;
        }

        // The judgement of a value the program would hold whole in `bytes`, its nodes `roots`, all made
        // (`whole_limits_t`): whether it may, its bytes then counted.
        static bool _held_whole(_builder_t *builder, uint64_t bytes, core::view_t<const uint64_t> roots)
        {
            program_t *ir = builder->ir;
            const whole_limits_t &limits = ir->whole_limits;
            uint64_t whole = ir->_whole_bytes + bytes; // each at most `total`, or a layout's 4 GiB
            bool held = whole <= limits.total && whole <= limits.base + 2 * ir->_node_bytes && (bytes <= limits.alone || _nodes_hold(builder, roots, (bytes + 1) / 2));
            ir->_whole_bytes += held ? bytes : 0;
            return held;
        }

        // Whether a struct constant read where it stands may be held whole in the block, judged at its first read.
        static bool _read_whole(_builder_t *builder, uint32_t constant)
        {
            program_t *ir = builder->ir;
            if (_stopped(builder) || node_is_whole(ir, core::at(&ir->constants, constant)))
            {
                return true;
            }
            uint32_t marks = core::at(&ir->constants, constant).marks;
            if ((marks & (CONSTANT_WHOLE | CONSTANT_PAST)) == 0)
            {
                uint64_t root = constant;
                bool held = _held_whole(builder, structure(ir, core::at(&ir->constants, constant).type).bytes, {.data = &root, .count = 1});
                marks |= held ? CONSTANT_WHOLE : CONSTANT_PAST;
                core::at(&ir->constants, constant).marks = marks;
            }
            return (marks & CONSTANT_WHOLE) != 0;
        }

        // The leaves gathered for one constant appended to the program's, together.
        static void _append_leaves(_builder_t *builder, const core::array_t<uint64_t> &leaves)
        {
            program_t *ir = builder->ir;
            if (_stopped(builder) || !core::reserve_grown(&ir->leaves, uint64_t{ir->leaves.count} + leaves.count))
            {
                _refused(builder);
                return;
            }
            for (uint32_t leaf = 0; leaf < leaves.count; leaf++)
            {
                ir->leaves.data[ir->leaves.count++] = leaves.data[leaf];
            }
        }

        static bool _repeats(_builder_t *builder, semantic::value_t value);

        // The one element of a repeated value, as `_value_leaves` lists a field: a scalar's bits, a record's leaves,
        // or its node when it is held apart.
        static void _element_leaves(_builder_t *builder, semantic::value_t element, type_t type, core::array_t<uint64_t> *out, core::array_t<constant_reference_t> *references)
        {
            if (!is_structure(type))
            {
                _push(builder, out, semantic::constant(builder->model, element).bits);
                return;
            }
            if (held_apart(builder->ir, type))
            {
                _push(builder, references, constant_reference_t{.leaf = 0, .constant = _structure_constant(builder, element), .type = type});
                return;
            }
            _value_leaves(builder, element, out, nullptr);
        }

        // A model's struct value as the program's constant, once for each value: one past CONSTANT_INLINE_BYTES that
        // is all zero, or a fixed array of one value, by its mark, else by its leaves and references.
        static uint32_t _structure_constant(_builder_t *builder, semantic::value_t value)
        {
            program_t *ir = builder->ir;
            if (const uint32_t *found = core::find(&ir->_by_constant, value._value))
            {
                return *found;
            }
            const semantic::model_t *model = builder->model;
            type_t type = _lowered(model, ir, semantic::constant(model, value).type);
            core::array_t<uint64_t> leaves = {.allocator = builder->allocator};
            core::array_t<constant_reference_t> references = {.allocator = builder->allocator};
            uint32_t marks = 0;
            if (held_apart(ir, type) && _is_zero_value(builder, value))
            {
                marks = CONSTANT_ZEROS;
            }
            else if (_repeats(builder, value))
            {
                marks = CONSTANT_REPEATED | CONSTANT_FILLED;
                _element_leaves(builder, semantic::member(model, value, 0), fixed_element(ir, type), &leaves, &references);
            }
            else
            {
                _value_leaves(builder, value, &leaves, &references);
            }
            for (uint32_t reference = 0; reference < references.count && !_stopped(builder); reference++)
            {
                uint32_t node = references.data[reference].constant;
                marks |= node != CONSTANT_ZERO ? core::at(&ir->constants, node).marks & CONSTANT_FILLED : 0;
            }
            uint32_t index = ir->constants.count;
            _push(builder, &ir->constants, structure_constant_t{.type = type, .first_leaf = ir->leaves.count, .first_reference = ir->constant_references.count, .reference_count = references.count, .marks = marks});
            _append_leaves(builder, leaves);
            for (uint32_t reference = 0; reference < references.count && !_stopped(builder); reference++)
            {
                _push(builder, &ir->constant_references, references.data[reference]);
            }
            ir->_node_bytes += _node_bytes(ir, type, leaves.count);
            core::destroy(&leaves);
            core::destroy(&references);
            if (!_stopped(builder) && !core::insert(&ir->_by_constant, value._value, index))
            {
                _refused(builder);
            }
            return index;
        }

        // An array's element, or a map's key or value, among its table's leaves: a scalar's bits; a record's leaves;
        // or, held apart (`held_apart`), its node's index, made first, or CONSTANT_ZERO.
        static void _table_leaf(_builder_t *builder, semantic::value_t member, type_t type, core::array_t<uint64_t> *leaves)
        {
            if (held_apart(builder->ir, type))
            {
                _push(builder, leaves, uint64_t{_is_zero_value(builder, member) ? CONSTANT_ZERO : _structure_constant(builder, member)});
            }
            else if (_record_value(builder->model, member))
            {
                _value_leaves(builder, member, leaves, nullptr);
            }
            else
            {
                _push(builder, leaves, semantic::constant(builder->model, member).bits);
            }
        }

        static bool _past_table(_builder_t *builder, semantic::value_t value);

        // A model's array value as one of the program's arrays (005/06 R1), once for each value: its element's type,
        // its length, and each element's leaves, an array element's an earlier array's index, made first.
        static uint32_t _array_leaf(_builder_t *builder, semantic::value_t value)
        {
            PYCO_SCRIPT_ASSERT(!_past_table(builder, value), "a program array holds no array the budget refuses");
            program_t *ir = builder->ir;
            if (const uint32_t *found = core::find(&ir->_by_array, value._value))
            {
                return *found;
            }
            const semantic::model_t *model = builder->model;
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            type_t element = _lowered(model, ir, semantic::array_element(&model->types, type));
            uint32_t length = semantic::array_length(model, value);
            if (length == 0)
            {
                return 0; // the empty array, leaf 0 as its run's word is, no array of the program's (rule 1, 06-2b)
            }
            core::array_t<uint64_t> leaves = {.allocator = builder->allocator};
            for (uint32_t which = 0; which < length && !_stopped(builder); which++)
            {
                _table_leaf(builder, semantic::member(model, value, which), element, &leaves);
            }
            uint32_t index = ir->arrays.count + 1; // its leaf: its index plus 1
            _push(builder, &ir->arrays, array_constant_t{.element = element, .length = length, .first_leaf = ir->leaves.count});
            _append_leaves(builder, leaves);
            core::destroy(&leaves);
            if (!_stopped(builder) && !core::insert(&ir->_by_array, value._value, index))
            {
                _refused(builder);
            }
            return index;
        }

        // A model's map value as one of the program's maps (005/07 R1), once for each value: its type, its entries'
        // count, and each entry's key's then value's leaves, a counted one's an earlier string's, array's or map's
        // index, made first. The empty map is leaf 0, as its run's word is.
        static uint32_t _map_leaf(_builder_t *builder, semantic::value_t value)
        {
            program_t *ir = builder->ir;
            if (const uint32_t *found = core::find(&ir->_by_map, value._value))
            {
                return *found;
            }
            const semantic::model_t *model = builder->model;
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            uint32_t length = semantic::array_length(model, value);
            if (length == 0)
            {
                return 0;
            }
            type_t map = _lowered(model, ir, type);
            core::array_t<uint64_t> leaves = {.allocator = builder->allocator};
            for (uint32_t which = 0; which < 2 * length && !_stopped(builder); which++)
            {
                _table_leaf(builder, semantic::member(model, value, which), which % 2 == 0 ? map_key(ir, map) : map_value(ir, map), &leaves);
            }
            uint32_t index = ir->maps.count + 1; // its leaf: its index plus 1
            _push(builder, &ir->maps, map_constant_t{.map = map, .length = length, .first_leaf = ir->leaves.count});
            _append_leaves(builder, leaves);
            core::destroy(&leaves);
            if (!_stopped(builder) && !core::insert(&ir->_by_map, value._value, index))
            {
                _refused(builder);
            }
            return index;
        }

        // A struct's default value, `T{}`: the model keeps it on the struct's symbol. A struct's alone: any other type
        // has no symbol to keep one on.
        static semantic::value_t _default_value(const _builder_t *builder, type_t type)
        {
            PYCO_SCRIPT_ASSERT(structure(builder->ir, type).symbol._value != 0, "a struct's type, whose symbol keeps its default");
            return semantic::symbol(builder->model, structure(builder->ir, type).symbol).value;
        }

        // Whether every bit of a struct value is zero, so `zero` writes it (R7): each distinct value of the model
        // decided once, by a stack of the values open and their next member (K3), so a struct whose members share one
        // value costs its distinct values, not its leaves. A float's -0.0 is not zero.
        static bool _is_zero_value(_builder_t *builder, semantic::value_t value)
        {
            const semantic::model_t *model = builder->model;
            if (const uint32_t *known = core::find(&builder->zero_values, value._value))
            {
                return *known != 0;
            }
            struct open_t
            {
                semantic::value_t value;
                uint32_t next;
                bool zero;
            };
            core::array_t<open_t> open = {.allocator = builder->allocator};
            _push(builder, &open, open_t{.value = value, .next = 0, .zero = true});
            bool zero = false;
            while (open.count > 0 && !_stopped(builder))
            {
                open_t &top = open.data[open.count - 1];
                uint32_t fields = _value_members(model, top.value); // an enum's inactive payloads are zero (005/03 R9)
                semantic::type_t held = semantic::representation(&model->types, semantic::constant(model, top.value).type);
                if (top.next == 0 && semantic::is_string(&model->types, held))
                {
                    top.zero = semantic::string_constant(model, top.value).length == 0; // "" is all zero bits (20)
                }
                if (top.next == 0 && (semantic::is_array(&model->types, held) || semantic::is_map(&model->types, held)))
                {
                    top.zero = semantic::array_length(model, top.value) == 0; // so is the empty array (005/06 R1), and map (07)
                }
                if (!top.zero || top.next == fields)
                {
                    zero = top.zero;
                    if (!core::insert(&builder->zero_values, top.value._value, zero ? 1u : 0u))
                    {
                        _refused(builder);
                    }
                    open.count--;
                    if (open.count > 0)
                    {
                        open.data[open.count - 1].zero = open.data[open.count - 1].zero && zero;
                    }
                    continue;
                }
                semantic::value_t field = semantic::member(model, top.value, top.next++);
                const semantic::constant_t &member = semantic::constant(model, field);
                if (!_record_value(model, field))
                {
                    top.zero = member.bits == 0;
                }
                else if (const uint32_t *known = core::find(&builder->zero_values, field._value))
                {
                    top.zero = *known != 0;
                }
                else
                {
                    _push(builder, &open, open_t{.value = field, .next = 0, .zero = true});
                }
            }
            core::destroy(&open);
            return zero && !_stopped(builder);
        }

        // A struct value written whole into `place`: `zero` when every bit of it is zero, else a copy of it as the
        // program's constant (R7).
        static void _constant_into(_builder_t *builder, semantic::value_t value, _place_t place, source::range_t range)
        {
            if (_is_zero_value(builder, value))
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &place, 1);
                return;
            }
            _emit_places(builder, opcode_t::copy_constant, nullptr, 0, nullptr, 0, _structure_constant(builder, value), range, &place, 1);
        }

        // A place's path grown by a field's index, on the top of the builder's paths. Past a refusal a place may count
        // more of the path than was pushed, so nothing is read from it (AQ81, AQ32's class).
        static _place_t _field_of(_builder_t *builder, _place_t place, uint32_t index)
        {
            if (_stopped(builder))
            {
                return place;
            }
            if (place.first + place.count != builder->path.count)
            {
                uint32_t first = builder->path.count;
                for (uint32_t at = 0; at < place.count && !_stopped(builder); at++)
                {
                    _push(builder, &builder->path, core::at(&builder->path, place.first + at));
                }
                place.first = first;
            }
            _push(builder, &builder->path, index);
            place.count++;
            return place;
        }

        static _place_t _temporary(_builder_t *builder, type_t type)
        {
            return {.slot = _new_slot(builder, slot_kind_t::temporary, type, 0), .first = builder->path.count, .count = 0};
        }

        static void _copy(_builder_t *builder, _place_t destination, _place_t source, source::range_t range)
        {
            const _place_t places[2] = {destination, source};
            _emit_places(builder, opcode_t::copy, nullptr, 0, nullptr, 0, 0, range, places, 2);
        }

        static void _store(_builder_t *builder, _place_t place, value_t value, source::range_t range)
        {
            _emit_places(builder, opcode_t::store, &value, 1, nullptr, 0, 0, range, &place, 1);
        }

        // A variable written: `value` its new value, and, a reference loop's scalar element, the element itself written
        // too (R43's Q1), so no write is lost however the loop ends.
        static void _set_variable(_builder_t *builder, uint32_t variable, value_t value, source::range_t range)
        {
            core::at(&builder->values, variable) = value;
            for (uint32_t index = builder->element_variables.count; index > 0; index--)
            {
                const _element_variable_t &element = core::at(&builder->element_variables, index - 1);
                if (element.variable == variable)
                {
                    value_t operands[2] = {element.index, value};
                    _place_t items = element.items;
                    opcode_t store = element.map ? opcode_t::map_value_store : element.span ? opcode_t::span_store : element.fixed ? opcode_t::fixed_store : opcode_t::array_store;
                    _emit_places(builder, store, operands, 2, nullptr, 0, 0, range, &items, 1);
                    return;
                }
            }
        }

        static value_t _load(_builder_t *builder, _place_t place, type_t type, source::range_t range)
        {
            uint32_t instruction = _emit_places(builder, opcode_t::load, nullptr, 0, &type, 1, 0, range, &place, 1);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        static void _value_into(_builder_t *builder, semantic::value_t value, _place_t place, source::range_t range);

        // Whether a place stands in a program constant (plans/006-abstraction 05 R16): once it is made nothing writes
        // it, so it is read where it stands and never copied to be kept, however much of it is read and whatever is
        // evaluated meanwhile.
        static bool _of_constant(const _builder_t *builder, _place_t place)
        {
            return place.slot < builder->constant_slots.count && core::at(&builder->constant_slots, place.slot) != 0;
        }

        static void _hold_constant(_builder_t *builder, uint32_t slot)
        {
            if (_stopped(builder) || slot == 0)
            {
                return;
            }
            if (slot >= builder->constant_slots.count && !core::resize(&builder->constant_slots, slot + 1))
            {
                _refused(builder);
                return;
            }
            core::at(&builder->constant_slots, slot) = 1;
        }

        static bool _past_table(_builder_t *builder, semantic::value_t value);

        // Whether a constant read where it stands has to be made for it, since the program may not hold it whole
        // (`whole_limits_t`): each value judged at its first read. One of at most CONSTANT_INLINE_BYTES holds itself,
        // but for a table in it.
        static bool _read_made(_builder_t *builder, type_t type, semantic::value_t value)
        {
            return _past_table(builder, value) || (held_apart(builder->ir, type) && !_read_whole(builder, _structure_constant(builder, value)));
        }

        // A struct constant of the program's in a new temporary, to be read where it stands (plans/006-abstraction 05
        // R16): its constant, which the block then holds whole; or, past what the program may hold, the value made in
        // the temporary, which the outermost loop that reads it made before it (`_make_loop_constants`).
        static _place_t _constant_place(_builder_t *builder, type_t type, semantic::value_t value, source::range_t range)
        {
            bool made = _read_made(builder, type, value);
            const uint32_t *standing = made ? core::find(&builder->made_constants, value._value) : nullptr;
            if (standing != nullptr)
            {
                return {.slot = *standing, .first = builder->path.count, .count = 0};
            }
            _place_t place = _temporary(builder, type);
            if (held_apart(builder->ir, type) && !made)
            {
                _emit_places(builder, opcode_t::copy_constant, nullptr, 0, nullptr, 0, _structure_constant(builder, value), range, &place, 1);
            }
            else
            {
                _value_into(builder, value, place, range);
            }
            _hold_constant(builder, place.slot);
            return place;
        }

        // The constants an outermost loop reads that have to be made, each once before it, its bounds and its
        // condition among what it reads (the pre-walk's `loop_constants`). Out of line, so that a nested statement's
        // frame holds none of it.
        PYCO_SCRIPT_NOINLINE static void _make_loop_constants(_builder_t *builder, uint32_t node)
        {
            const _range_t *made = core::find(&builder->loop_constants, node);
            for (uint32_t index = 0; made != nullptr && index < made->count && !_stopped(builder); index++)
            {
                semantic::value_t value = {core::at(&builder->made_values, made->first + index)};
                if (core::find(&builder->made_constants, value._value) != nullptr)
                {
                    continue;
                }
                _place_t place = _constant_place(builder, _lowered(builder->model, builder->ir, semantic::constant(builder->model, value).type), value, _range(builder, node));
                if (!_stopped(builder) && !core::insert(&builder->made_constants, value._value, place.slot))
                {
                    _refused(builder);
                }
            }
        }

        // Whether a place holds its value whatever is evaluated after it: a temporary's whole slot, and a constant's.
        static bool _holds(const _builder_t *builder, _place_t place)
        {
            return _of_constant(builder, place) || (place.count == 0 && core::at(&builder->function->slots, place.slot).kind == slot_kind_t::temporary);
        }

        // A place's value kept from what is evaluated after it: one that holds it as it is, any other place copied into
        // a temporary of its own (005/01 R5: a later operand may change a variable's).
        static _place_t _kept(_builder_t *builder, _place_t place, type_t type, source::range_t range)
        {
            if (place.slot == 0 || _holds(builder, place))
            {
                return place;
            }
            _place_t copy = _temporary(builder, type);
            _copy(builder, copy, place, range);
            return copy;
        }

        // Whether evaluating a node can write no variable, so a place read before it holds what it held (005/11 R15): a
        // name, a receiver, a constant, and an index, a field, a swizzle, a conversion or an operator of such, `??` and
        // `if ... then ... else` among them. A call of a function, a method or a built-in is none wherever it stands,
        // and so is anything taking `&mutable`, which only a call's argument can. A trap in it ends the run, so the
        // order of two reads is never seen.
        static bool _names_a_field(const _builder_t *builder, uint32_t selector, uint32_t *index);
        static bool _changes_nothing(const _builder_t *builder, uint32_t node)
        {
            if (semantic::value_of(builder->model, builder->file, node)._value != 0)
            {
                return true;
            }
            switch (_kind(builder, node))
            {
            case node_kind_t::name:
            case node_kind_t::receiver:
                return true;
            case node_kind_t::parenthesized:
            case node_kind_t::unary:
                return _changes_nothing(builder, _child(builder, node, 0));
            case node_kind_t::sum:
            case node_kind_t::product:
            case node_kind_t::bit_and:
            case node_kind_t::bit_or:
            case node_kind_t::bit_xor:
            case node_kind_t::logic_and:
            case node_kind_t::logic_or:
            case node_kind_t::comparison:
            case node_kind_t::shift:
            case node_kind_t::fallback:
            case node_kind_t::ternary:
                for (uint32_t index = 0; index < _count(builder, node); index++)
                {
                    if (!_changes_nothing(builder, _child(builder, node, index)))
                    {
                        return false;
                    }
                }
                return true;
            case node_kind_t::postfix:
                if (!_changes_nothing(builder, _child(builder, node, 0)))
                {
                    return false;
                }
                for (uint32_t index = 1; index < _count(builder, node); index++)
                {
                    uint32_t suffix = _child(builder, node, index);
                    semantic::resolution_t resolution = semantic::resolution_of(builder->model, builder->file, suffix);
                    uint32_t field = 0;
                    switch (_kind(builder, suffix))
                    {
                    case node_kind_t::selector:
                        if (resolution != semantic::resolution_t::vector_swizzle && !_names_a_field(builder, suffix, &field))
                        {
                            return false;
                        }
                        break;
                    case node_kind_t::bracket:
                        if (resolution != semantic::resolution_t::type_argument && (_count(builder, suffix) != 1 || !_changes_nothing(builder, _child(builder, suffix, 0))))
                        {
                            return false;
                        }
                        break;
                    case node_kind_t::slice:
                        if (!_changes_nothing(builder, _child(builder, suffix, 0)) || !_changes_nothing(builder, _child(builder, suffix, 1)))
                        {
                            return false;
                        }
                        break;
                    case node_kind_t::arguments:
                        if (resolution != semantic::resolution_t::conversion)
                        {
                            return false;
                        }
                        for (uint32_t argument = 0; argument < _count(builder, suffix); argument++)
                        {
                            if (!_changes_nothing(builder, _child(builder, suffix, argument)))
                            {
                                return false;
                            }
                        }
                        break;
                    default:
                        return false;
                    }
                }
                return true;
            default:
                return false;
            }
        }

        // Whether evaluating a node may write the variable `symbol` names: by a `&mutable` argument, or the receiver of
        // a method that writes it, whose path starts at it. Exclusivity (11) gives a variable no other name while
        // either stands, a reference loop and a reference's block hold what they were taken of, and a capture is never
        // written, so an inline function's body is read for none. A host's calls (M5) are to be read against this: a
        // function of a host's given `&mutable`, and a property's target, whose order is 20's.
        static bool _may_write(const _builder_t *builder, uint32_t node, semantic::symbol_t symbol)
        {
            node_kind_t kind = _kind(builder, node);
            if (syntax::node_layout(kind) == syntax::node_layout_t::leaf || kind == node_kind_t::inline_function || semantic::value_of(builder->model, builder->file, node)._value != 0)
            {
                return false;
            }
            uint32_t count = _count(builder, node);
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t part = _child(builder, node, index);
                uint32_t written = kind == node_kind_t::mutable_argument ? part : 0;
                uint32_t end = written != 0 && _kind(builder, part) == node_kind_t::postfix ? _count(builder, part) : 1;
                // A part of an array for a `&mutable` span, `&mutable cells[1 ..< 3]`, is written where it stands (11).
                end = end > 1 && _kind(builder, _child(builder, part, end - 1)) == node_kind_t::slice ? end - 1 : end;
                if (kind == node_kind_t::postfix && _kind(builder, part) == node_kind_t::arguments && index > 1)
                {
                    semantic::resolution_t called = semantic::resolution_of(builder->model, builder->file, part);
                    bool method = called == semantic::resolution_t::method_call && (semantic::symbol(builder->model, _symbol(builder, _child(builder, node, index - 1))).flags & semantic::SYMBOL_MUTABLE) != 0;
                    written = method || semantic::writes_receiver(called) ? node : 0;
                    end = index - 1;
                }
                uint32_t name = written != 0 ? semantic::path_name(builder->tree, written, end) : 0;
                if ((name != 0 && _symbol(builder, name)._value == symbol._value) || _may_write(builder, part, symbol))
                {
                    return true;
                }
            }
            return false;
        }

        // Whether evaluating `next` may write what `node`, before suffix `end` of a postfix, was read from (07-8,
        // AQ784): of a path, its variable; of anything else read where it stands, any variable.
        static bool _may_change(const _builder_t *builder, uint32_t node, uint32_t end, uint32_t next)
        {
            if (_changes_nothing(builder, next))
            {
                return false;
            }
            uint32_t name = semantic::path_name(builder->tree, node, end);
            return name == 0 || _may_write(builder, next, _symbol(builder, name));
        }

        // The suffixes of a whole node, as `path_name` takes them.
        static uint32_t _whole_end(const _builder_t *builder, uint32_t node)
        {
            return _kind(builder, node) == node_kind_t::postfix ? _count(builder, node) : 1;
        }

        // The value of `place`, `node`'s before suffix `end`, kept from the evaluation of `next` where that may write
        // what it was read from (005/05): a value that is kept is a second holder of what it holds, whose next write
        // copies it whole.
        static _place_t _kept_from(_builder_t *builder, _place_t place, type_t type, uint32_t node, uint32_t end, uint32_t next, source::range_t range)
        {
            return _may_change(builder, node, end, next) ? _kept(builder, place, type, range) : place;
        }

        // ---- vectors (005/08) ---------------------------------------------------------------------------------------

        static opcode_t _arithmetic_opcode(token_kind_t written, type_t type);
        static bool _is_untyped(const _builder_t *builder, uint32_t node);
        static _place_t _prefix_place(_builder_t *builder, uint32_t node, uint32_t end, type_t type);
        static uint32_t _lanes(const _builder_t *builder, uint32_t selector, uint32_t lanes[4]);

        // A vector's operation into `destination`, its sources `sources`, and a scalar operand when it has one.
        static void _vector_operation(_builder_t *builder, opcode_t opcode, _place_t destination, const _place_t *sources, uint32_t source_count, const value_t *scalar, source::range_t range)
        {
            _place_t places[4] = {destination, _no_place(builder), _no_place(builder), _no_place(builder)};
            for (uint32_t index = 0; index < source_count; index++)
            {
                places[index + 1] = sources[index];
            }
            _emit_places(builder, opcode, scalar, scalar ? 1 : 0, nullptr, 0, 0, range, places, source_count + 1);
        }

        // A scalar standing for every component of a vector of `type` (15: `min`, `max` and `clamp` take one in place
        // of any vector argument), or of a `quat`'s four (21: `mix`'s `t`, 09 AQ307): the vector made of it, each
        // component stored. A constant's is a program constant
        // of the vector, copied whole, which codegen reads in place at the optimized level, so it costs no row
        // (005/08 R23: `clamp(color, 0.0, 1.0)` is its row alone).
        static _place_t _splat(_builder_t *builder, type_t type, value_t scalar, source::range_t range)
        {
            _place_t made = _temporary(builder, type);
            const value_row_t *row = scalar._value != 0 && !_stopped(builder) ? &core::at(&builder->function->values, scalar._value) : nullptr;
            if (row && row->kind == value_kind_t::constant)
            {
                program_t *ir = builder->ir;
                uint32_t constant = ir->constants.count;
                core::array_t<uint64_t> leaves = {.allocator = builder->allocator};
                for (uint32_t index = 0; index < math_components(ir, type) && !_stopped(builder); index++)
                {
                    _push(builder, &leaves, row->bits);
                }
                _push(builder, &ir->constants, structure_constant_t{.type = type, .first_leaf = ir->leaves.count, .first_reference = ir->constant_references.count, .reference_count = 0});
                _append_leaves(builder, leaves);
                core::destroy(&leaves);
                _emit_places(builder, opcode_t::copy_constant, nullptr, 0, nullptr, 0, constant, range, &made, 1);
                return made;
            }
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &made, 1); // a whole write first
            for (uint32_t index = 0; index < math_components(builder->ir, type) && !_stopped(builder); index++)
            {
                _store(builder, _field_of(builder, made, index), scalar, range);
            }
            return made;
        }

        // Whether a type is one of 15's, a vector, a `quat` or a matrix (08-2), and its components' type.
        static bool _math(const _builder_t *builder, type_t type)
        {
            return math_components(builder->ir, type) != 0;
        }

        static type_t _component_of(const _builder_t *builder, type_t type)
        {
            return is_vector(builder->ir, type) ? vector_component(builder->ir, type) : TYPE_FLOAT32;
        }

        // A vector operand's place, or a scalar's made into a vector of `type`: a place read by the operation after
        // every operand is evaluated, so it is kept first when `later` says a later operand may change it (04's order,
        // 005/01 R5).
        static _place_t _vector_operand(_builder_t *builder, uint32_t node, type_t type, bool later, source::range_t range)
        {
            type_t given = _type(builder, node);
            if (math_components(builder->ir, given) == 0) // a `quat` or a matrix is no scalar to splat (08-2)
            {
                return _splat(builder, type, _value(builder, node), range);
            }
            _place_t place = _place(builder, node);
            return later ? _kept(builder, place, given, range) : place;
        }

        // Whether evaluating any of `node`'s children from `first` on may change the place `read` gave before them:
        // every one of them, not the next alone, since the operation reads its sources after the last (AQ281).
        static bool _later_changes(const _builder_t *builder, uint32_t read, uint32_t node, uint32_t first, uint32_t count)
        {
            for (uint32_t index = first; index < count; index++)
            {
                if (_may_change(builder, read, _whole_end(builder, read), _child(builder, node, index)))
                {
                    return true;
                }
            }
            return false;
        }

        // A vector's constructor (15, R3), into `made`: one vector of the other component, converted; one scalar, the
        // splat; or else its arguments' components in order, a scalar's one and a vector's each.
        static void _vector_made_into(_builder_t *builder, uint32_t arguments, type_t type, _place_t made)
        {
            source::range_t range = _range(builder, arguments);
            uint32_t count = _count(builder, arguments);
            if (is_matrix(builder->ir, type))
            {
                // A matrix (08-2, U6): one of its own type copied, one of the other size resized by its row, or its
                // columns, each copied into its field in order after a whole write.
                if (count == 1)
                {
                    uint32_t argument = _child(builder, arguments, 0);
                    _place_t source = _place(builder, argument);
                    if (same(_type(builder, argument), type))
                    {
                        _copy(builder, made, source, range);
                        return;
                    }
                    _vector_operation(builder, opcode_t::matrix_resize, made, &source, 1, nullptr, range);
                    return;
                }
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &made, 1);
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    uint32_t argument = _child(builder, arguments, index);
                    _copy(builder, _field_of(builder, made, index), _place(builder, argument), _range(builder, argument));
                }
                return;
            }
            type_t first = count == 1 ? _type(builder, _child(builder, arguments, 0)) : TYPE_NONE;
            // One argument written whole: a vector converted or copied, or a `quat` copied; a `quat` from a `vec4` by
            // its components below (08-2).
            bool whole = count == 1 && (same(first, type) || (is_vector(builder->ir, first) && is_vector(builder->ir, type)));
            if (!whole)
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &made, 1); // a whole write before the stores
            }
            if (count == 1 && (whole || !is_vector(builder->ir, first)))
            {
                uint32_t argument = _child(builder, arguments, 0);
                type_t given = _type(builder, argument);
                if (!_math(builder, given))
                {
                    value_t scalar = _value(builder, argument);
                    for (uint32_t index = 0; index < vector_count(builder->ir, type) && !_stopped(builder); index++)
                    {
                        _store(builder, _field_of(builder, made, index), scalar, range);
                    }
                    return;
                }
                _place_t source = _place(builder, argument);
                if (!same(given, type) && !same(vector_component(builder->ir, given), vector_component(builder->ir, type)))
                {
                    _vector_operation(builder, same(vector_component(builder->ir, type), TYPE_INT32) ? opcode_t::vector_to_ivector : opcode_t::ivector_to_vector, made, &source, 1, nullptr, range);
                    return;
                }
                _copy(builder, made, source, range);
                return;
            }
            uint32_t component = 0;
            for (uint32_t index = 0; index < count && !_stopped(builder); index++)
            {
                uint32_t argument = _child(builder, arguments, index);
                type_t given = _type(builder, argument);
                if (!is_vector(builder->ir, given))
                {
                    _store(builder, _field_of(builder, made, component++), _value(builder, argument), _range(builder, argument));
                    continue;
                }
                // A vector's components, each loaded from a place of its own, so a later argument reads none it
                // writes (the arguments are evaluated in order, 05).
                _place_t source = _kept(builder, _place(builder, argument), given, _range(builder, argument));
                for (uint32_t at = 0; at < vector_count(builder->ir, given) && !_stopped(builder); at++)
                {
                    value_t loaded = _load(builder, _field_of(builder, source, at), vector_component(builder->ir, given), _range(builder, argument));
                    _store(builder, _field_of(builder, made, component++), loaded, _range(builder, argument));
                }
            }
        }

        // The lanes `selector` names of the vector at `source`, read into a vector of `type`, of their count.
        static _place_t _swizzled(_builder_t *builder, uint32_t selector, _place_t source, type_t type)
        {
            uint32_t lanes[4] = {};
            uint32_t count = _lanes(builder, selector, lanes);
            _place_t read = _temporary(builder, type);
            _place_t places[2] = {read, source};
            _emit_places(builder, opcode_t::swizzle_read, nullptr, 0, nullptr, 0, swizzle_immediate(lanes, count), _range(builder, selector), places, 2);
            return read;
        }

        // A swizzle read (R5): the lanes of the vector before suffix `end - 1` of postfix `node` into a vector of their
        // count, by `swizzle_read`.
        static _place_t _swizzle_read(_builder_t *builder, uint32_t node, uint32_t end)
        {
            uint32_t selector = _child(builder, node, end - 1);
            _place_t source = end - 1 == 1 ? _place(builder, _child(builder, node, 0)) : _prefix_place(builder, node, end - 1, TYPE_NONE);
            return _swizzled(builder, selector, source, _type(builder, selector));
        }

        // The vector operation of an operator token on vectors of one component (R6, R8): two vectors; a vector and a
        // scalar on its right (`scalar_right`); or a scalar on its left.
        static opcode_t _vector_opcode(token_kind_t token, bool integer, bool left_vector, bool right_vector)
        {
            bool both = left_vector && right_vector;
            switch (token)
            {
            case token_kind_t::plus:
            case token_kind_t::plus_equal:
                return integer ? opcode_t::ivector_add : opcode_t::vector_add;
            case token_kind_t::minus:
            case token_kind_t::minus_equal:
                return integer ? opcode_t::ivector_subtract : opcode_t::vector_subtract;
            case token_kind_t::star:
            case token_kind_t::star_equal:
                return both ? (integer ? opcode_t::ivector_multiply : opcode_t::vector_multiply) : (integer ? opcode_t::ivector_scale : opcode_t::vector_scale);
            case token_kind_t::slash:
            case token_kind_t::slash_equal:
                if (both)
                {
                    return integer ? opcode_t::ivector_divide : opcode_t::vector_divide;
                }
                return left_vector ? (integer ? opcode_t::ivector_divide_scalar : opcode_t::vector_divide_scalar) : (integer ? opcode_t::ivector_scalar_divide : opcode_t::vector_scalar_divide);
            case token_kind_t::percent:
            case token_kind_t::percent_equal:
                return both ? opcode_t::ivector_remainder : left_vector ? opcode_t::ivector_remainder_scalar : opcode_t::ivector_scalar_remainder;
            default:
                PYCO_SCRIPT_ASSERT(false, "a vector's arithmetic operator (R6)");
                return opcode_t::vector_add;
            }
        }

        // `left * right`'s product of 15 (08-2), when the pair is one: its operation and its result's type, the left's
        // for `q * r` and `a * b`, the vector's for `q * v` and `m * v`; false for a component-wise pair.
        static bool _product_of(const _builder_t *builder, type_t left, type_t right, opcode_t *opcode, type_t *result)
        {
            const program_t *ir = builder->ir;
            bool vector = is_vector(ir, right);
            *opcode = is_quaternion(ir, left) ? (vector ? opcode_t::quaternion_rotate : opcode_t::quaternion_multiply) : (vector ? opcode_t::matrix_vector : opcode_t::matrix_multiply);
            *result = vector ? right : left;
            return (is_quaternion(ir, left) && (vector || is_quaternion(ir, right))) || (is_matrix(ir, left) && (vector || is_matrix(ir, right)));
        }

        // One step of a vector's operator chain, `left op right` into `destination`: either may be a scalar of the
        // component (R8), the vector's place the step's source and the scalar its operand; `*` of a `quat` or a
        // matrix and another of 15's types its product (08-2).
        static void _vector_step(_builder_t *builder, token_kind_t token, type_t type, _place_t left, value_t left_scalar, _place_t right, value_t right_scalar, _place_t destination, source::range_t range)
        {
            bool integer = same(_component_of(builder, type), TYPE_INT32);
            bool left_vector = left.slot != 0;
            bool right_vector = right.slot != 0;
            opcode_t product = opcode_t::vector_add;
            type_t made = TYPE_NONE;
            if (left_vector && right_vector && (token == token_kind_t::star || token == token_kind_t::star_equal) && _product_of(builder, _place_type(builder, left), _place_type(builder, right), &product, &made))
            {
                const _place_t sources[2] = {left, right};
                _vector_operation(builder, product, destination, sources, 2, nullptr, range);
                return;
            }
            opcode_t opcode = _vector_opcode(token, integer, left_vector, right_vector);
            if (left_vector && right_vector)
            {
                const _place_t sources[2] = {left, right};
                _vector_operation(builder, opcode, destination, sources, 2, nullptr, range);
                return;
            }
            _vector_operation(builder, opcode, destination, left_vector ? &left : &right, 1, left_vector ? &right_scalar : &left_scalar, range);
        }

        // A chain of `+` and `-`, or of `*`, `/` and `%`, whose type is a vector (R6, R8), left to right: its leading
        // scalars as scalars, the chain's prefix of untyped constants folded by the model, then from its first vector
        // operand each step a vector operation into a temporary of its own, the last into `into`.
        static _place_t _vector_chain_into(_builder_t *builder, uint32_t node, _place_t into)
        {
            uint32_t count = _count(builder, node);
            type_t type = _type(builder, node);
            type_t component = _component_of(builder, type);
            _place_t vector = _no_place(builder);
            value_t scalar = {0};
            uint32_t next = 1;
            semantic::value_t prefix = semantic::prefix_of(builder->model, builder->file, node);
            if (prefix._value != 0)
            {
                while (next < count && _is_untyped(builder, _child(builder, node, next)))
                {
                    next++;
                }
                scalar = _model_constant(builder, prefix);
            }
            else if (_math(builder, _type(builder, _child(builder, node, 0))))
            {
                vector = _vector_operand(builder, _child(builder, node, 0), _type(builder, _child(builder, node, 0)), _later_changes(builder, _child(builder, node, 0), node, 1, count > 1 ? 2 : 1), _range(builder, node));
            }
            else
            {
                scalar = _value(builder, _child(builder, node, 0));
            }
            for (uint32_t index = next; index < count && !_stopped(builder); index++)
            {
                uint32_t operand = _child(builder, node, index);
                uint32_t written = syntax::operator_token(builder->tree, node, index);
                token_kind_t token = _token(builder, written);
                source::range_t range = _token_range(builder, written);
                bool operand_vector = _math(builder, _type(builder, operand));
                if (vector.slot == 0 && !operand_vector)
                {
                    scalar = _binary_operation(builder, _arithmetic_opcode(token, component), scalar, _value(builder, operand), component, range);
                    continue;
                }
                _place_t right = operand_vector ? _place(builder, operand) : _no_place(builder);
                value_t right_scalar = operand_vector ? value_t{0} : _value(builder, operand);
                // Each step's own type (08-2): a product's result, or its operand of 15's types, so `m * a * v` is a
                // matrix and then a vector.
                type_t step = vector.slot != 0 ? _place_type(builder, vector) : _type(builder, operand);
                opcode_t product = opcode_t::vector_add;
                if (vector.slot != 0 && operand_vector && token == token_kind_t::star)
                {
                    PYCO_SCRIPT_UNUSED(_product_of(builder, _place_type(builder, vector), _type(builder, operand), &product, &step));
                }
                _place_t destination = index + 1 == count && into.slot != 0 ? into : _temporary(builder, step);
                _vector_step(builder, token, step, vector, scalar, right, right_scalar, destination, range);
                vector = destination;
            }
            return vector;
        }

        // `-v` (R6): its negation into `into`, an `int` vector's trapping on a component's minimum.
        static _place_t _vector_negation_into(_builder_t *builder, uint32_t node, _place_t into)
        {
            type_t type = _type(builder, node);
            _place_t operand = _place(builder, _child(builder, node, 0));
            _vector_operation(builder, same(_component_of(builder, type), TYPE_INT32) ? opcode_t::ivector_negate : opcode_t::vector_negate, into, &operand, 1, nullptr, _range(builder, node));
            return into;
        }

        static type_t _suffix_type(_builder_t *builder, uint32_t node, uint32_t arguments);

        static uint32_t _argument_node(const _builder_t *builder, uint32_t argument)
        {
            node_kind_t kind = _kind(builder, argument);
            return kind == node_kind_t::mutable_argument || kind == node_kind_t::reference_argument ? _child(builder, argument, 0) : argument;
        }

        // A built-in's arguments (03, 21, 22; plans/006-abstraction 01 R18): a call's, its postfix `node` and its
        // arguments' node `suffix`; or a function made of the built-in, `node` 0, its own parameters, each scalar's
        // value and each struct's place by its index, of the checker's signature `form`. A made function has no source
        // (R23, R24): every range it writes is empty, and nothing it reads can change between its arguments.
        struct _built_in_arguments_t
        {
            uint32_t node;
            uint32_t suffix;
            semantic::type_t form;
            const value_t *values;
            const _place_t *places;
        };

        static PYCO_SCRIPT_INLINE uint32_t _arguments_count(const _builder_t *builder, const _built_in_arguments_t &arguments)
        {
            return arguments.node != 0 ? _count(builder, arguments.suffix) : semantic::parameter_count(&builder->model->types, arguments.form);
        }

        static PYCO_SCRIPT_INLINE uint32_t _arguments_node(const _builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index)
        {
            return _argument_node(builder, _child(builder, arguments.suffix, index));
        }

        static PYCO_SCRIPT_INLINE type_t _arguments_type(const _builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index)
        {
            return arguments.node != 0 ? _type(builder, _arguments_node(builder, arguments, index)) : _lowered(builder->model, builder->ir, semantic::parameter_type(&builder->model->types, arguments.form, index));
        }

        static PYCO_SCRIPT_INLINE semantic::type_t _arguments_checked_type(const _builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index)
        {
            return arguments.node != 0 ? semantic::type_of(builder->model, builder->file, _arguments_node(builder, arguments, index)) : semantic::parameter_type(&builder->model->types, arguments.form, index);
        }

        static value_t _value(_builder_t *builder, uint32_t node);
        static _place_t _place(_builder_t *builder, uint32_t node);
        static type_t _suffix_type(_builder_t *builder, uint32_t node, uint32_t arguments);
        static semantic::type_t _suffix_semantic_type(_builder_t *builder, uint32_t node, uint32_t arguments);

        static PYCO_SCRIPT_INLINE value_t _arguments_value(_builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index)
        {
            return arguments.node != 0 ? _value(builder, _arguments_node(builder, arguments, index)) : arguments.values[index];
        }

        static PYCO_SCRIPT_INLINE _place_t _arguments_place(_builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index)
        {
            return arguments.node != 0 ? _place(builder, _arguments_node(builder, arguments, index)) : arguments.places[index];
        }

        // Whether evaluating any argument after `index` may change the place that one gave (AQ281); a made function's
        // parameters change nothing.
        static PYCO_SCRIPT_INLINE bool _arguments_change(const _builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index, uint32_t count)
        {
            return arguments.node != 0 && _later_changes(builder, _arguments_node(builder, arguments, index), arguments.suffix, index + 1, count);
        }

        // The call's result type, or the made function's.
        static PYCO_SCRIPT_INLINE type_t _arguments_result(_builder_t *builder, const _built_in_arguments_t &arguments)
        {
            return arguments.node != 0 ? _suffix_type(builder, arguments.node, arguments.suffix) : _lowered(builder->model, builder->ir, semantic::result_type(&builder->model->types, arguments.form));
        }

        static PYCO_SCRIPT_INLINE semantic::type_t _arguments_checked_result(_builder_t *builder, const _built_in_arguments_t &arguments)
        {
            return arguments.node != 0 ? _suffix_semantic_type(builder, arguments.node, arguments.suffix) : semantic::result_type(&builder->model->types, arguments.form);
        }

        // The call's range, its postfix's, or to its arguments' end when `whole`; a made function's empty.
        static PYCO_SCRIPT_INLINE source::range_t _arguments_range(const _builder_t *builder, const _built_in_arguments_t &arguments, bool whole)
        {
            if (arguments.node == 0)
            {
                return {};
            }
            source::range_t range = _range(builder, arguments.node);
            range.end = whole ? _range(builder, arguments.suffix).end : range.end;
            return range;
        }

        static _place_t _vector_operand(_builder_t *builder, uint32_t node, type_t type, bool later, source::range_t range);
        static _place_t _splat(_builder_t *builder, type_t type, value_t scalar, source::range_t range);

        // A vector operand of a built-in (`_vector_operand`): a made function's vector parameter's place, or its scalar
        // made a vector of `type`.
        static PYCO_SCRIPT_INLINE _place_t _arguments_vector(_builder_t *builder, const _built_in_arguments_t &arguments, uint32_t index, type_t type, bool later, source::range_t range)
        {
            if (arguments.node != 0)
            {
                return _vector_operand(builder, _child(builder, arguments.suffix, index), type, later, range);
            }
            return math_components(builder->ir, _arguments_type(builder, arguments, index)) == 0 ? _splat(builder, type, arguments.values[index], range) : arguments.places[index];
        }

        // `min`, `max`, `clamp` and `abs` on vectors (15): each argument a vector, or a scalar made into one first
        // (R23), into a temporary of the result's type, its suffix's and not the postfix's, which a selector after it
        // makes a component's (AQ294).
        static _place_t _vector_built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            // A declaration's slot is never a call's among the arguments (AQ82, AQ420): cleared before they are built,
            // the result going into a temporary.
            _drop_destination(builder);
            type_t type = _arguments_result(builder, arguments);
            if (_stopped(builder))
            {
                return _no_place(builder);
            }
            bool integer = same(vector_component(builder->ir, type), TYPE_INT32);
            source::range_t range = _arguments_range(builder, arguments, false);
            uint32_t count = _arguments_count(builder, arguments);
            _place_t sources[3] = {_no_place(builder), _no_place(builder), _no_place(builder)};
            for (uint32_t index = 0; index < count && index < 3 && !_stopped(builder); index++)
            {
                sources[index] = _arguments_vector(builder, arguments, index, type, _arguments_change(builder, arguments, index, count), range);
            }
            opcode_t opcode = opcode_t::vector_absolute;
            switch (built_in)
            {
            case semantic::built_in_t::min:
                opcode = integer ? opcode_t::ivector_minimum : opcode_t::vector_minimum;
                break;
            case semantic::built_in_t::max:
                opcode = integer ? opcode_t::ivector_maximum : opcode_t::vector_maximum;
                break;
            case semantic::built_in_t::clamp:
                opcode = integer ? opcode_t::ivector_clamp : opcode_t::vector_clamp;
                break;
            default:
                opcode = integer ? opcode_t::ivector_absolute : opcode_t::vector_absolute;
                break;
            }
            _place_t made = _temporary(builder, type);
            _vector_operation(builder, opcode, made, sources, count, nullptr, range);
            return made;
        }

        // The ones of the identity that a `quat`'s or a matrix's literal leaves out (15: a `quat`'s `w`, a matrix's
        // diagonal), written into its zeroed `place`: a column the literal gives is copied whole over them (AQ666:
        // the default was read from the type's symbol, and only a struct's type has one).
        static void _identity_ones_into(_builder_t *builder, uint32_t node, type_t type, _place_t place)
        {
            source::range_t range = _range(builder, node);
            bool matrix = is_matrix(builder->ir, type);
            uint32_t count = structure(builder->ir, type).field_count;
            for (uint32_t index = matrix ? 0 : count - 1; index < count && !_stopped(builder); index++)
            {
                bool given = false;
                for (uint32_t which = 1; which < _count(builder, node) && !given; which++)
                {
                    uint32_t field = 0;
                    core::string_view_t name = source::text(builder->registry, _token_range(builder, _node(builder, _child(builder, node, which)).first_token + 1));
                    given = semantic::component_index(name, &field) && field == index;
                }
                if (!given)
                {
                    _place_t member = _field_of(builder, place, index);
                    type_t written = field_type(builder->ir, type, index);
                    _store(builder, matrix ? _field_of(builder, member, index) : member,
                           _constant(builder, matrix ? field_type(builder->ir, written, index) : written, core::bits_of(1.0f)), range);
                }
            }
        }

        // A vector's literal (R3): every component zero, then each named one its value, by its letter. A `quat`'s
        // and a matrix's (08-2): the identity, its default, then each named component stored or column copied.
        static _place_t _vector_literal_into(_builder_t *builder, uint32_t node, type_t type, _place_t place)
        {
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, _range(builder, node), &place, 1);
            if (!is_vector(builder->ir, type))
            {
                _identity_ones_into(builder, node, type, place);
            }
            for (uint32_t index = 1; index < _count(builder, node) && !_stopped(builder); index++)
            {
                uint32_t part = _child(builder, node, index);
                core::string_view_t name = source::text(builder->registry, _token_range(builder, _node(builder, part).first_token + 1));
                uint32_t field = 0;
                PYCO_SCRIPT_UNUSED(semantic::component_index(name, &field)); // one letter or a column, the checker's
                if (is_matrix(builder->ir, type))
                {
                    _copy(builder, _field_of(builder, place, field), _place(builder, _child(builder, part, 0)), _range(builder, part));
                    continue;
                }
                _store(builder, _field_of(builder, place, field), _value(builder, _child(builder, part, 0)), _range(builder, part));
            }
            return place;
        }

        // A map's key or value, or an array's element, of `value`'s type `lowered`: its `which`-th member's.
        static type_t _table_part(const program_t *ir, type_t lowered, uint32_t which)
        {
            return !is_map(ir, lowered) ? array_element(ir, lowered) : which % 2 == 0 ? map_key(ir, lowered) : map_value(ir, lowered);
        }

        // Whether `value` holds, anywhere, an array or a map with an element, a key or a value held apart that the
        // program may not hold whole (`whole_limits_t`), which code builds then (005/06 R36, plans/006-abstraction 05
        // R16). Each such table is judged by its own elements' bytes, a table inside it by its own; an empty one's are
        // none, which any limit holds (AQ180 (a)). One verdict a value, the program's, so the model's shared values are
        // each looked at once. Its recursion follows the value's own nesting, which its literal bounds: a type that
        // holds an array of itself nests no deeper than the constant written (06 R25).
        static bool _past_table(_builder_t *builder, semantic::value_t value)
        {
            const semantic::model_t *model = builder->model;
            program_t *ir = builder->ir;
            if (const uint32_t *known = core::find(&ir->_past_tables, value._value))
            {
                return *known == 1;
            }
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            bool past = false;
            if (_record_value(model, value) && !semantic::is_string(&model->types, type))
            {
                bool map = semantic::is_map(&model->types, type);
                bool table = map || semantic::is_array(&model->types, type);
                uint32_t members = table ? (map ? 2 : 1) * semantic::array_length(model, value) : _value_members(model, value);
                for (uint32_t index = 0; index < members && !past && !_stopped(builder); index++)
                {
                    semantic::value_t member = semantic::member(model, value, index);
                    past = _record_value(model, member) && _past_table(builder, member);
                }
                type_t lowered = _lowered(model, ir, type);
                bool apart = table && (held_apart(ir, _table_part(ir, lowered, 0)) || held_apart(ir, _table_part(ir, lowered, 1)));
                if (apart && !past)
                {
                    // Its nodes made, then judged by the bytes its elements take.
                    core::array_t<uint64_t> nodes = {.allocator = builder->allocator};
                    uint64_t bytes = 0;
                    for (uint32_t index = 0; index < members && !_stopped(builder); index++)
                    {
                        type_t part = _table_part(ir, lowered, index);
                        bytes += is_structure(part) ? structure(ir, part).bytes : sizeof(uint64_t);
                        if (held_apart(ir, part))
                        {
                            _table_leaf(builder, semantic::member(model, value, index), part, &nodes);
                        }
                    }
                    past = !_stopped(builder) && !_held_whole(builder, bytes, {.data = nodes.data, .count = nodes.count});
                    core::destroy(&nodes);
                }
            }
            if (!_stopped(builder) && !core::insert(&ir->_past_tables, value._value, past ? 1u : 2u))
            {
                _refused(builder);
            }
            return past;
        }

        // Whether `value` is a fixed array of a scalar element listed whole with one constant not zero, its bits in
        // `bits` (005/06's ruling of `fixed_fill`'s scalar source, at the lowering, in 005/07-1): the source writes N
        // elements and the model keeps them, so its comparisons and its text are as written, and only its lowering
        // fills it, as R35's repeated form past the inline bytes is. A walk of its members, once a value, as its
        // listing's is.
        static bool _uniform_scalars(const _builder_t *builder, semantic::value_t value, semantic::type_t type, uint64_t *bits)
        {
            const semantic::model_t *model = builder->model;
            uint32_t length = semantic::array_length(model, value);
            if (!semantic::is_fixed(&model->types, type) || length < 2 || length != semantic::fixed_length(&model->types, type) ||
                is_structure(fixed_element(builder->ir, _lowered(model, builder->ir, type))))
            {
                return false;
            }
            uint64_t first = semantic::constant(model, semantic::member(model, value, 0)).bits;
            for (uint32_t index = 1; index < length; index++)
            {
                if (semantic::constant(model, semantic::member(model, value, index)).bits != first)
                {
                    return false;
                }
            }
            *bits = first;
            return first != 0;
        }

        // Whether `value` is a fixed array past CONSTANT_INLINE_BYTES of one value that is not all zero: a repeated one
        // (005/06 R35), or a listed one of one scalar constant (`_uniform_scalars`).
        static bool _repeats(_builder_t *builder, semantic::value_t value)
        {
            const semantic::model_t *model = builder->model;
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            if (!semantic::is_fixed(&model->types, type) || !held_apart(builder->ir, _lowered(model, builder->ir, type)))
            {
                return false;
            }
            uint64_t bits = 0;
            bool repeated = semantic::fixed_length(&model->types, type) > 1 && semantic::array_length(model, value) == 1;
            return repeated ? !_is_zero_value(builder, value) : _uniform_scalars(builder, value, type, &bits);
        }

        // Whether `value` holds, in its records and its fixed arrays' elements, one that `_repeats`, whatever stands
        // over it (AQ597: a struct of a listed `[2]grid` whose cells repeat): written whole into a place, such a value
        // is zeroed and filled by code (005/06 R35, its lowering as ruled), so no node lists it. Memoised per value;
        // its recursion follows the type's nesting, E9918's 64 levels. A `[]T`'s elements are the program's own array
        // or built by code already (R36), so it is not looked into.
        static bool _holds_filled(_builder_t *builder, semantic::value_t value)
        {
            if (const uint32_t *known = core::find(&builder->filled_values, value._value))
            {
                return *known == 1;
            }
            const semantic::model_t *model = builder->model;
            semantic::type_t type = semantic::representation(&model->types, semantic::constant(model, value).type);
            bool filled = _repeats(builder, value);
            if (_record_value(model, value) && !semantic::is_string(&model->types, type) && !semantic::is_array(&model->types, type) && !semantic::is_map(&model->types, type))
            {
                for (uint32_t index = 0; index < _value_members(model, value) && !filled && !_stopped(builder); index++)
                {
                    semantic::value_t member = semantic::member(model, value, index);
                    filled = _record_value(model, member) && _holds_filled(builder, member);
                }
            }
            if (!core::insert(&builder->filled_values, value._value, filled ? 1u : 2u))
            {
                _refused(builder);
            }
            return filled;
        }

        // A place of `slot` whole, its path at the top of the builder's.
        static _place_t _slot_place(const _builder_t *builder, uint32_t slot)
        {
            return {.slot = slot, .first = builder->path.count, .count = 0};
        }

        // One of a record's members written into field `index` of the record in `slot`: a record built or copied, a
        // scalar stored.
        static void _member_into(_builder_t *builder, uint32_t slot, uint32_t index, type_t type, semantic::value_t member, source::range_t range)
        {
            if (is_structure(type))
            {
                // Built before the field's place is made, since building one pushes places of its own.
                if (_past_table(builder, member) || _holds_filled(builder, member))
                {
                    _value_into(builder, member, _field_of(builder, _slot_place(builder, slot), index), range);
                    return;
                }
                _constant_into(builder, member, _field_of(builder, _slot_place(builder, slot), index), range);
                return;
            }
            _store(builder, _field_of(builder, _slot_place(builder, slot), index), _constant(builder, type, semantic::constant(builder->model, member).bits), range);
        }

        // A value that holds a table the program may not hold (`_past_table`), built by code into a temporary (005/06
        // R36): an array zeroed and each element pushed, a struct zeroed and each field written, an optional's or an
        // enum's payload built in a temporary and its case made whole. Each value once a writing (`built_values`), so a
        // constant naming another twice copies the first. Its recursion follows the value's type's nesting, E9918's 64
        // levels.
        static uint32_t _built_value(_builder_t *builder, semantic::value_t value, source::range_t range)
        {
            if (const uint32_t *built = core::find(&builder->built_values, value._value))
            {
                return *built;
            }
            const semantic::model_t *model = builder->model;
            program_t *ir = builder->ir;
            semantic::type_t checked = semantic::representation(&model->types, semantic::constant(model, value).type);
            type_t type = _lowered(model, ir, checked);
            _place_t made = _temporary(builder, type);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &made, 1);
            if (semantic::is_map(&model->types, checked))
            {
                // Each entry inserted in order, a record key or value built in a temporary of its own (005/07).
                for (uint32_t index = 0; index < semantic::array_length(model, value) && !_stopped(builder); index++)
                {
                    _place_t places[3] = {_slot_place(builder, made.slot), {}, {}};
                    uint32_t place_count = 1;
                    value_t operands[2] = {};
                    uint32_t operand_count = 0;
                    for (uint32_t part = 0; part < 2; part++)
                    {
                        semantic::value_t member = semantic::member(model, value, 2 * index + part);
                        type_t held_type = part == 0 ? map_key(ir, type) : map_value(ir, type);
                        if (!is_structure(held_type))
                        {
                            operands[operand_count++] = _constant(builder, held_type, semantic::constant(model, member).bits);
                            continue;
                        }
                        _place_t held = _temporary(builder, held_type);
                        _value_into(builder, member, held, range);
                        places[place_count++] = _slot_place(builder, held.slot);
                    }
                    _emit_places(builder, opcode_t::map_insert, operands, operand_count, nullptr, 0, 0, range, places, place_count);
                }
            }
            else if (semantic::is_array(&model->types, checked))
            {
                type_t element = array_element(ir, type);
                for (uint32_t index = 0; index < semantic::array_length(model, value) && !_stopped(builder); index++)
                {
                    semantic::value_t member = semantic::member(model, value, index);
                    if (!is_structure(element))
                    {
                        value_t pushed = _constant(builder, element, semantic::constant(model, member).bits);
                        _place_t into = _slot_place(builder, made.slot);
                        _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, range, &into, 1);
                        continue;
                    }
                    _place_t held = _temporary(builder, element);
                    _value_into(builder, member, held, range);
                    _place_t places[2] = {_slot_place(builder, made.slot), _slot_place(builder, held.slot)};
                    _emit_places(builder, opcode_t::array_push_record, nullptr, 0, nullptr, 0, 0, range, places, 2);
                }
            }
            else if (structure(ir, type).kind == structure_kind_t::optional || structure(ir, type).kind == structure_kind_t::enumeration)
            {
                // Its case's payload built in a temporary, then the case made whole; an empty optional left zero.
                bool optional = structure(ir, type).kind == structure_kind_t::optional;
                uint32_t which = optional ? OPTIONAL_SOME : static_cast<uint32_t>(semantic::constant(model, semantic::member(model, value, 0)).bits);
                bool present = !optional || semantic::constant(model, semantic::member(model, value, 1)).bits != 0;
                if (present)
                {
                    type_t payload = field_type(ir, type, optional ? OPTIONAL_PAYLOAD : 1 + which);
                    _place_t fields = _temporary(builder, payload);
                    _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &fields, 1);
                    uint32_t first = optional ? 0 : 1; // an enum's members: its tag, then its case's fields
                    for (uint32_t index = 0; index < structure(ir, payload).field_count && !_stopped(builder); index++)
                    {
                        _member_into(builder, fields.slot, index, field_type(ir, payload, index), semantic::member(model, value, first + index), range);
                    }
                    const _place_t places[2] = {_slot_place(builder, made.slot), _slot_place(builder, fields.slot)};
                    _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, which, range, places, 2);
                }
            }
            else
            {
                for (uint32_t index = 0; index < structure(ir, type).field_count && !_stopped(builder); index++)
                {
                    _member_into(builder, made.slot, index, field_type(ir, type, index), semantic::member(model, value, index), range);
                }
            }
            if (!_stopped(builder) && !core::insert(&builder->built_values, value._value, made.slot))
            {
                _refused(builder);
            }
            return made.slot;
        }

        // A model's value written whole into `place` (005/06 R36): a filled one by code in its place; one that holds a
        // table the program may not hold (`_past_table`) built by code once and copied; any other as the program's
        // constant (`_constant_into`).
        static void _fill_into(_builder_t *builder, semantic::value_t value, _place_t place, source::range_t range);

        static void _value_into(_builder_t *builder, semantic::value_t value, _place_t place, source::range_t range)
        {
            if (_holds_filled(builder, value))
            {
                // In its place, never in a temporary copied after (R35's lowering, (b)): zeroed, then filled.
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &place, 1);
                _fill_into(builder, value, place, range);
                return;
            }
            if (!_past_table(builder, value))
            {
                _constant_into(builder, value, place, range);
                return;
            }
            builder->writing++;
            uint32_t slot = _built_value(builder, value, range);
            _copy(builder, place, _slot_place(builder, slot), range);
            if (--builder->writing == 0)
            {
                core::clear(&builder->built_values);
            }
        }

        // A value written into `place`, whose bytes are zero already (R35's lowering, (b)): a repeated fixed array past
        // CONSTANT_INLINE_BYTES by `fixed_fill`, its element's value once, a record element built in a temporary of
        // its own; a listed fixed array element by element at constant indexes; an optional's or an enum's payload
        // built in a temporary, then its case made whole; a struct field by field, each in its place, a zero member
        // left as it is. Its recursion follows the value's type's nesting, E9918's 64 levels.
        static void _fill_into(_builder_t *builder, semantic::value_t value, _place_t place, source::range_t range)
        {
            const semantic::model_t *model = builder->model;
            program_t *ir = builder->ir;
            semantic::type_t checked = semantic::representation(&model->types, semantic::constant(model, value).type);
            type_t type = _lowered(model, ir, checked);
            if (semantic::is_fixed(&model->types, checked))
            {
                type_t element = fixed_element(ir, type);
                bool repeated = semantic::fixed_length(&model->types, checked) > 1 && semantic::array_length(model, value) == 1;
                uint64_t bits = 0;
                if (structure(ir, type).bytes > CONSTANT_INLINE_BYTES && _uniform_scalars(builder, value, checked, &bits))
                {
                    // A listed fixed array of one scalar constant, filled from it once (`fixed_fill`'s scalar source).
                    value_t filled = _constant(builder, element, bits);
                    _emit_places(builder, opcode_t::fixed_fill, &filled, 1, nullptr, 0, 0, range, &place, 1);
                    return;
                }
                if (repeated)
                {
                    semantic::value_t member = semantic::member(model, value, 0);
                    if (!is_structure(element))
                    {
                        value_t filled = _constant(builder, element, semantic::constant(model, member).bits);
                        _emit_places(builder, opcode_t::fixed_fill, &filled, 1, nullptr, 0, 0, range, &place, 1);
                        return;
                    }
                    _place_t held = _temporary(builder, element);
                    _value_into(builder, member, held, range);
                    _place_t places[2] = {place, _slot_place(builder, held.slot)};
                    _emit_places(builder, opcode_t::fixed_fill_record, nullptr, 0, nullptr, 0, 0, range, places, 2);
                    return;
                }
                for (uint32_t index = 0; index < semantic::array_length(model, value) && !_stopped(builder); index++)
                {
                    semantic::value_t member = semantic::member(model, value, index);
                    if (_is_zero_value(builder, member) || (!is_structure(element) && semantic::constant(model, member).bits == 0))
                    {
                        continue;
                    }
                    value_t at = _constant(builder, TYPE_INT32, index);
                    if (!is_structure(element))
                    {
                        value_t operands[2] = {at, _constant(builder, element, semantic::constant(model, member).bits)};
                        _emit_places(builder, opcode_t::fixed_store, operands, 2, nullptr, 0, 0, range, &place, 1);
                        continue;
                    }
                    _place_t held = _temporary(builder, element);
                    _value_into(builder, member, held, range);
                    _place_t places[2] = {place, _slot_place(builder, held.slot)};
                    _emit_places(builder, opcode_t::fixed_store_record, &at, 1, nullptr, 0, 0, range, places, 2);
                }
                return;
            }
            structure_kind_t kind = structure(ir, type).kind;
            if (kind == structure_kind_t::optional || kind == structure_kind_t::enumeration)
            {
                bool optional = kind == structure_kind_t::optional;
                uint32_t which = optional ? OPTIONAL_SOME : static_cast<uint32_t>(semantic::constant(model, semantic::member(model, value, 0)).bits);
                type_t payload = field_type(ir, type, optional ? OPTIONAL_PAYLOAD : 1 + which);
                _place_t fields = _temporary(builder, payload);
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &fields, 1);
                uint32_t first = optional ? 0 : 1; // an enum's members: its tag, then its case's fields
                for (uint32_t index = 0; index < structure(ir, payload).field_count && !_stopped(builder); index++)
                {
                    _member_into(builder, fields.slot, index, field_type(ir, payload, index), semantic::member(model, value, first + index), range);
                }
                const _place_t places[2] = {place, _slot_place(builder, fields.slot)};
                _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, which, range, places, 2);
                return;
            }
            for (uint32_t index = 0; index < structure(ir, type).field_count && !_stopped(builder); index++)
            {
                semantic::value_t member = semantic::member(model, value, index);
                type_t held = field_type(ir, type, index);
                if (!is_structure(held))
                {
                    uint64_t bits = semantic::constant(model, member).bits;
                    if (bits != 0)
                    {
                        _store(builder, _field_of(builder, place, index), _constant(builder, held, bits), range);
                    }
                    continue;
                }
                if (_is_zero_value(builder, member))
                {
                    continue;
                }
                if (_holds_filled(builder, member))
                {
                    _fill_into(builder, member, _field_of(builder, place, index), range);
                    continue;
                }
                _value_into(builder, member, _field_of(builder, place, index), range);
            }
        }

        // Whether every bit of `value`, of a value's form or a scalar's, is zero.
        static bool _is_all_zero(_builder_t *builder, semantic::value_t value)
        {
            bool scalar = !_record_value(builder->model, value) && !semantic::is_string(&builder->model->types, semantic::representation(&builder->model->types, semantic::constant(builder->model, value).type));
            return scalar ? semantic::constant(builder->model, value).bits == 0 : _is_zero_value(builder, value);
        }

        // Whether a struct's literal gives every field that isn't zero in `whole`, its type's default, so what it
        // leaves out is zero (AQ774). A field is given once (E0605), so counting those it gives says how many there may
        // be, and the walk of the type's fields ends at the first past them.
        static bool _leaves_out_zeros(_builder_t *builder, uint32_t node, type_t type, semantic::value_t whole)
        {
            uint32_t given = 0;
            for (uint32_t index = 1; index < _count(builder, node); index++)
            {
                uint32_t field = semantic::field_index(builder->model, _symbol(builder, _child(builder, node, index)));
                given += _is_all_zero(builder, semantic::member(builder->model, whole, field)) ? 0u : 1u;
            }
            uint32_t held = 0;
            for (uint32_t field = 0; field < structure(builder->ir, type).field_count && held <= given; field++)
            {
                held += _is_all_zero(builder, semantic::member(builder->model, whole, field)) ? 0u : 1u;
            }
            return held == given;
        }

        // `point { .x = 1 }` (06): its type's default value in `place`, or zeros where the fields it leaves out hold
        // nothing else, then each value it gives, in the order written, into its field (R7): a field of `place`
        // itself, which may be a path, a case's payload field's or a wrapping's value's (005/04-1: building from the
        // slot alone stored past a payload's field when a value did not fold).
        PYCO_SCRIPT_NOINLINE static _place_t _literal_into(_builder_t *builder, uint32_t node, type_t type, _place_t place)
        {
            if (_math(builder, type))
            {
                return _vector_literal_into(builder, node, type, place); // 005/08 R3, 08-2
            }
            source::range_t range = _range(builder, node);
            semantic::value_t whole = _default_value(builder, type);
            if (whole._value != 0 && _leaves_out_zeros(builder, node, type, whole))
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &place, 1);
            }
            else if (whole._value != 0)
            {
                _value_into(builder, whole, place, range);
            }
            else
            {
                // A struct with no default: one that holds an interface value in a field the literal gives (006/02
                // R10; E0615 otherwise), or one whose default a compile-time run's literal reaches before the walk
                // makes it (AQ494), each field it leaves out resolved by need at its check. So the place is zeroed and
                // each field it leaves out written with its own default, unless that is zero: a scalar's stored,
                // any other whole, a vector's and a struct's alike (AQ495: a scalar's was read as a struct value).
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &place, 1);
                semantic::symbol_t structure_symbol = structure(builder->ir, type).symbol;
                uint32_t fields = structure(builder->ir, type).field_count;
                for (uint32_t field = 0; field < fields && !_stopped(builder); field++)
                {
                    bool given = false;
                    for (uint32_t index = 1; index < _count(builder, node) && !given; index++)
                    {
                        given = semantic::field_index(builder->model, _symbol(builder, _child(builder, node, index))) == field;
                    }
                    semantic::value_t own = semantic::symbol(builder->model, {structure_symbol._value + 1 + field}).value;
                    type_t written = field_type(builder->ir, type, field);
                    given = given || own._value == 0 || _is_all_zero(builder, own); // a zero stands already
                    if (!given && !is_scalar(written))
                    {
                        _value_into(builder, own, _field_of(builder, place, field), range);
                    }
                    else if (!given)
                    {
                        _store(builder, _field_of(builder, place, field), _constant(builder, written, semantic::constant(builder->model, own).bits), range);
                    }
                }
            }
            for (uint32_t index = 1; index < _count(builder, node) && !_stopped(builder); index++)
            {
                uint32_t part = _child(builder, node, index);
                semantic::symbol_t field = _symbol(builder, part);
                uint32_t value = _child(builder, part, 0);
                type_t written = field_type(builder->ir, type, semantic::field_index(builder->model, field));
                if (is_structure(written))
                {
                    _place_t source = _place(builder, value);
                    _copy(builder, _field_of(builder, place, semantic::field_index(builder->model, field)), source, _range(builder, part));
                }
                else
                {
                    value_t given = _value(builder, value);
                    _store(builder, _field_of(builder, place, semantic::field_index(builder->model, field)), given, _range(builder, part));
                }
            }
            return place;
        }

        // A literal in a temporary of its own.
        static _place_t _literal(_builder_t *builder, uint32_t node, type_t type)
        {
            return _literal_into(builder, node, type, _temporary(builder, type));
        }

        // A vector selector's lanes (005/08 R5), each component's index from its letter, by the checker's one reading
        // of them (semantic::vector_letters); its count.
        static uint32_t _lanes(const _builder_t *builder, uint32_t selector, uint32_t lanes[4])
        {
            core::string_view_t name = source::text(builder->registry, _token_range(builder, _node(builder, selector).last_token));
            bool mixed = false;
            return semantic::vector_letters(name, lanes, &mixed);
        }

        // Whether a postfix's selector reads a field, a struct's or a vector's component (005/08 R2: `v.x` is a path as
        // a field's), and its index.
        static bool _names_a_field(const _builder_t *builder, uint32_t selector, uint32_t *index)
        {
            if (_kind(builder, selector) != node_kind_t::selector)
            {
                return false;
            }
            if (semantic::resolution_of(builder->model, builder->file, selector) == semantic::resolution_t::vector_component)
            {
                // A vector's or a `quat`'s component, or a matrix's column (005/08-2).
                return semantic::component_index(source::text(builder->registry, _token_range(builder, _node(builder, selector).last_token)), index);
            }
            semantic::symbol_t symbol = _symbol(builder, selector);
            if (symbol._value == 0 || semantic::symbol(builder->model, symbol).kind != semantic::symbol_kind_t::field)
            {
                return false;
            }
            *index = semantic::field_index(builder->model, symbol);
            return true;
        }

        // Whether a suffix names a property of the host's (20), `.position`, whose value a call of its getter gives.
        static bool _names_a_property(const _builder_t *builder, uint32_t suffix)
        {
            semantic::symbol_t symbol = _kind(builder, suffix) == node_kind_t::selector ? _symbol(builder, suffix) : semantic::symbol_t{0};
            return symbol._value != 0 && semantic::symbol(builder->model, symbol).kind == semantic::symbol_kind_t::property;
        }

        // Where a postfix's path before suffix `end` starts: past its last property, whose value is a temporary of its
        // own, or at its first suffix.
        static uint32_t _path_from(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            for (uint32_t index = _kind(builder, node) == node_kind_t::postfix ? end : 0; index > 1; index--)
            {
                if (_names_a_property(builder, _child(builder, node, index - 1)))
                {
                    return index;
                }
            }
            return 1;
        }

        // The suffix after the longest part of a postfix before suffix `end` that the checker folded, the constant the
        // rest of its path is read in, as `WORLD.tiles` of `WORLD.tiles[y][x]` or `rows.TABLE` of `rows.TABLE[i]`; 0
        // when it folded none.
        static uint32_t _folded_to(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            for (uint32_t at = end; at > 0; at--)
            {
                if (semantic::value_of(builder->model, builder->file, _child(builder, node, at - 1))._value != 0)
                {
                    return at;
                }
            }
            return 0;
        }

        // Whether a suffix is a plain selector of a field, `.x`, a step of the place before it: a `?.` step's selector
        // names a field too, but gives a value of its own, an optional (005/04 R3, AQ634).
        static bool _field_step(const _builder_t *builder, uint32_t selector, uint32_t *index)
        {
            return _names_a_field(builder, selector, index) && _token(builder, _node(builder, selector).first_token) == token_kind_t::dot;
        }

        // The suffix the field reads ending at suffix `end` of a postfix start at: `end` when none ends there.
        static uint32_t _fields_from(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            uint32_t from = end;
            uint32_t field = 0;
            while (from > 1 && _field_step(builder, _child(builder, node, from - 1), &field))
            {
                from--;
            }
            return from;
        }

        // Whether each index of a postfix's brackets before suffix `end` writes nothing (_changes_nothing), so an
        // element bound before the last of them is still the element when the read is made (005/11 R15).
        static bool _indexes_change_nothing(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            for (uint32_t index = 1; index < end; index++)
            {
                uint32_t suffix = _child(builder, node, index);
                if (_kind(builder, suffix) == node_kind_t::bracket && !_changes_nothing(builder, _child(builder, suffix, 0)))
                {
                    return false;
                }
            }
            return true;
        }

        // Whether a read of fields from `from` to `end` takes its part in place through the elements before `from`
        // (005/11 R15): the path to `from` one of fields and elements holding an element, each of its indexes one that
        // writes nothing, and the part a struct's, copied out at once, or a scalar's its caller loads `at_once`.
        static bool _read_in_place(const _builder_t *builder, uint32_t node, uint32_t from, uint32_t end, bool at_once)
        {
            if (from < 2 || !_through_element(builder, node, from))
            {
                return false;
            }
            if (!_indexes_change_nothing(builder, node, from))
            {
                return false;
            }
            return at_once || is_structure(_lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, _child(builder, node, end - 1))));
        }

        // A postfix whose suffixes from `from` to `end` read fields (06): the place before them, a struct variable's,
        // a literal's or a call's result, then each field's index. Through an element (005/11 R15) the read takes what
        // it reads: each element bound for reading, the part's place in it, and a struct part copied out into a
        // temporary at once, so the reference is used no further; a scalar part's place goes only to a caller that
        // loads it `at_once`, before anything else is evaluated. A constant's part stays where it is (006/05 R16). The
        // whole element is loaded only where it is the value read.
        PYCO_SCRIPT_NOINLINE static _place_t _fields_place(_builder_t *builder, uint32_t node, uint32_t from, uint32_t end, bool at_once = false)
        {
            _place_t place = _no_place(builder);
            bool bound = false;
            if (from == 1)
            {
                place = _place(builder, _child(builder, node, 0));
            }
            else if (_read_in_place(builder, node, from, end, at_once))
            {
                place = _written_place(builder, node, from, nullptr, false, true);
                bound = true;
            }
            else
            {
                _values_t results = _postfix_until(builder, node, from);
                place = {.slot = results.first_slot, .first = builder->path.count, .count = 0};
            }
            for (uint32_t index = from; index < end && place.slot != 0; index++)
            {
                uint32_t field = 0;
                PYCO_SCRIPT_UNUSED(_field_step(builder, _child(builder, node, index), &field)); // each one, by _fields_from
                place = _field_of(builder, place, field);
            }
            if (bound && place.slot != 0 && !_of_constant(builder, place) && is_structure(_place_type(builder, place)))
            {
                _place_t part = _temporary(builder, _place_type(builder, place));
                _copy(builder, part, place, _range(builder, node));
                place = part;
            }
            return place;
        }

        // Whether `node`, before suffix `end` of a postfix, is a path (11), by the checker's one answer: what a
        // reference is taken of where it stands, the overlap rule holding it (E0511). Anything else is a value.
        static bool _is_path(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            return semantic::path_name(builder->tree, node, end) != 0 && _path_from(builder, node, end) == 1;
        }

        // Whether a path taken by reference goes through an element, whose place is then found last (11 "Element
        // arguments"); a value's element, `(cells)[i]`, is read out where it is written, as the value is.
        static bool _element_path(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            return _is_path(builder, node, end) && _through_element(builder, node, end);
        }

        // Whether a call may write a variable once what is before argument `from` of `arguments` is evaluated: by a
        // `&mutable` argument wherever it stands, which the callee writes, or by evaluating one from `from` on.
        static bool _written_beside(const _builder_t *builder, uint32_t arguments, uint32_t from)
        {
            for (uint32_t index = 0; index < _count(builder, arguments); index++)
            {
                uint32_t argument = _child(builder, arguments, index);
                if (_kind(builder, argument) == node_kind_t::mutable_argument || (index >= from && !_changes_nothing(builder, _argument_node(builder, argument))))
                {
                    return true;
                }
            }
            return false;
        }

        // What a call reads by reference, `place`, of `node` before suffix `end`: a path's own place; and any other
        // value's a copy of it, when the call may write what it was read from (`written`), since a value is what it
        // was where it is written (11, AQ632): a path in parentheses, and a conversion, `must` or `try` of one, are
        // each read in place.
        static _place_t _by_reference(_builder_t *builder, uint32_t node, uint32_t end, _place_t place, bool written, source::range_t range)
        {
            return _stopped(builder) || place.slot == 0 || !written || _is_path(builder, node, end) ? place : _kept(builder, place, _place_type(builder, place), range);
        }

        // The place of a postfix's value before suffix `end`, of `type`: a method's receiver (005/02 R2), read in
        // place. One the checker folded, recorded at its last suffix, is its constant, copied: `shape.empty` (005/03
        // R9).
        static _place_t _prefix_place(_builder_t *builder, uint32_t node, uint32_t end, type_t type)
        {
            if (end == 1)
            {
                return _place(builder, _child(builder, node, 0));
            }
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, _child(builder, node, end - 1));
            if (folded._value != 0)
            {
                source::range_t range = _range(builder, node);
                range.end = _range(builder, _child(builder, node, end - 1)).end;
                return _constant_place(builder, type, folded, range);
            }
            uint32_t from = _fields_from(builder, node, end);
            if (from < end)
            {
                return _fields_place(builder, node, from, end);
            }
            _values_t results = _postfix_until(builder, node, end);
            return {.slot = results.first_slot, .first = builder->path.count, .count = 0};
        }

        // What a choice between ways needs of `into`, which each way writes whole, before they part (plans/008-speed 04
        // U16): nothing, since both verifiers ask of a read only that every way to it wrote the slot (03 T18). But a
        // write there too where the value holds what is counted, which lets go of what the place held before the ways
        // begin; where the slot holds a function value, which one row alone makes; and past as many such slots as a
        // function may have, which are counted with the ones that inlining makes. A part of a slot has the write that
        // its slot had.
        static void _before_ways(_builder_t *builder, const _place_t &into, source::range_t range)
        {
            const program_t *ir = builder->ir;
            const type_t type = _place_type(builder, into);
            function_t *function = builder->function;
            const bool whole = into.count == 0;
            if (!holds_strings(ir, type) && !is_function_value(ir, type) && (!whole || function->ways < SLOTS_BY_WAYS))
            {
                function->ways += whole ? 1 : 0;
                return;
            }
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &into, 1);
        }

        // A struct `if c then a else b` (04): a temporary each arm is copied into.
        PYCO_SCRIPT_NOINLINE static _place_t _ternary_into(_builder_t *builder, uint32_t node, _place_t result)
        {
            uint32_t count = _count(builder, node);
            source::range_t range = _range(builder, node);
            _before_ways(builder, result, range);
            _range_t variables = _written(builder, node);
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t selection = UINT32_MAX;
            for (uint32_t index = 0; index + 1 < count && !_stopped(builder); index += 2)
            {
                value_t condition = _value(builder, _child(builder, node, index));
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                uint32_t otherwise = _join(builder, selection, variables, 0, TYPE_NONE, 0);
                _branch(builder, condition, otherwise, false, value_t{0}, range);
                _copy(builder, result, _place(builder, _child(builder, node, index + 1)), range);
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                _edge_to_join(builder, edge, merge, value_t{0});
                _start_join(builder, otherwise);
            }
            _copy(builder, result, _place(builder, _child(builder, node, count - 1)), range);
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_join(builder, edge, merge, value_t{0});
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (_start_join(builder, merge) && selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return result;
        }

        // A struct ternary in a temporary of its own.
        static _place_t _ternary_place(_builder_t *builder, uint32_t node, type_t type)
        {
            return _ternary_into(builder, node, _temporary(builder, type));
        }

        // `a + b + c` of strings (10, 005/05): the left kept from the right's evaluation, the two joined into `into` at
        // the first operator, then each later piece appended at its own, so a chain makes one string and grows it in
        // place (R5). `into` is a temporary or a declaration's new slot, which no operand can be.
        PYCO_SCRIPT_NOINLINE static _place_t _joined_into(_builder_t *builder, uint32_t node, _place_t into)
        {
            type_t type = builder->ir->string_type;
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            source::range_t range = _token_range(builder, written);
            _place_t places[3] = {into, _kept_from(builder, _place(builder, _child(builder, node, 0)), type, _child(builder, node, 0), _whole_end(builder, _child(builder, node, 0)), _child(builder, node, 1), range), _no_place(builder)};
            places[2] = _place(builder, _child(builder, node, 1));
            _emit_places(builder, opcode_t::string_join, nullptr, 0, nullptr, 0, 0, range, places, 3);
            for (uint32_t index = 2; index < _count(builder, node) && !_stopped(builder); index++)
            {
                written = syntax::operator_token(builder->tree, node, index);
                _place_t pair[2] = {into, _place(builder, _child(builder, node, index))};
                _emit_places(builder, opcode_t::string_append, nullptr, 0, nullptr, 0, 0, _token_range(builder, written), pair, 2);
            }
            return into;
        }

        // ---- text types and interpolation (005/05 R7, R25, R27) -----------------------------------------------------

        // What a text type is built for: a checker's type, a case's payload by the case's symbol, or a result's `ok`
        // or `failed` payload by the result's type, each a key of the program's `_by_text` of its own.
        enum class _text_item_kind_t : uint32_t
        {
            type = 0,
            case_payload,
            ok_payload,
            failed_payload,
        };

        struct _text_item_t
        {
            _text_item_kind_t kind;
            uint32_t of; // the type's, or the case's symbol
            bool expanded;
        };

        static uint64_t _text_key(_text_item_kind_t kind, uint32_t of)
        {
            return uint64_t{static_cast<uint32_t>(kind)} << 32 | of;
        }

        // A text item's children, `count` of them, each the item it needs built first; `at` from 0.
        static uint32_t _text_child_count(const _builder_t *builder, const _text_item_t &item)
        {
            const semantic::model_t *model = builder->model;
            const semantic::type_table_t *types = &model->types;
            switch (item.kind)
            {
            case _text_item_kind_t::case_payload:
                return semantic::symbol(model, {item.of}).field_count;
            case _text_item_kind_t::ok_payload:
            {
                semantic::type_t success = semantic::result_success(types, {item.of});
                return semantic::kind_of(types, success) == semantic::type_kind_t::results ? semantic::result_count(types, success) : 1;
            }
            case _text_item_kind_t::failed_payload:
                return 1;
            case _text_item_kind_t::type:
                break;
            }
            semantic::type_t type = {item.of};
            switch (semantic::kind_of(types, type))
            {
            case semantic::type_kind_t::distinct:
            case semantic::type_kind_t::optional:
            case semantic::type_kind_t::array:
            case semantic::type_kind_t::fixed:
            case semantic::type_kind_t::span: // its element (005/07 R23)
                return 1;
            case semantic::type_kind_t::result:
            case semantic::type_kind_t::map: // its key, then its value (005/07)
                return 2;
            case semantic::type_kind_t::vector:
            case semantic::type_kind_t::quaternion:
            case semantic::type_kind_t::matrix:
                return semantic::math_members(types, type); // its components, a matrix's columns (005/08 Q11)
            case semantic::type_kind_t::structure:
                return semantic::symbol(model, {semantic::structure_symbol(types, type)}).field_count;
            case semantic::type_kind_t::enumeration:
                return semantic::has_payloads(types, type) ? semantic::symbol(model, {semantic::enumeration_symbol(types, type)}).field_count : 0;
            case semantic::type_kind_t::signature: // its parameters, then its results (007/04)
            {
                const semantic::type_t result = semantic::result_type(types, type);
                return semantic::parameter_count(types, type) + (semantic::kind_of(types, result) == semantic::type_kind_t::results ? semantic::result_count(types, result) : semantic::same(result, semantic::TYPE_NONE) ? 0 : 1);
            }
            case semantic::type_kind_t::boolean:
            case semantic::type_kind_t::int8:
            case semantic::type_kind_t::int16:
            case semantic::type_kind_t::int32:
            case semantic::type_kind_t::int64:
            case semantic::type_kind_t::uint8:
            case semantic::type_kind_t::uint16:
            case semantic::type_kind_t::uint32:
            case semantic::type_kind_t::uint64:
            case semantic::type_kind_t::float32:
            case semantic::type_kind_t::float64:
            case semantic::type_kind_t::string:
            case semantic::type_kind_t::handle:
            case semantic::type_kind_t::interface:
                return 0;
            // None of these has a text form: 10 refuses an interpolation of one, and no value is of the rest.
            case semantic::type_kind_t::none:
            case semantic::type_kind_t::error:
            case semantic::type_kind_t::untyped_integer:
            case semantic::type_kind_t::untyped_float:
            case semantic::type_kind_t::parameter:
            case semantic::type_kind_t::results:
                return 0;
            }
            return 0;
        }

        static _text_item_t _text_child_item(const _builder_t *builder, const _text_item_t &item, uint32_t at)
        {
            const semantic::model_t *model = builder->model;
            const semantic::type_table_t *types = &model->types;
            switch (item.kind)
            {
            case _text_item_kind_t::case_payload:
                return {.kind = _text_item_kind_t::type, .of = semantic::symbol(model, {semantic::symbol(model, {item.of}).first_field + at}).type._value, .expanded = false};
            case _text_item_kind_t::ok_payload:
            {
                semantic::type_t success = semantic::result_success(types, {item.of});
                bool several = semantic::kind_of(types, success) == semantic::type_kind_t::results;
                return {.kind = _text_item_kind_t::type, .of = (several ? semantic::result_at(types, success, at) : success)._value, .expanded = false};
            }
            case _text_item_kind_t::failed_payload:
                return {.kind = _text_item_kind_t::type, .of = semantic::result_error(types, {item.of})._value, .expanded = false};
            case _text_item_kind_t::type:
                break;
            }
            semantic::type_t type = {item.of};
            switch (semantic::kind_of(types, type))
            {
            case semantic::type_kind_t::distinct:
                return {.kind = _text_item_kind_t::type, .of = semantic::distinct_base(types, type)._value, .expanded = false};
            case semantic::type_kind_t::optional:
                return {.kind = _text_item_kind_t::type, .of = semantic::optional_value(types, type)._value, .expanded = false};
            case semantic::type_kind_t::array:
                return {.kind = _text_item_kind_t::type, .of = semantic::array_element(types, type)._value, .expanded = false};
            case semantic::type_kind_t::fixed:
                return {.kind = _text_item_kind_t::type, .of = semantic::fixed_element(types, type)._value, .expanded = false};
            case semantic::type_kind_t::span:
                return {.kind = _text_item_kind_t::type, .of = semantic::span_element(types, type)._value, .expanded = false};
            case semantic::type_kind_t::vector:
                return {.kind = _text_item_kind_t::type, .of = semantic::vector_component(types, type)._value, .expanded = false};
            case semantic::type_kind_t::quaternion:
                return {.kind = _text_item_kind_t::type, .of = semantic::TYPE_FLOAT32._value, .expanded = false}; // 08-2
            case semantic::type_kind_t::matrix:
                return {.kind = _text_item_kind_t::type, .of = semantic::matrix_column(types, type)._value, .expanded = false}; // a column
            case semantic::type_kind_t::map:
                return {.kind = _text_item_kind_t::type, .of = (at == 0 ? semantic::map_key(types, type) : semantic::map_value(types, type))._value, .expanded = false};
            case semantic::type_kind_t::result:
                return {.kind = at == 0 ? _text_item_kind_t::ok_payload : _text_item_kind_t::failed_payload, .of = type._value, .expanded = false};
            case semantic::type_kind_t::structure:
                return {.kind = _text_item_kind_t::type, .of = semantic::symbol(model, {semantic::structure_symbol(types, type) + 1 + at}).type._value, .expanded = false};
            case semantic::type_kind_t::signature:
            {
                const uint32_t parameters = semantic::parameter_count(types, type);
                const semantic::type_t result = semantic::result_type(types, type);
                const semantic::type_t given = at >= parameters && semantic::kind_of(types, result) == semantic::type_kind_t::results ? semantic::result_at(types, result, at - parameters) : result;
                return {.kind = _text_item_kind_t::type, .of = (at < parameters ? semantic::parameter_type(types, type, at) : given)._value, .expanded = false};
            }
            default:
                // An enum with payloads' case.
                return {.kind = _text_item_kind_t::case_payload, .of = semantic::enumeration_symbol(types, type) + 1 + at, .expanded = false};
            }
        }

        // A text type being built, on `_text_type`'s stack: its key's value until its row is made (06 R25).
        constexpr uint32_t _TEXT_OPEN = UINT32_MAX - 1;

        static uint32_t _built_text(const _builder_t *builder, const _text_item_t &item)
        {
            const uint32_t *found = core::find(&builder->ir->_by_text, _text_key(item.kind, item.of));
            return found ? *found : UINT32_MAX;
        }

        // A text type made before one it holds, which is filled in once made (06 R25: a type holds itself only through
        // an array's element or a map's value, and names its own text type through it).
        struct _text_fill_t
        {
            uint32_t index; // the text type that holds it
            uint32_t child; // which of its children it is, or _TEXT_BASE, a distinct type's base
            _text_item_t held;
        };

        constexpr uint32_t _TEXT_BASE = UINT32_MAX;

        // Whether a text type's child `at` may still be open as the type is made (AQ625). A type that holds itself is
        // entered at whichever type of its cycle the walk met first, so the one before that in the cycle finds it open:
        // any type that another holds and that holds one itself. Not a span or a result, which no type holds, so each
        // is only where a walk begins; an enum with payloads, whose children are its own cases' payloads; a map's key,
        // which holds no array or map; nor one that holds no other type. Only an assert asks it.
        [[maybe_unused]] static bool _may_be_open(text_kind_t kind, uint32_t at)
        {
            return kind == text_kind_t::array || (kind == text_kind_t::map && at == 1) || kind == text_kind_t::fixed || kind == text_kind_t::optional || kind == text_kind_t::structure || kind == text_kind_t::payload ||
                   kind == text_kind_t::distinct;
        }

        // A symbol's name, appended to the program's text names, its module's dotted path and a `.` before it when
        // `qualified` and the module is not the root's (10).
        static void _text_name(_builder_t *builder, semantic::symbol_t symbol, bool qualified, uint32_t *first, uint32_t *length)
        {
            program_t *ir = builder->ir;
            const semantic::symbol_row_t &row = semantic::symbol(builder->model, symbol);
            *first = ir->text_names.count;
            if (qualified && row.module != 0)
            {
                core::string_view_t path = core::at(&builder->program->modules, row.module).path;
                for (uint32_t at = 0; at < path.length; at++)
                {
                    _push(builder, &ir->text_names, path.data[at]);
                }
                _push(builder, &ir->text_names, '.');
            }
            // A generic type's instance by its name with its arguments, `stack[int]` (plans/006-abstraction 03 R8).
            core::string_view_t name = (row.flags & semantic::SYMBOL_INSTANCE) != 0 && (row.kind == semantic::symbol_kind_t::structure || row.kind == semantic::symbol_kind_t::enumeration)
                                           ? core::at(&builder->model->types.names, row.type._value)
                                           : core::text_of(builder->model->interner, row.name);
            for (uint32_t at = 0; at < name.length; at++)
            {
                _push(builder, &ir->text_names, name.data[at]);
            }
            *length = ir->text_names.count - *first;
        }

        // An item's text type, its children built: its kind, its name, its value's IR type and its children's.
        static void _build_text(_builder_t *builder, const _text_item_t &item, core::array_t<_text_fill_t> *fills)
        {
            const semantic::model_t *model = builder->model;
            const semantic::type_table_t *types = &model->types;
            program_t *ir = builder->ir;
            text_type_t made = {.kind = text_kind_t::payload, .name_first = 0, .name_length = 0, .type = TYPE_NONE, .base = 0, .first_child = ir->text_children.count, .child_count = 0};
            semantic::symbol_t named = {0};       // the definition its name is, qualified
            bool named_children = false;          // its children's names are its fields' or its cases'
            semantic::symbol_t first_named = {0}; // the first child's symbol, the rest after it
            uint32_t count = _text_child_count(builder, item);
            switch (item.kind)
            {
            case _text_item_kind_t::case_payload:
            {
                const semantic::symbol_row_t &found = semantic::symbol(model, {item.of});
                type_t enumeration = _lowered(model, ir, semantic::symbol(model, found.target).type);
                made.type = field_type(ir, enumeration, 1 + (item.of - found.target._value - 1));
                break;
            }
            case _text_item_kind_t::ok_payload:
            case _text_item_kind_t::failed_payload:
                made.type = field_type(ir, _lowered(model, ir, {item.of}), item.kind == _text_item_kind_t::ok_payload ? 1 : 2);
                break;
            case _text_item_kind_t::type:
            {
                semantic::type_t type = {item.of};
                made.type = _lowered(model, ir, type);
                switch (semantic::kind_of(types, type))
                {
                case semantic::type_kind_t::string:
                    made.kind = text_kind_t::string;
                    break;
                case semantic::type_kind_t::distinct:
                    made.kind = text_kind_t::distinct;
                    named = {semantic::distinct_symbol(types, type)};
                    break;
                case semantic::type_kind_t::structure:
                    made.kind = text_kind_t::structure;
                    named = {semantic::structure_symbol(types, type)};
                    named_children = true;
                    first_named = {named._value + 1};
                    break;
                case semantic::type_kind_t::enumeration:
                    made.kind = semantic::has_payloads(types, type) ? text_kind_t::cases : text_kind_t::enumeration;
                    named = {semantic::enumeration_symbol(types, type)};
                    named_children = true;
                    first_named = {named._value + 1};
                    break;
                case semantic::type_kind_t::optional:
                    made.kind = text_kind_t::optional;
                    break;
                case semantic::type_kind_t::result:
                    made.kind = text_kind_t::result;
                    break;
                case semantic::type_kind_t::vector:
                case semantic::type_kind_t::quaternion:
                case semantic::type_kind_t::matrix:
                {
                    // `vec3(1.0, 2.0, 3.0)` (10, 005/08 Q11): named as 15 writes it, its components its children; a
                    // `quat`'s likewise, and a matrix's its columns, each a vector's form (08-2).
                    made.kind = text_kind_t::vector;
                    core::string_builder_t written = {.bytes = {.allocator = builder->allocator}};
                    bool appended = semantic::append_type_name(&written, types, type);
                    made.name_first = ir->text_names.count;
                    for (uint32_t at = 0; appended && at < written.bytes.count; at++)
                    {
                        _push(builder, &ir->text_names, written.bytes.data[at]);
                    }
                    made.name_length = ir->text_names.count - made.name_first;
                    if (!appended)
                    {
                        _refused(builder);
                    }
                    core::destroy(&written.bytes);
                    break;
                }
                case semantic::type_kind_t::array:
                case semantic::type_kind_t::fixed:
                case semantic::type_kind_t::map:
                case semantic::type_kind_t::span:
                {
                    // Named by its type, which its empty form writes, `[]int{}` and `[0]int{}` (10, 005/06 R12), and
                    // `[string: int]{}` (005/07); a span's an empty dynamic array's, `[]int{}` (07 R26).
                    semantic::type_kind_t kind = semantic::kind_of(types, type);
                    bool span = kind == semantic::type_kind_t::span;
                    made.kind = kind == semantic::type_kind_t::fixed ? text_kind_t::fixed : kind == semantic::type_kind_t::map ? text_kind_t::map : span ? text_kind_t::span : text_kind_t::array;
                    core::string_builder_t written = {.bytes = {.allocator = builder->allocator}};
                    bool appended = span ? core::append(&written, core::text("[]")) && semantic::append_written_operand(&written, model, builder->program, semantic::span_element(types, type))
                                         : semantic::append_written_type(&written, model, builder->program, type);
                    made.name_first = ir->text_names.count;
                    for (uint32_t at = 0; appended && at < written.bytes.count; at++)
                    {
                        _push(builder, &ir->text_names, written.bytes.data[at]);
                    }
                    made.name_length = ir->text_names.count - made.name_first;
                    if (!appended)
                    {
                        _refused(builder);
                    }
                    core::destroy(&written.bytes);
                    break;
                }
                case semantic::type_kind_t::handle:
                    made.kind = text_kind_t::handle;
                    named = {semantic::handle_symbol(types, type)};
                    break;
                case semantic::type_kind_t::signature: // a host's function's parameter alone, no text (10)
                    made.kind = text_kind_t::function;
                    break;
                case semantic::type_kind_t::interface: // for an entry's values alone: 10 writes none as text
                    made.kind = text_kind_t::interface;
                    named = {semantic::interface_symbol(types, type)};
                    break;
                case semantic::type_kind_t::boolean:
                case semantic::type_kind_t::int8:
                case semantic::type_kind_t::int16:
                case semantic::type_kind_t::int32:
                case semantic::type_kind_t::int64:
                case semantic::type_kind_t::uint8:
                case semantic::type_kind_t::uint16:
                case semantic::type_kind_t::uint32:
                case semantic::type_kind_t::uint64:
                case semantic::type_kind_t::float32:
                case semantic::type_kind_t::float64:
                    made.kind = text_kind_t::scalar;
                    break;
                // None of these has a text form (`_text_child_count`).
                case semantic::type_kind_t::none:
                case semantic::type_kind_t::error:
                case semantic::type_kind_t::untyped_integer:
                case semantic::type_kind_t::untyped_float:
                case semantic::type_kind_t::parameter:
                case semantic::type_kind_t::results:
                    PYCO_SCRIPT_ASSERT(false, "a text type of a type with a text form");
                    break;
                }
                break;
            }
            }
            if (named._value != 0)
            {
                _text_name(builder, named, true, &made.name_first, &made.name_length);
            }
            if (made.kind == text_kind_t::enumeration)
            {
                // Its cases by their values, as the IR holds its tag.
                count = semantic::symbol(model, named).field_count;
            }
            for (uint32_t at = 0; at < count && !_stopped(builder); at++)
            {
                text_child_t child = {.name_first = 0, .name_length = 0, .text_type = 0, .value = 0};
                if (named_children)
                {
                    _text_name(builder, {first_named._value + at}, false, &child.name_first, &child.name_length);
                }
                if (made.kind == text_kind_t::enumeration)
                {
                    semantic::value_t written = semantic::symbol(model, {first_named._value + at}).value;
                    PYCO_SCRIPT_ASSERT(written._value != 0, "a case a text form finds by its value has one (AQ521)");
                    child.value = semantic::constant(model, written).bits;
                }
                else
                {
                    uint32_t built = _built_text(builder, _text_child_item(builder, item, at));
                    if (built == _TEXT_OPEN)
                    {
                        // Still being built below it on the stack, where the type's cycle was entered (06 R25, 07
                        // R12): filled in once its row is made.
                        PYCO_SCRIPT_ASSERT(_may_be_open(made.kind, at), "a text type's child built before it, but in a type that holds itself");
                        _push(builder, fills, _text_fill_t{.index = ir->text_types.count, .child = made.kind == text_kind_t::distinct ? _TEXT_BASE : at, .held = _text_child_item(builder, item, at)});
                        built = 0;
                    }
                    PYCO_SCRIPT_ASSERT(built != UINT32_MAX, "a text type's children built before it");
                    child.text_type = built;
                    if (made.kind == text_kind_t::function) // how it is passed, or that it is a result
                    {
                        static_assert(static_cast<uint32_t>(semantic::parameter_mode_t::mutable_reference) == static_cast<uint32_t>(bytecode::parameter_mode_t::mutable_reference), "the modes by one numbering");
                        child.value = at < semantic::parameter_count(types, {item.of}) ? static_cast<uint64_t>(semantic::parameter_mode(types, {item.of}, at)) : bytecode::FUNCTION_RESULT;
                    }
                }
                if (made.kind == text_kind_t::distinct)
                {
                    made.base = child.text_type;
                    continue;
                }
                _push(builder, &ir->text_children, child);
                made.child_count++;
            }
            made.first_child = made.child_count == 0 ? 0 : made.first_child;
            uint32_t index = ir->text_types.count;
            _push(builder, &ir->text_types, made);
            if (!_stopped(builder) && !core::insert(&ir->_by_text, _text_key(item.kind, item.of), index))
            {
                _refused(builder);
            }
        }

        // The text type of a checker's type (005/05 R25), built once for the program with every type it holds first, on
        // a stack of the items open (K3), so no nesting of types recurses. An item on the stack is marked open in
        // `_by_text`, so a type that holds itself (06 R25, 07 R12) is pushed once: the row that names it while it is
        // open is made before its own, and filled in once its own is (`_text_fill_t`).
        static uint32_t _text_type(_builder_t *builder, semantic::type_t type)
        {
            program_t *ir = builder->ir;
            _text_item_t root = {.kind = _text_item_kind_t::type, .of = type._value, .expanded = false};
            uint32_t found = _built_text(builder, root);
            if (found != UINT32_MAX)
            {
                PYCO_SCRIPT_ASSERT(found != _TEXT_OPEN, "a text type asked for while being built");
                return found;
            }
            core::array_t<_text_item_t> open = {.allocator = builder->allocator};
            core::array_t<_text_fill_t> fills = {.allocator = builder->allocator};
            _push(builder, &open, root);
            while (open.count > 0 && !_stopped(builder))
            {
                _text_item_t top = open.data[open.count - 1];
                uint32_t built = _built_text(builder, top);
                if (built != UINT32_MAX && built != _TEXT_OPEN)
                {
                    open.count--;
                    continue;
                }
                if (!top.expanded)
                {
                    open.data[open.count - 1].expanded = true;
                    if (!core::insert(&ir->_by_text, _text_key(top.kind, top.of), _TEXT_OPEN))
                    {
                        _refused(builder);
                    }
                    uint32_t count = _text_child_count(builder, top);
                    for (uint32_t at = 0; at < count && !_stopped(builder); at++)
                    {
                        _text_item_t child = _text_child_item(builder, top, at);
                        if (_built_text(builder, child) == UINT32_MAX)
                        {
                            _push(builder, &open, child);
                        }
                    }
                    continue;
                }
                _build_text(builder, top, &fills);
                open.count--;
            }
            for (uint32_t fill = 0; fill < fills.count && !_stopped(builder); fill++)
            {
                const _text_fill_t &filled = fills.data[fill];
                uint32_t held = _built_text(builder, filled.held);
                PYCO_SCRIPT_ASSERT(held != UINT32_MAX && held != _TEXT_OPEN, "a text type held open, made on the walk that made its holder's");
                text_type_t &holder = ir->text_types.data[filled.index];
                (filled.child == _TEXT_BASE ? holder.base : ir->text_children.data[holder.first_child + filled.child].text_type) = held;
            }
            core::destroy(&open);
            core::destroy(&fills);
            return _stopped(builder) ? 0 : _built_text(builder, root);
        }

        // The types of its host the program uses (`program_t::host_types`): each the checker marked, and each struct of
        // a script's whose layout a test gave, its text type made, then what those hold through optionals, arrays, maps
        // and distinct types, as the bytecode verifier walks them (`host_type`).
        static bool _declare_host_types(_builder_t *builder)
        {
            const semantic::model_t *model = builder->model;
            program_t *ir = builder->ir;
            core::array_t<uint32_t> reached = {.allocator = ir->allocator};
            for (uint32_t symbol = model->first_host; symbol < model->first_declared && !_stopped(builder); symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if ((row.flags & semantic::SYMBOL_HOST_USED) != 0 && (row.flags & semantic::SYMBOL_TYPE) != 0)
                {
                    uint32_t text = _text_type(builder, row.type);
                    _push(builder, &reached, text);
                }
            }
            for (uint32_t index = 0; index < ir->structures.count && !_stopped(builder); index++)
            {
                const structure_t row = ir->structures.data[index];
                if (row.declared != 0 && row.symbol._value >= model->first_declared)
                {
                    uint32_t text = _text_type(builder, semantic::symbol(model, row.symbol).type);
                    _push(builder, &reached, text);
                }
            }
            core::array_t<bool> marks = {.allocator = ir->allocator};
            bool kept = !_stopped(builder) && core::resize(&marks, ir->text_types.count);
            for (uint32_t at = 0; at < reached.count && kept; at++)
            {
                uint32_t text = reached.data[at];
                if (marks.data[text])
                {
                    continue;
                }
                marks.data[text] = true;
                const text_type_t &row = text_type(ir, text);
                bool given = row.kind == text_kind_t::structure && structure(ir, row.type).declared != 0;
                if (given || row.kind == text_kind_t::enumeration || row.kind == text_kind_t::handle)
                {
                    kept = core::push(&ir->host_types, text);
                }
                if (row.kind == text_kind_t::distinct)
                {
                    kept = kept && core::push(&reached, row.base);
                }
                bool holds = given || row.kind == text_kind_t::optional || row.kind == text_kind_t::array || row.kind == text_kind_t::fixed || row.kind == text_kind_t::map || row.kind == text_kind_t::span;
                for (uint32_t child = 0; child < row.child_count && holds && kept; child++)
                {
                    kept = core::push(&reached, text_child(ir, row, child).text_type);
                }
            }
            core::destroy(&marks);
            core::destroy(&reached);
            return kept;
        }

        static bool _number_before(const uint32_t &first, const uint32_t &second, void *)
        {
            return first < second;
        }

        static bool _named_before(const host_constant_t &first, const host_constant_t &second, void *user_data)
        {
            const char *names = static_cast<const program_t *>(user_data)->host_names.data;
            return core::compare({.data = names + first.name_first, .length = first.name_length}, {.data = names + second.name_first, .length = second.name_length}) < 0;
        }

        // A value of `type` that the block holds for its host, as `host_constant_t` does.
        static uint64_t _host_value(_builder_t *builder, semantic::type_t type, semantic::value_t value)
        {
            const semantic::model_t *model = builder->model;
            const semantic::type_table_t *types = &model->types;
            program_t *ir = builder->ir;
            type = semantic::representation(types, type);
            if (semantic::is_enumeration(types, type) && !_record_value(model, value))
            {
                // The case of its value, no enum having two of one (07, H9).
                uint32_t enumeration = semantic::enumeration_symbol(types, type);
                uint64_t bits = semantic::constant(model, value).bits;
                uint32_t at = 0;
                uint32_t count = semantic::symbol(model, {enumeration}).field_count;
                while (at < count && semantic::constant(model, semantic::symbol(model, {enumeration + 1 + at}).value).bits != bits)
                {
                    at++;
                }
                PYCO_SCRIPT_ASSERT(at < count, "a value of an enum's, one of its cases");
                return at;
            }
            if (semantic::is_string(types, type))
            {
                uint32_t leaf = _string_leaf(builder, value);
                if (leaf == 0 && !_stopped(builder))
                {
                    // The empty one is a string of the program's too, since what is recorded names one.
                    _push(builder, &ir->strings, string_constant_t{.first = ir->string_bytes.count, .length = 0});
                    leaf = ir->strings.count;
                }
                return uint64_t{leaf} - 1;
            }
            if (!_record_value(model, value))
            {
                return semantic::constant(model, value).bits;
            }
            // Whole in the block whatever `whole_limits_t` says: a host's bytes stand there once, as many as it gave,
            // however the source names them, and whatever a read of one by its parts was judged before (AQ756).
            uint32_t node = _structure_constant(builder, value);
            if (!_stopped(builder) && !node_is_whole(ir, core::at(&ir->constants, node)))
            {
                uint32_t *marks = &core::at(&ir->constants, node).marks;
                *marks = (*marks & ~CONSTANT_PAST) | CONSTANT_WHOLE;
            }
            return node;
        }

        // The constants of its host the program uses (`program_t::host_constants`), by their names, rising.
        static bool _declare_host_constants(_builder_t *builder)
        {
            const semantic::model_t *model = builder->model;
            program_t *ir = builder->ir;
            for (uint32_t symbol = model->first_host; symbol < model->first_declared && !_stopped(builder); symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if ((row.flags & semantic::SYMBOL_HOST_USED) == 0 || row.kind != semantic::symbol_kind_t::constant)
                {
                    continue;
                }
                host_constant_t made = {.name_first = ir->host_names.count, .name_length = 0, .text_type = 0, .value = 0};
                core::string_view_t path = core::at(&builder->program->modules, row.module).path;
                core::string_view_t name = core::text_of(model->interner, row.name);
                core::string_builder_t names = {.bytes = ir->host_names};
                bool kept = core::append(&names, path) && core::append_byte(&names, '.') && core::append(&names, name);
                ir->host_names = names.bytes;
                if (!kept)
                {
                    _refused(builder);
                    return false;
                }
                made.name_length = ir->host_names.count - made.name_first;
                made.text_type = _text_type(builder, row.type);
                made.value = _host_value(builder, row.type, row.value);
                _push(builder, &ir->host_constants, made);
            }
            return !_stopped(builder) && core::stable_sort<host_constant_t>({.data = ir->host_constants.data, .count = ir->host_constants.count}, _named_before, ir, ir->allocator);
        }

        // A function of the host's as the host declared it.
        static const host::function_t &_host_function(const _builder_t *builder, uint32_t symbol)
        {
            return builder->program->source.host->functions.data[semantic::symbol(builder->model, {symbol}).first_field];
        }

        // The module's path a function's row names, empty for a method, whose type's name says it, and that name.
        static core::string_view_t _host_path(const _builder_t *builder, const host::function_t &function)
        {
            return function.type == host::NO_TYPE ? builder->program->source.host->modules.data[function.module].path : core::string_view_t{};
        }

        static core::string_view_t _host_type_name(const _builder_t *builder, const host::function_t &function)
        {
            return function.type == host::NO_TYPE ? core::string_view_t{} : builder->program->source.host->types.data[function.type].name;
        }

        // By the module, then the type, then the name, as the block holds them (`bytecode::host_function_t`).
        static bool _function_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const _builder_t *builder = static_cast<const _builder_t *>(user_data);
            const host::function_t &one = _host_function(builder, first);
            const host::function_t &other = _host_function(builder, second);
            int32_t order = core::compare(_host_path(builder, one), _host_path(builder, other));
            order = order != 0 ? order : core::compare(_host_type_name(builder, one), _host_type_name(builder, other));
            return (order != 0 ? order : core::compare(one.name, other.name)) < 0;
        }

        static bool _trap_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const host::declarations_t *host = static_cast<const _builder_t *>(user_data)->program->source.host;
            const host::trap_t &one = host->traps.data[first];
            const host::trap_t &other = host->traps.data[second];
            int32_t order = core::compare(host->modules.data[one.module].path, host->modules.data[other.module].path);
            return (order != 0 ? order : core::compare(one.name, other.name)) < 0;
        }

        // Two names one after the other, at the end of the program's host names.
        static bool _add_host_names(program_t *ir, core::string_view_t module, core::string_view_t name)
        {
            core::string_builder_t names = {.bytes = ir->host_names};
            bool kept = core::append(&names, module) && core::append(&names, name);
            ir->host_names = names.bytes;
            return kept;
        }

        // A text type for each parameter of a signature and then each declared result (N1), a run of `texts` from
        // `*first`: each made first, since making one may add others.
        static bool _signature_texts(_builder_t *builder, semantic::type_t signature, core::array_t<uint32_t> *texts, uint32_t *first)
        {
            const semantic::type_table_t *types = &builder->model->types;
            semantic::type_t result = semantic::result_type(types, signature);
            bool several = semantic::kind_of(types, result) == semantic::type_kind_t::results;
            uint32_t parameters = semantic::parameter_count(types, signature);
            uint32_t values = parameters + (several ? semantic::result_count(types, result) : 1);
            *first = texts->count;
            bool kept = true;
            for (uint32_t at = 0; at < values && kept && !_stopped(builder); at++)
            {
                semantic::type_t type = at < parameters ? semantic::parameter_type(types, signature, at) : several ? semantic::result_at(types, result, at - parameters) : result;
                kept = core::push(texts, _text_type(builder, type));
            }
            return kept;
        }

        // The row of a host's function: its signature, and a text type for each parameter and declared result (N1). Its
        // traps are added by `_add_host_functions`, whose program's they are numbered by.
        static bool _add_host_function(_builder_t *builder, uint32_t symbol)
        {
            program_t *ir = builder->ir;
            const semantic::type_table_t *types = &builder->model->types;
            const host::function_t &function = _host_function(builder, symbol);
            core::string_view_t path = _host_path(builder, function);
            semantic::type_t signature = semantic::symbol(builder->model, {symbol}).type;
            host_function_t made = {.names_first = ir->host_names.count, .module_length = path.length, .name_length = function.name.length, .type_text = UINT32_MAX, .signature = {}, .effect = function.effect, .first_text = 0, .first_trap = 0, .trap_count = 0};
            bool kept = _add_host_names(ir, path, function.name) && _signature_run(builder->model, ir, signature, &made.signature);
            if (function.type != host::NO_TYPE)
            {
                made.type_text = _text_type(builder, semantic::parameter_type(types, signature, 0)); // a method's receiver's
            }
            kept = kept && _signature_texts(builder, signature, &ir->host_function_texts, &made.first_text);
            uint32_t index = ir->host_functions.count;
            kept = kept && core::push(&ir->host_functions, made) && core::insert(&ir->_by_host, symbol, index);
            if (!kept)
            {
                _refused(builder);
            }
            return !_stopped(builder);
        }

        // The rows of `functions`, a host's functions by their symbols, in their order, and then of the traps any of
        // them names, by their names, each function's by their numbers, rising.
        static bool _add_host_functions(_builder_t *builder, core::view_t<const uint32_t> functions)
        {
            program_t *ir = builder->ir;
            const host::declarations_t *host = builder->program->source.host;
            core::array_t<uint32_t> traps = {.allocator = builder->allocator};
            core::array_t<uint32_t> numbers = {.allocator = builder->allocator};
            uint32_t first = ir->host_functions.count;
            bool kept = true;
            for (uint32_t at = 0; at < functions.count && kept; at++)
            {
                kept = _add_host_function(builder, functions.data[at]);
            }
            kept = kept && core::resize(&numbers, functions.count == 0 ? 0 : host->traps.count);
            for (uint32_t trap = 0; trap < numbers.count; trap++)
            {
                numbers.data[trap] = UINT32_MAX;
            }
            // Those a growth of the compile-time program finds there already keep their numbers, by their names.
            for (uint32_t trap = 0; trap < numbers.count && kept; trap++)
            {
                const host::trap_t &row = host->traps.data[trap];
                core::string_view_t path = host->modules.data[row.module].path;
                for (uint32_t known = 0; known < ir->host_traps.count; known++)
                {
                    const host_trap_t &held = ir->host_traps.data[known];
                    const char *names = ir->host_names.data + held.names_first;
                    bool same = core::equal({.data = names, .length = held.module_length}, path) && core::equal({.data = names + held.module_length, .length = held.name_length}, row.name);
                    numbers.data[trap] = same ? known : numbers.data[trap];
                }
            }
            for (uint32_t at = 0; at < functions.count && kept; at++)
            {
                const host::function_t &function = _host_function(builder, functions.data[at]);
                for (uint32_t raised = 0; raised < function.trap_count && kept; raised++)
                {
                    uint32_t trap = host->raised.data[function.first_trap + raised];
                    if (numbers.data[trap] == UINT32_MAX)
                    {
                        numbers.data[trap] = 0; // met; its number once they are in order
                        kept = core::push(&traps, trap);
                    }
                }
            }
            kept = kept && core::stable_sort<uint32_t>({.data = traps.data, .count = traps.count}, _trap_before, builder, builder->allocator);
            for (uint32_t at = 0; at < traps.count && kept; at++)
            {
                const host::trap_t &trap = host->traps.data[traps.data[at]];
                core::string_view_t path = host->modules.data[trap.module].path;
                numbers.data[traps.data[at]] = ir->host_traps.count;
                kept = core::push(&ir->host_traps, host_trap_t{.names_first = ir->host_names.count, .module_length = path.length, .name_length = trap.name.length}) && _add_host_names(ir, path, trap.name);
            }
            for (uint32_t at = 0; at < functions.count && kept; at++)
            {
                const host::function_t &function = _host_function(builder, functions.data[at]);
                host_function_t &row = ir->host_functions.data[first + at];
                row.first_trap = ir->host_function_traps.count;
                row.trap_count = function.trap_count;
                for (uint32_t raised = 0; raised < function.trap_count && kept; raised++)
                {
                    kept = core::push(&ir->host_function_traps, numbers.data[host->raised.data[function.first_trap + raised]]);
                }
                core::view_t<uint32_t> run = {.data = ir->host_function_traps.data + row.first_trap, .count = kept ? function.trap_count : 0};
                kept = kept && core::stable_sort<uint32_t>(run, _number_before, nullptr, builder->allocator);
            }
            core::destroy(&traps);
            core::destroy(&numbers);
            if (!kept)
            {
                _refused(builder);
            }
            return !_stopped(builder);
        }

        // The functions of its host's the program calls (`program_t::host_functions`).
        static bool _declare_host_functions(_builder_t *builder)
        {
            const semantic::model_t *model = builder->model;
            core::array_t<uint32_t> used = {.allocator = builder->allocator};
            for (uint32_t symbol = model->first_host; symbol < model->first_declared && !_stopped(builder); symbol++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, {symbol});
                if ((row.flags & semantic::SYMBOL_HOST_USED) != 0 && (row.kind == semantic::symbol_kind_t::function || row.kind == semantic::symbol_kind_t::method))
                {
                    _push(builder, &used, symbol);
                }
            }
            bool kept = !_stopped(builder) && core::stable_sort<uint32_t>({.data = used.data, .count = used.count}, _function_before, builder, builder->allocator) && _add_host_functions(builder, {.data = used.data, .count = used.count});
            core::destroy(&used);
            return kept;
        }

        // A growth's, in the order it meets them: the compile-time program's stand in any (02 B8).
        static bool _grow_host_functions(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, core::view_t<const semantic::symbol_t> functions)
        {
            _builder_t builder = {};
            builder.model = model;
            builder.program = program;
            builder.registry = registry;
            builder.ir = ir;
            builder.allocator = ir->allocator;
            core::array_t<uint32_t> met = {.allocator = ir->allocator};
            bool kept = true;
            for (uint32_t at = 0; at < functions.count && kept; at++)
            {
                const semantic::symbol_row_t &row = semantic::symbol(model, functions.data[at]);
                bool hosts = (row.kind == semantic::symbol_kind_t::function || row.kind == semantic::symbol_kind_t::method) && !has_place(row);
                kept = !hosts || core::find(&ir->_by_host, functions.data[at]._value) != nullptr || core::push(&met, functions.data[at]._value);
            }
            kept = kept && (met.count == 0 || _add_host_functions(&builder, {.data = met.data, .count = met.count}));
            core::destroy(&met);
            return kept;
        }

        // The text types of each function a host may find (03-2): what each value an entry takes and gives is made of,
        // by which it is held to the host's.
        static bool _declare_entry_texts(_builder_t *builder)
        {
            program_t *ir = builder->ir;
            core::string_view_t root = core::at(&builder->program->modules, 0).path;
            bool kept = true;
            for (uint32_t at = 0; at < root.length && kept; at++)
            {
                kept = core::push(&ir->root_path, root.data[at]);
            }
            for (uint32_t index = 0; index < ir->functions.count && kept && !_stopped(builder); index++)
            {
                function_t &function = ir->functions.data[index];
                kept = !function.callable || _signature_texts(builder, semantic::symbol(builder->model, function.symbol).type, &ir->entry_texts, &function.first_text);
            }
            if (!kept)
            {
                _refused(builder);
            }
            return !_stopped(builder);
        }

        // The defaults that a struct gives its own fields, whole in the block, but for a zero where the field's type
        // has one too: what else its default holds is its fields' types', which each says once (03-3, AQ725).
        static bool _declare_own_defaults(_builder_t *builder, uint32_t text)
        {
            program_t *ir = builder->ir;
            const text_type_t row = ir->text_types.data[text];
            const uint32_t owner = structure(ir, row.type).symbol._value; // its fields right after it
            bool kept = true;
            for (uint32_t field = 0; field < row.child_count && kept && !_stopped(builder); field++)
            {
                const semantic::symbol_row_t held = semantic::symbol(builder->model, {owner + 1 + field});
                if ((held.flags & semantic::SYMBOL_OWN_DEFAULT) == 0 || held.value._value == 0)
                {
                    continue;
                }
                const text_type_t *type = &ir->text_types.data[ir->text_children.data[row.first_child + field].text_type];
                while (type->kind == text_kind_t::distinct)
                {
                    type = &ir->text_types.data[type->base];
                }
                bool zero = type->kind == text_kind_t::scalar || type->kind == text_kind_t::string || type->kind == text_kind_t::optional || type->kind == text_kind_t::array || type->kind == text_kind_t::map || type->kind == text_kind_t::handle;
                if (!zero || !_is_all_zero(builder, held.value))
                {
                    // One more than the program may hold whole is said to be, its value built by code alone (AQ749).
                    const bool past = _record_value(builder->model, held.value) && _read_made(builder, _lowered(builder->model, ir, semantic::constant(builder->model, held.value).type), held.value);
                    kept = core::push(&ir->type_defaults, type_default_t{.text_type = text, .field = field, .value = past ? 0 : _host_value(builder, held.type, held.value), .past = past});
                }
            }
            return kept;
        }

        // Values of one type as one of the program's arrays (05-3): an annotation's, or an annotated constant's. Its
        // index, or NOT_LISTED for one the program may not hold whole (`whole_limits_t`), which nothing else makes.
        static uint32_t _listed_array(_builder_t *builder, semantic::type_t type, core::view_t<const semantic::value_t> values)
        {
            program_t *ir = builder->ir;
            const semantic::model_t *model = builder->model;
            const type_t element = _lowered(model, ir, type);
            core::array_t<uint64_t> leaves = {.allocator = builder->allocator};
            bool whole = true;
            for (uint32_t index = 0; index < values.count && whole && !_stopped(builder); index++)
            {
                const semantic::constant_t &value = semantic::constant(model, values.data[index]);
                if (semantic::is_untyped(&model->types, value.type))
                {
                    const bool integer = semantic::same(value.type, semantic::TYPE_UNTYPED_INTEGER);
                    _push(builder, &leaves, integer ? core::low_bits(value.integer) : uint64_t{core::bits_of(value.as_float32)});
                    continue;
                }
                whole = !_record_value(model, values.data[index]) || !_past_table(builder, values.data[index]);
                if (whole)
                {
                    _table_leaf(builder, values.data[index], element, &leaves);
                }
            }
            if (whole && held_apart(ir, element) && !_stopped(builder))
            {
                whole = _held_whole(builder, uint64_t{values.count} * structure(ir, element).bytes, {.data = leaves.data, .count = leaves.count});
            }
            const uint32_t made = ir->arrays.count;
            if (whole)
            {
                _push(builder, &ir->arrays, array_constant_t{.element = element, .length = values.count, .first_leaf = ir->leaves.count});
                _append_leaves(builder, leaves);
            }
            core::destroy(&leaves);
            return whole ? made : bytecode::NOT_LISTED;
        }

        static uint32_t _listed_form(_builder_t *builder, uint32_t type)
        {
            return type == bytecode::NOT_LISTED ? bytecode::NOT_LISTED : _text_type(builder, semantic::type_t{type});
        }

        // The annotations' values: each registered annotation's in one array, its uses in the listing's order. One with
        // no parameters has none.
        static void _list_annotations(_builder_t *builder)
        {
            core::array_t<bytecode::annotation_t> *rows = &builder->ir->listing.annotations;
            const uint32_t registered = rows->count == 0 ? 0 : builder->program->source.host->annotations.count;
            // Each annotation's values side by side, by the host's places, as they are counted first.
            core::array_t<semantic::value_t> values = {.allocator = builder->allocator};
            core::array_t<uint32_t> first = {.allocator = builder->allocator};
            core::array_t<uint32_t> used = {.allocator = builder->allocator};
            if (!core::resize(&values, rows->count) || !core::resize(&first, registered + 1) || !core::resize(&used, registered))
            {
                _refused(builder);
            }
            for (uint32_t index = 0; index < rows->count && !_stopped(builder); index++)
            {
                first.data[rows->data[index].array + 1]++;
            }
            for (uint32_t annotation = 0; annotation < registered && !_stopped(builder); annotation++)
            {
                first.data[annotation + 1] += first.data[annotation];
            }
            for (uint32_t index = 0; index < rows->count && !_stopped(builder); index++)
            {
                bytecode::annotation_t *row = &rows->data[index];
                const bool parameters = builder->program->source.host->annotations.data[row->array].parameter_count > 0;
                values.data[first.data[row->array] + used.data[row->array]] = {row->element};
                row->element = parameters ? used.data[row->array] : bytecode::NOT_LISTED;
                used.data[row->array]++;
            }
            for (uint32_t annotation = 0; annotation < registered && !_stopped(builder); annotation++)
            {
                const bool parameters = builder->program->source.host->annotations.data[annotation].parameter_count > 0;
                const core::view_t<const semantic::value_t> held = {.data = values.data + first.data[annotation], .count = used.data[annotation]};
                used.data[annotation] = held.count > 0 && parameters ? _listed_array(builder, core::at(&builder->model->annotation_types, annotation), held) : bytecode::NOT_LISTED; // its array from here on
            }
            for (uint32_t index = 0; index < rows->count && !_stopped(builder); index++)
            {
                rows->data[index].array = used.data[rows->data[index].array];
            }
            core::destroy(&used);
            core::destroy(&values);
            core::destroy(&first);
        }

        // What the program declares (05-3), from the checker's list: each type a text type of the program's, a function
        // its index where a host can call it, and an annotated constant's value and the annotations' in arrays.
        static bool _list_program(_builder_t *builder)
        {
            program_t *ir = builder->ir;
            bytecode::listing_t *listing = &ir->listing;
            if (!semantic::list_declarations(builder->model, builder->program, builder->registry, ir->allocator, listing))
            {
                _refused(builder);
                return false;
            }
            for (uint32_t index = 0; index < listing->declarations.count && !_stopped(builder); index++)
            {
                bytecode::declaration_t row = listing->declarations.data[index];
                if (row.kind == bytecode::declared_kind_t::function || row.kind == bytecode::declared_kind_t::method)
                {
                    const uint32_t *found = core::find(&ir->_by_symbol, row.held);
                    row.held = found != nullptr && ir->functions.data[*found].callable ? *found : bytecode::NOT_LISTED;
                }
                else if (row.held != bytecode::NOT_LISTED)
                {
                    const semantic::value_t value = {row.held};
                    row.held = _listed_array(builder, semantic::type_t{row.form}, {.data = &value, .count = 1});
                }
                row.form = _listed_form(builder, row.form);
                listing->declarations.data[index] = row;
            }
            for (uint32_t index = 0; index < listing->members.count && !_stopped(builder); index++)
            {
                listing->members.data[index].form = _listed_form(builder, listing->members.data[index].form);
            }
            _list_annotations(builder);
            return !_stopped(builder);
        }

        // The defaults of each struct that the functions a host can call, and those of its host's it calls, take, give
        // or hold (03-3), and of each a declaration is or holds (05-3).
        static bool _declare_type_defaults(_builder_t *builder)
        {
            program_t *ir = builder->ir;
            core::array_t<uint32_t> waiting = {.allocator = ir->allocator};
            core::array_t<bool> met = {.allocator = ir->allocator};
            bool kept = core::resize(&met, ir->text_types.count);
            const core::array_t<uint32_t> *const all[] = {&ir->entry_texts, &ir->host_function_texts};
            for (const core::array_t<uint32_t> *texts : all)
            {
                for (uint32_t at = 0; at < texts->count && kept; at++)
                {
                    kept = core::push(&waiting, texts->data[at]);
                }
            }
            for (uint32_t at = 0; at < ir->listing.declarations.count + ir->listing.members.count && kept; at++)
            {
                const uint32_t form = at < ir->listing.declarations.count ? ir->listing.declarations.data[at].form : ir->listing.members.data[at - ir->listing.declarations.count].form;
                kept = form == bytecode::NOT_LISTED || core::push(&waiting, form);
            }
            while (kept && waiting.count > 0 && !_stopped(builder))
            {
                uint32_t text = waiting.data[--waiting.count];
                if (met.data[text])
                {
                    continue;
                }
                met.data[text] = true;
                const text_type_t row = ir->text_types.data[text];
                if (row.kind == text_kind_t::structure)
                {
                    kept = _declare_own_defaults(builder, text);
                }
                if (row.kind == text_kind_t::distinct)
                {
                    kept = kept && core::push(&waiting, row.base);
                }
                for (uint32_t child = 0; child < row.child_count && row.kind != text_kind_t::enumeration && kept; child++)
                {
                    kept = core::push(&waiting, ir->text_children.data[row.first_child + child].text_type);
                }
            }
            core::destroy(&waiting);
            core::destroy(&met);
            if (!kept)
            {
                _refused(builder);
            }
            return !_stopped(builder);
        }

        // What the program uses of its host (plans/007-boundary 01 Y3, D18; 02 B1), and what a host may call of it.
        static bool _declare_host_uses(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir)
        {
            _builder_t builder = {};
            builder.model = model;
            builder.program = program;
            builder.registry = registry;
            builder.ir = ir;
            builder.allocator = ir->allocator;
            return _declare_host_types(&builder) && _declare_host_constants(&builder) && _declare_host_functions(&builder) && _declare_entry_texts(&builder);
        }

        // What a host reads of the program and its functions don't: what it declares, and its types' defaults. Made
        // once every function is, so a type, a constant or a record of theirs stands where it would without.
        static bool _describe(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, program_t *ir, const build_options_t &options)
        {
            _builder_t builder = {};
            builder.model = model;
            builder.program = program;
            builder.registry = registry;
            builder.ir = ir;
            builder.allocator = ir->allocator;
            return (options.unlisted || _list_program(&builder)) && _declare_type_defaults(&builder);
        }

        // An interpolation's specifier, read again from its token's text (R7), the checker having held it.
        static core::format_specifier_t _specifier(const _builder_t *builder, uint32_t interpolation)
        {
            core::format_specifier_t specifier = {};
            if ((_node(builder, interpolation).flags & syntax::NODE_FORMATTED) != 0)
            {
                core::string_view_t text = source::text(builder->registry, _token_range(builder, _node(builder, interpolation).last_token));
                core::specifier_error_t error = core::parse_format_specifier(text, &specifier);
                PYCO_SCRIPT_ASSERT(error == core::specifier_error_t::none, "a checked specifier");
                PYCO_SCRIPT_UNUSED(error); // checked by the assert only
            }
            return specifier;
        }

        // A value's text form at `value`, of checker type `type`, appended to `into` by `string_text` with no
        // specifier: a struct's from its place, a scalar's loaded first (005/05 R28, a failed result's error).
        static void _text_into(_builder_t *builder, _place_t into, semantic::type_t type, _place_t value, source::range_t range)
        {
            uint32_t text = _text_type(builder, type);
            if (_stopped(builder))
            {
                return;
            }
            type_t lowered = text_type(builder->ir, text).type;
            if (is_structure(lowered))
            {
                const _place_t pair[2] = {into, value};
                _emit_places(builder, opcode_t::string_text, nullptr, 0, nullptr, 0, text, range, pair, 2);
                return;
            }
            value_t loaded = _load(builder, value, lowered, range);
            _emit_places(builder, opcode_t::string_text, &loaded, 1, nullptr, 0, text, range, &into, 1);
        }

        // `"a{x}b{y:5}"` (10, 005/05 R7): its pieces in order into `into`, a temporary or a declaration's new slot: its
        // first literal piece copied in, or "" written when it starts with a value, then each literal piece appended,
        // a string value appended as it is, and every other value's text form written by `string_text` with its text
        // type and specifier, each right after its value is evaluated, so the string grows in place (R5).
        PYCO_SCRIPT_NOINLINE static _place_t _interpolated_into(_builder_t *builder, uint32_t node, _place_t into)
        {
            type_t string = builder->ir->string_type;
            bool started = false;
            for (uint32_t index = 0; index < _count(builder, node) && !_stopped(builder); index++)
            {
                uint32_t part = _child(builder, node, index);
                source::range_t range = _range(builder, part);
                if (_kind(builder, part) == node_kind_t::string_part)
                {
                    semantic::value_t piece = semantic::value_of(builder->model, builder->file, part);
                    if (piece._value == 0 || semantic::string_constant(builder->model, piece).length == 0)
                    {
                        continue;
                    }
                    if (!started)
                    {
                        _constant_into(builder, piece, into, range);
                        started = true;
                        continue;
                    }
                    _place_t pair[2] = {into, _constant_place(builder, string, piece, range)};
                    _emit_places(builder, opcode_t::string_append, nullptr, 0, nullptr, 0, 0, range, pair, 2);
                    continue;
                }
                if (!started)
                {
                    _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &into, 1);
                    started = true;
                }
                uint32_t expression = _child(builder, part, 0);
                uint32_t text = _text_type(builder, semantic::type_of(builder->model, builder->file, expression));
                core::format_specifier_t specifier = _specifier(builder, part);
                uint64_t packed = pack_specifier(specifier);
                type_t type = _type(builder, expression);
                if (_stopped(builder))
                {
                    break;
                }
                // Each distinct format met (R27), a level-independent count for E9913.
                uint64_t format = uint64_t{text} << 40 | packed;
                if (!core::find(&builder->ir->_formats, format))
                {
                    if (!core::insert(&builder->ir->_formats, format, builder->ir->format_count))
                    {
                        _refused(builder);
                        break;
                    }
                    builder->ir->format_count++;
                }
                if (is_structure(type))
                {
                    _place_t pair[2] = {into, _place(builder, expression)};
                    bool direct = text_type(builder->ir, text).kind == text_kind_t::string;
                    uint32_t instruction = _emit_places(builder, direct ? opcode_t::string_append : opcode_t::string_text, nullptr, 0, nullptr, 0, direct ? 0 : text, range, pair, 2);
                    if (instruction != UINT32_MAX && !direct)
                    {
                        core::at(&builder->function->instructions, instruction).specifier = packed;
                    }
                    continue;
                }
                value_t value = _value(builder, expression);
                uint32_t instruction = _emit_places(builder, opcode_t::string_text, &value, 1, nullptr, 0, text, range, &into, 1);
                if (instruction != UINT32_MAX)
                {
                    core::at(&builder->function->instructions, instruction).specifier = packed;
                }
            }
            if (!started)
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, _range(builder, node), &into, 1);
            }
            return into;
        }

        // Where a struct-typed expression's value is: a variable's own place, read in place, or a temporary that holds
        // it. A folded one is its constant, copied.
        // A vector's operator chain or negation into `destination` (005/08 R6, R7), apart from `_place` and
        // `_place_into`, whose frames every nesting level of an expression holds (builder_stack_at_the_nesting_limit).
        PYCO_SCRIPT_NOINLINE static _place_t _vector_place_into(_builder_t *builder, uint32_t node, _place_t destination)
        {
            return _kind(builder, node) == node_kind_t::unary ? _vector_negation_into(builder, node, destination) : _vector_chain_into(builder, node, destination);
        }

        PYCO_SCRIPT_NOINLINE static _place_t _vector_place(_builder_t *builder, uint32_t node, type_t type)
        {
            return _vector_place_into(builder, node, _temporary(builder, type));
        }

        // AQ82's rule held for every call kind at once (AQ420): a declaration's slot belongs to the one call it was set
        // for, which takes it before building anything, so no value, an argument's above all, is ever built while it
        // is set. A call kind that forgets fails here in every debug run. Out of line, so the recursion's frames, which
        // the nesting limit's stack bound holds, gain nothing.
        PYCO_SCRIPT_NOINLINE static void _destination_taken(const _builder_t *builder)
        {
            PYCO_SCRIPT_ASSERT(builder->destination.slot == 0, "the declaration's slot taken by its call before any value is built (AQ82, AQ420)");
            PYCO_SCRIPT_UNUSED(builder);
        }

        // A declaration's slot left untaken by a value that is no call's, built in a temporary of its own (AQ82,
        // AQ420). Out of line, so no frame of the builder's recursion holds the cleared place, which the nesting
        // limit's stack bound counts at -O0.
        PYCO_SCRIPT_NOINLINE static void _drop_destination(_builder_t *builder)
        {
            builder->destination = _no_place(builder);
        }

        static bool _converts(const _builder_t *builder, uint32_t node);
        static void _converted_into(_builder_t *builder, uint32_t node, _place_t destination);

        static _place_t _place(_builder_t *builder, uint32_t node)
        {
            _destination_taken(builder);
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return _no_place(builder);
            }
            type_t type = _type(builder, node);
            if (_wraps(builder, node))
            {
                _place_t wrapped = _temporary(builder, type);
                _wrapped_into(builder, node, wrapped);
                return wrapped;
            }
            if (_converts(builder, node))
            {
                _place_t converted = _temporary(builder, type);
                _converted_into(builder, node, converted);
                return converted;
            }
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, node);
            if (folded._value != 0)
            {
                return _constant_place(builder, type, folded, _range(builder, node));
            }
            switch (_kind(builder, node))
            {
            case node_kind_t::parenthesized:
                return _place(builder, _child(builder, node, 0));
            case node_kind_t::name:
            case node_kind_t::receiver:
                return _name_place(builder, _symbol(builder, node));
            case node_kind_t::struct_literal:
                return _literal(builder, node, type);
            case node_kind_t::array_literal:
            case node_kind_t::map_literal:
            {
                // `[a, b]` of values where a value goes, an operand or an argument (005/06-1), and `[k: v]` (005/07):
                // built in a temporary of its own, so its elements read nothing it writes (the generator's first array
                // programs).
                _place_t place = _temporary(builder, type);
                _place_into(builder, node, place);
                return place;
            }
            case node_kind_t::sum:
                if (_math(builder, type))
                {
                    return _vector_place(builder, node, type); // 005/08 R6, a `quat`'s and a matrix's too
                }
                return _joined_into(builder, node, _temporary(builder, type));
            case node_kind_t::product: // a vector's, the only one a place has
            case node_kind_t::unary:   // likewise
                return _vector_place(builder, node, type);
            case node_kind_t::interpolated_string:
                return _interpolated_into(builder, node, _temporary(builder, type));
            case node_kind_t::ternary:
                return _ternary_place(builder, node, type);
            case node_kind_t::match:
                return _match_into(builder, node, _temporary(builder, type));
            case node_kind_t::fallback:
            {
                _place_t place = _temporary(builder, type);
                _fallback(builder, node, &place);
                return place;
            }
            case node_kind_t::try_expression:
            {
                bool several = false;
                return _try(builder, node, &several);
            }
            case node_kind_t::postfix:
            {
                uint32_t from = _fields_from(builder, node, _count(builder, node));
                if (from < _count(builder, node))
                {
                    return _fields_place(builder, node, from, _count(builder, node));
                }
                _values_t results = _postfix_until(builder, node, _count(builder, node));
                return {.slot = results.first_slot, .first = builder->path.count, .count = 0};
            }
            default:
                return _no_place(builder); // nothing a compiled program holds: the verifier names the slot it lacks
            }
        }

        // A struct declaration's value built straight into its new slot (AQ82): nothing can reference the slot yet, its
        // name not in scope in its own value (02), so a literal, a constant, a ternary, a match or a call's one struct
        // result is written there whole, and no second place of its size is live beside it; any other value is copied
        // in.
        static void _place_into(_builder_t *builder, uint32_t node, _place_t destination)
        {
            if (!_stopped(builder) && builder->current != NO_BLOCK && _wraps(builder, node))
            {
                _wrapped_into(builder, node, destination);
                return;
            }
            if (!_stopped(builder) && builder->current != NO_BLOCK && _converts(builder, node))
            {
                _converted_into(builder, node, destination);
                return;
            }
            while (!_stopped(builder) && builder->current != NO_BLOCK && _kind(builder, node) == node_kind_t::parenthesized && semantic::value_of(builder->model, builder->file, node)._value == 0)
            {
                node = _child(builder, node, 0);
            }
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return;
            }
            type_t type = _type(builder, node);
            source::range_t range = _range(builder, node);
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, node);
            if (folded._value != 0)
            {
                _value_into(builder, folded, destination, range);
                return;
            }
            switch (_kind(builder, node))
            {
            case node_kind_t::struct_literal:
                _literal_into(builder, node, type, destination);
                return;
            case node_kind_t::array_literal:
            {
                // `[a, b]` of values (09, 005/06-1): the destination zeroed, its whole write, then each element pushed
                // in the order written, a record's from its place. A literal of constants is folded, a program array.
                // A fixed array's (005/06 R2): each element stored at its constant index, which codegen folds to an
                // offset, never pushed (the generator's fixed family: `return [a, b, b, a]` as a `[4]int`).
                bool fixed = is_fixed(builder->ir, type);
                type_t element = is_array(builder->ir, type) ? array_element(builder->ir, type) : fixed ? fixed_element(builder->ir, type) : TYPE_NONE;
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &destination, 1);
                for (uint32_t index = 0; index < _count(builder, node) && !_stopped(builder) && builder->current != NO_BLOCK; index++)
                {
                    uint32_t member = _child(builder, node, index);
                    if (fixed)
                    {
                        value_t at = _constant(builder, TYPE_INT32, index);
                        if (is_structure(element))
                        {
                            _place_t places[2] = {destination, _place(builder, member)};
                            _emit_places(builder, opcode_t::fixed_store_record, &at, 1, nullptr, 0, 0, _range(builder, member), places, 2);
                            continue;
                        }
                        value_t operands[2] = {at, _value(builder, member)};
                        _emit_places(builder, opcode_t::fixed_store, operands, 2, nullptr, 0, 0, _range(builder, member), &destination, 1);
                        continue;
                    }
                    if (is_structure(element))
                    {
                        _place_t places[2] = {destination, _place(builder, member)};
                        _emit_places(builder, opcode_t::array_push_record, nullptr, 0, nullptr, 0, 0, _range(builder, member), places, 2);
                        continue;
                    }
                    value_t pushed = _value(builder, member);
                    _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, _range(builder, member), &destination, 1);
                }
                return;
            }
            case node_kind_t::map_literal:
            {
                // `[k: v, ...]` of values (09, 005/07): the destination zeroed, the empty map, then each entry inserted
                // in the order written, its key then its value evaluated, a record's from its place, so a later equal
                // key keeps the earlier's place with the later value (R10). A literal of constants is folded, a program
                // map.
                type_t key = map_key(builder->ir, type);
                type_t value = map_value(builder->ir, type);
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &destination, 1);
                for (uint32_t index = 0; index < _count(builder, node) && !_stopped(builder) && builder->current != NO_BLOCK; index++)
                {
                    uint32_t entry = _child(builder, node, index);
                    _place_t places[3] = {destination, {}, {}};
                    uint32_t place_count = 1;
                    value_t operands[2] = {};
                    uint32_t operand_count = 0;
                    _map_part(builder, _child(builder, entry, 0), key, places, &place_count, operands, &operand_count);
                    _map_part(builder, _child(builder, entry, 1), value, places, &place_count, operands, &operand_count);
                    _emit_places(builder, opcode_t::map_insert, operands, operand_count, nullptr, 0, 0, _range(builder, entry), places, place_count);
                }
                return;
            }
            case node_kind_t::sum:
                if (_math(builder, type))
                {
                    _vector_place_into(builder, node, destination); // 005/08 R6, a `quat`'s and a matrix's too
                    return;
                }
                _joined_into(builder, node, destination);
                return;
            case node_kind_t::product:
            case node_kind_t::unary:
                if (_math(builder, type))
                {
                    _vector_place_into(builder, node, destination);
                    return;
                }
                break;
            case node_kind_t::interpolated_string:
                _interpolated_into(builder, node, destination);
                return;
            case node_kind_t::ternary:
                _ternary_into(builder, node, destination);
                return;
            case node_kind_t::match:
                _match_into(builder, node, destination);
                return;
            case node_kind_t::fallback:
                _fallback(builder, node, &destination);
                return;
            case node_kind_t::postfix:
                // A call's struct result goes into a whole slot only, never a field (bytecode's field_result): a
                // wrapping's value is its payload's field, so a call there is copied in (005/04-1).
                if (destination.count == 0 && _fields_from(builder, node, _count(builder, node)) == _count(builder, node))
                {
                    builder->destination = destination;
                    _values_t results = _postfix_until(builder, node, _count(builder, node));
                    builder->destination = _no_place(builder);
                    if (results.first_slot != destination.slot)
                    {
                        _copy(builder, destination, {.slot = results.first_slot, .first = builder->path.count, .count = 0}, range);
                    }
                    return;
                }
                break;
            default:
                break;
            }
            _copy(builder, destination, _place(builder, node), range);
        }

        static opcode_t _arithmetic_opcode(token_kind_t written, type_t type)
        {
            bool floats = is_float(type);
            switch (written)
            {
            case token_kind_t::plus:
            case token_kind_t::plus_equal:
            case token_kind_t::plus_plus:
                return floats ? opcode_t::float_add : opcode_t::add;
            case token_kind_t::minus:
            case token_kind_t::minus_equal:
            case token_kind_t::minus_minus:
                return floats ? opcode_t::float_subtract : opcode_t::subtract;
            case token_kind_t::star:
            case token_kind_t::star_equal:
                return floats ? opcode_t::float_multiply : opcode_t::multiply;
            case token_kind_t::slash:
            case token_kind_t::slash_equal:
                return floats ? opcode_t::float_divide : opcode_t::divide;
            case token_kind_t::percent:
            case token_kind_t::percent_equal:
                return floats ? opcode_t::float_remainder : opcode_t::remainder;
            case token_kind_t::ampersand:
            case token_kind_t::ampersand_equal:
                return opcode_t::bit_and;
            case token_kind_t::bar:
            case token_kind_t::bar_equal:
                return opcode_t::bit_or;
            case token_kind_t::caret:
            case token_kind_t::caret_equal:
                return opcode_t::bit_xor;
            case token_kind_t::shift_left:
            case token_kind_t::shift_left_equal:
                return opcode_t::shift_left;
            case token_kind_t::shift_right:
            case token_kind_t::shift_right_equal:
                return opcode_t::shift_right;
            default:
                PYCO_SCRIPT_ASSERT(false, "an arithmetic operator");
                return opcode_t::add;
            }
        }

        static bool _is_untyped(const _builder_t *builder, uint32_t node)
        {
            return semantic::is_untyped(&builder->model->types, semantic::type_of(builder->model, builder->file, node));
        }

        // A chain of one operator kind, left to right (03): its leading untyped constants come folded from the model,
        // in the chain's type (prefix_of), and each later operand is applied at its operator's token.
        PYCO_SCRIPT_NOINLINE static value_t _chain(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            type_t type = _type(builder, node);
            value_t accumulated = {0};
            uint32_t next = 1;
            semantic::value_t prefix = semantic::prefix_of(builder->model, builder->file, node);
            if (prefix._value != 0)
            {
                while (next < count && _is_untyped(builder, _child(builder, node, next)))
                {
                    next++;
                }
                accumulated = _model_constant(builder, prefix);
            }
            else
            {
                accumulated = _value(builder, _child(builder, node, 0));
            }
            for (uint32_t index = next; index < count && !_stopped(builder); index++)
            {
                uint32_t operand = _child(builder, node, index);
                value_t right = _value(builder, operand);
                uint32_t written = syntax::operator_token(builder->tree, node, index);
                accumulated = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), accumulated, right, type, _token_range(builder, written));
            }
            return accumulated;
        }

        PYCO_SCRIPT_NOINLINE static value_t _unary(_builder_t *builder, uint32_t node)
        {
            uint32_t token = _node(builder, node).first_token;
            uint32_t inner = _child(builder, node, 0);
            value_t operand = _value(builder, inner);
            type_t type = _type(builder, inner);
            opcode_t opcode = opcode_t::logic_not;
            switch (_token(builder, token))
            {
            case token_kind_t::minus:
                if (is_integer(type) && !is_signed(type))
                {
                    // An unsigned type's `-x`, which only an instance has (plans/006-abstraction 03 R16): `0 - x`, 0
                    // for 0 and `integer_overflow` otherwise, E0303's reason; the checker refuses it in code written by
                    // hand.
                    source::range_t range = _token_range(builder, token);
                    return _binary_operation(builder, _arithmetic_opcode(token_kind_t::minus, type), _constant(builder, type, 0), operand, type, range);
                }
                opcode = is_float(type) ? opcode_t::float_negate : opcode_t::negate;
                break;
            case token_kind_t::tilde:
                opcode = opcode_t::bit_not;
                break;
            default:
                break; // `!`, or E0313's `not` read as it
            }
            return _unary_operation(builder, opcode, operand, type, _token_range(builder, token));
        }

        PYCO_SCRIPT_NOINLINE static value_t _shift(_builder_t *builder, uint32_t node)
        {
            uint32_t count_node = _child(builder, node, 1);
            value_t value = _value(builder, _child(builder, node, 0));
            value_t count = _value(builder, count_node);
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            return _binary_operation(builder, _arithmetic_opcode(_token(builder, written), TYPE_INT32), value, count, _type(builder, node), _token_range(builder, written));
        }

        // `a == b` of two structs (11 "Equality"): the left kept from the right's evaluation, then compared field by
        // field; of two strings by bytes, and their orderings too, which for UTF-8 is the code points' order (10). Two
        // spans are compared where they are (005/07 R23, AQ263): a span is never copied, and a span operand is a
        // parameter's name, whose evaluation changes nothing.
        PYCO_SCRIPT_NOINLINE static value_t _structures_compared(_builder_t *builder, uint32_t node, type_t type)
        {
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            source::range_t range = _token_range(builder, written);
            if (_math(builder, type) && same(_component_of(builder, type), TYPE_FLOAT32))
            {
                // A float vector's `==` by IEEE per component, and `!=` its `not` (005/08 R1), a `quat`'s and a
                // matrix's likewise (08-2); an int vector's is its bytes', `equal_structures`'.
                _place_t compared[2] = {_kept_from(builder, _place(builder, _child(builder, node, 0)), type, _child(builder, node, 0), _whole_end(builder, _child(builder, node, 0)), _child(builder, node, 1), range), _no_place(builder)};
                compared[1] = _place(builder, _child(builder, node, 1));
                uint32_t made = _emit_places(builder, opcode_t::vector_equal, nullptr, 0, &TYPE_BOOL, 1, 0, range, compared, 2);
                value_t equal = made == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, made).first_result};
                return _token(builder, written) == token_kind_t::bang_equal ? _unary_operation(builder, opcode_t::logic_not, equal, TYPE_BOOL, range) : equal;
            }
            _place_t left = _place(builder, _child(builder, node, 0));
            _place_t places[2] = {is_span(builder->ir, type) ? left : _kept_from(builder, left, type, _child(builder, node, 0), _whole_end(builder, _child(builder, node, 0)), _child(builder, node, 1), range), _no_place(builder)};
            places[1] = _place(builder, _child(builder, node, 1));
            opcode_t opcode = _token(builder, written) == token_kind_t::bang_equal ? opcode_t::not_equal_structures : opcode_t::equal_structures;
            switch (_token(builder, written))
            {
            case token_kind_t::less:
                opcode = opcode_t::string_less;
                break;
            case token_kind_t::less_equal:
                opcode = opcode_t::string_less_equal;
                break;
            case token_kind_t::greater:
                opcode = opcode_t::string_greater;
                break;
            case token_kind_t::greater_equal:
                opcode = opcode_t::string_greater_equal;
                break;
            default:
                break;
            }
            uint32_t instruction = _emit_places(builder, opcode, nullptr, 0, &TYPE_BOOL, 1, 0, range, places, 2);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        static value_t _presence(_builder_t *builder, _place_t optional, source::range_t range);

        // Whether a comparison is an optional's with `none` (08), which its presence alone answers: no value is read,
        // so one that holds an interface value, which no equality may walk (AQ435), is asked too (006/02 R20), and no
        // program holds an empty optional of a large value to compare with (006/05 R16).
        static bool _compared_with_none(const _builder_t *builder, uint32_t node, type_t compared)
        {
            return is_optional(builder->ir, compared) && (_kind(builder, _child(builder, node, 0)) == node_kind_t::none || _kind(builder, _child(builder, node, 1)) == node_kind_t::none);
        }

        PYCO_SCRIPT_NOINLINE static value_t _comparison(_builder_t *builder, uint32_t node)
        {
            uint32_t first = _child(builder, node, 0);
            type_t compared = _type(builder, first);
            if (is_structure(compared) && _compared_with_none(builder, node, compared))
            {
                // `maybe == none` asks whether it is empty (08): its presence, negated for `==`.
                uint32_t written = syntax::operator_token(builder->tree, node, 1);
                source::range_t range = _token_range(builder, written);
                uint32_t optional = _kind(builder, first) == node_kind_t::none ? _child(builder, node, 1) : first;
                value_t present = _presence(builder, _place(builder, optional), range);
                return _token(builder, written) == token_kind_t::bang_equal ? present : _unary_operation(builder, opcode_t::logic_not, present, TYPE_BOOL, range);
            }
            if (is_structure(compared))
            {
                return _structures_compared(builder, node, compared);
            }
            value_t left = _value(builder, first);
            value_t right = _value(builder, _child(builder, node, 1));
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            opcode_t opcode = opcode_t::equal;
            switch (_token(builder, written))
            {
            case token_kind_t::bang_equal:
                opcode = opcode_t::not_equal;
                break;
            case token_kind_t::less:
                opcode = opcode_t::less;
                break;
            case token_kind_t::less_equal:
                opcode = opcode_t::less_equal;
                break;
            case token_kind_t::greater:
                opcode = opcode_t::greater;
                break;
            case token_kind_t::greater_equal:
                opcode = opcode_t::greater_equal;
                break;
            default:
                break;
            }
            return _binary_operation(builder, opcode, left, right, TYPE_BOOL, _token_range(builder, written));
        }

        // A branch on `condition` to a new block of the current region, which it makes current, and to `otherwise`.
        static void _branch(_builder_t *builder, value_t condition, uint32_t otherwise, bool otherwise_on_true, value_t extra, source::range_t range)
        {
            uint32_t then = _new_block(builder, builder->region, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &condition, 1, 2, 0, range);
            if (edge != UINT32_MAX)
            {
                _edge_to_block(builder, otherwise_on_true ? edge + 1 : edge, then, nullptr, 0);
                _edge_to_join(builder, otherwise_on_true ? edge : edge + 1, otherwise, extra);
            }
            _start(builder, then);
        }

        // `a && b && c` and `a || b || c` (03 "Logic"): each operand in its own block, the deciding one jumping to the
        // merge with its value, which the merge's parameter takes (R4).
        PYCO_SCRIPT_NOINLINE static value_t _logic(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            bool conjunction = _kind(builder, node) == node_kind_t::logic_and;
            source::range_t range = _range(builder, node);
            uint32_t merge = _join(builder, builder->region, _written(builder, node), 1, TYPE_BOOL, 0);
            uint32_t selection = UINT32_MAX;
            value_t decided = _constant(builder, TYPE_BOOL, conjunction ? 0 : 1);
            for (uint32_t index = 0; index < count && !_stopped(builder); index++)
            {
                value_t operand = _value(builder, _child(builder, node, index));
                if (index + 1 == count)
                {
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                    _edge_to_join(builder, edge, merge, operand);
                    break;
                }
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                _branch(builder, operand, merge, !conjunction, decided, range);
            }
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            if (selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return builder->extra;
        }

        // `if c then a else if d then b else e` (04 "The ternary"): each condition in turn, each arm jumping to the
        // merge with its value.
        PYCO_SCRIPT_NOINLINE static value_t _ternary(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            source::range_t range = _range(builder, node);
            _range_t variables = _written(builder, node);
            uint32_t merge = _join(builder, builder->region, variables, 1, _type(builder, node), 0);
            uint32_t selection = UINT32_MAX;
            uint32_t index = 0;
            for (; index + 1 < count && !_stopped(builder); index += 2)
            {
                value_t condition = _value(builder, _child(builder, node, index));
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                uint32_t otherwise = _join(builder, selection, variables, 0, TYPE_NONE, 0);
                _branch(builder, condition, otherwise, false, value_t{0}, range);
                value_t arm = _value(builder, _child(builder, node, index + 1));
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                _edge_to_join(builder, edge, merge, arm);
                _start_join(builder, otherwise);
            }
            value_t last = _value(builder, _child(builder, node, count - 1));
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_join(builder, edge, merge, last);
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            if (selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return builder->extra;
        }

        // ---- `match` and `is` (07, 005/03 R9) -----------------------------------------------------------------------

        static void _statement(_builder_t *builder, uint32_t node);
        static value_t _in_range(_builder_t *builder, value_t value, type_t type, uint64_t low, uint64_t high, source::range_t range);

        // What an arm's pattern asks of the subject, from what the checker recorded: every value, one value, a range of
        // integers (closed, canonical bits), or none at all, an empty range's.
        enum class _test_kind_t : uint32_t
        {
            every = 0,
            point,
            range,
            never,
        };

        struct _test_t
        {
            _test_kind_t kind;
            uint64_t low;
            uint64_t high;
        };

        static bool _ordered_before(type_t type, uint64_t first, uint64_t second)
        {
            return is_signed(type) ? static_cast<int64_t>(first) < static_cast<int64_t>(second) : first < second;
        }

        // Whether a type is an enum with payloads, a record whose tag a test reads (005/03 R9).
        static bool _has_payloads(const _builder_t *builder, type_t type)
        {
            return is_structure(type) && structure(builder->ir, type).kind == structure_kind_t::enumeration;
        }

        // A case pattern's case, by its position among its enum's cases: the symbol the checker recorded at it, or for
        // a result's `.ok` and `.failed`, which have none, the case it recorded as the pattern's constant (005/04 R3).
        static uint32_t _case_position(const _builder_t *builder, uint32_t pattern)
        {
            semantic::symbol_t member = _symbol(builder, pattern);
            if (member._value == 0)
            {
                return static_cast<uint32_t>(semantic::constant(builder->model, semantic::value_of(builder->model, builder->file, pattern)).bits);
            }
            return member._value - semantic::symbol(builder->model, member).target._value - 1;
        }

        // `type` is the subject's: an enum with payloads is tested by its tag, its case's position (R9).
        static _test_t _test(const _builder_t *builder, uint32_t pattern, type_t type)
        {
            switch (_kind(builder, pattern))
            {
            case node_kind_t::blank:
                return {_test_kind_t::every, 0, 0};
            case node_kind_t::case_pattern:
                if (_has_payloads(builder, type))
                {
                    uint32_t position = _case_position(builder, pattern);
                    return {_test_kind_t::point, position, position};
                }
                break;
            case node_kind_t::range_pattern:
            {
                uint64_t low = semantic::constant(builder->model, semantic::value_of(builder->model, builder->file, _child(builder, pattern, 0))).bits;
                uint64_t high = semantic::constant(builder->model, semantic::value_of(builder->model, builder->file, _child(builder, pattern, 1))).bits;
                if (!(_node(builder, pattern).flags & syntax::NODE_INCLUSIVE))
                {
                    // `a ..< b`: empty when `b` is no greater than `a`, so `b - 1` never passes a bound.
                    if (!_ordered_before(type, low, high))
                    {
                        return {_test_kind_t::never, 0, 0};
                    }
                    uint32_t width = bit_width(type);
                    uint64_t mask = width == 64 ? UINT64_MAX : (1ull << width) - 1;
                    high = is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(high) - 1) : ((high - 1) & mask);
                }
                return _ordered_before(type, high, low) ? _test_t{_test_kind_t::never, 0, 0} : _test_t{_test_kind_t::range, low, high};
            }
            default:
                break;
            }
            // A case, recorded at its pattern, or a constant.
            semantic::value_t held = semantic::value_of(builder->model, builder->file, pattern);
            PYCO_SCRIPT_ASSERT(held._value != 0, "a pattern's value is known (AQ521)");
            uint64_t bits = semantic::constant(builder->model, held).bits;
            return {_test_kind_t::point, bits, bits};
        }

        // An arm's test (005/04 R15): its pattern's, or its alternatives' together: every value when one matches every
        // value, none when none matches any, and else a point when each is a point or matches none, so a `switch` takes
        // each point to the arm, or a range, the alternatives then tested in turn; the bounds are each alternative's.
        static _test_t _arm_test(const _builder_t *builder, uint32_t pattern, type_t type)
        {
            if (_kind(builder, pattern) != node_kind_t::alternatives)
            {
                return _test(builder, pattern, type);
            }
            bool every = false;
            bool none = true;
            bool points = true;
            for (uint32_t index = 0; index < _count(builder, pattern); index++)
            {
                _test_t test = _test(builder, _child(builder, pattern, index), type);
                every = every || test.kind == _test_kind_t::every;
                none = none && test.kind == _test_kind_t::never;
                points = points && (test.kind == _test_kind_t::point || test.kind == _test_kind_t::never);
            }
            return {every ? _test_kind_t::every : (none ? _test_kind_t::never : (points ? _test_kind_t::point : _test_kind_t::range)), 0, 0};
        }

        // A pattern's alternatives, or the pattern alone as one.
        static uint32_t _alternative_count(const _builder_t *builder, uint32_t pattern)
        {
            return _kind(builder, pattern) == node_kind_t::alternatives ? _count(builder, pattern) : 1;
        }

        static uint32_t _alternative(const _builder_t *builder, uint32_t pattern, uint32_t index)
        {
            return _kind(builder, pattern) == node_kind_t::alternatives ? _child(builder, pattern, index) : pattern;
        }

        // A `match`'s or an `is`'s subject as its tests read it: its value, or an enum with payloads' tag, loaded from
        // its place, which the arm's or the block's bindings then unpack (R5, R9).
        static value_t _subject(_builder_t *builder, uint32_t node, _place_t *place)
        {
            *place = _no_place(builder);
            if (is_string(builder->ir, _type(builder, node)))
            {
                *place = _place(builder, node); // a string's tests compare its place with each constant (005/05 R23)
                return {0};
            }
            if (!_has_payloads(builder, _type(builder, node)))
            {
                return _value(builder, node);
            }
            *place = _place(builder, node);
            return _load(builder, _field_of(builder, *place, 0), TYPE_UINT32, _range(builder, node));
        }

        // The type a subject's tests compare: an enum with payloads' tag.
        static type_t _selector_type(const _builder_t *builder, type_t type)
        {
            return _has_payloads(builder, type) ? TYPE_UINT32 : type;
        }

        // Whether a pattern binds a name: a case pattern's, `_` binding none.
        static bool _binds_a_name(const _builder_t *builder, uint32_t pattern)
        {
            if (_kind(builder, pattern) == node_kind_t::alternatives)
            {
                return _binds_a_name(builder, _child(builder, pattern, 0)); // each alternative binds the same (R15)
            }
            bool named = false;
            for (uint32_t index = 0; _kind(builder, pattern) == node_kind_t::case_pattern && index < _count(builder, pattern); index++)
            {
                named = named || _kind(builder, _child(builder, pattern, index)) == node_kind_t::name;
            }
            return named;
        }

        // A case pattern's bindings, as its arm or its `if`'s or `while`'s block begins (R5): the case's payload
        // unpacked from the subject's place into a temporary of its own (R9's (i)), then each binding's variable loaded
        // from its field, or its struct slot copied from it. A pattern that binds no name unpacks nothing.
        static void _bind_taken(_builder_t *builder, uint32_t bindings, _place_t value, bool fields);

        static void _bind_one_case(_builder_t *builder, uint32_t pattern, _place_t subject, type_t type);

        // Alternatives that bind names (005/04 R15): the subject's tag picks the one that matched, each unpacking its
        // case into the same variables, which a join after them takes, a range of their own; the last alternative is
        // the one left when the others' tags are not, since the arm or the block is entered only when one matched.
        static void _bind_alternatives(_builder_t *builder, uint32_t pattern, _place_t subject, type_t type)
        {
            uint32_t first = _child(builder, pattern, 0);
            uint32_t written = builder->written_variables.count;
            for (uint32_t index = 0; index < _count(builder, first); index++)
            {
                uint32_t binding = _child(builder, first, index);
                uint32_t variable = _kind(builder, binding) == node_kind_t::name ? _variable(builder, _symbol(builder, binding)) : _NO_VARIABLE;
                if (variable != _NO_VARIABLE)
                {
                    _push(builder, &builder->written_variables, variable);
                }
            }
            _range_t bound = {.first = written, .count = builder->written_variables.count - written};
            source::range_t range = _range(builder, pattern);
            uint32_t done = _join(builder, builder->region, bound, 0, TYPE_NONE, 0);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            value_t tag = _load(builder, _field_of(builder, subject, 0), TYPE_UINT32, range);
            uint32_t count = _count(builder, pattern);
            for (uint32_t index = 0; index < count && !_stopped(builder) && builder->current != NO_BLOCK; index++)
            {
                uint32_t alternative = _child(builder, pattern, index);
                uint32_t otherwise = _NO_JOIN;
                if (index + 1 < count)
                {
                    value_t matched = _binary_operation(builder, opcode_t::equal, tag, _constant(builder, TYPE_UINT32, _case_position(builder, alternative)), TYPE_BOOL, _range(builder, alternative));
                    otherwise = _join(builder, selection, {0, 0}, 0, TYPE_NONE, 0);
                    _branch(builder, matched, otherwise, false, value_t{0}, _range(builder, alternative));
                }
                _bind_one_case(builder, alternative, subject, type);
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, alternative));
                _edge_to_join(builder, edge, done, value_t{0});
                if (otherwise != _NO_JOIN)
                {
                    _start_join(builder, otherwise);
                }
            }
            _close_region(builder, selection, NO_BLOCK);
            if (_start_join(builder, done))
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
        }

        static void _bind_case(_builder_t *builder, uint32_t pattern, _place_t subject, type_t type)
        {
            if (!_stopped(builder) && builder->current != NO_BLOCK && pattern != 0 && _kind(builder, pattern) == node_kind_t::binding_condition)
            {
                bool fields = false;
                _place_t taken = _taken_from(builder, subject, _range(builder, pattern), &fields);
                _bind_taken(builder, _child(builder, pattern, 0), taken, fields); // `if value := maybe` (005/04 R3)
                return;
            }
            if (_stopped(builder) || builder->current == NO_BLOCK || !_binds_a_name(builder, pattern) || !_has_payloads(builder, type))
            {
                return;
            }
            if (_kind(builder, pattern) == node_kind_t::alternatives)
            {
                _bind_alternatives(builder, pattern, subject, type);
                return;
            }
            _bind_one_case(builder, pattern, subject, type);
        }

        // One case pattern's bindings, unpacked from the subject.
        static void _bind_one_case(_builder_t *builder, uint32_t pattern, _place_t subject, type_t type)
        {
            uint32_t which = _case_position(builder, pattern);
            type_t payload = builder->ir->fields.data[structure(builder->ir, type).first_field + 1 + which];
            _place_t fields = _temporary(builder, payload);
            const _place_t places[2] = {fields, subject};
            _emit_places(builder, opcode_t::unpack_case, nullptr, 0, nullptr, 0, which, _range(builder, pattern), places, 2);
            for (uint32_t index = 0; index < _count(builder, pattern) && !_stopped(builder); index++)
            {
                uint32_t binding = _child(builder, pattern, index);
                if (_kind(builder, binding) != node_kind_t::name)
                {
                    continue;
                }
                semantic::symbol_t symbol = _symbol(builder, binding);
                type_t field = field_type(builder->ir, payload, index);
                if (is_structure(field))
                {
                    uint32_t slot = _structure_slot(builder, symbol);
                    if (slot != 0)
                    {
                        _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, _field_of(builder, fields, index), _range(builder, binding));
                    }
                    continue;
                }
                uint32_t variable = _variable(builder, symbol);
                value_t value = _load(builder, _field_of(builder, fields, index), field, _range(builder, binding));
                if (variable != _NO_VARIABLE)
                {
                    _set_variable(builder, variable, value, _range(builder, binding));
                }
            }
        }

        // Whether a string subject's place holds the bytes of the constant at `pattern`, by `equal_structures` (005/05
        // R23), the constant copied into a temporary as any string literal is.
        static value_t _string_equals(_builder_t *builder, _place_t subject, uint32_t pattern, source::range_t range)
        {
            _place_t places[2] = {subject, _place(builder, pattern)};
            uint32_t instruction = _emit_places(builder, opcode_t::equal_structures, nullptr, 0, &TYPE_BOOL, 1, 0, range, places, 2);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        // Whether the subject passes a test, as one `bool`: a string subject's by its place, the others' by their
        // value.
        static value_t _passes(_builder_t *builder, value_t subject, _place_t place, type_t type, uint32_t pattern, const _test_t &test, source::range_t range)
        {
            switch (test.kind)
            {
            case _test_kind_t::every:
                return _constant(builder, TYPE_BOOL, 1);
            case _test_kind_t::never:
                return _constant(builder, TYPE_BOOL, 0);
            case _test_kind_t::point:
                if (is_string(builder->ir, type))
                {
                    return _string_equals(builder, place, pattern, range);
                }
                return _binary_operation(builder, opcode_t::equal, subject, _constant(builder, type, test.low), TYPE_BOOL, range);
            case _test_kind_t::range:
                return _in_range(builder, subject, type, test.low, test.high, range);
            }
            return {0};
        }

        // Whether the subject passes a pattern, as one `bool`: its test, or any of its alternatives' (005/04 R15),
        // their `bool`s as `uint8`s or'ed, then against 0, with no branch, so a `match`'s header still ends in its own
        // branch and an `is` is one value; every test is pure, so testing them all changes nothing.
        static value_t _passes_pattern(_builder_t *builder, value_t subject, _place_t place, type_t type, uint32_t pattern, source::range_t range)
        {
            if (_kind(builder, pattern) != node_kind_t::alternatives)
            {
                return _passes(builder, subject, place, _selector_type(builder, type), pattern, _test(builder, pattern, type), range);
            }
            value_t any = {0};
            for (uint32_t index = 0; index < _count(builder, pattern) && !_stopped(builder); index++)
            {
                uint32_t one = _child(builder, pattern, index);
                value_t passes = _passes(builder, subject, place, _selector_type(builder, type), one, _test(builder, one, type), _range(builder, one));
                value_t bit = _unary_operation(builder, opcode_t::convert, passes, TYPE_UINT8, range);
                any = index == 0 ? bit : _binary_operation(builder, opcode_t::bit_or, any, bit, TYPE_UINT8, range);
            }
            return _binary_operation(builder, opcode_t::not_equal, any, _constant(builder, TYPE_UINT8, 0), TYPE_BOOL, range);
        }

        static void _place_into(_builder_t *builder, uint32_t node, _place_t destination);

        // One arm's result, its bindings first, then its jump to the merge: an expression's value, a struct-typed one
        // built into `into` (005/03 R9: a match giving an enum with payloads), or a statement or a block.
        static void _arm_result(_builder_t *builder, uint32_t arm, uint32_t merge, bool expression, _place_t subject, type_t type, const _place_t *into)
        {
            uint32_t result = _child(builder, arm, 1);
            _bind_case(builder, _child(builder, arm, 0), subject, type);
            value_t value = {0};
            if (expression && into)
            {
                _place_into(builder, _child(builder, result, 0), *into);
            }
            else if (expression)
            {
                value = _value(builder, _child(builder, result, 0));
            }
            else if (_kind(builder, result) == node_kind_t::block)
            {
                _block(builder, result);
            }
            else
            {
                _statement(builder, result);
            }
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, result));
            _edge_to_join(builder, edge, merge, value);
        }

        // A `match`, its subject once (005/03 R5), then its arms: a `switch` when every arm before the default tests
        // one value of an integer subject, an enum's or a constant's, else each arm's test in turn, as an `if` chain.
        // The default is the first arm that matches every value, or the last arm, since every match is exhaustive (R9).
        // An arm no value reaches, after the default or a repeated value, or an empty range, is left out.
        // A struct-typed match expression's arms build into `into`, its merge taking no value.
        PYCO_SCRIPT_NOINLINE static value_t _match(_builder_t *builder, uint32_t node, bool expression, const _place_t *into = nullptr)
        {
            uint32_t count = _count(builder, node);
            source::range_t range = _range(builder, node);
            _range_t variables = _written(builder, node);
            bool valued = expression && !into;
            uint32_t merge = _join(builder, builder->region, variables, valued ? 1 : 0, valued ? _type(builder, node) : TYPE_NONE, 0);
            uint32_t subject_node = _child(builder, node, 0);
            _place_t place = _no_place(builder);
            value_t subject = _subject(builder, subject_node, &place);
            type_t type = _type(builder, subject_node);
            type_t selector = _selector_type(builder, type);
            // The arms reached, in order, each with its test: up to the default.
            uint32_t base = builder->scratch.count;
            bool switched = is_integer(selector);
            uint32_t default_arm = count - 1;
            uint32_t tested = 0;
            for (uint32_t index = 1; index < count; index++)
            {
                _test_t test = _arm_test(builder, _child(builder, _child(builder, node, index), 0), type);
                if (test.kind == _test_kind_t::every || index + 1 == count)
                {
                    default_arm = index;
                    break;
                }
                if (test.kind == _test_kind_t::never)
                {
                    continue;
                }
                switched = switched && test.kind == _test_kind_t::point;
                _push(builder, &builder->scratch, value_t{index});
                tested++;
            }
            // A match whose first arm takes every value tests nothing, so it is its arm alone, in no region of its own:
            // a selection's header ends in its branch, and a construct in that arm opens its own (005/04-1's generator
            // found `match n { _ => (if c then 1 else 2) }` refused by the verifier, its ternary in the header).
            if (tested == 0)
            {
                builder->scratch.count = base;
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _arm_result(builder, _child(builder, node, default_arm), merge, expression, place, type, into);
                }
                return _start_join(builder, merge) && valued ? builder->extra : value_t{0};
            }
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder))
            {
                builder->scratch.count = base;
                return {0};
            }
            if (switched && tested > 0)
            {
                // The selector, then each tested arm's values, each of its alternatives' (005/04 R15), once, at its
                // first arm, by its interned constant; then each value's edge to its arm's one join, the default edge
                // last. An arm whose every value an earlier arm has takes no edge: it is never reached.
                core::hash_map_t<uint32_t, bool> seen = {.allocator = builder->allocator, .seed = builder->ir->map_seed};
                core::array_t<uint32_t> value_arms = {.allocator = builder->allocator};
                uint32_t operands = builder->scratch.count;
                _push(builder, &builder->scratch, subject);
                for (uint32_t index = 0; index < tested && !_stopped(builder); index++)
                {
                    uint32_t arm = core::at(&builder->scratch, base + index)._value;
                    uint32_t pattern = _child(builder, _child(builder, node, arm), 0);
                    for (uint32_t alternative = 0; alternative < _alternative_count(builder, pattern) && !_stopped(builder); alternative++)
                    {
                        _test_t test = _test(builder, _alternative(builder, pattern, alternative), type);
                        if (test.kind != _test_kind_t::point)
                        {
                            continue; // an empty range's, which no value reaches
                        }
                        value_t value = _constant(builder, selector, test.low);
                        if (core::find(&seen, value._value))
                        {
                            continue; // a value an earlier arm or alternative has: never reached by it
                        }
                        if (!core::insert(&seen, value._value, true) || !core::push(&value_arms, arm))
                        {
                            _refused(builder);
                        }
                        _push(builder, &builder->scratch, value);
                    }
                }
                core::destroy(&seen);
                uint32_t cases = builder->scratch.count - operands - 1;
                uint32_t edge = _terminate(builder, opcode_t::switch_branch, builder->scratch.data + operands, cases + 1, cases + 1, 0, range);
                // Each arm's join, every one taking the variables as the switch has them, so each arm starts from them
                // whatever the arm before it wrote; an arm reached by several values takes an edge from each.
                core::array_t<uint32_t> joins = {.allocator = builder->allocator};
                if (!_stopped(builder) && !core::resize(&joins, count))
                {
                    _refused(builder);
                }
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    core::at(&joins, index) = _NO_JOIN;
                }
                for (uint32_t index = 0; index <= cases && edge != UINT32_MAX && !_stopped(builder); index++)
                {
                    uint32_t arm = index < cases ? core::at(&value_arms, index) : default_arm;
                    if (core::at(&joins, arm) == _NO_JOIN)
                    {
                        core::at(&joins, arm) = _join(builder, selection, variables, 0, TYPE_NONE, 0);
                    }
                    _edge_to_join(builder, edge + index, core::at(&joins, arm), value_t{0});
                }
                for (uint32_t arm = 1; arm < count && edge != UINT32_MAX && !_stopped(builder); arm++)
                {
                    if (core::at(&joins, arm) != _NO_JOIN && _start_join(builder, core::at(&joins, arm)))
                    {
                        _arm_result(builder, _child(builder, node, arm), merge, expression, place, type, into);
                    }
                }
                core::destroy(&value_arms);
                core::destroy(&joins);
            }
            else
            {
                for (uint32_t index = 0; index < tested && !_stopped(builder) && builder->current != NO_BLOCK; index++)
                {
                    uint32_t arm = core::at(&builder->scratch, base + index)._value;
                    uint32_t pattern = _child(builder, _child(builder, node, arm), 0);
                    value_t condition = _passes_pattern(builder, subject, place, type, pattern, _range(builder, pattern));
                    uint32_t otherwise = _join(builder, selection, variables, 0, TYPE_NONE, 0);
                    _branch(builder, condition, otherwise, false, value_t{0}, _range(builder, pattern));
                    _arm_result(builder, _child(builder, node, arm), merge, expression, place, type, into);
                    _start_join(builder, otherwise);
                }
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _arm_result(builder, _child(builder, node, default_arm), merge, expression, place, type, into);
                }
            }
            builder->scratch.count = base;
            _close_region(builder, selection, NO_BLOCK);
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            core::at(&builder->function->regions, selection).merge = builder->current;
            return valued ? builder->extra : value_t{0};
        }

        // A struct-typed `match` (005/03 R9) into `result`, which each arm writes whole.
        static _place_t _match_into(_builder_t *builder, uint32_t node, _place_t result)
        {
            _before_ways(builder, result, _range(builder, node));
            PYCO_SCRIPT_UNUSED(_match(builder, node, true, &result));
            return result;
        }

        // `value is pattern` (07): its test as a `bool`, and the subject's place, which the bindings of an `if`'s or a
        // `while`'s whole condition unpack as its block begins (R7).
        PYCO_SCRIPT_NOINLINE static value_t _is_at(_builder_t *builder, uint32_t node, _place_t *place)
        {
            uint32_t subject_node = _child(builder, node, 0);
            value_t subject = _subject(builder, subject_node, place);
            type_t type = _type(builder, subject_node);
            return _passes_pattern(builder, subject, *place, type, _child(builder, node, 1), _range(builder, node));
        }

        static value_t _is(_builder_t *builder, uint32_t node)
        {
            _place_t place = _no_place(builder);
            return _is_at(builder, node, &place);
        }

        // What an `if`'s or a `while`'s whole condition binds for its block: an `is`'s pattern, after any parentheses
        // (005/03 U8), with its subject's place and type; a pattern of 0 binds nothing.
        struct _bound_t
        {
            uint32_t pattern;
            _place_t place;
            type_t type;
        };

        static uint32_t _binding_test(const _builder_t *builder, uint32_t condition)
        {
            uint32_t test = condition;
            while (_kind(builder, test) == node_kind_t::parenthesized)
            {
                test = _child(builder, test, 0);
            }
            return _kind(builder, test) == node_kind_t::is_test && _binds_a_name(builder, _child(builder, test, 1)) ? test : 0;
        }

        // An `if`'s or a `while`'s condition (04): its value, the `is` that binds evaluated as itself, so its block
        // has the subject's place to unpack.
        static value_t _condition(_builder_t *builder, uint32_t condition, _bound_t *bound)
        {
            uint32_t test = _binding_test(builder, condition);
            *bound = {.pattern = 0, .place = _no_place(builder), .type = TYPE_NONE};
            if (_kind(builder, condition) == node_kind_t::binding_condition)
            {
                // `if value := maybe` (005/04 R3): the optional's presence, and its place, whose value the block binds.
                bound->pattern = condition;
                bound->place = _place(builder, _child(builder, condition, 1));
                bound->type = _place_type(builder, bound->place);
                return _holds_value(builder, bound->place, _range(builder, condition)); // a result's `ok` too (R3)
            }
            if (test == 0)
            {
                return _value(builder, condition);
            }
            bound->pattern = _child(builder, test, 1);
            bound->type = _type(builder, _child(builder, test, 0));
            return _is_at(builder, test, &bound->place);
        }

        // `T(x)` (03 "Conversions"): nothing for the same type, `convert` where every value fits or rounds, and
        // `convert_checked` where one may not.
        // Whether a postfix's suffix with no type recorded at it is its last, so the postfix's type is the suffix's
        // (AQ294): one a selector, an index or a call follows is the checker's gap, an assert, and the build faulted
        // (AQ469), never the following suffix's type, which in release read a vector's tables past their end.
        static bool _suffix_last(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            bool last = _child(builder, node, _count(builder, node) - 1) == arguments;
            PYCO_SCRIPT_ASSERT(last, "a suffix another follows has its type recorded at its arguments (AQ294)");
            if (!last)
            {
                _faulted(builder);
            }
            return last;
        }

        // The type a call's or a conversion's suffix gives in postfix `node`: the one the checker records at its
        // arguments when a method's receiver is that value, no node of its own (005/02 R2), or a selector follows it
        // (AQ294), else the node's when the suffix is its last; TYPE_NONE, the build refused, otherwise.
        static type_t _suffix_type(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            semantic::type_t recorded = semantic::type_of(builder->model, builder->file, arguments);
            if (recorded._value != 0)
            {
                return _lowered(builder->model, builder->ir, recorded);
            }
            return _suffix_last(builder, node, arguments) ? _type(builder, node) : TYPE_NONE;
        }

        // ---- enums (005/03 R3, R9) ----------------------------------------------------------------------------------

        // An integer type's unsigned type of its width.
        static type_t _unsigned_of(type_t type)
        {
            return is_signed(type) ? type_t{type._value + (TYPE_UINT8._value - TYPE_INT8._value)} : type;
        }

        // Whether `value` of the integer `type` lies in `low ..= high`, its canonical bits, as one `bool`: its distance
        // from `low`, modulo the width and unsigned, no more than the range's width, so no comparison is past a bound.
        static value_t _in_range(_builder_t *builder, value_t value, type_t type, uint64_t low, uint64_t high, source::range_t range)
        {
            uint32_t width = bit_width(type);
            uint64_t mask = width == 64 ? UINT64_MAX : (1ull << width) - 1;
            type_t unsigned_type = _unsigned_of(type);
            value_t distance = _binary_operation(builder, opcode_t::wrapping_subtract, value, _constant(builder, type, low), type, range);
            if (!same(unsigned_type, type))
            {
                distance = _unary_operation(builder, opcode_t::wrapping_convert, distance, unsigned_type, range);
            }
            return _binary_operation(builder, opcode_t::less_equal, distance, _constant(builder, unsigned_type, (high - low) & mask), TYPE_BOOL, range);
        }

        // A block that holds only `trap`, reached when `condition` is false, its region a selection's (R4), as an
        // `assert`'s is.
        static void _text_into(_builder_t *builder, _place_t into, semantic::type_t type, _place_t value, source::range_t range);

        // The constant ": " (005/05 R28) as the program's string constant, made once.
        static uint32_t _separator_constant(_builder_t *builder)
        {
            program_t *ir = builder->ir;
            if (ir->_separator != UINT32_MAX)
            {
                return ir->_separator;
            }
            uint32_t first = ir->string_bytes.count;
            _push(builder, &ir->string_bytes, uint8_t{':'});
            _push(builder, &ir->string_bytes, uint8_t{' '});
            _push(builder, &ir->strings, string_constant_t{.first = first, .length = 2});
            uint32_t index = ir->constants.count;
            _push(builder, &ir->constants, structure_constant_t{.type = ir->string_type, .first_leaf = ir->leaves.count, .first_reference = ir->constant_references.count, .reference_count = 0});
            _push(builder, &ir->leaves, uint64_t{ir->strings.count}); // its index plus 1 (rule 1, 06-2b)
            ir->_separator = _stopped(builder) ? UINT32_MAX : index;
            return index;
        }

        // A failing path's trap (005/05 R28): `trap` alone, or with its message made here, where the trap is known to
        // happen: the author's `message` (0 for none), then for a failed result `failed`'s error's text form, after
        // ": " when there is a message, so a trap while it is made is that trap, at its own position.
        static void _trap_with(_builder_t *builder, trap_t trap, source::range_t range, uint32_t message, _place_t failed, semantic::type_t result, _place_t message_place = {})
        {
            bool failure = failed.slot != 0;
            bool messaged = message != 0 || message_place.slot != 0;
            if (!messaged && !failure)
            {
                _terminate(builder, opcode_t::trap, nullptr, 0, 0, static_cast<uint32_t>(trap), range);
                return;
            }
            type_t string = builder->ir->string_type;
            _place_t text = _temporary(builder, string);
            if (message != 0)
            {
                _place_into(builder, message, text);
            }
            else if (message_place.slot != 0)
            {
                _copy(builder, text, message_place, range); // a made function's message, its parameter (006/01 R18)
            }
            else
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &text, 1);
            }
            if (failure && !_stopped(builder) && builder->current != NO_BLOCK)
            {
                if (messaged)
                {
                    _place_t separator = _temporary(builder, string);
                    _emit_places(builder, opcode_t::copy_constant, nullptr, 0, nullptr, 0, _separator_constant(builder), range, &separator, 1);
                    const _place_t pair[2] = {text, separator};
                    _emit_places(builder, opcode_t::string_append, nullptr, 0, nullptr, 0, 0, range, pair, 2);
                }
            }
            // A refusal in the separator stops the builder, whose places then have no type to ask (AQ125's class).
            if (failure && !_stopped(builder) && builder->current != NO_BLOCK)
            {
                // The error, out of the failed case's payload, its field 0 (005/04 R5).
                type_t payload = builder->ir->fields.data[structure(builder->ir, _place_type(builder, failed)).first_field + 1 + semantic::RESULT_FAILED];
                _place_t unpacked = _temporary(builder, payload);
                const _place_t pair[2] = {unpacked, failed};
                _emit_places(builder, opcode_t::unpack_case, nullptr, 0, nullptr, 0, semantic::RESULT_FAILED, range, pair, 2);
                _text_into(builder, text, semantic::result_error(&builder->model->types, result), _field_of(builder, unpacked, 0), range);
            }
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return;
            }
            uint32_t instruction = _emit_places(builder, opcode_t::trap_message, nullptr, 0, nullptr, 0, static_cast<uint32_t>(trap), range, &text, 1);
            PYCO_SCRIPT_UNUSED(instruction);
            builder->current = NO_BLOCK;
        }

        static void _trap_unless(_builder_t *builder, value_t condition, trap_t trap, source::range_t range, uint32_t message = 0, _place_t failed_place = {}, semantic::type_t result = {},
                                 _place_t message_place = {})
        {
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder))
            {
                return;
            }
            uint32_t failed = _new_block(builder, selection, 0);
            uint32_t passed = _new_block(builder, core::at(&builder->function->regions, selection).parent, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &condition, 1, 2, 0, range);
            _edge_to_block(builder, edge, passed, nullptr, 0);
            _edge_to_block(builder, edge == UINT32_MAX ? edge : edge + 1, failed, nullptr, 0);
            _start(builder, failed);
            _trap_with(builder, trap, range, message, failed_place, result, message_place);
            _close_region(builder, selection, passed);
            _start(builder, passed);
        }

        static bool _bits_before(const uint64_t &first, const uint64_t &second, void *user_data)
        {
            bool signed_type = *static_cast<const bool *>(user_data);
            return signed_type ? static_cast<int64_t>(first) < static_cast<int64_t>(second) : first < second;
        }

        // `priority(n)` at run time (07): `conversion_out_of_range` unless some case has `value`, the integer in the
        // enum's underlying type already. A dense set of values is one range check; a sparse one a `switch` whose every
        // case goes on and whose default traps.
        // An enum's cases' values, in its underlying type's order, into `values`; none when the builder stopped.
        static void _case_values(_builder_t *builder, semantic::type_t enumeration, core::array_t<uint64_t> *values)
        {
            const semantic::model_t *model = builder->model;
            semantic::symbol_t symbol = {semantic::enumeration_symbol(&model->types, enumeration)};
            uint32_t cases = semantic::symbol(model, symbol).field_count;
            bool kept = core::resize(values, cases);
            for (uint32_t index = 0; index < cases && kept; index++)
            {
                semantic::value_t held = semantic::symbol(model, {symbol._value + 1 + index}).value;
                PYCO_SCRIPT_ASSERT(held._value != 0, "a case a conversion may give has its value (AQ521)");
                values->data[index] = semantic::constant(model, held).bits;
            }
            bool signed_type = is_signed(_lowered(model, builder->ir, enumeration));
            kept = kept && core::stable_sort(core::view_t<uint64_t>{.data = values->data, .count = values->count}, _bits_before, &signed_type, builder->allocator);
            if (!kept)
            {
                values->count = 0;
                _refused(builder);
            }
        }

        static void _enumeration_check(_builder_t *builder, value_t value, semantic::type_t enumeration, source::range_t range)
        {
            type_t type = _lowered(builder->model, builder->ir, enumeration);
            core::array_t<uint64_t> values = {.allocator = builder->allocator};
            _case_values(builder, enumeration, &values);
            uint32_t cases = values.count;
            if (cases == 0)
            {
                core::destroy(&values);
                return;
            }
            // The values differ (E0703), so they are dense when their span is their count.
            uint64_t span = values.data[cases - 1] - values.data[0];
            if (span == cases - 1)
            {
                _trap_unless(builder, _in_range(builder, value, type, values.data[0], values.data[cases - 1], range), trap_t::conversion_out_of_range, range);
                core::destroy(&values);
                return;
            }
            uint32_t base = builder->scratch.count;
            _push(builder, &builder->scratch, value);
            for (uint32_t index = 0; index < cases; index++)
            {
                _push(builder, &builder->scratch, _constant(builder, type, values.data[index]));
            }
            core::destroy(&values);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder))
            {
                builder->scratch.count = base;
                return;
            }
            uint32_t failed = _new_block(builder, selection, 0);
            uint32_t passed = _new_block(builder, core::at(&builder->function->regions, selection).parent, 0);
            uint32_t edge = _terminate(builder, opcode_t::switch_branch, builder->scratch.data + base, cases + 1, cases + 1, 0, range);
            builder->scratch.count = base;
            for (uint32_t index = 0; index < cases && edge != UINT32_MAX; index++)
            {
                _edge_to_block(builder, edge + index, passed, nullptr, 0);
            }
            _edge_to_block(builder, edge == UINT32_MAX ? edge : edge + cases, failed, nullptr, 0);
            _start(builder, failed);
            _terminate(builder, opcode_t::trap, nullptr, 0, 0, static_cast<uint32_t>(trap_t::conversion_out_of_range), range);
            _close_region(builder, selection, passed);
            _start(builder, passed);
        }

        // The checker's type of a conversion's suffix: the one recorded at its arguments, else the postfix's when the
        // suffix is its last (AQ294); none, the build refused, otherwise.
        static semantic::type_t _suffix_semantic_type(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            semantic::type_t recorded = semantic::type_of(builder->model, builder->file, arguments);
            if (recorded._value != 0)
            {
                return recorded;
            }
            return _suffix_last(builder, node, arguments) ? semantic::type_of(builder->model, builder->file, node) : semantic::type_t{};
        }

        // A number of `from` as one of `to`, trapping where it does not fit (03), the checker's types of the two
        // `written` and `target`.
        static value_t _converted_number(_builder_t *builder, value_t value, type_t from, type_t to, semantic::type_t written, semantic::type_t target, source::range_t range)
        {
            if (!same(from, to))
            {
                opcode_t opcode = converts(opcode_t::convert, from, to) ? opcode_t::convert : opcode_t::convert_checked;
                value = _unary_operation(builder, opcode, value, to, range);
            }
            // An integer to an enum: in its underlying type first, then one of its cases' values (005/03 R3).
            const semantic::type_table_t *types = &builder->model->types;
            target = semantic::representation(types, target);
            if (semantic::is_enumeration(types, target) && !semantic::is_enumeration(types, semantic::representation(types, written)))
            {
                _enumeration_check(builder, value, target, range);
            }
            return value;
        }

        static value_t _conversion(_builder_t *builder, uint32_t node, uint32_t arguments)
        {
            uint32_t argument = _child(builder, arguments, 0);
            value_t value = _value(builder, argument);
            type_t from = _type(builder, argument);
            type_t to = _suffix_type(builder, node, arguments);
            if (_stopped(builder))
            {
                return value;
            }
            return _converted_number(builder, value, from, to, semantic::type_of(builder->model, builder->file, argument), _suffix_semantic_type(builder, node, arguments), _range(builder, node));
        }

        // A node's number computed in a type of its own, then converted to the one it records (03, AQ685).
        PYCO_SCRIPT_NOINLINE static value_t _cast(_builder_t *builder, uint32_t node)
        {
            uint32_t outer = builder->uncast;
            builder->uncast = node;
            type_t from = _type(builder, node);
            value_t value = _value(builder, node);
            builder->uncast = outer;
            if (_stopped(builder))
            {
                return value;
            }
            return _converted_number(builder, value, from, _type(builder, node), semantic::cast_of(builder->model, builder->file, node), semantic::type_of(builder->model, builder->file, node), _range(builder, node));
        }


        // `assert(condition)` (04): a branch to a block that holds only `trap assertion_failed`, at the call (R4).
        PYCO_SCRIPT_NOINLINE static void _assertion(_builder_t *builder, const _built_in_arguments_t &arguments)
        {
            value_t condition = _arguments_value(builder, arguments, 0);
            source::range_t range = _arguments_range(builder, arguments, false);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder))
            {
                return; // the region may not be there to read
            }
            uint32_t failed = _new_block(builder, selection, 0);
            uint32_t passed = _new_block(builder, core::at(&builder->function->regions, selection).parent, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &condition, 1, 2, 0, range);
            _edge_to_block(builder, edge, passed, nullptr, 0);
            _edge_to_block(builder, edge == UINT32_MAX ? edge : edge + 1, failed, nullptr, 0);
            _start(builder, failed);
            bool messaged = _arguments_count(builder, arguments) > 1;
            uint32_t message = messaged && arguments.node != 0 ? _child(builder, arguments.suffix, 1) : 0;
            _trap_with(builder, trap_t::assertion_failed, range, message, _no_place(builder), {}, messaged && arguments.node == 0 ? arguments.places[1] : _no_place(builder));
            _close_region(builder, selection, passed);
            _start(builder, passed);
        }

        static opcode_t _built_in_opcode(semantic::built_in_t built_in, type_t type)
        {
            switch (built_in)
            {
            case semantic::built_in_t::min:
                return opcode_t::minimum;
            case semantic::built_in_t::max:
                return opcode_t::maximum;
            case semantic::built_in_t::clamp:
                return opcode_t::clamp;
            case semantic::built_in_t::abs:
                return is_float(type) ? opcode_t::float_absolute : opcode_t::absolute;
            case semantic::built_in_t::wrapping_add:
                return opcode_t::wrapping_add;
            case semantic::built_in_t::wrapping_sub:
                return opcode_t::wrapping_subtract;
            case semantic::built_in_t::wrapping_mul:
                return opcode_t::wrapping_multiply;
            case semantic::built_in_t::wrapping_neg:
                return opcode_t::wrapping_negate;
            case semantic::built_in_t::saturating_add:
                return opcode_t::saturating_add;
            case semantic::built_in_t::saturating_sub:
                return opcode_t::saturating_subtract;
            case semantic::built_in_t::saturating_mul:
                return opcode_t::saturating_multiply;
            case semantic::built_in_t::saturating_neg:
                return opcode_t::saturating_negate;
            case semantic::built_in_t::rotate_left:
                return opcode_t::rotate_left;
            case semantic::built_in_t::rotate_right:
                return opcode_t::rotate_right;
            case semantic::built_in_t::saturating_convert:
                return opcode_t::saturating_convert;
            case semantic::built_in_t::wrapping_convert:
                return opcode_t::wrapping_convert;
            case semantic::built_in_t::bit_cast:
                return opcode_t::bit_cast;
            case semantic::built_in_t::none:
            case semantic::built_in_t::assertion:
            case semantic::built_in_t::checked_add: // optionals' (005/04), which `_checked` and `_must` build
            case semantic::built_in_t::checked_sub:
            case semantic::built_in_t::checked_mul:
            case semantic::built_in_t::checked_neg:
            case semantic::built_in_t::checked_convert:
            case semantic::built_in_t::must:
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) case semantic::built_in_t::math_##name: // `_math` builds these
#define PYCO_SCRIPT_MATH_CONSTANT(name, float32_bits, float64_bits)
#include "../semantic/math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) case semantic::built_in_t::strings_##name: // `_strings` builds these
#include "../semantic/strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a scalar function");
            return opcode_t::minimum;
        }

        // The deliberate conversions whose result is the type itself (03): any but `checked_convert`.
        static bool _converts_outright(semantic::built_in_t built_in)
        {
            return built_in == semantic::built_in_t::saturating_convert || built_in == semantic::built_in_t::wrapping_convert || built_in == semantic::built_in_t::bit_cast;
        }

        // A built-in scalar function's call, or a scalar's deliberate conversion's (03): an unsigned `abs` is its
        // operand, and a conversion to the same type is the value itself.
        static PYCO_SCRIPT_INLINE value_t _built_in(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            uint32_t count = _arguments_count(builder, arguments);
            value_t operands[3] = {};
            for (uint32_t index = 0; index < count && index < 3; index++)
            {
                operands[index] = _arguments_value(builder, arguments, index);
            }
            type_t type = _arguments_result(builder, arguments);
            if (_stopped(builder))
            {
                return operands[0];
            }
            type_t from = _arguments_type(builder, arguments, 0);
            if ((_converts_outright(built_in) && same(from, type)) || (built_in == semantic::built_in_t::abs && is_integer(type) && !is_signed(type)))
            {
                return operands[0];
            }
            return _operation(builder, _built_in_opcode(built_in, type), operands, count < 3 ? count : 3, type, _arguments_range(builder, arguments, false));
        }

        // A function value made into a temporary of its type (006/01 R1, R5): `function_make` of the function `made`,
        // with its captures' place when it takes them.
        static _place_t _function_make(_builder_t *builder, uint32_t made, type_t type, _place_t captures, source::range_t range)
        {
            const _place_t places[2] = {_temporary(builder, type), captures};
            _emit_places(builder, opcode_t::function_make, nullptr, 0, nullptr, 0, made, range, places, captures.slot != 0 ? 2 : 1);
            return places[0];
        }

        // Where a function value comes from (12, 006/01 R5, R6): a parameter of a function type passed on, its own slot
        // `passed`; or a function's name or an inline function, `made` (UINT32_MAX for neither), its value made where
        // it is consumed, an inline function's captures filled now, where it is written, in 05's order: each captured
        // variable's value, as the enclosing function holds it, into its field of a temporary of the captures' struct.
        struct _function_source_t
        {
            _place_t passed;
            uint32_t made;
            _place_t captures;
        };

        // A function value's own node (006/01 AQ392): parentheses name the value they hold, as the checker reads them;
        // an instance named with its type arguments, `largest[int]`, is its name's, where the checker recorded the
        // instance (plans/006-abstraction 03 R17).
        static uint32_t _held_value(const _builder_t *builder, uint32_t node)
        {
            while (true)
            {
                if (_kind(builder, node) == node_kind_t::parenthesized)
                {
                    node = _child(builder, node, 0);
                    continue;
                }
                // `math.sqrt` and `checked_convert[int8]` keep their own node, where the checker recorded their form
                // (R18, AQ606).
                uint32_t count = _kind(builder, node) == node_kind_t::postfix ? _count(builder, node) : 0;
                if (count < 2 || semantic::symbol(builder->model, _symbol(builder, node)).kind == semantic::symbol_kind_t::built_in_function)
                {
                    return node;
                }
                // Another module's function, `shapes.area` or `shapes.largest[int]`, is its selector's (AQ709).
                uint32_t named = semantic::resolution_of(builder->model, builder->file, _child(builder, node, 1)) == semantic::resolution_t::export_name ? 1 : 0;
                bool argument = count == named + 2 && semantic::resolution_of(builder->model, builder->file, _child(builder, node, named + 1)) == semantic::resolution_t::type_argument;
                if (argument || (named == 1 && count == 2))
                {
                    node = _child(builder, node, named);
                    continue;
                }
                return node;
            }
        }

        static _function_source_t _function_source(_builder_t *builder, uint32_t node)
        {
            node = _held_value(builder, node);
            semantic::symbol_t symbol = _symbol(builder, node);
            const semantic::symbol_row_t &row = semantic::symbol(builder->model, symbol);
            _function_source_t source = {.passed = _no_place(builder), .made = UINT32_MAX, .captures = _no_place(builder)};
            if (row.kind == semantic::symbol_kind_t::built_in_function)
            {
                // A built-in's function made in the form its value's type chose (R18, R22).
                if (!made_function_of(builder->ir, symbol, semantic::type_of(builder->model, builder->file, node), &source.made))
                {
                    source.made = UINT32_MAX;
                    _faulted(builder);
                }
                return source;
            }
            if (row.kind != semantic::symbol_kind_t::function)
            {
                source.passed = _place(builder, node);
                return source;
            }
            if (!has_place(row))
            {
                // The host's, by the program's own (B7).
                if (!made_function_of(builder->ir, symbol, row.type, &source.made))
                {
                    source.made = UINT32_MAX;
                    _faulted(builder);
                }
                return source;
            }
            if (!function_of(builder->ir, symbol, &source.made))
            {
                source.made = UINT32_MAX;
                _faulted(builder);
                return source;
            }
            type_t captures = captures_type(builder->ir, symbol);
            if (!same(captures, TYPE_NONE))
            {
                source::range_t range = _range(builder, node);
                _place_t filled = _temporary(builder, captures);
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &filled, 1);
                for (uint32_t field = 0; field < row.field_count && !_stopped(builder); field++)
                {
                    // The capture's variable, the enclosing function's own or its own capture.
                    semantic::symbol_t variable = semantic::symbol(builder->model, core::at(&builder->model->captures, row.first_field + field)).target;
                    _place_t place = _field_of(builder, filled, field);
                    type_t held = field_type(builder->ir, captures, field);
                    if (is_structure(held))
                    {
                        _copy(builder, place, _name_place(builder, variable), range);
                        continue;
                    }
                    uint32_t at = _variable(builder, variable);
                    _store(builder, place, at == _NO_VARIABLE ? value_t{0} : core::at(&builder->values, at), range);
                }
                source.captures = filled;
            }
            return source;
        }

        // A function value's argument (12, 006/01 R5): a parameter passed on is its own slot; a made one is made after
        // every other argument (`_call`), so its make and its call share a block.
        static void _function_argument(_builder_t *builder, uint32_t node, type_t type)
        {
            _function_source_t source = _function_source(builder, node);
            if (source.made == UINT32_MAX)
            {
                _push(builder, &builder->places, source.passed);
                return;
            }
            _push(builder, &builder->deferred_arguments, _deferred_argument_t{.node = node, .at = builder->places.count, .write_back = UINT32_MAX, .type = type, .source = source.captures, .function_value = true, .made = source.made});
            _push(builder, &builder->places, _no_place(builder));
        }

        // A call of a script function (05): each argument left to right, then the call, then each write-back assigned
        // to its variable or stored into its field (R4). A scalar `&mutable` argument is its variable's value, or its
        // field's, read; a struct argument is a place (005/01 R5): the caller's own for `&` and `&mutable`, and for one
        // by value unless the call may write it, or a host is given it, when it is a temporary copy (07-8); and each
        // struct result goes to a temporary of its own, the call's places the struct parameters' in order, then the
        // results'. Its declared results: the scalars' values consecutive, and the structs' temporaries.
        PYCO_SCRIPT_NOINLINE static _values_t _call(_builder_t *builder, source::range_t range, uint32_t callee, uint32_t arguments, const _receiver_t *receiver)
        {
            // A declaration's slot for the one struct result, taken before anything is built, the function value and
            // the arguments, so no call among them has it (AQ82, AQ545).
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            // A function's call, or a call through a function value, a parameter's of a function type (006/01 R14):
            // the value's slot read first, the call by the value's signature.
            uint32_t index = 0;
            _place_t through = _no_place(builder);
            const semantic::symbol_kind_t callee_kind = semantic::symbol(builder->model, _symbol(builder, callee)).kind;
            // A function or a method of the host's, by its row among the program's (007-boundary 02 B2).
            const bool hosts = (callee_kind == semantic::symbol_kind_t::function || callee_kind == semantic::symbol_kind_t::method) && !has_place(semantic::symbol(builder->model, _symbol(builder, callee)));
            // A member's call (006/02 R12): through the interface value, its receiver, by the member's signature, which
            // holds no receiver, its index among its interface's members the immediate.
            const bool member = receiver != nullptr && !same(receiver->interface, TYPE_NONE);
            if (member)
            {
                semantic::symbol_t named = _symbol(builder, callee);
                index = named._value - semantic::symbol(builder->model, named).target._value - 1;
                if (!is_interface(builder->ir, receiver->interface) || index >= structure(builder->ir, receiver->interface).member_count)
                {
                    _faulted(builder); // nothing a compiled program holds
                    return {{0}, 0, 0, nullptr};
                }
            }
            else if (hosts)
            {
                const uint32_t *found = core::find(&builder->ir->_by_host, _symbol(builder, callee)._value);
                if (found == nullptr)
                {
                    _faulted(builder); // nothing a compiled program holds
                    return {{0}, 0, 0, nullptr};
                }
                index = *found;
            }
            else if (callee_kind == semantic::symbol_kind_t::function || callee_kind == semantic::symbol_kind_t::method)
            {
                if (!function_of(builder->ir, _symbol(builder, callee), &index))
                {
                    _faulted(builder);
                    return {{0}, 0, 0, nullptr};
                }
            }
            else
            {
                through = _place(builder, callee);
                type_t value = through.slot == 0 ? TYPE_NONE : _place_type(builder, through);
                if (!is_function_value(builder->ir, value))
                {
                    _faulted(builder); // nothing a compiled program holds
                    return {{0}, 0, 0, nullptr};
                }
                index = function_value_signature(builder->ir, value);
            }
            const signature_t signature = member              ? core::at(&builder->ir->signatures, interface_member(builder->ir, receiver->interface, index).signature)
                                          : through.slot != 0 ? core::at(&builder->ir->signatures, index)
                                          : hosts             ? core::at(&builder->ir->host_functions, index).signature
                                                              : core::at(&builder->ir->functions, index).signature;
            const type_t *types = builder->ir->types.data + signature.first_type;
            const semantic::parameter_mode_t *modes = builder->ir->modes.data + signature.first_mode;
            uint32_t base = builder->scratch.count;
            uint32_t variables = builder->write_backs.count;
            uint32_t places = builder->places.count;
            uint32_t typed = builder->call_types.count;
            uint32_t count = _count(builder, arguments);
            // A method's receiver is its parameter 0 (005/02 R2), read before the arguments: a struct's place by
            // address, or a scalar's value, its write-back the first, since it is the first parameter. One through an
            // element is the first deferred argument (AQ207).
            uint32_t skipped = receiver && !member ? 1 : 0;
            const bool receiver_written = receiver && (member ? interface_member(builder->ir, receiver->interface, index).is_mutable : modes[0] == semantic::parameter_mode_t::mutable_reference);
            uint32_t deferred = builder->deferred_arguments.count;
            uint32_t deferred_indexes = builder->deferred_indexes.count;
            if (through.slot != 0)
            {
                _push(builder, &builder->places, through);
            }
            if (receiver && receiver->deferred)
            {
                bool record = !receiver->scalar;
                _push(builder, &builder->deferred_arguments,
                      _deferred_argument_t{.node = receiver->node, .end = receiver->end, .first_index = builder->deferred_indexes.count, .record = record,
                                           .writable = receiver->writable, .chain = receiver->chain, .at = record ? builder->places.count : builder->scratch.count, .write_back = receiver->written_back ? builder->write_backs.count : UINT32_MAX,
                                           .type = member ? receiver->interface : types[0]});
                if (receiver->chain == nullptr && !_path_indexes(builder, receiver->node, receiver->end, &builder->deferred_indexes)) // a chain's are evaluated already
                {
                    return {{0}, 0, 0, nullptr};
                }
                if (record)
                {
                    _push(builder, &builder->places, _no_place(builder));
                }
                else
                {
                    _push(builder, &builder->scratch, value_t{0});
                    if (receiver->written_back)
                    {
                        _push(builder, &builder->write_backs, _NO_VARIABLE);
                        _push(builder, &builder->write_back_places, _no_place(builder));
                        _push(builder, &builder->write_back_elements, _element_store_t{});
                    }
                }
            }
            else if (receiver && !receiver->scalar)
            {
                _push(builder, &builder->places, receiver->place);
            }
            else if (receiver)
            {
                _push(builder, &builder->scratch, receiver->value);
                if (receiver->written_back)
                {
                    _push(builder, &builder->write_backs, receiver->variable);
                    _push(builder, &builder->write_back_places, receiver->field);
                    _push(builder, &builder->write_back_elements, _element_store_t{});
                }
            }
            for (uint32_t written_index = 0; written_index < count && written_index + skipped < signature.parameter_count && !_stopped(builder); written_index++)
            {
                uint32_t argument = written_index + skipped;
                uint32_t written = _child(builder, arguments, written_index);
                uint32_t path = _argument_node(builder, written);
                if (is_span(builder->ir, types[argument]))
                {
                    // A span's argument (11, 005/07 R11, R23): its source's place, or its path's indexes when it goes
                    // through an element, and a slice's bounds, now, in order; the span made last, after every
                    // argument, as an element argument's reference is (06 R4.4), so it binds its source for the call.
                    uint32_t end = _kind(builder, path) == node_kind_t::postfix ? _count(builder, path) : 0;
                    bool sliced = end > 1 && _kind(builder, _child(builder, path, end - 1)) == node_kind_t::slice;
                    uint32_t source_end = sliced ? end - 1 : end;
                    bool deep = source_end > 1 && _element_path(builder, path, source_end);
                    bool mutable_reference = modes[argument] == semantic::parameter_mode_t::mutable_reference;
                    _deferred_argument_t made = {.node = path, .end = source_end, .first_index = builder->deferred_indexes.count, .record = true, .writable = mutable_reference, .at = builder->places.count,
                                                 .write_back = UINT32_MAX, .type = types[argument], .span = true, .sliced = sliced, .through = deep, .source = _no_place(builder), .bounds = {}};
                    if (deep && !_path_indexes(builder, path, source_end, &builder->deferred_indexes))
                    {
                        return {{0}, 0, 0, nullptr};
                    }
                    if (!deep)
                    {
                        made.source = sliced ? _prefix_place(builder, path, source_end, _type(builder, _child(builder, path, end - 1))) : _place(builder, path);
                        made.source = _by_reference(builder, path, source_end, made.source, receiver_written || _written_beside(builder, arguments, written_index + 1), _range(builder, path));
                    }
                    if (sliced)
                    {
                        _wide_bounds(builder, _child(builder, path, end - 1), _range(builder, path), made.bounds);
                    }
                    _push(builder, &builder->deferred_arguments, made);
                    _push(builder, &builder->places, _no_place(builder));
                    continue;
                }
                if (is_function_value(builder->ir, types[argument]))
                {
                    _function_argument(builder, path, types[argument]);
                    continue;
                }
                // One that converts, to an optional, a result or an interface, is a value made anew, no element's
                // place.
                const bool converted = _wraps(builder, path) || _converts(builder, path);
                bool element = modes[argument] != semantic::parameter_mode_t::value && !converted && _kind(builder, path) == node_kind_t::postfix && _element_path(builder, path, _count(builder, path));
                if (element)
                {
                    // An element by reference (06 R4.4): its indexes now, in order, its reference, or a scalar's value,
                    // after every argument.
                    bool record = is_structure(types[argument]);
                    bool mutable_reference = modes[argument] == semantic::parameter_mode_t::mutable_reference;
                    _push(builder, &builder->deferred_arguments,
                          _deferred_argument_t{.node = path, .end = _count(builder, path), .first_index = builder->deferred_indexes.count, .record = record, .writable = mutable_reference,
                                               .at = record ? builder->places.count : builder->scratch.count, .write_back = !record && mutable_reference ? builder->write_backs.count : UINT32_MAX, .type = types[argument]});
                    if (!_path_indexes(builder, path, _count(builder, path), &builder->deferred_indexes))
                    {
                        return {{0}, 0, 0, nullptr};
                    }
                    if (record)
                    {
                        _push(builder, &builder->places, _no_place(builder));
                        continue;
                    }
                    _push(builder, &builder->scratch, value_t{0});
                    if (mutable_reference)
                    {
                        _push(builder, &builder->write_backs, _NO_VARIABLE);
                        _push(builder, &builder->write_back_places, _no_place(builder));
                        _push(builder, &builder->write_back_elements, _element_store_t{});
                    }
                    continue;
                }
                if (is_structure(types[argument]))
                {
                    _place_t place = _place(builder, path);
                    if (modes[argument] == semantic::parameter_mode_t::value && !hosts)
                    {
                        // No callee writes its parameter, so it reads the value where it stands (07-8), but for one
                        // that the call may write meanwhile, by another argument or its receiver.
                        place = receiver_written || _may_change(builder, path, _whole_end(builder, path), arguments) ? _kept(builder, place, types[argument], _range(builder, written)) : place;
                    }
                    else if (modes[argument] == semantic::parameter_mode_t::value)
                    {
                        _place_t copy = _temporary(builder, types[argument]);
                        _copy(builder, copy, place, _range(builder, written));
                        place = copy;
                    }
                    else
                    {
                        place = _by_reference(builder, path, _kind(builder, path) == node_kind_t::postfix ? _count(builder, path) : 0, place, receiver_written || _written_beside(builder, arguments, written_index + 1), _range(builder, path));
                    }
                    _push(builder, &builder->places, place);
                    continue;
                }
                value_t value = {0};
                if (_kind(builder, written) == node_kind_t::mutable_argument)
                {
                    uint32_t inner = _child(builder, written, 0);
                    uint32_t variable = _variable(builder, _symbol(builder, inner));
                    _place_t field = _no_place(builder);
                    if (_kind(builder, inner) == node_kind_t::postfix)
                    {
                        field = _place(builder, inner);
                        value = _load(builder, field, types[argument], _range(builder, inner));
                    }
                    else
                    {
                        value = variable == _NO_VARIABLE ? value_t{0} : _variable_value(builder, variable);
                    }
                    _push(builder, &builder->write_backs, variable);
                    _push(builder, &builder->write_back_places, field);
                    _push(builder, &builder->write_back_elements, _element_store_t{});
                }
                else
                {
                    value = _value(builder, written);
                }
                _push(builder, &builder->scratch, value);
            }
            // The element arguments' references and values, in order, after every argument (06 R4.4): a record's bound,
            // for writing to a `&mutable` parameter; a scalar's loaded, a `&mutable` one's stored back after the call.
            for (uint32_t at = deferred; at < builder->deferred_arguments.count && !_stopped(builder); at++)
            {
                const _deferred_argument_t made = core::at(&builder->deferred_arguments, at);
                const value_t *indexes = builder->deferred_indexes.data + made.first_index;
                if (made.function_value)
                {
                    continue; // made below, after every other
                }
                uint32_t outer = made.record && !made.writable ? _shared_writes(builder, deferred, made) : 0;
                if (made.span)
                {
                    // The span made into a temporary from its source, writable for a `&mutable` parameter (its
                    // array made its own), binding its source for the call (R23); a part of it sliced from that span
                    // into another, the first consumed by the slice as a call would consume it (R27), since a slice
                    // reads a span alone.
                    _place_t spanned[2] = {_temporary(builder, made.type), made.through ? _written_place(builder, made.node, made.end, indexes, made.writable, false, outer) : made.source};
                    source::range_t span_range = _range(builder, made.node);
                    _emit_places(builder, opcode_t::span_make, nullptr, 0, nullptr, 0, made.writable ? 1 : 0, span_range, spanned, 2);
                    if (made.sliced)
                    {
                        _place_t sliced[2] = {_temporary(builder, made.type), spanned[0]};
                        _emit_places(builder, opcode_t::span_slice, made.bounds, 2, nullptr, 0, made.writable ? 1 : 0, span_range, sliced, 2);
                        spanned[0] = sliced[0];
                    }
                    core::at(&builder->places, made.at) = spanned[0];
                    continue;
                }
                if (made.record)
                {
                    core::at(&builder->places, made.at) = made.chain != nullptr ? _chain_receiver(builder, *made.chain, made.end, made.writable, outer)
                                                                                : _written_place(builder, made.node, made.end, indexes, made.writable, false, outer);
                    continue;
                }
                uint32_t last = _child(builder, made.node, made.end - 1);
                source::range_t reached = _range(builder, made.node);
                if (_kind(builder, last) == node_kind_t::bracket)
                {
                    uint32_t before = 0;
                    for (uint32_t step = 1; step + 1 < made.end; step++)
                    {
                        before += _kind(builder, _child(builder, made.node, step)) == node_kind_t::bracket ? 1 : 0;
                    }
                    // A scalar element of an array, a fixed array or a span (AQ267: a span's by its own rows, read
                    // through the span parameter that holds it).
                    _place_t array = _written_place(builder, made.node, made.end - 1, indexes, made.writable);
                    bool fixed = is_fixed(builder->ir, _place_type(builder, array));
                    bool span = is_span(builder->ir, _place_type(builder, array));
                    type_t element = made.type;
                    opcode_t load = span ? opcode_t::span_load : fixed ? opcode_t::fixed_load : opcode_t::array_load;
                    uint32_t instruction = _emit_places(builder, load, &indexes[before], 1, &element, 1, 0, reached, &array, 1);
                    core::at(&builder->scratch, made.at) = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                    if (made.write_back != UINT32_MAX)
                    {
                        core::at(&builder->write_back_elements, made.write_back) = {.array = array, .index = indexes[before], .fixed = fixed, .span = span};
                    }
                    continue;
                }
                _place_t field = _written_place(builder, made.node, made.end, indexes, made.writable);
                core::at(&builder->scratch, made.at) = _load(builder, field, made.type, reached);
                if (made.write_back != UINT32_MAX)
                {
                    core::at(&builder->write_back_places, made.write_back) = field;
                }
            }
            // The function values, each made last into a temporary, so nothing between its make and the call can leave
            // the block (006/01 R5: a made value is consumed in its block).
            for (uint32_t at = deferred; at < builder->deferred_arguments.count && !_stopped(builder); at++)
            {
                const _deferred_argument_t made = core::at(&builder->deferred_arguments, at);
                if (made.function_value)
                {
                    core::at(&builder->places, made.at) = _function_make(builder, made.made, made.type, made.source, _range(builder, made.node));
                }
            }
            builder->deferred_arguments.count = deferred;
            builder->deferred_indexes.count = deferred_indexes;
            // The results: the scalars' types, then the write-backs', and a temporary for each struct's.
            uint32_t declared = signature.result_count - signature.write_back_count;
            uint32_t scalars = 0;
            uint32_t structures = 0;
            for (uint32_t result = 0; result < declared; result++)
            {
                structures += is_structure(types[signature.parameter_count + result]) ? 1 : 0;
            }
            bool directed = destination.slot != 0 && structures == 1;
            uint32_t first_slot = directed ? destination.slot : builder->function->slots.count;
            for (uint32_t result = 0; result < signature.result_count && !_stopped(builder); result++)
            {
                type_t type = types[signature.parameter_count + result];
                if (result < declared && is_structure(type))
                {
                    _push(builder, &builder->places, directed ? destination : _temporary(builder, type));
                    continue;
                }
                _push(builder, &builder->call_types, type);
                scalars += result < declared ? 1 : 0;
            }
            uint32_t instruction = UINT32_MAX;
            if (!_stopped(builder))
            {
                opcode_t opcode = member              ? (interface_member(builder->ir, receiver->interface, index).is_mutable ? opcode_t::member_call_mutable : opcode_t::member_call)
                                  : through.slot != 0 ? opcode_t::call_indirect
                                  : hosts             ? opcode_t::host_call
                                                      : opcode_t::call;
                instruction = _emit_places(builder, opcode, builder->scratch.data + base, builder->scratch.count - base, builder->call_types.data + typed, builder->call_types.count - typed, index, range,
                                           builder->places.data + places, builder->places.count - places);
            }
            builder->scratch.count = base;
            builder->places.count = places;
            builder->call_types.count = typed;
            if (instruction == UINT32_MAX)
            {
                builder->write_backs.count = variables;
                builder->write_back_places.count = variables;
                builder->write_back_elements.count = variables;
                return {{0}, 0, 0, nullptr};
            }
            uint32_t first = core::at(&builder->function->instructions, instruction).first_result;
            for (uint32_t write_back = 0; variables + write_back < builder->write_backs.count; write_back++)
            {
                uint32_t variable = core::at(&builder->write_backs, variables + write_back);
                _place_t field = core::at(&builder->write_back_places, variables + write_back);
                _element_store_t element = core::at(&builder->write_back_elements, variables + write_back);
                value_t written = {first + scalars + write_back};
                if (element.array.slot != 0)
                {
                    value_t operands[2] = {element.index, written};
                    opcode_t store = element.span ? opcode_t::span_store : element.fixed ? opcode_t::fixed_store : opcode_t::array_store;
                    _emit_places(builder, store, operands, 2, nullptr, 0, 0, range, &element.array, 1);
                }
                else if (field.slot != 0)
                {
                    _store(builder, field, written, range);
                }
                else if (variable != _NO_VARIABLE)
                {
                    _set_variable(builder, variable, written, range);
                }
            }
            builder->write_backs.count = variables;
            builder->write_back_places.count = variables;
            builder->write_back_elements.count = variables;
            return {{first}, declared, first_slot, types + signature.parameter_count};
        }

        // A postfix's values, its suffixes before `end` read: a call's declared results, or one value. A call's range
        // reaches its arguments' end, so a field read after it is no part of it.
        static void _place_into(_builder_t *builder, uint32_t node, _place_t destination);

        // `shape.circle(2.0)` (07, 005/03 R9), its case recorded at the selector before its payload's values: the
        // values into a temporary of the case's payload, zeroed whole first, field by field in order, then the enum's
        // temporary, or a declaration's slot, written whole by `make_case` from it, every other case's payload zero
        // (C6). The declaration's slot is the case's, taken before its values, so no call among them has it (AQ82;
        // 005/04-1: a call's struct in a payload was given it, a slot of the enum's type).
        PYCO_SCRIPT_NOINLINE static _values_t _case_value(_builder_t *builder, uint32_t node, uint32_t end)
        {
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            semantic::symbol_t member = _symbol(builder, _child(builder, node, end - 2));
            uint32_t arguments = _child(builder, node, end - 1);
            // Its enum's type, not the postfix's: a method may follow, `shape.circle(2.0).area()`.
            type_t type = _lowered(builder->model, builder->ir, semantic::symbol(builder->model, semantic::symbol(builder->model, member).target).type);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            if (_stopped(builder) || !is_structure(type))
            {
                return {{0}, 0, 0, nullptr};
            }
            uint32_t which = member._value - semantic::symbol(builder->model, member).target._value - 1;
            const structure_t &enumeration = structure(builder->ir, type);
            type_t payload = builder->ir->fields.data[enumeration.first_field + 1 + which];
            _place_t fields = _temporary(builder, payload);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &fields, 1); // its whole write
            for (uint32_t index = 0; index < _count(builder, arguments) && !_stopped(builder) && builder->current != NO_BLOCK; index++)
            {
                uint32_t argument = _child(builder, arguments, index);
                _place_t field = _field_of(builder, fields, index);
                if (is_structure(field_type(builder->ir, payload, index)))
                {
                    _place_into(builder, argument, field);
                }
                else
                {
                    _store(builder, field, _value(builder, argument), _range(builder, argument));
                }
            }
            _place_t made = destination.slot != 0 ? destination : _temporary(builder, type);
            const _place_t places[2] = {made, fields};
            _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, which, range, places, 2);
            return {{0}, 1, made.slot, nullptr};
        }

        // ---- optionals (005/04) -------------------------------------------------------------------------------------

        static void _return_out(_builder_t *builder, uint32_t base, source::range_t range);

        // Whether a postfix's suffixes before `end` end in a `?.` step: its selector, or its method's arguments.
        static bool _ends_in_step(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            uint32_t last = _child(builder, node, end - 1);
            return _is_optional_step(builder, last) || (end >= 3 && _kind(builder, last) == node_kind_t::arguments && _is_optional_step(builder, _child(builder, node, end - 2)));
        }

        // Whether the checker wrapped a node's `T` where a `?T` is expected (R2), and it is not the one being built as
        // its own value.
        static bool _wraps(const _builder_t *builder, uint32_t node)
        {
            return node != builder->unwrapped && semantic::wrapped_of(builder->model, builder->file, node)._value != semantic::TYPE_NONE._value;
        }

        // Whether the checker converted a node's value to an interface (006/02 R19), and it is not the one being built
        // as its own value. A node also wrapped is wrapped first, the conversion inside the wrapping.
        static bool _converts(const _builder_t *builder, uint32_t node)
        {
            return node != builder->unconverted && (node == builder->unwrapped || !_wraps(builder, node)) &&
                   semantic::converted_of(builder->model, builder->file, node).type._value != semantic::TYPE_NONE._value;
        }

        // A converted node's interface value made into `destination` (006/02 R2, R3, R12): its value built as its own
        // type's, a struct's in a place and a scalar's as a value, its constant when the checker folded it, then
        // `interface_make` of it by the table of its type for the interface, which writes the slot whole.
        PYCO_SCRIPT_NOINLINE static void _converted_into(_builder_t *builder, uint32_t node, _place_t destination)
        {
            source::range_t range = _range(builder, node);
            semantic::converted_t held = semantic::converted_of(builder->model, builder->file, node);
            type_t own = _lowered(builder->model, builder->ir, held.type);
            const uint32_t *table = core::find(&builder->ir->_by_table, uint64_t{held.interface._value} << 32 | held.type._value);
            if (table == nullptr)
            {
                _faulted(builder); // no table for the pair
                return;
            }
            uint32_t outer = builder->unconverted;
            builder->unconverted = node;
            if (is_structure(own) && is_interface(builder->ir, own))
            {
                // A distinct type of an interface, held in its struct of it alone (R21): the value copied into a
                // temporary of that struct, which the make copies.
                const uint32_t *wrap = core::find(&builder->ir->_by_wrap, own._value);
                _place_t place = _place(builder, node);
                builder->unconverted = outer;
                if (wrap == nullptr)
                {
                    _faulted(builder); // no struct for it
                    return;
                }
                _place_t wrapped = _temporary(builder, {*wrap});
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &wrapped, 1);
                _copy(builder, _field_of(builder, wrapped, 0), place, range);
                const _place_t places[2] = {destination, wrapped};
                _emit_places(builder, opcode_t::interface_make, nullptr, 0, nullptr, 0, *table, range, places, 2);
                return;
            }
            if (is_structure(own))
            {
                _place_t place = held.value._value != 0 ? _constant_place(builder, own, held.value, range) : _place(builder, node);
                const _place_t places[2] = {destination, place};
                builder->unconverted = outer;
                _emit_places(builder, opcode_t::interface_make, nullptr, 0, nullptr, 0, *table, range, places, 2);
                return;
            }
            value_t value = held.value._value != 0 ? _model_constant(builder, held.value) : _value(builder, node);
            builder->unconverted = outer;
            _emit_places(builder, opcode_t::interface_make_value, &value, 1, nullptr, 0, *table, range, &destination, 1);
        }

        // The type a place reaches through its path.
        static type_t _place_type(const _builder_t *builder, _place_t place)
        {
            if (place.slot == 0 || _stopped(builder))
            {
                return TYPE_NONE;
            }
            type_t type = core::at(&builder->function->slots, place.slot).type;
            for (uint32_t at = 0; at < place.count && is_structure(type); at++)
            {
                type = field_type(builder->ir, type, core::at(&builder->path, place.first + at));
            }
            return type;
        }

        // The checker's optional of a checker type, as the IR's: the type itself when it is an optional, since a `?.`
        // step's result is never nested further (08).
        static type_t _optional_of(const _builder_t *builder, semantic::type_t type)
        {
            if (semantic::is_step_optional(&builder->model->types, type))
            {
                return _lowered(builder->model, builder->ir, type);
            }
            const uint32_t *found = core::find(&builder->ir->_by_optional, type._value);
            return found ? type_t{*found} : TYPE_NONE;
        }

        // An optional's presence, a `bool` loaded at [1], and its value's place at [0], read in place, as only a read
        // may (R5).
        static value_t _presence(_builder_t *builder, _place_t optional, source::range_t range)
        {
            return _load(builder, _field_of(builder, optional, OPTIONAL_PRESENCE), TYPE_BOOL, range);
        }

        static _place_t _optional_value(_builder_t *builder, _place_t optional)
        {
            return _field_of(builder, _field_of(builder, optional, OPTIONAL_PAYLOAD), 0);
        }

        // Whether a place's type is a result's, an enum of `ok` and `failed` (005/04 R5).
        static bool _is_result_type(const _builder_t *builder, type_t type)
        {
            return is_result(builder->ir, type);
        }

        // Whether an optional holds a value, its presence, or a result is `ok`, its tag 0 (005/04 R3), as one `bool`.
        static value_t _holds_value(_builder_t *builder, _place_t place, source::range_t range)
        {
            if (_is_result_type(builder, _place_type(builder, place)))
            {
                value_t tag = _load(builder, _field_of(builder, place, 0), TYPE_UINT32, range);
                return _binary_operation(builder, opcode_t::equal, tag, _constant(builder, TYPE_UINT32, semantic::RESULT_OK), TYPE_BOOL, range);
            }
            return _load(builder, _field_of(builder, place, OPTIONAL_PRESENCE), TYPE_BOOL, range);
        }

        // What an `if :=` or a guard binds from (005/04 R3): an optional's value, read in place, or a result's `ok`
        // payload, unpacked into a temporary, since nothing is addressed within an enum (R9), its success values its
        // fields; `*fields` says which.
        static _place_t _taken_from(_builder_t *builder, _place_t place, source::range_t range, bool *fields)
        {
            type_t type = _place_type(builder, place);
            *fields = _is_result_type(builder, type);
            if (!*fields)
            {
                return _optional_value(builder, place);
            }
            type_t payload = builder->ir->fields.data[structure(builder->ir, type).first_field + 1 + semantic::RESULT_OK];
            _place_t unpacked = _temporary(builder, payload);
            if (_stopped(builder))
            {
                return _no_place(builder); // the temporary refused, so no slot to read a type from (AQ125)
            }
            const _place_t places[2] = {unpacked, place};
            _emit_places(builder, opcode_t::unpack_case, nullptr, 0, nullptr, 0, semantic::RESULT_OK, range, places, 2);
            return unpacked;
        }

        // What `??`, `try` and `must` give from an optional or a result whose value is there (R3): the value's place,
        // a result's one success value its `ok` payload's field 0, or with `*several`, the payload, whose fields are
        // its success values.
        static _place_t _held_place(_builder_t *builder, _place_t place, source::range_t range, bool *several)
        {
            bool fields = false;
            _place_t taken = _taken_from(builder, place, range, &fields);
            *several = false;
            if (_stopped(builder) || taken.slot == 0)
            {
                return _no_place(builder); // a refusal there leaves no place to ask its type (AQ125)
            }
            *several = fields && structure(builder->ir, _place_type(builder, taken)).field_count > 1;
            return fields && !*several ? _field_of(builder, taken, 0) : taken;
        }

        // A result's several success values (R3) from its `ok` payload, laid out as a call's results are: its scalars
        // loaded in order, so consecutive values, then its structs copied in order into consecutive temporaries.
        static _values_t _payload_values(_builder_t *builder, _place_t payload, source::range_t range)
        {
            if (_stopped(builder) || payload.slot == 0)
            {
                return {{0}, 0, 0, nullptr};
            }
            const structure_t row = structure(builder->ir, _place_type(builder, payload));
            const type_t *types = builder->ir->fields.data + row.first_field;
            value_t first = {0};
            for (uint32_t index = 0; index < row.field_count; index++)
            {
                if (!is_structure(types[index]))
                {
                    value_t loaded = _load(builder, _field_of(builder, payload, index), types[index], range);
                    first = first._value == 0 ? loaded : first;
                }
            }
            uint32_t first_slot = 0;
            for (uint32_t index = 0; index < row.field_count; index++)
            {
                if (is_structure(types[index]))
                {
                    _place_t copy = _temporary(builder, types[index]);
                    first_slot = first_slot == 0 ? copy.slot : first_slot;
                    _copy(builder, copy, _field_of(builder, payload, index), range);
                }
            }
            return {first, row.field_count, first_slot, types};
        }

        // The optional at `into`, of `type`, made present (R5): its `some` payload a temporary, zeroed whole, its value
        // a scalar's `value` stored or the struct at `source` copied into it, then `make_case` of case 1 from it.
        static void _make_some(_builder_t *builder, _place_t into, type_t type, value_t value, _place_t source, source::range_t range)
        {
            if (!is_optional(builder->ir, type))
            {
                _faulted(builder); // nothing a compiled program holds
                return;
            }
            type_t payload = optional_payload(type);
            _place_t some = _temporary(builder, payload);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &some, 1);
            _place_t field = _field_of(builder, some, 0);
            if (is_structure(field_type(builder->ir, payload, 0)))
            {
                _copy(builder, field, source, range);
            }
            else
            {
                _store(builder, field, value, range);
            }
            const _place_t places[2] = {into, {.slot = some.slot, .first = builder->path.count, .count = 0}};
            _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, OPTIONAL_SOME, range, places, 2);
        }

        // A `T` where a `?T` is expected (R2), into `destination`: built as a `T` straight into the field of its
        // `some` payload, zeroed whole first, then made present. A constant's wrapping is its constant.
        static void _wrapped_into(_builder_t *builder, uint32_t node, _place_t destination)
        {
            source::range_t range = _range(builder, node);
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, node);
            if (folded._value != 0)
            {
                _value_into(builder, folded, destination, range);
                return;
            }
            type_t type = _type(builder, node);
            bool result = is_structure(type) && structure(builder->ir, type).kind == structure_kind_t::enumeration;
            if (!is_optional(builder->ir, type) && !result)
            {
                _faulted(builder); // nothing a compiled program holds
                return;
            }
            // An optional's `some` payload, or a result's `ok` payload, case 0, its one success value (005/04 R2).
            type_t payload = result ? builder->ir->fields.data[structure(builder->ir, type).first_field + 1 + semantic::RESULT_OK] : optional_payload(type);
            _place_t some = _temporary(builder, payload);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &some, 1);
            uint32_t outer = builder->unwrapped;
            builder->unwrapped = node;
            _place_t field = _field_of(builder, some, 0);
            if (is_structure(field_type(builder->ir, payload, 0)))
            {
                _place_into(builder, node, field);
            }
            else
            {
                _store(builder, field, _value(builder, node), range);
            }
            builder->unwrapped = outer;
            const _place_t places[2] = {destination, {.slot = some.slot, .first = builder->path.count, .count = 0}};
            _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, result ? static_cast<uint32_t>(semantic::RESULT_OK) : OPTIONAL_SOME, range, places, 2);
        }

        // `a ?? b ?? c` (08), one list left to right (U6): each optional's presence, or result's `ok`, tested in turn,
        // the first present one's value taken, else the last operand's, each evaluated only when needed and every one
        // jumping to the merge: a scalar's as the merge's value, a struct's copied into `into`.
        PYCO_SCRIPT_NOINLINE static value_t _fallback(_builder_t *builder, uint32_t node, const _place_t *into)
        {
            uint32_t count = _count(builder, node);
            _range_t variables = _written(builder, node);
            type_t type = _type(builder, node);
            if (into)
            {
                _before_ways(builder, *into, _range(builder, node));
            }
            uint32_t merge = _join(builder, builder->region, variables, into ? 0 : 1, into ? TYPE_NONE : type, 0);
            uint32_t selection = UINT32_MAX;
            for (uint32_t index = 0; index + 1 < count && !_stopped(builder) && builder->current != NO_BLOCK; index++)
            {
                source::range_t range = _token_range(builder, syntax::operator_token(builder->tree, node, index + 1));
                _place_t optional = _place(builder, _child(builder, node, index));
                value_t present = _holds_value(builder, optional, range); // a result's `ok` too (R3)
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                uint32_t otherwise = _join(builder, selection, variables, 0, TYPE_NONE, 0);
                _branch(builder, present, otherwise, false, value_t{0}, range);
                bool several = false; // never, by E0811
                _place_t value = _held_place(builder, optional, range, &several);
                value_t taken = {0};
                if (into)
                {
                    _copy(builder, *into, value, range);
                }
                else
                {
                    taken = _load(builder, value, type, range);
                }
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
                _edge_to_join(builder, edge, merge, taken);
                _start_join(builder, otherwise);
            }
            uint32_t last = _child(builder, node, count - 1);
            value_t taken = {0};
            if (into)
            {
                _place_into(builder, last, *into);
            }
            else
            {
                taken = _value(builder, last);
            }
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, last));
            _edge_to_join(builder, edge, merge, taken);
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (!_start_join(builder, merge))
            {
                return {0};
            }
            if (selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return into ? value_t{0} : builder->extra;
        }

        // A built-in method's argument as its operation takes it: a scalar's value, or a record's place.
        struct _method_operand_t
        {
            value_t value;
            _place_t place;
        };

        static _values_t _method_operation(_builder_t *builder, semantic::resolution_t resolution, type_t collection, _place_t receiver, const _method_operand_t *arguments, _place_t destination,
                                           type_t made, source::range_t range);
        // A built-in method's receiver when it is a `?.` step's value (AQ142, AQ614): `place`, where it stands, or with
        // `chain`, one found once the method's arguments are evaluated. Neither, the postfix before the method's.
        struct _given_t
        {
            _place_t place;
            const _chain_t *chain;
        };

        static _values_t _string_method(_builder_t *builder, uint32_t node, uint32_t end, bool length, const _given_t &given);
        static _values_t _string_search(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given);
        static _values_t _string_split(_builder_t *builder, uint32_t node, uint32_t end, const _given_t &given);

        // A string method's result type, as the checker gives it, `find`'s value's (its `?int` a `?.` step's own), and
        // `split`'s the type the checker recorded at its `arguments`.
        static semantic::type_t _string_method_result(const _builder_t *builder, semantic::resolution_t resolution, uint32_t arguments)
        {
            switch (resolution)
            {
            case semantic::resolution_t::string_split:
                return semantic::type_of(builder->model, builder->file, arguments);
            case semantic::resolution_t::string_length:
            case semantic::resolution_t::string_find:
                return semantic::TYPE_INT32;
            case semantic::resolution_t::string_byte:
                return semantic::TYPE_UINT8;
            case semantic::resolution_t::string_trim:
                return semantic::TYPE_STRING;
            default:
                return semantic::TYPE_BOOL;
            }
        }

        static _values_t _array_method(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given);
        static _values_t _map_method(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given);

        // An array's or a map's method's result type, as the checker gives it (09), TYPE_NONE for none: of the
        // collection it recorded at the selector, or for `keys` and `values` at the arguments.
        static semantic::type_t _container_method_result(const _builder_t *builder, semantic::resolution_t resolution, uint32_t selector, uint32_t arguments)
        {
            using semantic::resolution_t;
            const semantic::type_table_t *types = &builder->model->types;
            semantic::type_t collection = semantic::representation(types, semantic::type_of(builder->model, builder->file, selector));
            semantic::type_t result = semantic::TYPE_NONE;
            semantic::type_t element = semantic::is_map(types, collection)     ? semantic::map_value(types, collection)
                                       : semantic::is_fixed(types, collection) ? semantic::fixed_element(types, collection)
                                       : semantic::is_array(types, collection) ? semantic::array_element(types, collection)
                                                                               : semantic::TYPE_NONE;
            switch (resolution)
            {
            case resolution_t::array_length:
            case resolution_t::map_length:
                return semantic::TYPE_INT32;
            case resolution_t::array_contains:
            case resolution_t::map_contains:
                return semantic::TYPE_BOOL;
            case resolution_t::array_pop:
            case resolution_t::array_remove:
            case resolution_t::array_sum:
                return element;
            case resolution_t::array_index_of:
            case resolution_t::array_last:
            case resolution_t::array_least:
            case resolution_t::array_greatest:
            case resolution_t::map_remove:
            {
                bool found = semantic::find_optional(types, resolution == resolution_t::array_index_of ? semantic::TYPE_INT32 : element, &result);
                PYCO_SCRIPT_ASSERT(found, "the checker interned a method's optional");
                PYCO_SCRIPT_UNUSED(found); // checked by the assert only
                return result;
            }
            case resolution_t::array_reversed:
                return collection;
            case resolution_t::map_keys:
            case resolution_t::map_values:
                return semantic::type_of(builder->model, builder->file, arguments);
            default:
                return result; // one that writes and gives nothing
            }
        }

        // ---- `?.` steps (08, plans/006-abstraction 05 AQ626) --------------------------------------------------------

        // A `?.` step as the checker resolved it: whether it calls a method, and what it gives before the one optional
        // it is given as.
        struct _step_t
        {
            semantic::type_t result;
            bool called;
            bool nothing; // a method that returns nothing
            bool known;   // false for one the checker resolved to nothing a value has
        };

        static _step_t _step_of(const _builder_t *builder, uint32_t node, uint32_t selector)
        {
            const semantic::type_table_t *types = &builder->model->types;
            uint32_t suffix = _child(builder, node, selector);
            _step_t step = {.result = semantic::TYPE_NONE, .called = selector + 1 < _count(builder, node) && _kind(builder, _child(builder, node, selector + 1)) == node_kind_t::arguments, .nothing = false, .known = true};
            uint32_t arguments = step.called ? _child(builder, node, selector + 1) : 0;
            semantic::resolution_t resolution = step.called ? semantic::resolution_of(builder->model, builder->file, arguments) : semantic::resolution_t::none;
            uint32_t part = 0;
            if (semantic::is_string_method(resolution))
            {
                // A string's own method (AQ142), `find` giving its `?int` whole, as `index_of` does.
                step.result = _string_method_result(builder, resolution, arguments);
                bool found = resolution != semantic::resolution_t::string_find || semantic::find_optional(types, step.result, &step.result);
                PYCO_SCRIPT_ASSERT(found, "the checker interned a method's optional");
                PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            }
            else if (semantic::is_array_method(resolution) || semantic::is_map_method(resolution))
            {
                step.result = _container_method_result(builder, resolution, suffix, arguments);
                step.nothing = step.result._value == semantic::TYPE_NONE._value;
            }
            else if (resolution == semantic::resolution_t::method_call && _symbol(builder, suffix)._value != 0)
            {
                // A user's method or an interface's member, by its signature.
                step.result = semantic::result_type(types, semantic::symbol(builder->model, _symbol(builder, suffix)).type);
                step.nothing = semantic::kind_of(types, step.result) == semantic::type_kind_t::results;
            }
            else if (!step.called && _symbol(builder, suffix)._value != 0 && (_names_a_field(builder, suffix, &part) || _names_a_property(builder, suffix)))
            {
                step.result = semantic::symbol(builder->model, _symbol(builder, suffix)).type;
            }
            else if (!step.called && (semantic::resolution_of(builder->model, builder->file, suffix) == semantic::resolution_t::vector_swizzle || _names_a_field(builder, suffix, &part)))
            {
                // A vector's component or swizzle, or a matrix's column, which no symbol names (AQ637): what the
                // optional the checker recorded there holds.
                step.result = semantic::optional_value(types, semantic::type_of(builder->model, builder->file, suffix));
            }
            else
            {
                step.known = false;
            }
            return step;
        }

        // A postfix's `?.` steps read of a path (11): each value they reach is read where it stands, so nothing on the
        // way is copied. The path's indexes and a map's key are evaluated once, before the first test, and the place
        // they name is found for the tests. A method that writes, or whose arguments may, has it found again once they
        // are evaluated (`_chain_receiver`), so no reference is held while something is written (11 "Element
        // arguments").
        struct _chain_t
        {
            uint32_t node;
            uint32_t first;       // the first step's selector
            uint32_t first_index; // its path's indexes, in `deferred_indexes`
            bool read;            // no step calls a method, so an index outside its array is a read's trap
            bool mapped;          // its path ends in a map's index, whose value is at `position`
            value_t position;
        };

        // The place the chain's path reaches before its first step: an optional, or for a map's index the map.
        static _place_t _chain_path(_builder_t *builder, const _chain_t &chain, bool writable, uint32_t outer)
        {
            return _written_place(builder, chain.node, chain.mapped ? chain.first - 1 : chain.first, builder->deferred_indexes.data + chain.first_index, writable, chain.read, outer);
        }

        // The place of an element of `container`, bound by `element_reference`: a map's record value at a live
        // position, for reading, or an optional's, for writing, at no index.
        static _place_t _chain_bound(_builder_t *builder, _place_t container, type_t element, const value_t *index, source::range_t range)
        {
            _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0};
            const _place_t places[2] = {bound, container};
            _emit_places(builder, opcode_t::element_reference, index, index != nullptr ? 1 : 0, nullptr, 0, index != nullptr ? 0 : 1, range, places, 2);
            if (_of_constant(builder, container))
            {
                _hold_constant(builder, bound.slot);
            }
            return bound;
        }

        // The receiver of the chain's step at `selector`, the first of its steps to call a method, found once the
        // method's arguments are evaluated: every step before it a field, each through the optional it is in, read
        // in place. `writes` for a method that writes it, the first step's alone: the optional bound for writing, then
        // its value by a reference of its own, the one way a value within an optional is written. `outer` as
        // `_written_place`'s.
        static _place_t _chain_receiver(_builder_t *builder, const _chain_t &chain, uint32_t selector, bool writes, uint32_t outer)
        {
            source::range_t range = _range(builder, chain.node);
            range.end = _range(builder, _child(builder, chain.node, selector)).end;
            _place_t place = _chain_path(builder, chain, writes, outer);
            type_t type = _place_type(builder, place);
            if (_stopped(builder) || place.slot == 0)
            {
                return _no_place(builder); // refused, so its place has no type to ask
            }
            if (writes)
            {
                return _chain_bound(builder, place, optional_value(builder->ir, type), nullptr, range);
            }
            bool there = chain.mapped;
            if (chain.mapped)
            {
                place = _chain_bound(builder, place, map_value(builder->ir, type), &chain.position, range);
            }
            for (uint32_t step = chain.first; step < selector && !_stopped(builder); step++)
            {
                uint32_t field = 0;
                PYCO_SCRIPT_UNUSED(_names_a_field(builder, _child(builder, chain.node, step), &field)); // each a field's
                place = _field_of(builder, there ? place : _optional_value(builder, place), field);
                there = !semantic::is_step_optional(&builder->model->types, _step_of(builder, chain.node, step).result);
            }
            return there ? place : _optional_value(builder, place);
        }

        static type_t _property_handle(_builder_t *builder, semantic::symbol_t property);
        static _values_t _property_get(_builder_t *builder, semantic::symbol_t property, value_t handle, _place_t destination, source::range_t range);

        // What a chain has reached: where it stands, or a scalar a method gave, and whether it is a value, with no
        // optional left to test.
        struct _reached_t
        {
            _place_t place;
            value_t scalar;
            bool there;
        };

        // A `?.` step's method (08), on the value at `reached`, or found once its arguments are evaluated, by `chain`:
        // its one result, a scalar's value or a record's place. A distinct scalar's `mutable` method takes the scalar's
        // value and gives it back, so its optional is written back whole after the call by `make_case`, from a `some`
        // payload of its own, and a trap on the way leaves it as it was.
        PYCO_SCRIPT_NOINLINE static _reached_t _step_method(_builder_t *builder, uint32_t node, uint32_t selector, const _reached_t &reached, _place_t optional, const _chain_t *chain, bool writes, semantic::type_t result, source::range_t range)
        {
            uint32_t suffix = _child(builder, node, selector);
            uint32_t arguments = _child(builder, node, selector + 1);
            semantic::resolution_t resolution = semantic::resolution_of(builder->model, builder->file, arguments);
            const _given_t given = {.place = chain != nullptr ? _no_place(builder) : reached.place, .chain = chain};
            builder->destination = _no_place(builder);
            _values_t results = {{0}, 0, 0, nullptr};
            if (resolution == semantic::resolution_t::string_length || resolution == semantic::resolution_t::string_byte)
            {
                results = _string_method(builder, node, selector + 2, resolution == semantic::resolution_t::string_length, given);
            }
            else if (resolution == semantic::resolution_t::string_split)
            {
                results = _string_split(builder, node, selector + 2, given);
            }
            else if (semantic::is_string_method(resolution))
            {
                results = _string_search(builder, node, selector + 2, resolution, given);
            }
            else if (semantic::is_map_method(resolution))
            {
                results = _map_method(builder, node, selector + 2, resolution, given);
            }
            else if (semantic::is_array_method(resolution))
            {
                results = _array_method(builder, node, selector + 2, resolution, given);
            }
            else
            {
                semantic::symbol_t member = _symbol(builder, suffix);
                const semantic::symbol_row_t row = semantic::symbol(builder->model, member);
                bool interface_member = row.kind == semantic::symbol_kind_t::member;
                type_t type = _lowered(builder->model, builder->ir, interface_member ? semantic::symbol(builder->model, row.target).type : _receiver_type(builder->model, member));
                _receiver_t receiver = {.place = _no_place(builder), .value = {0}, .scalar = !is_structure(type), .written_back = false, .variable = _NO_VARIABLE, .field = _no_place(builder),
                                        .interface = interface_member ? type : TYPE_NONE};
                _place_t some = _no_place(builder);
                if (receiver.scalar && writes)
                {
                    some = _temporary(builder, optional_payload(_place_type(builder, optional)));
                    _copy(builder, some, _field_of(builder, optional, OPTIONAL_PAYLOAD), range);
                    receiver.field = _field_of(builder, some, 0);
                    receiver.value = _load(builder, receiver.field, type, range);
                    receiver.written_back = true;
                }
                else if (receiver.scalar)
                {
                    receiver.value = reached.place.slot != 0 ? _load(builder, reached.place, type, range) : reached.scalar;
                }
                else if (chain != nullptr)
                {
                    receiver.deferred = true;
                    receiver.writable = writes;
                    receiver.node = node;
                    receiver.end = selector;
                    receiver.chain = chain;
                }
                else
                {
                    receiver.place = reached.place;
                }
                results = _call(builder, range, suffix, arguments, &receiver);
                if (some.slot != 0 && !_stopped(builder) && builder->current != NO_BLOCK)
                {
                    const _place_t places[2] = {_chain_path(builder, *chain, true, 0), {.slot = some.slot, .first = builder->path.count, .count = 0}};
                    _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, OPTIONAL_SOME, range, places, 2);
                }
            }
            // Its one result: a record in a slot, or a scalar's value.
            bool record = !_stopped(builder) && results.count == 1 && is_structure(_lowered(builder->model, builder->ir, result));
            return {.place = {.slot = record ? results.first_slot : 0, .first = builder->path.count, .count = 0}, .scalar = record ? value_t{0} : results.first, .there = false};
        }

        static _place_t _prefix_place(_builder_t *builder, uint32_t node, uint32_t end, type_t type);

        // A postfix's `?.` steps ending at suffix `end` (08), left to right without recursion (K3): one optional, the
        // last step's, zeroed, then each optional on the way tested in one selection, an absent one leaving to its one
        // merge, and the last step's value made present, or copied when it is an optional itself (R5), into a
        // declaration's slot when it is given one (AQ82). Its values: that optional, or none for a method that returns
        // nothing.
        PYCO_SCRIPT_NOINLINE static _values_t _optional_steps(_builder_t *builder, uint32_t node, uint32_t end)
        {
            const semantic::type_table_t *types = &builder->model->types;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            uint32_t first = 1;
            while (first < end && !_is_optional_step(builder, _child(builder, node, first)))
            {
                first++;
            }
            uint32_t method = first; // the first step that calls one, whose arguments alone run while the path is reached
            bool given_beside = false; // a property on the way there, whose value is a temporary no write reaches (20)
            while (method < end && !_step_of(builder, node, method).called)
            {
                given_beside = given_beside || _names_a_property(builder, _child(builder, node, method));
                method++;
            }
            uint32_t last = end - 1 > first && _kind(builder, _child(builder, node, end - 1)) == node_kind_t::arguments ? end - 2 : end - 1;
            uint32_t arguments = method < end ? _child(builder, node, method + 1) : 0;
            bool beside = method < end && _written_beside(builder, arguments, 0);
            source::range_t whole = _range(builder, node);
            whole.end = _range(builder, _child(builder, node, end - 1)).end;

            // What stands before the first step: a path through an element or a map's record value, read in place, but
            // one whose steps read fields alone and whose index may write, which is the value it was before the write;
            // any other path's own place; or a value.
            semantic::resolution_t called = method == first && method < end ? semantic::resolution_of(builder->model, builder->file, arguments) : semantic::resolution_t::none;
            bool writes = semantic::writes_receiver(called) || (called == semantic::resolution_t::method_call && (semantic::symbol(builder->model, _symbol(builder, _child(builder, node, first))).flags & semantic::SYMBOL_MUTABLE) != 0);
            uint32_t bracket = first > 1 && _kind(builder, _child(builder, node, first - 1)) == node_kind_t::bracket ? _child(builder, node, first - 1) : 0;
            type_t indexed = bracket != 0 ? _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, bracket)) : TYPE_NONE;
            bool path = _is_path(builder, node, first);
            bool mapped = path && is_map(builder->ir, indexed) && is_structure(map_value(builder->ir, indexed)) && (_through_element(builder, node, first - 1) || _fields_from(builder, node, first - 1) == 1);
            bool through = mapped || (path && _through_element(builder, node, first));
            bool in_place = through && (method < end || _indexes_change_nothing(builder, node, first));
            uint32_t deferred_indexes = builder->deferred_indexes.count;
            _chain_t chain = {.node = node, .first = first, .first_index = deferred_indexes, .read = method == end, .mapped = mapped, .position = {0}};
            _place_t optional = _no_place(builder);
            _place_t entries = _no_place(builder);
            value_t present = {0};
            if (in_place)
            {
                if (!_path_indexes(builder, node, mapped ? first - 1 : first, &builder->deferred_indexes))
                {
                    return {{0}, 0, 0, nullptr};
                }
                _place_t places[2] = {};
                uint32_t place_count = 1;
                value_t operands[1] = {};
                uint32_t operand_count = 0;
                if (mapped)
                {
                    _map_part(builder, _child(builder, bracket, 0), map_key(builder->ir, indexed), places, &place_count, operands, &operand_count);
                }
                if (_stopped(builder))
                {
                    return {{0}, 0, 0, nullptr};
                }
                optional = _chain_path(builder, chain, false, 0);
                if (mapped)
                {
                    entries = optional;
                    places[0] = entries;
                    uint32_t instruction = _emit_places(builder, opcode_t::map_find, operands, operand_count, &TYPE_INT32, 1, 0, whole, places, place_count);
                    chain.position = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                    present = _binary_operation(builder, opcode_t::less_equal, _constant(builder, TYPE_INT32, 0), chain.position, TYPE_BOOL, whole);
                }
            }
            else
            {
                semantic::value_t folded = first > 1 ? semantic::value_of(builder->model, builder->file, _child(builder, node, first - 1)) : semantic::value_t{0};
                type_t folded_type = folded._value != 0 ? _lowered(builder->model, builder->ir, semantic::constant(builder->model, folded).type) : TYPE_NONE;
                optional = _by_reference(builder, node, first, _prefix_place(builder, node, first, folded_type), beside, _range(builder, node));
            }

            _step_t given = _step_of(builder, node, last);
            if (!given.known)
            {
                _faulted(builder);
            }
            type_t type = given.nothing || _stopped(builder) ? TYPE_NONE : _optional_of(builder, given.result);
            _place_t into = given.nothing || _stopped(builder) ? _no_place(builder) : destination.slot != 0 ? destination : _temporary(builder, type);
            if (into.slot != 0)
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, whole, &into, 1);
            }
            uint32_t merge = _join(builder, builder->region, _written(builder, _child(builder, node, first)), 0, TYPE_NONE, 0);
            uint32_t selection = UINT32_MAX;
            _reached_t reached = {.place = optional, .scalar = {0}, .there = false};
            for (uint32_t selector = first; selector < end && !_stopped(builder) && builder->current != NO_BLOCK;)
            {
                _step_t step = _step_of(builder, node, selector);
                uint32_t suffix = _child(builder, node, selector);
                source::range_t range = _range(builder, node);
                range.end = _range(builder, _child(builder, node, step.called ? selector + 1 : selector)).end;
                if (!step.known)
                {
                    // Its gap, never a method's row read (AQ637, as AQ469's suffix of no type). No assert, so the case
                    // that holds it reaches the verdict.
                    _faulted(builder);
                    break;
                }
                if (!reached.there)
                {
                    bool entry = selector == first && in_place && mapped;
                    present = entry ? present : _presence(builder, reached.place, range);
                    if (selection == UINT32_MAX)
                    {
                        selection = _open_region(builder, region_kind_t::selection, builder->current);
                    }
                    _branch(builder, present, merge, false, value_t{0}, range);
                    optional = reached.place;
                    reached.place = entry ? _chain_bound(builder, entries, map_value(builder->ir, indexed), &chain.position, range) : _optional_value(builder, reached.place);
                }
                uint32_t field = 0;
                if (step.called)
                {
                    bool found_again = selector == method && (writes || (in_place && beside && !given_beside));
                    reached = _step_method(builder, node, selector, reached, optional, found_again ? &chain : nullptr, writes && selector == first, step.result, range);
                }
                else if (_names_a_property(builder, suffix))
                {
                    type_t handle = _property_handle(builder, _symbol(builder, suffix));
                    _values_t got = _property_get(builder, _symbol(builder, suffix), reached.place.slot != 0 ? _load(builder, reached.place, handle, range) : reached.scalar, _no_place(builder), range);
                    reached = {.place = {.slot = got.first_slot, .first = builder->path.count, .count = 0}, .scalar = got.first, .there = false};
                }
                else if (semantic::resolution_of(builder->model, builder->file, suffix) == semantic::resolution_t::vector_swizzle)
                {
                    type_t lanes = _lowered(builder->model, builder->ir, step.result); // a vector of its lanes' count
                    reached = {.place = _swizzled(builder, suffix, reached.place, lanes), .scalar = {0}, .there = true};
                }
                else if (_names_a_field(builder, suffix, &field))
                {
                    // A field, or a vector's component or a matrix's column, as a plain selector reads it (AQ637).
                    reached.place = _field_of(builder, reached.place, field);
                }
                reached.there = !semantic::is_step_optional(types, step.result);
                selector += step.called ? 2 : 1;
            }
            if (into.slot != 0 && !_stopped(builder) && builder->current != NO_BLOCK)
            {
                if (!reached.there)
                {
                    _copy(builder, into, reached.place, whole); // an optional, kept at one level
                }
                else
                {
                    type_t held = reached.place.slot == 0 ? TYPE_NONE : _place_type(builder, reached.place);
                    value_t scalar = reached.place.slot != 0 && !is_structure(held) ? _load(builder, reached.place, held, whole) : reached.scalar;
                    _make_some(builder, into, type, scalar, reached.place, whole);
                }
            }
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, whole);
            _edge_to_join(builder, edge, merge, value_t{0});
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (_start_join(builder, merge) && selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            builder->deferred_indexes.count = deferred_indexes;
            return given.nothing ? _values_t{{0}, 0, 0, nullptr} : _values_t{{0}, 1, into.slot, nullptr};
        }

        // `try` on a result (R3): its failure passed up, its error unpacked and made into the enclosing result's
        // `failed`, whose error is of the same type, in the result's slot.
        static void _pass_failure(_builder_t *builder, _place_t failed, source::range_t range)
        {
            uint32_t slot = core::at(&builder->result_slots, 0);
            if (_stopped(builder) || slot == 0 || failed.slot == 0)
            {
                return; // a refusal before it left a slot of no type (AQ125's class)
            }
            _place_t result = {.slot = slot, .first = builder->path.count, .count = 0};
            type_t own = builder->ir->fields.data[structure(builder->ir, _place_type(builder, failed)).first_field + 1 + semantic::RESULT_FAILED];
            type_t returned = builder->ir->fields.data[structure(builder->ir, _place_type(builder, result)).first_field + 1 + semantic::RESULT_FAILED];
            _place_t error = _temporary(builder, own);
            if (_stopped(builder))
            {
                return; // refused (AQ125's class)
            }
            const _place_t unpacked[2] = {error, failed};
            _emit_places(builder, opcode_t::unpack_case, nullptr, 0, nullptr, 0, semantic::RESULT_FAILED, range, unpacked, 2);
            _place_t passed = _temporary(builder, returned);
            if (_stopped(builder))
            {
                return;
            }
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &passed, 1);
            type_t type = field_type(builder->ir, own, 0);
            if (is_structure(type))
            {
                _copy(builder, _field_of(builder, passed, 0), _field_of(builder, error, 0), range);
            }
            else
            {
                _store(builder, _field_of(builder, passed, 0), _load(builder, _field_of(builder, error, 0), type, range), range);
            }
            const _place_t made[2] = {result, {.slot = passed.slot, .first = builder->path.count, .count = 0}};
            _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, semantic::RESULT_FAILED, range, made, 2);
        }

        // `try maybe` (08): an optional's value's place, or a result's success's (`_held_place`, R3), when one is
        // there, else `none` returned, the result's slot zeroed, or the failure passed up, through the defer chains as
        // `return` goes (R4): a branch to a block of its own, its region a selection's, as an `assert`'s trap block is.
        PYCO_SCRIPT_NOINLINE static _place_t _try(_builder_t *builder, uint32_t node, bool *several)
        {
            *several = false;
            source::range_t range = _range(builder, node);
            _place_t optional = _place(builder, _child(builder, node, 0));
            if (_stopped(builder) || optional.slot == 0)
            {
                return _no_place(builder);
            }
            bool result = _is_result_type(builder, _place_type(builder, optional));
            value_t present = _holds_value(builder, optional, range);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            if (_stopped(builder) || builder->current == NO_BLOCK || builder->result_slots.count == 0)
            {
                return _no_place(builder); // the region may not be there to read; a compiled `try` has a result
            }
            uint32_t failed = _new_block(builder, selection, 0);
            uint32_t passed = _new_block(builder, core::at(&builder->function->regions, selection).parent, 0);
            uint32_t edge = _terminate(builder, opcode_t::branch, &present, 1, 2, 0, range);
            _edge_to_block(builder, edge, passed, nullptr, 0);
            _edge_to_block(builder, edge == UINT32_MAX ? edge : edge + 1, failed, nullptr, 0);
            _start(builder, failed);
            // The chain's selector is this exit's, and the passed path's is what it was.
            value_t selector = core::at(&builder->values, _SELECTOR_VARIABLE);
            if (result)
            {
                _pass_failure(builder, optional, range);
            }
            else
            {
                _place_t returned = {.slot = core::at(&builder->result_slots, 0), .first = builder->path.count, .count = 0};
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &returned, 1);
            }
            _return_out(builder, builder->scratch.count, range);
            core::at(&builder->values, _SELECTOR_VARIABLE) = selector;
            _close_region(builder, selection, passed);
            _start(builder, passed);
            return _held_place(builder, optional, range, several);
        }

        // `must(maybe)` (08): the optional's value's place, or a result's success's (`_held_place`, R3), after a branch
        // to a block that holds only `trap none_unwrapped`, or `failure_unwrapped` for a result, at the call (R11).
        static _place_t _must(_builder_t *builder, const _built_in_arguments_t &arguments, bool *several)
        {
            *several = false;
            source::range_t range = _arguments_range(builder, arguments, true);
            _place_t optional = _arguments_place(builder, arguments, 0);
            if (_stopped(builder) || optional.slot == 0)
            {
                return _no_place(builder);
            }
            bool result = _is_result_type(builder, _place_type(builder, optional));
            // Its message (005/05 R28): the author's, and a failed result's error's text form.
            bool messaged = _arguments_count(builder, arguments) > 1;
            uint32_t message = messaged && arguments.node != 0 ? _child(builder, arguments.suffix, 1) : 0;
            _place_t message_place = messaged && arguments.node == 0 ? arguments.places[1] : _no_place(builder);
            semantic::type_t checked = _arguments_checked_type(builder, arguments, 0);
            _trap_unless(builder, _holds_value(builder, optional, range), result ? trap_t::failure_unwrapped : trap_t::none_unwrapped, range, message, result ? optional : _no_place(builder), checked,
                         message_place);
            return _held_place(builder, optional, range, several);
        }

        static void _case_values(_builder_t *builder, semantic::type_t enumeration, core::array_t<uint64_t> *values);

        // `checked_add(a, b)` and its kin (03, R7), into an optional temporary or a declaration's slot: zeroed, then a
        // branch on each test, the overflow's, a conversion's fit and an enum's case, to the merge when it fails, and
        // where every one passes, the wrapped or converted value made present (R5).
        PYCO_SCRIPT_NOINLINE static uint32_t _checked(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            source::range_t range = _arguments_range(builder, arguments, true);
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            type_t type = _arguments_result(builder, arguments);
            if (_stopped(builder) || !is_optional(builder->ir, type))
            {
                return 0;
            }
            _place_t into = destination.slot != 0 ? destination : _temporary(builder, type);
            type_t value_type = optional_value(builder->ir, type);
            if (is_structure(value_type))
            {
                // A value that is no scalar converts to itself, or to or from its base alone (03, 07, 16), which never
                // traps: `checked_convert`'s, a copy of it made present (AQ607).
                _make_some(builder, into, type, {0}, _arguments_place(builder, arguments, 0), range);
                return into.slot;
            }
            value_t operands[2] = {_arguments_value(builder, arguments, 0), {0}};
            if (_arguments_count(builder, arguments) > 1)
            {
                operands[1] = _arguments_value(builder, arguments, 1);
            }
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &into, 1);
            uint32_t merge = _join(builder, builder->region, _range_t{0, 0}, 0, TYPE_NONE, 0);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            value_t value = {0};
            if (built_in == semantic::built_in_t::checked_convert)
            {
                type_t from = _arguments_type(builder, arguments, 0);
                value = operands[0];
                if (!same(from, value_type) && converts(opcode_t::convert, from, value_type))
                {
                    value = _unary_operation(builder, opcode_t::convert, value, value_type, range);
                }
                else if (!same(from, value_type))
                {
                    uint32_t instruction = _emit(builder, opcode_t::convert_fits, &value, 1, &TYPE_BOOL, 1, value_type._value, range);
                    value_t fits = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                    _branch(builder, fits, merge, false, value_t{0}, range);
                    value = _unary_operation(builder, opcode_t::convert_checked, value, value_type, range);
                }
                // An integer to an enum: one of its cases' values (005/03 R3), tested as `T(x)` tests it, but to the
                // merge where that traps.
                const semantic::type_table_t *types = &builder->model->types;
                semantic::type_t target = semantic::representation(types, semantic::optional_value(types, semantic::representation(types, _arguments_checked_result(builder, arguments))));
                if (semantic::is_enumeration(types, target) && !semantic::is_enumeration(types, semantic::representation(types, _arguments_checked_type(builder, arguments, 0))))
                {
                    core::array_t<uint64_t> values = {.allocator = builder->allocator};
                    _case_values(builder, target, &values);
                    if (!_stopped(builder) && values.count > 0 && values.data[values.count - 1] - values.data[0] == values.count - 1)
                    {
                        _branch(builder, _in_range(builder, value, value_type, values.data[0], values.data[values.count - 1], range), merge, false, value_t{0}, range);
                    }
                    else if (!_stopped(builder) && values.count > 0)
                    {
                        uint32_t base = builder->scratch.count;
                        _push(builder, &builder->scratch, value);
                        for (uint32_t index = 0; index < values.count; index++)
                        {
                            _push(builder, &builder->scratch, _constant(builder, value_type, values.data[index]));
                        }
                        uint32_t passed = _new_block(builder, builder->region, 0);
                        uint32_t edge = _terminate(builder, opcode_t::switch_branch, builder->scratch.data + base, values.count + 1, values.count + 1, 0, range);
                        builder->scratch.count = base;
                        for (uint32_t index = 0; index < values.count && edge != UINT32_MAX; index++)
                        {
                            _edge_to_block(builder, edge + index, passed, nullptr, 0);
                        }
                        _edge_to_join(builder, edge == UINT32_MAX ? edge : edge + values.count, merge, value_t{0});
                        _start(builder, passed);
                    }
                    core::destroy(&values);
                }
            }
            else
            {
                opcode_t test = opcode_t::add_overflows;
                opcode_t wrapped = opcode_t::wrapping_add;
                switch (built_in)
                {
                case semantic::built_in_t::checked_sub:
                    test = opcode_t::subtract_overflows;
                    wrapped = opcode_t::wrapping_subtract;
                    break;
                case semantic::built_in_t::checked_mul:
                    test = opcode_t::multiply_overflows;
                    wrapped = opcode_t::wrapping_multiply;
                    break;
                case semantic::built_in_t::checked_neg:
                    // `0 - x`, which overflows where a negation does, a signed minimum's or any unsigned but 0.
                    operands[1] = operands[0];
                    operands[0] = _constant(builder, value_type, 0);
                    test = opcode_t::subtract_overflows;
                    wrapped = opcode_t::wrapping_subtract;
                    break;
                default:
                    break;
                }
                value_t overflows = _binary_operation(builder, test, operands[0], operands[1], TYPE_BOOL, range);
                _branch(builder, overflows, merge, true, value_t{0}, range);
                value = _binary_operation(builder, wrapped, operands[0], operands[1], value_type, range);
            }
            _make_some(builder, into, type, value, _no_place(builder), range);
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_join(builder, edge, merge, value_t{0});
            _close_region(builder, selection, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            return into.slot;
        }

        // A built-in method's receiver, the value before suffix `end` of postfix `node`, as a user's method's is (11,
        // AQ640): one through an element found once the arguments are evaluated (`_receiver_found`), its indexes now;
        // any other path's read where it stands, the checker holding it; and a value kept from `argument`, the node of
        // the first argument or 0, when that may write what it was read from.
        struct _receiver_opened_t
        {
            _place_t place;
            uint32_t first_index;
            bool through;
        };

        static _receiver_opened_t _receiver_opened(_builder_t *builder, uint32_t node, uint32_t end, type_t type, const _given_t &given, uint32_t argument, source::range_t range)
        {
            _receiver_opened_t opened = {.place = given.place, .first_index = builder->deferred_indexes.count, .through = given.chain != nullptr || (given.place.slot == 0 && _element_path(builder, node, end))};
            if (opened.through && given.chain == nullptr)
            {
                opened.through = _path_indexes(builder, node, end, &builder->deferred_indexes); // refused, there is none to find
            }
            else if (!opened.through && given.place.slot == 0)
            {
                opened.place = _by_reference(builder, node, end, _prefix_place(builder, node, end, type), argument != 0 && !_changes_nothing(builder, argument), range);
            }
            return opened;
        }

        static _place_t _bound_receiver(_builder_t *builder, uint32_t node, uint32_t end, uint32_t first_index, bool writes);

        static _place_t _receiver_found(_builder_t *builder, uint32_t node, uint32_t end, const _given_t &given, const _receiver_opened_t &opened, bool writes)
        {
            return !opened.through ? opened.place : given.chain != nullptr ? _chain_receiver(builder, *given.chain, end, writes, 0) : _bound_receiver(builder, node, end, opened.first_index, writes);
        }

        // A string's `length()` or `byte(i)` (10, 005/05), the call's postfix where it traps.
        PYCO_SCRIPT_NOINLINE static _values_t _string_method(_builder_t *builder, uint32_t node, uint32_t end, bool length, const _given_t &given)
        {
            uint32_t arguments = _child(builder, node, end - 1);
            type_t type = builder->ir->string_type;
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            builder->destination = _no_place(builder); // a scalar's, so none is its
            uint32_t argument = length ? 0 : _argument_node(builder, _child(builder, arguments, 0));
            _receiver_opened_t opened = _receiver_opened(builder, node, end - 2, type, given, argument, range);
            _method_operand_t offset = {.value = length ? value_t{0} : _value(builder, argument), .place = _no_place(builder)};
            _place_t text = _receiver_found(builder, node, end - 2, given, opened, false);
            semantic::resolution_t resolution = length ? semantic::resolution_t::string_length : semantic::resolution_t::string_byte;
            return _method_operation(builder, resolution, type, text, &offset, _no_place(builder), TYPE_NONE, range);
        }

        // 10's other methods (005/05-2): `contains`, `starts_with` and `ends_with` a `bool`, `find` a `?int` and `trim`
        // a string, each of these two in a temporary or the declaration's slot it is built in, its slot then the value.
        PYCO_SCRIPT_NOINLINE static _values_t _string_search(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given)
        {
            uint32_t arguments = _child(builder, node, end - 1);
            type_t type = builder->ir->string_type;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            uint32_t argument = resolution == semantic::resolution_t::string_trim ? 0 : _argument_node(builder, _child(builder, arguments, 0));
            _receiver_opened_t opened = _receiver_opened(builder, node, end - 2, type, given, argument, range);
            if (argument == 0)
            {
                return _method_operation(builder, resolution, type, _receiver_found(builder, node, end - 2, given, opened, false), nullptr, destination, type, range);
            }
            _method_operand_t sought = {.value = {0}, .place = _place(builder, argument)};
            _place_t text = _receiver_found(builder, node, end - 2, given, opened, false);
            type_t made = resolution == semantic::resolution_t::string_find ? _optional_of(builder, semantic::TYPE_INT32) : TYPE_NONE;
            return _method_operation(builder, resolution, type, text, &sought, destination, made, range);
        }

        // `text[first ..< last]` and `..=` (10, 005/05): the string kept from its offsets' evaluation, then its bytes
        // between them copied into a temporary, or the declaration's slot it is built in; the slot.
        PYCO_SCRIPT_NOINLINE static uint32_t _string_slice(_builder_t *builder, uint32_t node, uint32_t end)
        {
            uint32_t suffix = _child(builder, node, end - 1);
            type_t type = builder->ir->string_type;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            uint32_t first = _child(builder, suffix, 0);
            uint32_t last = _child(builder, suffix, 1);
            _place_t text = _prefix_place(builder, node, end - 1, type);
            text = _may_change(builder, node, end - 1, first) || _may_change(builder, node, end - 1, last) ? _kept(builder, text, type, range) : text;
            value_t offsets[2] = {_value(builder, first), {0}};
            offsets[1] = _value(builder, last);
            _place_t places[2] = {destination.slot != 0 ? destination : _temporary(builder, type), text};
            uint32_t inclusive = (_node(builder, suffix).flags & syntax::NODE_INCLUSIVE) != 0 ? 1 : 0;
            _emit_places(builder, opcode_t::string_slice, offsets, 2, nullptr, 0, inclusive, range, places, 2);
            return places[0].slot;
        }

        // ---- arrays (005/06) --------------------------------------------------------------------------------------

        // An array's `length()`, `push(value)` and `pop()` (09, 005/06-1): its receiver the postfix before the
        // selector, in place, which the checker typed at the selector; `push` and `pop` write it there (R14). A record
        // element is pushed from a place and popped into a temporary, or the declaration's slot it is built in.
        // The IR's type of `?value`, which the checker interned for an array method's result (005/06-2c).
        static type_t _optional_of(_builder_t *builder, semantic::type_t value)
        {
            semantic::type_t optional = {0};
            bool found = semantic::find_optional(&builder->model->types, value, &optional);
            PYCO_SCRIPT_ASSERT(found, "the checker interned an array method's optional");
            PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            return _lowered(builder->model, builder->ir, optional);
        }

        // The place a written path roots at, `node` before suffix `end` (06 R25, AQ232): its variable's, through
        // parentheses, then each field's, up to its first element, `*element` set when it meets one. The path past an
        // element goes on in element slots its binding makes later, which no source evaluated before can be in, so
        // this root and the places its own slot's binding chain reaches are all of a destination's chain a source can
        // meet. A path from anything but a variable roots nowhere: its head is a temporary of its own.
        static _place_t _written_root(_builder_t *builder, uint32_t node, uint32_t end, bool *element)
        {
            *element = false;
            switch (_kind(builder, node))
            {
            case node_kind_t::parenthesized:
            {
                uint32_t inner = _child(builder, node, 0);
                return _written_root(builder, inner, _kind(builder, inner) == node_kind_t::postfix ? _count(builder, inner) : 0, element);
            }
            case node_kind_t::name:
            case node_kind_t::receiver:
                return _name_place(builder, _symbol(builder, node));
            case node_kind_t::postfix:
                break;
            default:
                return _no_place(builder);
            }
            if (_path_from(builder, node, end) > 1)
            {
                return _no_place(builder); // a value of the host's, in a slot of its own (20)
            }
            uint32_t head = _child(builder, node, 0);
            _place_t place = _written_root(builder, head, _kind(builder, head) == node_kind_t::postfix ? _count(builder, head) : 0, element);
            for (uint32_t index = 1; index < end && place.slot != 0 && !*element && !_stopped(builder); index++)
            {
                uint32_t suffix = _child(builder, node, index);
                if (_kind(builder, suffix) == node_kind_t::bracket)
                {
                    *element = true;
                    break;
                }
                uint32_t field = 0;
                if (!_field_step(builder, suffix, &field))
                {
                    return _no_place(builder);
                }
                place = _field_of(builder, place, field);
            }
            return place;
        }

        static core::view_t<const uint32_t> _path_view(const _builder_t *builder, _place_t place)
        {
            return {.data = place.count == 0 ? nullptr : builder->path.data + place.first, .count = place.count};
        }

        // A by-value record source written into an array, or into a place inside one, copied to a temporary first when
        // its place meets the destination's chain from `root` (06 R25, AQ227, AQ232): by ir::meets_chain, the IR
        // verifier's own test, so the two cannot disagree, whatever road the source's place came by (a parenthesis, a
        // conversion that costs nothing). The copy is made where the source's place is, before any binding of the
        // destination's elements, under whose writable pin the IR refuses a copy of the holder; a source that meets
        // nothing stays in place.
        static _place_t _apart_from(_builder_t *builder, _place_t source, _place_t root, type_t type, source::range_t range)
        {
            if (_stopped(builder) || builder->current == NO_BLOCK || source.slot == 0 || root.slot == 0 ||
                !meets_chain(builder->function, source.slot, _path_view(builder, source), root.slot, _path_view(builder, root), {.data = builder->element_bindings.data, .count = builder->element_bindings.count}))
            {
                return source;
            }
            _place_t copied = _temporary(builder, type);
            _copy(builder, copied, source, range);
            return copied;
        }

        // A method's receiver through an element, bound once every argument is evaluated (11, AQ207): its indexes,
        // from `first_index` in `deferred_indexes`, evaluated before them in order. Bound for writing when the method
        // writes.
        static _place_t _bound_receiver(_builder_t *builder, uint32_t node, uint32_t end, uint32_t first_index, bool writes)
        {
            _place_t place = _written_place(builder, node, end, builder->deferred_indexes.data + first_index, writes);
            builder->deferred_indexes.count = first_index;
            return place;
        }

        // `sort_by(key)` (09, plans/006-abstraction 01 R13, U3, U4, AQ381): the key's captures filled where it is
        // written, then the array bound (when reached through an element, its indexes taken already); then a loop over
        // the elements in index order, each turn making the key's value in its own block, the make consumed by that
        // turn's call, which takes the element by value, a record's copied out, or by `&`, a record's bound in place;
        // each key pushed into the keys' array, reserved to the length first; then `array_sort_by`, which orders the
        // elements by the keys and calls nothing. A key that traps leaves the array as it was.
        static void _sort_by_with(_builder_t *builder, type_t array, _place_t place, type_t key_type, type_t keys_type, _function_source_t source, source::range_t range);

        static void _sort_by(_builder_t *builder, uint32_t node, uint32_t end, type_t array, const _given_t &given, const _receiver_opened_t &opened, source::range_t range)
        {
            const semantic::model_t *model = builder->model;
            uint32_t arguments = _child(builder, node, end - 1);
            uint32_t key_node = _argument_node(builder, _child(builder, arguments, 0));
            type_t key_type = _type(builder, key_node);
            type_t keys_type = _lowered(model, builder->ir, semantic::type_of(model, builder->file, arguments));
            if (_stopped(builder))
            {
                return;
            }
            if (!is_function_value(builder->ir, key_type) || !is_array(builder->ir, keys_type))
            {
                _faulted(builder); // nothing a compiled program holds
                return;
            }
            _function_source_t source = _function_source(builder, key_node);
            _sort_by_with(builder, array, _receiver_found(builder, node, end - 2, given, opened, true), key_type, keys_type, source, range);
        }

        // `sort_by`'s loop and sort on the array's place, its key's source made or passed already (`_sort_by`'s, or a
        // method table's made function's parameter, R16): the keys gathered by the key's calls in index order, then
        // `array_sort_by`.
        static void _sort_by_with(_builder_t *builder, type_t array, _place_t place, type_t key_type, type_t keys_type, _function_source_t source, source::range_t range)
        {
            uint32_t signature_index = function_value_signature(builder->ir, key_type);
            const signature_t signature = core::at(&builder->ir->signatures, signature_index);
            bool by_reference = core::at(&builder->ir->modes, signature.first_mode) == semantic::parameter_mode_t::reference;
            type_t key = array_element(builder->ir, keys_type);
            bool fixed = is_fixed(builder->ir, array);
            type_t element = fixed ? fixed_element(builder->ir, array) : array_element(builder->ir, array);
            bool record = is_structure(element);
            value_t length = {0};
            if (fixed)
            {
                length = _constant(builder, TYPE_INT32, structure(builder->ir, array).length);
            }
            else
            {
                type_t measured = TYPE_INT32;
                uint32_t instruction = _emit_places(builder, opcode_t::array_length, nullptr, 0, &measured, 1, 0, range, &place, 1);
                length = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            }
            _place_t keys = _temporary(builder, keys_type);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &keys, 1);
            _emit_places(builder, opcode_t::array_reserve, &length, 1, nullptr, 0, 0, range, &keys, 1);
            // A record element passed by `&` is bound in place, its slot one for every turn.
            _place_t bound = record && by_reference ? _place_t{.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0} : _no_place(builder);
            // The loop's index, the one variable it writes, from 0.
            uint32_t index = _declare_variable(builder, {0}, TYPE_INT32, 0);
            _range_t variables = {.first = builder->written_variables.count, .count = 1};
            _push(builder, &builder->written_variables, index);
            if (_stopped(builder))
            {
                return;
            }
            core::at(&builder->values, index) = _constant(builder, TYPE_INT32, 0);
            uint32_t parent = builder->region;
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_header(builder, edge, header, value_t{0}, variables);
            _start(builder, header);
            if (_stopped(builder))
            {
                return;
            }
            core::at(&builder->values, index) = _parameter(builder, header, TYPE_INT32);
            uint32_t merge = _join(builder, parent, variables, 0, TYPE_NONE, 0);
            value_t current = core::at(&builder->values, index);
            value_t tested = _binary_operation(builder, opcode_t::less, current, length, TYPE_BOOL, range);
            uint32_t body = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, range);
            if (branch != UINT32_MAX)
            {
                _edge_to_block(builder, branch, body, nullptr, 0);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, body);
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = body;
                row.continue_target = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, range);
            // The element, as the key takes it.
            value_t operand = {0};
            _place_t argument = _no_place(builder);
            if (record && by_reference)
            {
                _place_t places[2] = {bound, place};
                _emit_places(builder, opcode_t::element_reference, &current, 1, nullptr, 0, 0, range, places, 2);
                argument = bound;
            }
            else if (record)
            {
                argument = _temporary(builder, element);
                _place_t places[2] = {argument, place};
                _emit_places(builder, fixed ? opcode_t::fixed_load_record : opcode_t::array_load_record, &current, 1, nullptr, 0, 0, range, places, 2);
            }
            else
            {
                uint32_t instruction = _emit_places(builder, fixed ? opcode_t::fixed_load : opcode_t::array_load, &current, 1, &element, 1, 0, range, &place, 1);
                operand = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            }
            // The key's value, made at every turn in this block (AQ381), then its call, the key pushed.
            _place_t value = source.made == UINT32_MAX ? source.passed : _function_make(builder, source.made, key_type, source.captures, range);
            _place_t places[3] = {value, argument, _no_place(builder)};
            uint32_t place_count = record ? 2 : 1;
            bool key_record = is_structure(key);
            if (key_record)
            {
                places[place_count++] = _temporary(builder, key);
            }
            uint32_t instruction = _emit_places(builder, opcode_t::call_indirect, &operand, record ? 0 : 1, &key, key_record ? 0 : 1, signature_index, range, places, place_count);
            if (key_record)
            {
                _place_t pushed[2] = {keys, places[place_count - 1]};
                _emit_places(builder, opcode_t::array_push_record, nullptr, 0, nullptr, 0, 0, range, pushed, 2);
            }
            else
            {
                value_t pushed = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                _emit_places(builder, opcode_t::array_push, &pushed, 1, nullptr, 0, 0, range, &keys, 1);
            }
            core::at(&builder->values, index) = _binary_operation(builder, opcode_t::wrapping_add, current, _constant(builder, TYPE_INT32, 1), TYPE_INT32, range);
            uint32_t back = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _edge_to_header(builder, back, header, value_t{0}, variables);
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
            _place_t sorted[2] = {place, keys};
            _emit_places(builder, opcode_t::array_sort_by, nullptr, 0, nullptr, 0, 0, range, sorted, 2);
        }

        // `destination`, or a temporary of `made` when it is none: where a method's struct result is written whole.
        static _place_t _made_into(_builder_t *builder, _place_t destination, type_t made)
        {
            return destination.slot != 0 ? destination : _temporary(builder, made);
        }

        // A string's, an array's, a fixed array's or a map's built-in method (09, 10) on its receiver's place, its
        // arguments evaluated already, in order, each a scalar's value or a record's place, and its one operation
        // emitted, each row's places and operands in the order operations.inc gives them: a scalar result its value; a
        // struct result written whole into `destination`, or a temporary of `made` when it has none, its slot. A fixed
        // array's `length()` is its type's. `sort_by`, which calls its key, is `_sort_by`'s. The call's lowering
        // (`_array_method`, `_map_method`, the string methods) and a method table's made function
        // (plans/006-abstraction 02 R16) both lower through it, so a method and the member it satisfies can't differ.
        static _values_t _method_operation(_builder_t *builder, semantic::resolution_t resolution, type_t collection, _place_t receiver, const _method_operand_t *arguments, _place_t destination,
                                           type_t made, source::range_t range)
        {
            using semantic::resolution_t;
            const program_t *ir = builder->ir;
            bool fixed = is_fixed(ir, collection);
            type_t element = fixed ? fixed_element(ir, collection) : is_array(ir, collection) ? array_element(ir, collection) : is_span(ir, collection) ? span_element(ir, collection) : TYPE_NONE;
            bool record = is_structure(element);
            _place_t places[3] = {};
            uint32_t place_count = 0;
            value_t operands[2] = {};
            uint32_t operand_count = 0;
            type_t result = TYPE_NONE;
            opcode_t opcode = opcode_t::array_clear;
            bool slot = false; // the result is the first place's slot
            switch (resolution)
            {
            case resolution_t::string_length:
            case resolution_t::string_byte:
                opcode = resolution == resolution_t::string_length ? opcode_t::string_length : opcode_t::string_byte;
                result = resolution == resolution_t::string_length ? TYPE_INT32 : TYPE_UINT8;
                places[place_count++] = receiver;
                if (resolution == resolution_t::string_byte)
                {
                    operands[operand_count++] = arguments[0].value;
                }
                break;
            case resolution_t::string_find:
                opcode = opcode_t::string_find;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                places[place_count++] = arguments[0].place;
                slot = true;
                break;
            case resolution_t::string_contains:
            case resolution_t::string_starts_with:
            case resolution_t::string_ends_with:
                opcode = resolution == resolution_t::string_contains ? opcode_t::string_contains : resolution == resolution_t::string_starts_with ? opcode_t::string_starts_with : opcode_t::string_ends_with;
                result = TYPE_BOOL;
                places[place_count++] = receiver;
                places[place_count++] = arguments[0].place;
                break;
            case resolution_t::string_trim:
                opcode = opcode_t::string_trim;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                slot = true;
                break;
            case resolution_t::string_split:
                opcode = opcode_t::array_split;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                places[place_count++] = arguments[0].place;
                slot = true;
                break;
            case resolution_t::array_length:
                if (fixed)
                {
                    // Its type's (005/06 R2), its receiver evaluated by its caller.
                    return {_constant(builder, TYPE_INT32, structure(ir, collection).length), 1, 0, nullptr};
                }
                opcode = opcode_t::array_length;
                result = TYPE_INT32;
                places[place_count++] = receiver;
                break;
            case resolution_t::array_push:
                opcode = record ? opcode_t::array_push_record : opcode_t::array_push;
                places[place_count++] = receiver;
                if (record)
                {
                    places[place_count++] = arguments[0].place;
                }
                else
                {
                    operands[operand_count++] = arguments[0].value;
                }
                break;
            case resolution_t::array_pop:
                opcode = record ? opcode_t::array_pop_record : opcode_t::array_pop;
                if (record)
                {
                    places[place_count++] = _made_into(builder, destination, element);
                    slot = true;
                }
                else
                {
                    result = element;
                }
                places[place_count++] = receiver;
                break;
            case resolution_t::array_last:
                opcode = opcode_t::array_last;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                slot = true;
                break;
            case resolution_t::array_insert:
                opcode = opcode_t::array_insert;
                places[place_count++] = receiver;
                operands[operand_count++] = arguments[0].value;
                if (record)
                {
                    places[place_count++] = arguments[1].place;
                }
                else
                {
                    operands[operand_count++] = arguments[1].value;
                }
                break;
            case resolution_t::array_remove:
                opcode = opcode_t::array_remove;
                if (record)
                {
                    places[place_count++] = _made_into(builder, destination, element);
                    slot = true;
                }
                else
                {
                    result = element;
                }
                places[place_count++] = receiver;
                operands[operand_count++] = arguments[0].value;
                break;
            case resolution_t::array_reserve:
                opcode = opcode_t::array_reserve;
                places[place_count++] = receiver;
                operands[operand_count++] = arguments[0].value;
                break;
            case resolution_t::array_contains:
            case resolution_t::array_index_of:
                opcode = resolution == resolution_t::array_contains ? opcode_t::array_contains : opcode_t::array_index_of;
                if (resolution == resolution_t::array_index_of)
                {
                    places[place_count++] = _made_into(builder, destination, made);
                    slot = true;
                }
                else
                {
                    result = TYPE_BOOL;
                }
                places[place_count++] = receiver;
                if (record)
                {
                    places[place_count++] = arguments[0].place;
                }
                else
                {
                    operands[operand_count++] = arguments[0].value;
                }
                break;
            case resolution_t::array_sort:
                opcode = opcode_t::array_sort;
                places[place_count++] = receiver;
                break;
            case resolution_t::array_reversed:
                opcode = opcode_t::array_reversed;
                places[place_count++] = _made_into(builder, destination, collection);
                places[place_count++] = receiver;
                slot = true;
                break;
            case resolution_t::array_sum:
                opcode = opcode_t::array_sum;
                if (record)
                {
                    places[place_count++] = _made_into(builder, destination, element);
                    slot = true;
                }
                else
                {
                    result = element;
                }
                places[place_count++] = receiver;
                break;
            case resolution_t::array_least:
            case resolution_t::array_greatest:
                opcode = resolution == resolution_t::array_least ? opcode_t::array_least : opcode_t::array_greatest;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                slot = true;
                break;
            case resolution_t::array_fill:
                opcode = opcode_t::array_fill;
                places[place_count++] = receiver;
                if (record)
                {
                    places[place_count++] = arguments[0].place;
                }
                else
                {
                    operands[operand_count++] = arguments[0].value;
                }
                break;
            case resolution_t::array_swap:
                opcode = opcode_t::array_swap;
                places[place_count++] = receiver;
                operands[operand_count++] = arguments[0].value;
                operands[operand_count++] = arguments[1].value;
                break;
            case resolution_t::map_length:
                opcode = opcode_t::map_length;
                result = TYPE_INT32;
                places[place_count++] = receiver;
                break;
            case resolution_t::map_contains:
            case resolution_t::map_remove:
                opcode = resolution == resolution_t::map_contains ? opcode_t::map_contains : opcode_t::map_remove;
                if (resolution == resolution_t::map_remove)
                {
                    places[place_count++] = _made_into(builder, destination, made);
                    slot = true;
                }
                else
                {
                    result = TYPE_BOOL;
                }
                places[place_count++] = receiver;
                if (is_structure(map_key(ir, collection)))
                {
                    places[place_count++] = arguments[0].place;
                }
                else
                {
                    operands[operand_count++] = arguments[0].value;
                }
                break;
            case resolution_t::map_keys:
            case resolution_t::map_values:
                opcode = resolution == resolution_t::map_keys ? opcode_t::map_keys : opcode_t::map_values;
                places[place_count++] = _made_into(builder, destination, made);
                places[place_count++] = receiver;
                slot = true;
                break;
            default: // array_clear, map_clear
                opcode = resolution == resolution_t::map_clear ? opcode_t::map_clear : opcode_t::array_clear;
                places[place_count++] = receiver;
                break;
            }
            uint32_t instruction = _emit_places(builder, opcode, operands, operand_count, &result, same(result, TYPE_NONE) ? 0 : 1, 0, range, places, place_count);
            if (!same(result, TYPE_NONE))
            {
                return {instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result}, 1, 0, nullptr};
            }
            return slot ? _values_t{{0}, 1, places[0].slot, nullptr} : _values_t{{0}, 0, 0, nullptr};
        }

        // 09's array methods (005/06, 06-2c): `length()`, `push` and `pop` by rows of their own; the others by one
        // `array_call` operation each, the array's place first, then its arguments in order, a scalar's value an
        // operand and a record's its place, and a result written into a temporary, or the declaration's slot it is
        // built in, where it is a struct (`last`'s `?T`, `index_of`'s `?int`, `reversed`'s array, a record's
        // `remove`). No argument can write its receiver (exclusivity, 11).
        PYCO_SCRIPT_NOINLINE static _values_t _array_method(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given)
        {
            const semantic::model_t *model = builder->model;
            uint32_t selector = _child(builder, node, end - 2);
            uint32_t arguments = _child(builder, node, end - 1);
            semantic::type_t checked = semantic::representation(&model->types, semantic::type_of(model, builder->file, selector));
            type_t array = _lowered(model, builder->ir, checked);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            bool fixed = is_fixed(builder->ir, array);
            const bool span = is_span(builder->ir, array);
            if (!_stopped(builder) && span && resolution == semantic::resolution_t::array_length)
            {
                // A span's `length()`, a row of its own (R11).
                _place_t place = _through_element(builder, node, end - 2) ? _written_place(builder, node, end - 2, nullptr, false) : _prefix_place(builder, node, end - 2, array);
                type_t result = TYPE_INT32;
                uint32_t instruction = _emit_places(builder, opcode_t::span_length, nullptr, 0, &result, 1, 0, range, &place, 1);
                return {instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result}, 1, 0, nullptr};
            }
            if (_stopped(builder) || (!is_array(builder->ir, array) && !fixed && !span))
            {
                return {{0}, 0, 0, nullptr};
            }
            type_t element = fixed ? fixed_element(builder->ir, array) : span ? span_element(builder->ir, array) : array_element(builder->ir, array);
            // An array reached through an element (06 R4) is the element itself, bound for writing when the method
            // writes, after every argument (11, AQ207), as a call's element argument's is.
            bool writes = semantic::writes_receiver(resolution);
            uint32_t count = _count(builder, arguments);
            _receiver_opened_t opened = _receiver_opened(builder, node, end - 2, array, given, count > 0 ? _argument_node(builder, _child(builder, arguments, 0)) : 0, range);
            if (resolution == semantic::resolution_t::array_sort_by)
            {
                _sort_by(builder, node, end, array, given, opened, range);
                return {{0}, 0, 0, nullptr};
            }
            if (resolution == semantic::resolution_t::array_length)
            {
                // A fixed array's length is its type's: its receiver evaluated, as a call in it runs (18, AQ244: the
                // checker folds the call only where a constant is required), then the length a constant.
                return _method_operation(builder, resolution, array, _receiver_found(builder, node, end - 2, given, opened, writes), nullptr, destination, TYPE_NONE, range);
            }
            // Its arguments in order: an element's value, a record's place, one the method writes into the array apart
            // from the array's chain (06 R25, AQ227); an index or a count by its value.
            bool record = is_structure(element);
            bool reading = resolution == semantic::resolution_t::array_contains || resolution == semantic::resolution_t::array_index_of;
            // A struct result's place made before the arguments, as its row's first.
            bool gives = resolution == semantic::resolution_t::array_pop || resolution == semantic::resolution_t::array_remove || resolution == semantic::resolution_t::array_sum;
            const bool optional = resolution == semantic::resolution_t::array_last || resolution == semantic::resolution_t::array_least || resolution == semantic::resolution_t::array_greatest;
            const semantic::type_t checked_element = semantic::is_fixed(&model->types, checked)  ? semantic::fixed_element(&model->types, checked)
                                                     : semantic::is_span(&model->types, checked) ? semantic::span_element(&model->types, checked)
                                                                                                 : semantic::array_element(&model->types, checked);
            type_t made = optional                                               ? _optional_of(builder, checked_element)
                          : resolution == semantic::resolution_t::array_index_of ? _optional_of(builder, semantic::TYPE_INT32)
                          : resolution == semantic::resolution_t::array_reversed ? array
                          : gives && record                                      ? element
                                                                                 : TYPE_NONE;
            destination = same(made, TYPE_NONE) ? destination : _made_into(builder, destination, made);
            _method_operand_t operands[2] = {};
            for (uint32_t at = 0; at < count && at < 2 && !_stopped(builder); at++)
            {
                uint32_t argument = _argument_node(builder, _child(builder, arguments, at));
                bool written = ((resolution == semantic::resolution_t::array_push || resolution == semantic::resolution_t::array_fill) && at == 0) || (resolution == semantic::resolution_t::array_insert && at == 1);
                bool element_argument = written || (reading && at == 0);
                if (element_argument && record)
                {
                    bool element_step = false;
                    _place_t place = _place(builder, argument);
                    operands[at].place = written ? _apart_from(builder, place, _written_root(builder, node, end - 2, &element_step), element, range) : place;
                    continue;
                }
                operands[at].value = _value(builder, argument);
            }
            return _method_operation(builder, resolution, array, _receiver_found(builder, node, end - 2, given, opened, writes), operands, destination, made, range);
        }

        // A map's key or value as its operation takes it (005/07, operations.inc): a record's place, appended to
        // `places`, or a scalar's value, appended to `operands`.
        static void _map_part(_builder_t *builder, uint32_t argument, type_t type, _place_t *places, uint32_t *place_count, value_t *operands, uint32_t *operand_count)
        {
            if (is_structure(type))
            {
                places[(*place_count)++] = _place(builder, argument);
                return;
            }
            operands[(*operand_count)++] = _value(builder, argument);
        }

        // `scores[key]` (09, 005/07 R4): the map kept from its key's evaluation, then its value as a `?V`, written into
        // a temporary, or the declaration's slot it is built in; the slot.
        PYCO_SCRIPT_NOINLINE static _values_t _map_index(_builder_t *builder, uint32_t node, uint32_t end)
        {
            const semantic::model_t *model = builder->model;
            uint32_t suffix = _child(builder, node, end - 1);
            semantic::type_t checked = semantic::representation(&model->types, semantic::type_of(model, builder->file, suffix)); // the checker's, there
            type_t map = _lowered(model, builder->ir, checked);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            if (_stopped(builder) || !is_map(builder->ir, map))
            {
                return {{0}, 0, 0, nullptr};
            }
            uint32_t key_node = _child(builder, suffix, 0);
            _place_t places[3] = {destination.slot != 0 ? destination : _temporary(builder, _optional_of(builder, semantic::map_value(&model->types, checked))), {}, {}};
            uint32_t place_count = 1;
            places[place_count++] = _kept_from(builder, _prefix_place(builder, node, end - 1, map), map, node, end - 1, key_node, range);
            value_t operands[1] = {};
            uint32_t operand_count = 0;
            _map_part(builder, key_node, map_key(builder->ir, map), places, &place_count, operands, &operand_count);
            _emit_places(builder, opcode_t::map_lookup, operands, operand_count, nullptr, 0, 0, range, places, place_count);
            return {{0}, 1, places[0].slot, nullptr};
        }

        // 09's map methods (005/07 R5), each one operation, the map's place first after a destination written whole,
        // then its key, a scalar's value an operand and a record's its place: `length()` a `map_length`;
        // `contains(key)` a bool; `remove(key)` a `?V` in a temporary, or the declaration's slot it is built in;
        // `clear()`; `keys()` and `values()` a new array the same way. Its key can't write its receiver (exclusivity,
        // 11). A map reached through an element is the element itself, bound for writing when the method writes (06
        // R4).
        PYCO_SCRIPT_NOINLINE static _values_t _map_method(_builder_t *builder, uint32_t node, uint32_t end, semantic::resolution_t resolution, const _given_t &given)
        {
            const semantic::model_t *model = builder->model;
            uint32_t selector = _child(builder, node, end - 2);
            uint32_t arguments = _child(builder, node, end - 1);
            semantic::type_t checked = semantic::representation(&model->types, semantic::type_of(model, builder->file, selector));
            type_t map = _lowered(model, builder->ir, checked);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            if (_stopped(builder) || !is_map(builder->ir, map))
            {
                return {{0}, 0, 0, nullptr};
            }
            bool writes = semantic::writes_receiver(resolution);
            uint32_t key_node = _count(builder, arguments) > 0 ? _argument_node(builder, _child(builder, arguments, 0)) : 0;
            _receiver_opened_t opened = _receiver_opened(builder, node, end - 2, map, given, key_node, range);
            // A struct result's place made first, as its row's first; then its key, a record's by its place; and last a
            // map reached through an element, whether the method reads or writes it (11 "Element arguments", AQ633):
            // the key's call may write a field beside it, and a trap in the key comes before the index's.
            type_t made = resolution == semantic::resolution_t::map_remove ? _optional_of(builder, semantic::map_value(&model->types, checked))
                          : resolution == semantic::resolution_t::map_keys || resolution == semantic::resolution_t::map_values ? _lowered(model, builder->ir, semantic::type_of(model, builder->file, arguments))
                                                                                                                                 : TYPE_NONE;
            destination = same(made, TYPE_NONE) ? destination : _made_into(builder, destination, made);
            _method_operand_t operands[1] = {};
            if (key_node != 0 && is_structure(map_key(builder->ir, map)))
            {
                operands[0].place = _place(builder, key_node);
            }
            else if (key_node != 0)
            {
                operands[0].value = _value(builder, key_node);
            }
            return _method_operation(builder, resolution, map, _receiver_found(builder, node, end - 2, given, opened, writes), operands, destination, made, range);
        }

        // `items[i]` (09, 005/06-1): the array kept from its index's evaluation, then its element, a scalar's value, or
        // a record's copied out into a temporary, or the declaration's slot it is built in (R4: no element's address),
        // a constant's bound where it stands.
        PYCO_SCRIPT_NOINLINE static _values_t _array_index(_builder_t *builder, uint32_t node, uint32_t end)
        {
            uint32_t suffix = _child(builder, node, end - 1);
            type_t array = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, suffix)); // the checker's, there
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            bool fixed = is_fixed(builder->ir, array); // a fixed array's element in place (005/06 R2)
            bool span = is_span(builder->ir, array);   // a span's where its storage holds it (005/07 R23)
            if (_stopped(builder) || (!is_array(builder->ir, array) && !fixed && !span))
            {
                return {{0}, 0, 0, nullptr};
            }
            type_t element = fixed ? fixed_element(builder->ir, array) : span ? span_element(builder->ir, array) : array_element(builder->ir, array);
            uint32_t index_node = _child(builder, suffix, 0);
            // An array reached through an element, `grid[y][x]`, `rows[y].cells[x]` (005/11 R15, AQ355), every index on
            // the path writing nothing, or a constant's, which nothing writes (006/05 R16): the path bound for reading
            // and the one element loaded from it at once, a record element copied out, so the array it is in is never
            // copied out first.
            bool in_place = !span && end > 2 && _through_element(builder, node, end - 1) && (_folded_to(builder, node, end - 1) != 0 || _indexes_change_nothing(builder, node, end));
            _place_t place = span ? _prefix_place(builder, node, end - 1, array)
                             : in_place ? _written_place(builder, node, end - 1, nullptr, false, true)
                                        : _kept_from(builder, _prefix_place(builder, node, end - 1, array), array, node, end - 1, index_node, range);
            value_t index = _value(builder, index_node);
            if (span && is_structure(element))
            {
                // A record element read: bound by its reference, then copied out whole (R23).
                _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0};
                _place_t places[2] = {bound, place};
                _emit_places(builder, opcode_t::element_reference, &index, 1, nullptr, 0, 0, range, places, 2);
                _place_t copied = destination.slot != 0 ? destination : _temporary(builder, element);
                _copy(builder, copied, bound, range);
                return {{0}, 1, copied.slot, nullptr};
            }
            if (span)
            {
                uint32_t instruction = _emit_places(builder, opcode_t::span_load, &index, 1, &element, 1, 0, range, &place, 1);
                return {instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result}, 1, 0, nullptr};
            }
            if (is_structure(element) && destination.slot == 0 && _of_constant(builder, place))
            {
                // A constant's record element read where it stands (006/05 R16), as an element argument is.
                _place_t places[2] = {{.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0}, place};
                _emit_places(builder, opcode_t::element_reference, &index, 1, nullptr, 0, 0, range, places, 2);
                _hold_constant(builder, places[0].slot);
                return {{0}, 1, places[0].slot, nullptr};
            }
            if (is_structure(element))
            {
                _place_t places[2] = {destination.slot != 0 ? destination : _temporary(builder, element), place};
                _emit_places(builder, fixed ? opcode_t::fixed_load_record : opcode_t::array_load_record, &index, 1, nullptr, 0, 0, range, places, 2);
                return {{0}, 1, places[0].slot, nullptr};
            }
            uint32_t instruction = _emit_places(builder, fixed ? opcode_t::fixed_load : opcode_t::array_load, &index, 1, &element, 1, 0, range, &place, 1);
            return {instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result}, 1, 0, nullptr};
        }

        // `items[first ..< last]` and `..=` (09, R8): the array kept from its bounds' evaluation, then a slice of it
        // sharing its elements in a temporary, or the declaration's slot it is built in; the slot.
        PYCO_SCRIPT_NOINLINE static uint32_t _array_slice(_builder_t *builder, uint32_t node, uint32_t end, type_t array)
        {
            uint32_t suffix = _child(builder, node, end - 1);
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            uint32_t first = _child(builder, suffix, 0);
            uint32_t last = _child(builder, suffix, 1);
            _place_t source = _prefix_place(builder, node, end - 1, array);
            source = _may_change(builder, node, end - 1, first) || _may_change(builder, node, end - 1, last) ? _kept(builder, source, array, range) : source;
            value_t bounds[2] = {_value(builder, first), {0}};
            bounds[1] = _value(builder, last);
            _place_t places[2] = {destination.slot != 0 ? destination : _temporary(builder, array), source};
            uint32_t inclusive = (_node(builder, suffix).flags & syntax::NODE_INCLUSIVE) != 0 ? 1 : 0;
            _emit_places(builder, opcode_t::array_slice, bounds, 2, nullptr, 0, inclusive, range, places, 2);
            return places[0].slot;
        }

        // `grid[first ..< last]` and `..=` of a fixed array (09, AQ184): a new `[]T` of a copy of the elements kept, in
        // a temporary or the declaration's slot it is built in; the fixed array kept from its bounds' evaluation; the
        // slot. Its bounds are widened to 64 bits of their signedness, each a uint64's bits to the row, so a negative
        // one is outside; `..=`'s end is one past its last, wrapping for a signed bound (`0 ..= -1` empty) and
        // saturating for an unsigned one (an all-ones last stays outside).
        // A slice's two bounds as a fixed array's and a span's rows take them (AQ184, 005/07 R23): each widened to 64
        // bits of its signedness, a uint64's bits to the row, so a negative one is outside; `..=`'s end one past its
        // last, wrapping for a signed bound (`0 ..= -1` empty) and saturating for an unsigned one (an all-ones last
        // stays outside).
        static void _wide_bounds(_builder_t *builder, uint32_t suffix, source::range_t range, value_t (&bounds)[2])
        {
            uint32_t first = _child(builder, suffix, 0);
            uint32_t last = _child(builder, suffix, 1);
            bounds[0] = _value(builder, first);
            bounds[1] = _value(builder, last);
            type_t bound = _type(builder, first);
            type_t wide = is_signed(bound) ? TYPE_INT64 : TYPE_UINT64;
            for (uint32_t index = 0; index < 2; index++)
            {
                bounds[index] = same(bound, wide) ? bounds[index] : _unary_operation(builder, opcode_t::convert, bounds[index], wide, range);
            }
            if ((_node(builder, suffix).flags & syntax::NODE_INCLUSIVE) != 0)
            {
                bounds[1] = _binary_operation(builder, is_signed(wide) ? opcode_t::wrapping_add : opcode_t::saturating_add, bounds[1], _constant(builder, wide, 1), wide, range);
            }
        }

        PYCO_SCRIPT_NOINLINE static uint32_t _fixed_slice(_builder_t *builder, uint32_t node, uint32_t end, type_t fixed)
        {
            const semantic::model_t *model = builder->model;
            uint32_t suffix = _child(builder, node, end - 1);
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            uint32_t first = _child(builder, suffix, 0);
            uint32_t last = _child(builder, suffix, 1);
            semantic::type_t made = {0};
            bool found = semantic::find_array(&model->types, semantic::fixed_element(&model->types, semantic::representation(&model->types, semantic::type_of(model, builder->file, suffix))), &made);
            PYCO_SCRIPT_ASSERT(found, "the checker interned a fixed array's slice's type");
            PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            type_t array = _lowered(model, builder->ir, made);
            _place_t source = _prefix_place(builder, node, end - 1, fixed);
            source = _may_change(builder, node, end - 1, first) || _may_change(builder, node, end - 1, last) ? _kept(builder, source, fixed, range) : source;
            value_t bounds[2] = {};
            _wide_bounds(builder, suffix, range, bounds);
            _place_t places[2] = {destination.slot != 0 ? destination : _temporary(builder, array), source};
            _emit_places(builder, opcode_t::fixed_slice, bounds, 2, nullptr, 0, 0, range, places, 2);
            return places[0].slot;
        }

        // `text.split(separator)` (10, 005/06-1): its pieces as a `[]string` in a temporary, or the declaration's slot
        // it is built in.
        PYCO_SCRIPT_NOINLINE static _values_t _string_split(_builder_t *builder, uint32_t node, uint32_t end, const _given_t &given)
        {
            uint32_t arguments = _child(builder, node, end - 1);
            type_t type = builder->ir->string_type;
            type_t pieces = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, arguments));
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, arguments).end;
            uint32_t argument = _argument_node(builder, _child(builder, arguments, 0));
            _receiver_opened_t opened = _receiver_opened(builder, node, end - 2, type, given, argument, range);
            _method_operand_t separator = {.value = {0}, .place = _place(builder, argument)};
            _place_t text = _receiver_found(builder, node, end - 2, given, opened, false);
            return _method_operation(builder, semantic::resolution_t::string_split, type, text, &separator, destination, pieces, range);
        }

        // A vector's postfix forms (005/08 R3, R5, 15's built-ins), each apart from `_postfix_until`, whose frame every
        // nesting level of an expression holds, so their places add nothing to it (builder_stack_at_the_nesting_limit).
        PYCO_SCRIPT_NOINLINE static _values_t _vector_swizzle_values(_builder_t *builder, uint32_t node, uint32_t end)
        {
            return {{0}, 1, _swizzle_read(builder, node, end).slot, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _vector_made_values(_builder_t *builder, uint32_t node, uint32_t suffix)
        {
            // In a temporary, or a declaration's slot when it is given one.
            type_t type = _suffix_type(builder, node, suffix);
            if (_stopped(builder))
            {
                return {{0}, 0, 0, nullptr};
            }
            _place_t made = builder->destination.slot != 0 ? builder->destination : _temporary(builder, type);
            builder->destination = _no_place(builder);
            _vector_made_into(builder, suffix, type, made);
            return {{0}, 1, made.slot, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _vector_built_in_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            return {{0}, 1, _vector_built_in(builder, built_in, arguments).slot, nullptr};
        }

        // ---- 21's `math` (plans/005-data 09 Q10, R15) ---------------------------------------------------------------

        // A scalar's operation, one a function of 09-1's.
        static opcode_t _math_opcode(semantic::built_in_t built_in)
        {
            switch (built_in)
            {
            case semantic::built_in_t::math_floor:
                return opcode_t::math_floor;
            case semantic::built_in_t::math_ceil:
                return opcode_t::math_ceil;
            case semantic::built_in_t::math_trunc:
                return opcode_t::math_trunc;
            case semantic::built_in_t::math_round:
                return opcode_t::math_round;
            case semantic::built_in_t::math_sqrt:
                return opcode_t::math_sqrt;
            case semantic::built_in_t::math_fract:
                return opcode_t::math_fract;
            case semantic::built_in_t::math_sign:
                return opcode_t::math_sign;
            case semantic::built_in_t::math_radians:
                return opcode_t::math_radians;
            case semantic::built_in_t::math_degrees:
                return opcode_t::math_degrees;
            case semantic::built_in_t::math_mod:
                return opcode_t::math_mod;
            case semantic::built_in_t::math_step:
                return opcode_t::math_step;
            case semantic::built_in_t::math_mix:
                return opcode_t::math_mix;
            case semantic::built_in_t::math_smoothstep:
                return opcode_t::math_smoothstep;
            case semantic::built_in_t::math_sin:
                return opcode_t::math_sin;
            case semantic::built_in_t::math_cos:
                return opcode_t::math_cos;
            case semantic::built_in_t::math_tan:
                return opcode_t::math_tan;
            case semantic::built_in_t::math_asin:
                return opcode_t::math_asin;
            case semantic::built_in_t::math_acos:
                return opcode_t::math_acos;
            case semantic::built_in_t::math_atan:
                return opcode_t::math_atan;
            case semantic::built_in_t::math_exp:
                return opcode_t::math_exp;
            case semantic::built_in_t::math_exp2:
                return opcode_t::math_exp2;
            case semantic::built_in_t::math_log:
                return opcode_t::math_log;
            case semantic::built_in_t::math_log2:
                return opcode_t::math_log2;
            case semantic::built_in_t::math_log10:
                return opcode_t::math_log10;
            case semantic::built_in_t::math_atan2:
                return opcode_t::math_atan2;
            case semantic::built_in_t::math_pow:
                return opcode_t::math_pow;
            case semantic::built_in_t::math_div_floor:
                return opcode_t::div_floor;
            case semantic::built_in_t::math_mod_floor:
                return opcode_t::mod_floor;
            case semantic::built_in_t::math_div_euclid:
                return opcode_t::div_euclid;
            case semantic::built_in_t::math_mod_euclid:
                return opcode_t::mod_euclid;
            default:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a math function of 09-1's or 09-2's on a scalar");
            return opcode_t::math_floor;
        }

        // A component-wise function's code, `vector_math`'s immediate.
        static core::math_function_t _math_function(semantic::built_in_t built_in)
        {
            switch (built_in)
            {
            case semantic::built_in_t::math_floor:
                return core::math_function_t::floor;
            case semantic::built_in_t::math_ceil:
                return core::math_function_t::ceil;
            case semantic::built_in_t::math_trunc:
                return core::math_function_t::trunc;
            case semantic::built_in_t::math_round:
                return core::math_function_t::round;
            case semantic::built_in_t::math_sqrt:
                return core::math_function_t::sqrt;
            case semantic::built_in_t::math_fract:
                return core::math_function_t::fract;
            case semantic::built_in_t::math_sign:
                return core::math_function_t::sign;
            case semantic::built_in_t::math_radians:
                return core::math_function_t::radians;
            case semantic::built_in_t::math_degrees:
                return core::math_function_t::degrees;
            case semantic::built_in_t::math_mod:
                return core::math_function_t::mod;
            case semantic::built_in_t::math_step:
                return core::math_function_t::step;
            case semantic::built_in_t::math_mix:
                return core::math_function_t::mix;
            case semantic::built_in_t::math_smoothstep:
                return core::math_function_t::smoothstep;
            case semantic::built_in_t::math_sin:
                return core::math_function_t::sin;
            case semantic::built_in_t::math_cos:
                return core::math_function_t::cos;
            case semantic::built_in_t::math_tan:
                return core::math_function_t::tan;
            case semantic::built_in_t::math_asin:
                return core::math_function_t::asin;
            case semantic::built_in_t::math_acos:
                return core::math_function_t::acos;
            case semantic::built_in_t::math_atan:
                return core::math_function_t::atan;
            case semantic::built_in_t::math_exp:
                return core::math_function_t::exp;
            case semantic::built_in_t::math_exp2:
                return core::math_function_t::exp2;
            case semantic::built_in_t::math_log:
                return core::math_function_t::log;
            case semantic::built_in_t::math_log2:
                return core::math_function_t::log2;
            case semantic::built_in_t::math_log10:
                return core::math_function_t::log10;
            case semantic::built_in_t::math_atan2:
                return core::math_function_t::atan2;
            case semantic::built_in_t::math_pow:
                return core::math_function_t::pow;
            default:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a component-wise math function");
            return core::math_function_t::floor;
        }

        // 21's matrix and quaternion functions (09-4, R26): their routine by the function and its first argument's
        // type.
        static bool _is_matrix_built_in(semantic::built_in_t built_in)
        {
            switch (built_in)
            {
            case semantic::built_in_t::math_transpose:
            case semantic::built_in_t::math_determinant:
            case semantic::built_in_t::math_inverse:
            case semantic::built_in_t::math_translation:
            case semantic::built_in_t::math_scaling:
            case semantic::built_in_t::math_rotation:
            case semantic::built_in_t::math_rotation3:
            case semantic::built_in_t::math_quat_axis_angle:
            case semantic::built_in_t::math_conjugate:
            case semantic::built_in_t::math_slerp:
                return true;
            default:
                return false;
            }
        }

        static core::matrix_function_t _matrix_function(const program_t *program, semantic::built_in_t built_in, type_t first)
        {
            bool four = is_matrix(program, first) && matrix_count(program, first) == 4;
            switch (built_in)
            {
            case semantic::built_in_t::math_transpose:
                return four ? core::matrix_function_t::transpose4 : core::matrix_function_t::transpose3;
            case semantic::built_in_t::math_determinant:
                return four ? core::matrix_function_t::determinant4 : core::matrix_function_t::determinant3;
            case semantic::built_in_t::math_inverse:
                return is_quaternion(program, first) ? core::matrix_function_t::inverse_quaternion : (four ? core::matrix_function_t::inverse4 : core::matrix_function_t::inverse3);
            case semantic::built_in_t::math_translation:
                return core::matrix_function_t::translation;
            case semantic::built_in_t::math_scaling:
                return core::matrix_function_t::scaling;
            case semantic::built_in_t::math_rotation:
                return core::matrix_function_t::rotation4;
            case semantic::built_in_t::math_rotation3:
                return core::matrix_function_t::rotation3;
            case semantic::built_in_t::math_quat_axis_angle:
                return core::matrix_function_t::quat_axis_angle;
            case semantic::built_in_t::math_conjugate:
                return core::matrix_function_t::conjugate;
            default:
                return core::matrix_function_t::slerp;
            }
        }

        // One `matrix_math` on the arguments' places, the angle's or t's value its one operand, into a temporary of the
        // result's type; a determinant one `matrix_determinant` and its `float` value.
        PYCO_SCRIPT_NOINLINE static _values_t _matrix_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments, type_t type, uint32_t count, source::range_t range)
        {
            type_t first = _arguments_type(builder, arguments, 0);
            core::matrix_function_t function = _matrix_function(builder->ir, built_in, first);
            bool scalar = core::matrix_takes_scalar(function);
            _place_t places[3] = {_no_place(builder), _no_place(builder), _no_place(builder)};
            value_t operand = {0};
            uint32_t place_count = 1;
            for (uint32_t index = 0; index < count && index < 3 && !_stopped(builder); index++)
            {
                if (scalar && index + 1 == count)
                {
                    operand = _arguments_value(builder, arguments, index);
                }
                else if (place_count < 3)
                {
                    places[place_count++] = _arguments_vector(builder, arguments, index, _arguments_type(builder, arguments, index), _arguments_change(builder, arguments, index, count), range);
                }
            }
            if (_stopped(builder))
            {
                return {{0}, 1, 0, nullptr};
            }
            uint32_t immediate = static_cast<uint32_t>(function);
            if (function == core::matrix_function_t::determinant3 || function == core::matrix_function_t::determinant4)
            {
                uint32_t made = _emit_places(builder, opcode_t::matrix_determinant, nullptr, 0, &TYPE_FLOAT32, 1, immediate, range, places + 1, place_count - 1);
                return {made == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, made).first_result}, 1, 0, nullptr};
            }
            places[0] = _temporary(builder, type);
            _emit_places(builder, opcode_t::matrix_math, &operand, scalar ? 1 : 0, nullptr, 0, immediate, range, places, place_count);
            return {{0}, 1, places[0].slot, nullptr};
        }

        // A `strings` function's code (core::strings_function_t), by its built-in; a parser's `T` is its result's,
        // the `?T` it is built into.
        static core::strings_function_t _strings_function(semantic::built_in_t built_in)
        {
            switch (built_in)
            {
            case semantic::built_in_t::strings_to_upper:
                return core::strings_function_t::to_upper;
            case semantic::built_in_t::strings_to_lower:
                return core::strings_function_t::to_lower;
            case semantic::built_in_t::strings_repeat:
                return core::strings_function_t::repeat;
            case semantic::built_in_t::strings_join:
                return core::strings_function_t::join;
            case semantic::built_in_t::strings_pad_left:
                return core::strings_function_t::pad_left;
            case semantic::built_in_t::strings_pad_right:
                return core::strings_function_t::pad_right;
            case semantic::built_in_t::strings_from_bytes:
                return core::strings_function_t::from_bytes;
            case semantic::built_in_t::strings_to_bytes:
                return core::strings_function_t::to_bytes;
            case semantic::built_in_t::strings_parse_int:
                return core::strings_function_t::parse_int;
            case semantic::built_in_t::strings_parse_float:
                return core::strings_function_t::parse_float;
            default:
                PYCO_SCRIPT_ASSERT(false, "a strings function (semantic::is_strings_function)");
                return core::strings_function_t::to_upper;
            }
        }

        // A `strings` call (22, 005-data 10 R5): one `strings_call` on its arguments' places, `repeat`'s count and a
        // padding's width and fill its operands, read in order, into the declaration's slot it is built in or a
        // temporary of its result's type. A place read after a later argument that may change it is kept first (04's
        // order, 005/01 R5, AQ281).
        PYCO_SCRIPT_NOINLINE static _values_t _strings_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            type_t type = _arguments_result(builder, arguments);
            uint32_t count = _arguments_count(builder, arguments);
            source::range_t range = _arguments_range(builder, arguments, true);
            _place_t places[3] = {_no_place(builder), _no_place(builder), _no_place(builder)};
            value_t operands[2] = {};
            uint32_t place_count = 1;
            uint32_t operand_count = 0;
            for (uint32_t index = 0; index < count && !_stopped(builder); index++)
            {
                type_t given = _arguments_type(builder, arguments, index);
                if (is_scalar(given))
                {
                    if (operand_count < 2)
                    {
                        operands[operand_count++] = _arguments_value(builder, arguments, index);
                    }
                }
                else if (place_count < 3)
                {
                    _place_t place = _arguments_place(builder, arguments, index);
                    places[place_count++] = _arguments_change(builder, arguments, index, count) ? _kept(builder, place, given, range) : place;
                }
            }
            if (_stopped(builder))
            {
                return {{0}, 1, 0, nullptr};
            }
            places[0] = destination.slot != 0 ? destination : _temporary(builder, type);
            _emit_places(builder, opcode_t::strings_call, operands, operand_count, nullptr, 0, static_cast<uint32_t>(_strings_function(built_in)), range, places, place_count);
            return {{0}, 1, places[0].slot, nullptr};
        }

        // A `math` call: on scalars, one operation on its arguments' values; on a float vector or a `quat`, one on
        // their places, a scalar standing for a vector (U3) made one of its value first, as `clamp`'s bounds are
        // (`_vector_operand`). Never lowered here: a target maps each operation or lowers it itself (D2).
        PYCO_SCRIPT_NOINLINE static _values_t _math_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            // A declaration's slot is never this call's, whose result goes into a temporary, nor any call's among its
            // arguments (AQ82): cleared before they are built. (AQ420: `mt := math.translation(vec3(...))` built its
            // argument's vec3 into mt's mat4 slot, a store the verifier refused.)
            _drop_destination(builder);
            type_t type = _arguments_result(builder, arguments);
            uint32_t count = _arguments_count(builder, arguments);
            source::range_t range = _arguments_range(builder, arguments, false);
            type_t first = _arguments_type(builder, arguments, 0);
            if (_stopped(builder))
            {
                return {{0}, 0, 0, nullptr};
            }
            if (_is_matrix_built_in(built_in))
            {
                return _matrix_values(builder, built_in, arguments, type, count, range);
            }
            if (math_components(builder->ir, type) == 0 && math_components(builder->ir, first) == 0)
            {
                value_t operands[3] = {};
                for (uint32_t index = 0; index < count && index < 3; index++)
                {
                    operands[index] = _arguments_value(builder, arguments, index);
                }
                if (_stopped(builder))
                {
                    return {operands[0], 1, 0, nullptr};
                }
                return {_operation(builder, _math_opcode(built_in), operands, count < 3 ? count : 3, type, range), 1, 0, nullptr};
            }
            // The vectors' type: the result's, or a `float` result's arguments'.
            type_t vector = math_components(builder->ir, type) != 0 ? type : first;
            _place_t places[4] = {_no_place(builder), _no_place(builder), _no_place(builder), _no_place(builder)};
            for (uint32_t index = 0; index < count && index < 3 && !_stopped(builder); index++)
            {
                places[index + 1] = _arguments_vector(builder, arguments, index, vector, _arguments_change(builder, arguments, index, count), range);
            }
            switch (built_in)
            {
            case semantic::built_in_t::math_dot:
            case semantic::built_in_t::math_length:
            case semantic::built_in_t::math_distance:
            {
                opcode_t opcode = built_in == semantic::built_in_t::math_dot ? opcode_t::vector_dot : built_in == semantic::built_in_t::math_length ? opcode_t::vector_length : opcode_t::vector_distance;
                uint32_t made = _emit_places(builder, opcode, nullptr, 0, &TYPE_FLOAT32, 1, 0, range, places + 1, count);
                return {made == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, made).first_result}, 1, 0, nullptr};
            }
            case semantic::built_in_t::math_normalize:
            case semantic::built_in_t::math_cross:
            {
                places[0] = _temporary(builder, type);
                _vector_operation(builder, built_in == semantic::built_in_t::math_normalize ? opcode_t::vector_normalize : opcode_t::vector_cross, places[0], places + 1, count, nullptr, range);
                return {{0}, 1, places[0].slot, nullptr};
            }
            default:
                places[0] = _temporary(builder, type);
                _emit_places(builder, opcode_t::vector_math, nullptr, 0, nullptr, 0, static_cast<uint32_t>(_math_function(built_in)), range, places, count + 1);
                return {{0}, 1, places[0].slot, nullptr};
            }
        }

        // A built-in's call, or a function made of it (03, 08, 15, 21, 22; plans/006-abstraction 01 R18): its values,
        // by the one lowering each built-in has.
        // `must(maybe)`'s values (08): the value's place, a struct's copied out whole into a temporary or a
        // declaration's slot.
        PYCO_SCRIPT_NOINLINE static _values_t _must_values(_builder_t *builder, const _built_in_arguments_t &arguments)
        {
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            bool several = false;
            _place_t value = _must(builder, arguments, &several);
            source::range_t range = _arguments_range(builder, arguments, false);
            if (several || value.slot == 0)
            {
                return _payload_values(builder, value, range); // a result's success values (R3)
            }
            type_t type = _place_type(builder, value);
            if (!is_structure(type))
            {
                return {_load(builder, value, type, range), 1, 0, nullptr};
            }
            _place_t copy = destination.slot != 0 ? destination : _temporary(builder, type);
            _copy(builder, copy, value, range);
            return {{0}, 1, copy.slot, nullptr};
        }

        // ---- a built-in's form (AQ427) --------------------------------------------------------------------------
        //
        // A built-in's call is one level of a call's nesting, so its dispatch's frame is on the nesting limit's stack
        // once a level. Its family is found first, with nothing built, and its values built through a table of one
        // signature: one call site, whatever the families' number (608 bytes on debug at 006-02-1, a scalar call's
        // work inlined in it).

        enum class _built_in_form_t : uint32_t
        {
            assertion,
            must,
            checked,  // `checked_add`, `checked_sub`, `checked_mul`, `checked_neg`, `checked_convert`
            math,     // 21's (09)
            strings,  // 22's (10)
            outright, // any other deliberate conversion of a value that is no scalar (03, 16; AQ610)
            vector,   // 005/08: 15's built-ins
            scalar,   // any other: a scalar function's call, or a scalar's deliberate conversion's (03)
            count,
        };

        using _built_in_handler_t = _values_t (*)(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments);

        PYCO_SCRIPT_NOINLINE static _built_in_form_t _built_in_form(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            if (built_in == semantic::built_in_t::assertion)
            {
                return _built_in_form_t::assertion;
            }
            if (built_in == semantic::built_in_t::must)
            {
                return _built_in_form_t::must;
            }
            if (built_in == semantic::built_in_t::checked_add || built_in == semantic::built_in_t::checked_sub || built_in == semantic::built_in_t::checked_mul || built_in == semantic::built_in_t::checked_neg ||
                built_in == semantic::built_in_t::checked_convert)
            {
                return _built_in_form_t::checked;
            }
            if (semantic::is_math_function(built_in))
            {
                return _built_in_form_t::math;
            }
            if (semantic::is_strings_function(built_in))
            {
                return _built_in_form_t::strings;
            }
            type_t result = _arguments_result(builder, arguments);
            if (_converts_outright(built_in) && is_structure(result))
            {
                return _built_in_form_t::outright; // a distinct vector's too, before 15's built-ins
            }
            return is_vector(builder->ir, result) ? _built_in_form_t::vector : _built_in_form_t::scalar;
        }

        PYCO_SCRIPT_NOINLINE static _values_t _assertion_values(_builder_t *builder, semantic::built_in_t, const _built_in_arguments_t &arguments)
        {
            _assertion(builder, arguments);
            return {{0}, 0, 0, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _must_form_values(_builder_t *builder, semantic::built_in_t, const _built_in_arguments_t &arguments)
        {
            return _must_values(builder, arguments);
        }

        PYCO_SCRIPT_NOINLINE static _values_t _checked_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            return {{0}, 1, _checked(builder, built_in, arguments), nullptr};
        }

        // `saturating_convert`, `wrapping_convert` and `bit_cast` of a value that is no scalar, which converts to
        // itself, or to or from its base alone (16), so its value is the argument's: copied into a temporary or a
        // declaration's slot, as `must`'s is (AQ610).
        PYCO_SCRIPT_NOINLINE static _values_t _outright_values(_builder_t *builder, semantic::built_in_t, const _built_in_arguments_t &arguments)
        {
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            type_t type = _arguments_result(builder, arguments);
            source::range_t range = _arguments_range(builder, arguments, true);
            _place_t value = _arguments_place(builder, arguments, 0);
            if (_stopped(builder) || value.slot == 0)
            {
                return {{0}, 1, 0, nullptr};
            }
            _place_t copy = destination.slot != 0 ? destination : _temporary(builder, type);
            _copy(builder, copy, value, range);
            return {{0}, 1, copy.slot, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _scalar_values(_builder_t *builder, semantic::built_in_t built_in, const _built_in_arguments_t &arguments)
        {
            return {_built_in(builder, built_in, arguments), 1, 0, nullptr};
        }

        struct _built_in_handlers_t
        {
            _built_in_handler_t handlers[static_cast<uint32_t>(_built_in_form_t::count)];
        };

        static constexpr _built_in_handlers_t _built_in_handlers()
        {
            _built_in_handlers_t table = {};
            table.handlers[static_cast<uint32_t>(_built_in_form_t::assertion)] = _assertion_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::must)] = _must_form_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::checked)] = _checked_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::math)] = _math_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::strings)] = _strings_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::outright)] = _outright_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::vector)] = _vector_built_in_values;
            table.handlers[static_cast<uint32_t>(_built_in_form_t::scalar)] = _scalar_values;
            return table;
        }

        static constexpr _built_in_handlers_t _BUILT_IN_HANDLERS = _built_in_handlers();

        static constexpr bool _every_built_in_handled()
        {
            for (uint32_t form = 0; form < static_cast<uint32_t>(_built_in_form_t::count); form++)
            {
                if (_BUILT_IN_HANDLERS.handlers[form] == nullptr)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(_every_built_in_handled(), "every built-in form has its handler");

        // The dispatch, the arguments made in its own frame, which is the one between a built-in's call and its
        // arguments' as the nesting limit's stack counts it; every family's work through its handler (AQ427).
        PYCO_SCRIPT_NOINLINE static _values_t _built_in_values(_builder_t *builder, semantic::built_in_t built_in, uint32_t node, uint32_t suffix, semantic::type_t form, const value_t *values, const _place_t *places)
        {
            const _built_in_arguments_t arguments = {.node = node, .suffix = suffix, .form = form, .values = values, .places = places};
            return _BUILT_IN_HANDLERS.handlers[static_cast<uint32_t>(_built_in_form(builder, built_in, arguments))](builder, built_in, arguments);
        }

        // ---- a postfix's form (AQ427) ---------------------------------------------------------------------------
        //
        // Every level of a call's nesting passes through `_postfix_until`, so its frame is on the nesting limit's stack
        // once a level. Without optimization each call site keeps its own arguments' and result's slots, so its
        // branches, a call each and a method's receiver among them, grew that frame with every form added (1,056 bytes
        // on debug at 006-02-1). The postfix is classified first, out of line and with nothing built (`_postfix_of`),
        // and its form is then built through a table of one signature: one call site, whatever the forms' number.
        // Each handler stands on the stack only for its own form.

        // What a postfix up to `end` is, in the order its tests are made.
        enum class _postfix_form_t : uint32_t
        {
            nothing,          // no suffix past the callee
            optional_steps,   // a path that ends in an optional's step (`?.`)
            vector_swizzle,   // 005/08 R5
            case_value,       // an enum's case, with its payload
            string_method,    // a string's `length` or `byte`
            string_search,    // `find`, `contains`, `starts_with`, `ends_with`, `trim`
            array_method,     // 09's methods
            map_method,       // 09's
            string_split,     // 10's
            slice,            // a string's, an array's or a fixed array's
            index,            // a map's or an array's element
            method_call,      // 005/02 R2
            property,         // a property of the host's, got (20)
            vector_make,      // a vector's constructor (005/08 R3)
            conversion,       // a type's conversion
            call,             // a script function's, or a parameter's of a function type (006/01 R14)
            built_in_call,    // a built-in function's
            unresolved,       // nothing the checker lets through
            count,
        };

        struct _postfix_t
        {
            uint32_t callee; // the callee's node: `shapes.area(...)`'s selector stands for the function
            uint32_t next;   // the first suffix after the callee, past a deliberate conversion's type argument
            _postfix_form_t form;
        };

        using _postfix_handler_t = _values_t (*)(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &postfix);

        // The postfix's form up to suffix `end`, by its suffixes' kinds and the resolutions the checker recorded:
        // nothing is built here, so this frame is gone before any part is built.
        PYCO_SCRIPT_NOINLINE static _postfix_t _postfix_of(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            _postfix_t postfix = {.callee = _child(builder, node, 0), .next = 1, .form = _postfix_form_t::nothing};
            if (end > 2 && semantic::resolution_of(builder->model, builder->file, _child(builder, node, 1)) == semantic::resolution_t::export_name)
            {
                postfix.callee = _child(builder, node, 1); // `shapes.area(...)`: the selector stands for the function
                postfix.next = 2;
            }
            if (postfix.next < end && semantic::resolution_of(builder->model, builder->file, _child(builder, node, postfix.next)) == semantic::resolution_t::type_argument)
            {
                postfix.next++; // a deliberate conversion's type argument, which its use type gives
            }
            if (postfix.next >= end)
            {
                return postfix;
            }
            uint32_t last = _child(builder, node, end - 1);
            semantic::resolution_t resolution = semantic::resolution_of(builder->model, builder->file, last);
            if (_ends_in_step(builder, node, end))
            {
                postfix.form = _postfix_form_t::optional_steps;
            }
            else if (end > 1 && _kind(builder, last) == node_kind_t::selector && resolution == semantic::resolution_t::vector_swizzle)
            {
                postfix.form = _postfix_form_t::vector_swizzle;
            }
            else if (end > 2 && resolution == semantic::resolution_t::case_value)
            {
                postfix.form = _postfix_form_t::case_value;
            }
            else if (end > 2 && (resolution == semantic::resolution_t::string_length || resolution == semantic::resolution_t::string_byte))
            {
                postfix.form = _postfix_form_t::string_method;
            }
            else if (end > 2 && (resolution == semantic::resolution_t::string_find || resolution == semantic::resolution_t::string_contains || resolution == semantic::resolution_t::string_starts_with ||
                                 resolution == semantic::resolution_t::string_ends_with || resolution == semantic::resolution_t::string_trim))
            {
                postfix.form = _postfix_form_t::string_search;
            }
            else if (end > 2 && resolution >= semantic::resolution_t::array_length && resolution <= semantic::resolution_t::array_swap)
            {
                postfix.form = _postfix_form_t::array_method;
            }
            else if (end > 2 && resolution >= semantic::resolution_t::map_length && resolution <= semantic::resolution_t::map_values)
            {
                postfix.form = _postfix_form_t::map_method;
            }
            else if (end > 2 && resolution == semantic::resolution_t::string_split)
            {
                postfix.form = _postfix_form_t::string_split;
            }
            else if (end > 1 && _kind(builder, last) == node_kind_t::slice)
            {
                postfix.form = _postfix_form_t::slice;
            }
            else if (end > 1 && _kind(builder, last) == node_kind_t::bracket)
            {
                postfix.form = _postfix_form_t::index;
            }
            else if (end > 2 && resolution == semantic::resolution_t::method_call)
            {
                postfix.form = _postfix_form_t::method_call;
            }
            else if (_names_a_property(builder, last))
            {
                postfix.form = _postfix_form_t::property;
            }
            else
            {
                switch (semantic::resolution_of(builder->model, builder->file, _child(builder, node, postfix.next)))
                {
                case semantic::resolution_t::vector_make:
                    postfix.form = _postfix_form_t::vector_make;
                    break;
                case semantic::resolution_t::conversion:
                    postfix.form = _postfix_form_t::conversion;
                    break;
                case semantic::resolution_t::call:
                case semantic::resolution_t::call_through: // a parameter of a function type's (006/01 R14)
                    postfix.form = _postfix_form_t::call;
                    break;
                case semantic::resolution_t::built_in_call:
                    postfix.form = _postfix_form_t::built_in_call;
                    break;
                default:
                    postfix.form = _postfix_form_t::unresolved;
                    break;
                }
            }
            return postfix;
        }

        static _values_t _nothing_postfix(_builder_t *, uint32_t, uint32_t, const _postfix_t &)
        {
            return {{0}, 0, 0, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _optional_steps_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _optional_steps(builder, node, end);
        }

        // A swizzle's value goes into a temporary of its own type: a declaration's slot is no call's in its vector
        // (AQ82, AQ420).
        PYCO_SCRIPT_NOINLINE static _values_t _vector_swizzle_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            _drop_destination(builder);
            return _vector_swizzle_values(builder, node, end); // 005/08 R5
        }

        PYCO_SCRIPT_NOINLINE static _values_t _case_value_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _case_value(builder, node, end);
        }

        PYCO_SCRIPT_NOINLINE static _values_t _string_method_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            semantic::resolution_t resolution = semantic::resolution_of(builder->model, builder->file, _child(builder, node, end - 1));
            return _string_method(builder, node, end, resolution == semantic::resolution_t::string_length, _given_t{_no_place(builder), nullptr});
        }

        PYCO_SCRIPT_NOINLINE static _values_t _string_search_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _string_search(builder, node, end, semantic::resolution_of(builder->model, builder->file, _child(builder, node, end - 1)), _given_t{_no_place(builder), nullptr});
        }

        PYCO_SCRIPT_NOINLINE static _values_t _array_method_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _array_method(builder, node, end, semantic::resolution_of(builder->model, builder->file, _child(builder, node, end - 1)), _given_t{_no_place(builder), nullptr});
        }

        PYCO_SCRIPT_NOINLINE static _values_t _map_method_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _map_method(builder, node, end, semantic::resolution_of(builder->model, builder->file, _child(builder, node, end - 1)), _given_t{_no_place(builder), nullptr});
        }

        PYCO_SCRIPT_NOINLINE static _values_t _string_split_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            return _string_split(builder, node, end, _given_t{_no_place(builder), nullptr});
        }

        // A string's, an array's or a fixed array's, by the type the slice has, its prefix's (09, 10).
        PYCO_SCRIPT_NOINLINE static _values_t _slice_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            type_t sliced = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, _child(builder, node, end - 1)));
            if (is_fixed(builder->ir, sliced))
            {
                return {{0}, 1, _fixed_slice(builder, node, end, sliced), nullptr};
            }
            return {{0}, 1, is_array(builder->ir, sliced) ? _array_slice(builder, node, end, sliced) : _string_slice(builder, node, end), nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _index_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            bool map = is_map(builder->ir, _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, _child(builder, node, end - 1))));
            return map ? _map_index(builder, node, end) : _array_index(builder, node, end);
        }

        // A method's call (005/02 R2): its receiver, the value before its selector, in place. A declaration's slot is
        // this call's, never a call's in the receiver (AQ82). A distinct scalar's receiver is its value, and a mutable
        // method's is written back into its variable or its field (R2).
        PYCO_SCRIPT_NOINLINE static _values_t _method_call_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            uint32_t last = _child(builder, node, end - 1);
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            semantic::symbol_t method = _symbol(builder, _child(builder, node, end - 2));
            if (semantic::symbol(builder->model, method).kind == semantic::symbol_kind_t::member)
            {
                // A member's call (006/02 R6, R12): the interface value before the selector its receiver, in place,
                // one through an element found last, after every argument, as a method's is (AQ207); a `mutable`
                // member's block is made its own by the call's row.
                const semantic::symbol_row_t &named = semantic::symbol(builder->model, method);
                type_t interface = _lowered(builder->model, builder->ir, semantic::symbol(builder->model, named.target).type); // the member's interface
                bool writes = (named.flags & semantic::SYMBOL_MUTABLE) != 0;
                _receiver_t receiver = {.place = _no_place(builder), .value = {0}, .scalar = false, .written_back = false, .variable = _NO_VARIABLE, .field = _no_place(builder), .interface = interface};
                if (_element_path(builder, node, end - 2))
                {
                    receiver.deferred = true;
                    receiver.writable = writes;
                    receiver.node = node;
                    receiver.end = end - 2;
                }
                else
                {
                    receiver.place = _by_reference(builder, node, end - 2, _prefix_place(builder, node, end - 2, interface), _written_beside(builder, last, 0), _range(builder, node));
                }
                builder->destination = destination;
                source::range_t range = _range(builder, node);
                range.end = _range(builder, last).end;
                return _call(builder, range, _child(builder, node, end - 2), last, &receiver);
            }
            type_t receiver_type = _lowered(builder->model, builder->ir, _receiver_type(builder->model, method));
            _receiver_t receiver = {.place = _no_place(builder), .value = {0}, .scalar = !is_structure(receiver_type), .written_back = false, .variable = _NO_VARIABLE, .field = _no_place(builder)};
            bool mutating = (semantic::symbol(builder->model, method).flags & semantic::SYMBOL_MUTABLE) != 0;
            if (_element_path(builder, node, end - 2))
            {
                // An element's receiver, or a scalar's through one (06 R4): a `&mutable` argument for a mutable method
                // and a `&` one otherwise (11), so found last, after every argument (AQ207), by `_call`.
                receiver.deferred = true;
                receiver.writable = mutating;
                receiver.node = node;
                receiver.end = end - 2;
                receiver.written_back = receiver.scalar && mutating;
            }
            else if (!receiver.scalar)
            {
                receiver.place = _by_reference(builder, node, end - 2, _prefix_place(builder, node, end - 2, receiver_type), _written_beside(builder, last, 0), _range(builder, node));
            }
            else
            {
                uint32_t from = _fields_from(builder, node, end - 2);
                uint32_t base = _child(builder, node, 0);
                if (end - 2 == 1)
                {
                    receiver.value = _value(builder, base);
                    node_kind_t kind = _kind(builder, base);
                    receiver.variable = kind == node_kind_t::name || kind == node_kind_t::receiver ? _variable(builder, _symbol(builder, base)) : _NO_VARIABLE;
                }
                else if (from < end - 2)
                {
                    receiver.field = _fields_place(builder, node, from, end - 2);
                    receiver.value = _load(builder, receiver.field, receiver_type, _range(builder, node));
                }
                else
                {
                    // A call's or a conversion's value, folded when the checker folded it.
                    semantic::value_t folded = semantic::value_of(builder->model, builder->file, _child(builder, node, end - 3));
                    receiver.value = folded._value != 0 ? _model_constant(builder, folded) : _result_value(_postfix_until(builder, node, end - 2), 0);
                }
                receiver.written_back = mutating;
            }
            builder->destination = destination;
            source::range_t range = _range(builder, node);
            range.end = _range(builder, last).end;
            return _call(builder, range, _child(builder, node, end - 2), last, &receiver);
        }

        // ---- properties (20 "Properties", plans/007-boundary 02 B11, U7)
        // ---------------------------------------------

        // The IR's type of the handle a property is of.
        static type_t _property_handle(_builder_t *builder, semantic::symbol_t property)
        {
            return _lowered(builder->model, builder->ir, semantic::symbol(builder->model, semantic::symbol(builder->model, property).target).type);
        }

        // A call of a property's getter (`function` 0) or its setter (1) by its row among the program's.
        static uint32_t _property_call(_builder_t *builder, semantic::symbol_t property, uint32_t function, const value_t *operands, uint32_t operand_count, const type_t *result, const _place_t *place, source::range_t range)
        {
            const uint32_t *found = core::find(&builder->ir->_by_host, semantic::symbol(builder->model, property).first_field + function);
            if (found == nullptr)
            {
                _faulted(builder); // one the program doesn't list
            }
            return _stopped(builder) || builder->current == NO_BLOCK ? UINT32_MAX : _emit_places(builder, opcode_t::host_call, operands, operand_count, result, result != nullptr ? 1 : 0, *found, range, place, place != nullptr ? 1 : 0);
        }

        // A property's value: a scalar's, or a record's in `destination` or a temporary.
        static _values_t _property_get(_builder_t *builder, semantic::symbol_t property, value_t handle, _place_t destination, source::range_t range)
        {
            type_t type = _lowered(builder->model, builder->ir, semantic::symbol(builder->model, property).type);
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return {{0}, 0, 0, nullptr};
            }
            if (is_structure(type))
            {
                _place_t made = destination.slot != 0 ? destination : _temporary(builder, type);
                PYCO_SCRIPT_UNUSED(_property_call(builder, property, 0, &handle, 1, nullptr, &made, range));
                return {{0}, 1, made.slot, nullptr};
            }
            uint32_t instruction = _property_call(builder, property, 0, &handle, 1, &type, nullptr, range);
            return {instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result}, 1, 0, nullptr};
        }

        // A property's write: `value` a scalar's, `place` a record's.
        static void _property_set(_builder_t *builder, semantic::symbol_t property, value_t handle, value_t value, _place_t place, source::range_t range)
        {
            const value_t operands[2] = {handle, value};
            PYCO_SCRIPT_UNUSED(_property_call(builder, property, 1, operands, place.slot != 0 ? 1 : 2, nullptr, place.slot != 0 ? &place : nullptr, range));
        }

        // The handle before suffix `end` of a postfix, evaluated.
        static value_t _handle_before(_builder_t *builder, uint32_t node, uint32_t end)
        {
            if (end == 1)
            {
                return _value(builder, _child(builder, node, 0));
            }
            uint32_t from = _fields_from(builder, node, end);
            if (from < end)
            {
                return _load(builder, _fields_place(builder, node, from, end, true), _property_handle(builder, _symbol(builder, _child(builder, node, end))), _range(builder, node));
            }
            return _result_value(_postfix_until(builder, node, end), 0);
        }

        // `thing.position`, its getter called; or, where a statement is writing a part of it, the slot it was got into.
        PYCO_SCRIPT_NOINLINE static _values_t _property_postfix(_builder_t *builder, uint32_t node, uint32_t end, const _postfix_t &)
        {
            if (builder->held_property.node == node && builder->held_property.from == end)
            {
                return {{0}, 1, builder->held_property.slot, nullptr};
            }
            _place_t destination = builder->destination;
            builder->destination = _no_place(builder);
            uint32_t suffix = _child(builder, node, end - 1);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            value_t handle = _handle_before(builder, node, end - 1);
            return _property_get(builder, _symbol(builder, suffix), handle, destination, range);
        }

        // A constructor takes a declaration's slot before its arguments are built, so none is a call's among them
        // (AQ82, AQ420).
        PYCO_SCRIPT_NOINLINE static _values_t _vector_make_postfix(_builder_t *builder, uint32_t node, uint32_t, const _postfix_t &postfix)
        {
            return _vector_made_values(builder, node, _child(builder, node, postfix.next)); // a vector's constructor (005/08 R3)
        }

        // A conversion's value is its argument's place or a temporary: a declaration's slot is no call's in its
        // argument (AQ82, AQ420).
        PYCO_SCRIPT_NOINLINE static _values_t _conversion_postfix(_builder_t *builder, uint32_t node, uint32_t, const _postfix_t &postfix)
        {
            uint32_t suffix = _child(builder, node, postfix.next);
            _drop_destination(builder);
            if (is_structure(_suffix_type(builder, node, suffix)))
            {
                // A distinct struct's conversion to or from its base is its value's place (005/02 R4), a field's copied
                // out, so the value is a slot's whole, as a call's struct result is.
                uint32_t argument = _child(builder, suffix, 0);
                _place_t place = _place(builder, argument);
                if (place.count != 0)
                {
                    _place_t copy = _temporary(builder, _suffix_type(builder, node, suffix));
                    _copy(builder, copy, place, _range(builder, argument));
                    place = copy;
                }
                return {{0}, 1, place.slot, nullptr};
            }
            return {_conversion(builder, node, suffix), 1, 0, nullptr};
        }

        PYCO_SCRIPT_NOINLINE static _values_t _call_postfix(_builder_t *builder, uint32_t node, uint32_t, const _postfix_t &postfix)
        {
            uint32_t suffix = _child(builder, node, postfix.next);
            source::range_t range = _range(builder, node);
            range.end = _range(builder, suffix).end;
            return _call(builder, range, postfix.callee, suffix, nullptr);
        }

        // The lowering a made function shares (R18).
        PYCO_SCRIPT_NOINLINE static _values_t _built_in_call_postfix(_builder_t *builder, uint32_t node, uint32_t, const _postfix_t &postfix)
        {
            return _built_in_values(builder, semantic::symbol(builder->model, _symbol(builder, postfix.callee)).built_in, node, _child(builder, node, postfix.next), {0}, nullptr, nullptr);
        }

        // The checker resolves every suffix a compiled program holds to one of the above or folds it, so a kind it lets
        // through unresolved fails here (AQ89); without asserts, the compile ends `faulted`.
        static _values_t _unresolved_postfix(_builder_t *builder, uint32_t, uint32_t, const _postfix_t &)
        {
            PYCO_SCRIPT_ASSERT(false, "a call, a conversion or a built-in's call");
            _faulted(builder);
            return {{0}, 0, 0, nullptr};
        }

        struct _postfix_handlers_t
        {
            _postfix_handler_t handlers[static_cast<uint32_t>(_postfix_form_t::count)];
        };

        // Each form's handler, set by its form, so the table holds them in any order; every form has one.
        static constexpr _postfix_handlers_t _postfix_handlers()
        {
            _postfix_handlers_t table = {};
            table.handlers[static_cast<uint32_t>(_postfix_form_t::nothing)] = _nothing_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::optional_steps)] = _optional_steps_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::vector_swizzle)] = _vector_swizzle_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::case_value)] = _case_value_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::string_method)] = _string_method_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::string_search)] = _string_search_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::array_method)] = _array_method_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::map_method)] = _map_method_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::string_split)] = _string_split_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::slice)] = _slice_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::index)] = _index_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::method_call)] = _method_call_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::property)] = _property_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::vector_make)] = _vector_make_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::conversion)] = _conversion_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::call)] = _call_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::built_in_call)] = _built_in_call_postfix;
            table.handlers[static_cast<uint32_t>(_postfix_form_t::unresolved)] = _unresolved_postfix;
            return table;
        }

        static constexpr _postfix_handlers_t _POSTFIX_HANDLERS = _postfix_handlers();

        static constexpr bool _every_postfix_handled()
        {
            for (uint32_t form = 0; form < static_cast<uint32_t>(_postfix_form_t::count); form++)
            {
                if (_POSTFIX_HANDLERS.handlers[form] == nullptr)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(_every_postfix_handled(), "every postfix form has its handler");

        // The postfix's values up to suffix `end`: its form found, then built through its handler, so this frame, which
        // every level of a call's nesting holds, keeps the form alone (R11, AQ427).
        PYCO_SCRIPT_NOINLINE static _values_t _postfix_until(_builder_t *builder, uint32_t node, uint32_t end)
        {
            _postfix_t postfix = _postfix_of(builder, node, end);
            return _POSTFIX_HANDLERS.handlers[static_cast<uint32_t>(postfix.form)](builder, node, end, postfix);
        }

        // A postfix's values, or a folded one's constant. A struct's value is evaluated for what it does.
        static _values_t _values(_builder_t *builder, uint32_t node)
        {
            semantic::value_t value = semantic::value_of(builder->model, builder->file, node);
            if (value._value != 0)
            {
                return {_model_constant(builder, value), 1, 0, nullptr};
            }
            if (_kind(builder, node) == node_kind_t::postfix && _fields_from(builder, node, _count(builder, node)) == _count(builder, node))
            {
                return _postfix_until(builder, node, _count(builder, node));
            }
            if (_kind(builder, node) == node_kind_t::try_expression && semantic::kind_of(&builder->model->types, semantic::type_of(builder->model, builder->file, node)) == semantic::type_kind_t::results)
            {
                // `try` of a result's several success values, as a call's results (R3).
                bool several = false;
                _place_t payload = _try(builder, node, &several);
                return _payload_values(builder, payload, _range(builder, node));
            }
            if (is_structure(_type(builder, node)))
            {
                PYCO_SCRIPT_UNUSED(_place(builder, node));
                return {{0}, 0, 0, nullptr};
            }
            return {_value(builder, node), 1, 0, nullptr};
        }

        // The struct result at `index` of a call's declared results, as its place.
        static _place_t _result_place(const _builder_t *builder, const _values_t &values, uint32_t index)
        {
            uint32_t structs = 0;
            for (uint32_t result = 0; result < index; result++)
            {
                structs += is_structure(values.types[result]) ? 1 : 0;
            }
            return {.slot = values.first_slot + structs, .first = builder->path.count, .count = 0};
        }

        // The scalar result at `index` of a call's declared results, as its value.
        static value_t _result_value(const _values_t &values, uint32_t index)
        {
            uint32_t scalars = 0;
            for (uint32_t result = 0; values.types && result < index; result++)
            {
                scalars += is_structure(values.types[result]) ? 0 : 1;
            }
            return {values.first._value + (values.types ? scalars : index)};
        }

        // ---- the forms' table (AQ427) ----------------------------------------------------------------------------
        //
        // Every level of an expression passes through `_value`, so its frame is on the nesting limit's stack once a
        // level. Without optimization each call site keeps its own arguments' and result's slots, so a switch with a
        // call per form grew that frame with every form added (336 bytes on debug at 006-02-1). The forms are reached
        // through a table of one signature instead: one call site, whatever their number. A form whose own function
        // takes other arguments has an adapter here, which stands on the stack only for its own form.

        using _value_form_t = value_t (*)(_builder_t *builder, uint32_t node);

        // Nothing a compiled program holds.
        static value_t _no_value_form(_builder_t *builder, uint32_t)
        {
            _faulted(builder);
            return {0};
        }

        PYCO_SCRIPT_NOINLINE static value_t _parenthesized_form(_builder_t *builder, uint32_t node)
        {
            return _value(builder, _child(builder, node, 0));
        }

        PYCO_SCRIPT_NOINLINE static value_t _variable_form(_builder_t *builder, uint32_t node)
        {
            uint32_t variable = _variable(builder, _symbol(builder, node));
            return variable == _NO_VARIABLE ? value_t{0} : core::at(&builder->values, variable);
        }

        PYCO_SCRIPT_NOINLINE static value_t _match_form(_builder_t *builder, uint32_t node)
        {
            return _match(builder, node, true);
        }

        PYCO_SCRIPT_NOINLINE static value_t _fallback_form(_builder_t *builder, uint32_t node)
        {
            return _fallback(builder, node, nullptr);
        }

        PYCO_SCRIPT_NOINLINE static value_t _try_form(_builder_t *builder, uint32_t node)
        {
            bool several = false;
            return _load(builder, _try(builder, node, &several), _type(builder, node), _range(builder, node));
        }

        PYCO_SCRIPT_NOINLINE static value_t _postfix_form(_builder_t *builder, uint32_t node)
        {
            uint32_t from = _fields_from(builder, node, _count(builder, node));
            if (from < _count(builder, node))
            {
                // A scalar field of a struct (06): read from its place.
                return _load(builder, _fields_place(builder, node, from, _count(builder, node), true), _type(builder, node), _range(builder, node));
            }
            _values_t values = _postfix_until(builder, node, _count(builder, node));
            return values.count == 1 ? _result_value(values, 0) : value_t{0};
        }

        struct _value_forms_t
        {
            _value_form_t forms[syntax::NODE_KIND_COUNT];
        };

        static constexpr _value_forms_t _value_forms()
        {
            _value_forms_t table = {};
            for (uint32_t kind = 0; kind < syntax::NODE_KIND_COUNT; kind++)
            {
                table.forms[kind] = _no_value_form;
            }
            table.forms[static_cast<uint32_t>(node_kind_t::parenthesized)] = _parenthesized_form;
            table.forms[static_cast<uint32_t>(node_kind_t::name)] = _variable_form;
            table.forms[static_cast<uint32_t>(node_kind_t::receiver)] = _variable_form;
            table.forms[static_cast<uint32_t>(node_kind_t::unary)] = _unary;
            table.forms[static_cast<uint32_t>(node_kind_t::sum)] = _chain;
            table.forms[static_cast<uint32_t>(node_kind_t::product)] = _chain;
            table.forms[static_cast<uint32_t>(node_kind_t::bit_and)] = _chain;
            table.forms[static_cast<uint32_t>(node_kind_t::bit_or)] = _chain;
            table.forms[static_cast<uint32_t>(node_kind_t::bit_xor)] = _chain;
            table.forms[static_cast<uint32_t>(node_kind_t::logic_and)] = _logic;
            table.forms[static_cast<uint32_t>(node_kind_t::logic_or)] = _logic;
            table.forms[static_cast<uint32_t>(node_kind_t::shift)] = _shift;
            table.forms[static_cast<uint32_t>(node_kind_t::comparison)] = _comparison;
            table.forms[static_cast<uint32_t>(node_kind_t::ternary)] = _ternary;
            table.forms[static_cast<uint32_t>(node_kind_t::match)] = _match_form;
            table.forms[static_cast<uint32_t>(node_kind_t::is_test)] = _is;
            table.forms[static_cast<uint32_t>(node_kind_t::fallback)] = _fallback_form;
            table.forms[static_cast<uint32_t>(node_kind_t::try_expression)] = _try_form;
            table.forms[static_cast<uint32_t>(node_kind_t::postfix)] = _postfix_form;
            return table;
        }

        static constexpr _value_forms_t _VALUE_FORMS = _value_forms();

        // Whether `node`'s value is to be built: the destination taken, the block live, and no constant folded, which
        // `value` then holds.
        PYCO_SCRIPT_NOINLINE static bool _value_to_build(_builder_t *builder, uint32_t node, value_t *value)
        {
            _destination_taken(builder);
            *value = {0};
            if (_stopped(builder) || builder->current == NO_BLOCK)
            {
                return false;
            }
            semantic::value_t folded = semantic::value_of(builder->model, builder->file, node);
            if (folded._value != 0)
            {
                *value = _model_constant(builder, folded);
                return false;
            }
            if (node != builder->uncast && !semantic::same(semantic::cast_of(builder->model, builder->file, node), semantic::TYPE_NONE))
            {
                *value = _cast(builder, node);
                return false;
            }
            return true;
        }

        // The dispatch, which every level of an expression passes through: one call, through the forms' table, and
        // nothing else in its frame (R11, AQ427).
        static value_t _value(_builder_t *builder, uint32_t node)
        {
            value_t value;
            if (!_value_to_build(builder, node, &value))
            {
                return value;
            }
            return _VALUE_FORMS.forms[static_cast<uint32_t>(_kind(builder, node))](builder, node);
        }

        // ---- statements ---------------------------------------------------------------------------------------------

        // Whether a postfix's suffixes before `end` are a path of fields and elements holding an element step,
        // `cells[i].height`, `grid[i][j]` (06 R4): each a field's selector or an index into an array or a fixed array,
        // by the type the checker recorded at it, so a generic's `[T]` and a call are no step of one.
        static bool _through_element(const _builder_t *builder, uint32_t node, uint32_t end)
        {
            if (_kind(builder, node) != node_kind_t::postfix)
            {
                return false;
            }
            bool element = false;
            uint32_t folded = _folded_to(builder, node, end);
            uint32_t from = _path_from(builder, node, end);
            for (uint32_t index = folded > from ? folded : from; index < end; index++)
            {
                uint32_t suffix = _child(builder, node, index);
                if (_kind(builder, suffix) == node_kind_t::bracket)
                {
                    type_t array = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, suffix));
                    if (!is_array(builder->ir, array) && !is_fixed(builder->ir, array) && !is_span(builder->ir, array))
                    {
                        return false;
                    }
                    element = true;
                    continue;
                }
                uint32_t field = 0;
                if (!_field_step(builder, suffix, &field))
                {
                    return false;
                }
            }
            return element;
        }

        // How many arrays of a read argument's path other arguments of its call bind for writing, from `first` in
        // `deferred_arguments` (AQ623): those the two paths share, whatever their indexes, so always the path's outer
        // ones. The argument binds them for writing in its own turn, so the storage it refers into is the array's own
        // and a later binding moves nothing (R43). An array past them it binds for reading, since the call may take
        // that array by `&` too.
        static uint32_t _shared_writes(const _builder_t *builder, uint32_t first, const _deferred_argument_t &read)
        {
            uint32_t most = 0;
            for (uint32_t at = first; at < builder->deferred_arguments.count; at++)
            {
                const _deferred_argument_t &other = core::at(&builder->deferred_arguments, at);
                if (!other.writable || other.end < 2 || read.end < 2 || _symbol(builder, _child(builder, other.node, 0))._value != _symbol(builder, _child(builder, read.node, 0))._value)
                {
                    continue;
                }
                uint32_t shared = 0;
                for (uint32_t step = 1; step < other.end && step < read.end; step++)
                {
                    uint32_t one = _child(builder, other.node, step);
                    uint32_t two = _child(builder, read.node, step);
                    bool element = _kind(builder, one) == node_kind_t::bracket && _kind(builder, two) == node_kind_t::bracket;
                    uint32_t fields[2] = {};
                    if (!element && (!_field_step(builder, one, &fields[0]) || !_field_step(builder, two, &fields[1]) || fields[0] != fields[1]))
                    {
                        break;
                    }
                    shared += element ? 1 : 0;
                }
                most = shared > most ? shared : most;
            }
            return most;
        }

        // The place a written path reaches before suffix `end` (plans/005-data 06 R4, R43): its variable's, then each
        // field's, and through each record element an element slot bound for writing to it, its index evaluated once,
        // in order, so the write goes to the element itself, the array made its own first. Every index is evaluated
        // before any element is bound (AQ616): one may read what a reference bound for writing pins. A `read`'s path
        // (005/11 R15) is bound for reading, its indexes writing nothing and taken as its elements are, each at the
        // range a whole element's read has, from the postfix's start to its bracket's end, so a trap is reported where
        // it was. A path into a constant starts at the longest part of it the checker folded (006/05 R16), so
        // `WORLD.tiles[y]` reads the constant `tiles` is and not `WORLD`'s, and each element bound of it is the
        // constant's too. The first `outer` arrays of a path that is not `writable` are bound for writing all the same
        // (`_shared_writes`), and so is each array a hold's path shares with a path its block writes, which the checker
        // marked at its index (AQ630). A `whole` element, the path's last part, is reported where a load and a store of
        // one are, at the path from its start.
        static _place_t _written_place(_builder_t *builder, uint32_t node, uint32_t end, const value_t *indexes, bool writable, bool read, uint32_t outer, bool whole)
        {
            uint32_t first = builder->deferred_indexes.count;
            bool own = indexes == nullptr && !read;
            if (own && !_path_indexes(builder, node, end, &builder->deferred_indexes))
            {
                return _no_place(builder);
            }
            uint32_t folded = _folded_to(builder, node, end);
            uint32_t start = _path_from(builder, node, end);
            uint32_t from = folded > start ? folded : start;
            _place_t place = _no_place(builder);
            if (start > 1)
            {
                place = {.slot = _postfix_until(builder, node, start).first_slot, .first = builder->path.count, .count = 0};
            }
            else if (folded > 1)
            {
                semantic::type_t type = semantic::constant(builder->model, semantic::value_of(builder->model, builder->file, _child(builder, node, folded - 1))).type;
                place = _prefix_place(builder, node, folded, _lowered(builder->model, builder->ir, type));
            }
            else
            {
                place = _place(builder, _child(builder, node, 0));
            }
            uint32_t taken = 0;
            for (uint32_t index = start; index < from; index++)
            {
                taken += _kind(builder, _child(builder, node, index)) == node_kind_t::bracket ? 1 : 0; // of the folded part
            }
            uint32_t arrays = 0;
            for (uint32_t index = from; index < end && place.slot != 0 && !_stopped(builder); index++)
            {
                uint32_t suffix = _child(builder, node, index);
                if (_kind(builder, suffix) == node_kind_t::selector)
                {
                    uint32_t field = 0;
                    PYCO_SCRIPT_UNUSED(_field_step(builder, suffix, &field)); // a written path's selectors are fields
                    place = _field_of(builder, place, field);
                    continue;
                }
                type_t array = _place_type(builder, place);
                type_t element = is_fixed(builder->ir, array) ? fixed_element(builder->ir, array) : is_span(builder->ir, array) ? span_element(builder->ir, array) : array_element(builder->ir, array);
                value_t at = own ? core::at(&builder->deferred_indexes, first + taken++) : indexes != nullptr ? indexes[taken++] : _value(builder, _child(builder, suffix, 0));
                _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0};
                _place_t places[2] = {bound, place};
                source::range_t range = _range(builder, suffix);
                if (read || (whole && index + 1 == end))
                {
                    range.start = _range(builder, node).start;
                }
                bool shared = arrays++ < outer || semantic::resolution_of(builder->model, builder->file, suffix) == semantic::resolution_t::held_beside_write;
                _emit_places(builder, opcode_t::element_reference, &at, 1, nullptr, 0, writable || shared ? 1 : 0, range, places, 2);
                if (_of_constant(builder, place))
                {
                    _hold_constant(builder, bound.slot);
                }
                place = bound;
            }
            builder->deferred_indexes.count = own ? first : builder->deferred_indexes.count;
            return place;
        }

        // A path's index values before suffix `end`, past its last property, each evaluated in order onto `values`
        // (R4.4: a call's element references are made after every argument is evaluated, their indexes among them).
        // False once the builder has stopped, when an index may be missing and none may be read (AQ647).
        static bool _path_indexes(_builder_t *builder, uint32_t node, uint32_t end, core::array_t<value_t> *values)
        {
            for (uint32_t index = _path_from(builder, node, end); index < end && !_stopped(builder); index++)
            {
                uint32_t suffix = _child(builder, node, index);
                if (_kind(builder, suffix) == node_kind_t::bracket)
                {
                    _push(builder, values, _value(builder, _child(builder, suffix, 0)));
                }
            }
            return !_stopped(builder);
        }

        // A target's place: a written path's through its elements, by its `indexes` when they are evaluated already,
        // any other as it reads.
        static _place_t _target_place(_builder_t *builder, uint32_t target, const value_t *indexes = nullptr)
        {
            return _through_element(builder, target, _count(builder, target)) ? _written_place(builder, target, _count(builder, target), indexes) : _place(builder, target);
        }

        // Whether a target is a swizzle (005/08 R5), `v.zx`: its last suffix a swizzle's selector.
        static bool _swizzle_target(const _builder_t *builder, uint32_t target)
        {
            if (_kind(builder, target) != node_kind_t::postfix)
            {
                return false;
            }
            uint32_t last = _child(builder, target, _count(builder, target) - 1);
            return _kind(builder, last) == node_kind_t::selector && semantic::resolution_of(builder->model, builder->file, last) == semantic::resolution_t::vector_swizzle;
        }

        // A swizzle target's vector, the place before its selector, as a target's is: through an element its written
        // place, else its variable's or its fields'.
        static _place_t _swizzle_base(_builder_t *builder, uint32_t target, const value_t *indexes = nullptr)
        {
            uint32_t end = _count(builder, target) - 1;
            if (_through_element(builder, target, end))
            {
                return _written_place(builder, target, end, indexes);
            }
            if (builder->held_property.node == target && builder->held_property.from == end)
            {
                return {.slot = builder->held_property.slot, .first = builder->path.count, .count = 0}; // `thing.position.xy`
            }
            if (end == 1)
            {
                return _place(builder, _child(builder, target, 0));
            }
            uint32_t from = _fields_from(builder, target, end);
            return from < end ? _fields_place(builder, target, from, end) : _no_place(builder); // the checker's E1501 refuses any other
        }

        // A swizzle's write (R5): `source`, a vector of the lanes' count, written into the target's vector at them.
        static void _swizzle_write(_builder_t *builder, uint32_t target, _place_t base, _place_t source, source::range_t range)
        {
            uint32_t lanes[4] = {};
            uint32_t count = _lanes(builder, _child(builder, target, _count(builder, target) - 1), lanes);
            _place_t places[2] = {base, source};
            _emit_places(builder, opcode_t::swizzle_write, nullptr, 0, nullptr, 0, swizzle_immediate(lanes, count), range, places, 2);
        }

        // An array's element as a target, `items[i]` (09, 005/06-1): its array's place, its index evaluated once, its
        // element's type; false for any other target.
        struct _element_target_t
        {
            _place_t array;
            value_t index;
            type_t element;
            bool fixed; // a fixed array's (005/06 R2), its element in place by fixed_load and fixed_store
            bool span;  // a span's (005/07 R23): a scalar by span_load and span_store, a record through its reference
        };

        // Its path's indexes, the last the element's own, are evaluated in order before its array is bound (AQ616), or
        // were already, at `indexes`: an array reached through an element is bound for reading or for writing by
        // `writable` (AQ282).
        static bool _element_target(_builder_t *builder, uint32_t target, _element_target_t *found, const value_t *indexes = nullptr, bool writable = true)
        {
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0;
            if (end < 2 || _kind(builder, _child(builder, target, end - 1)) != node_kind_t::bracket)
            {
                return false;
            }
            uint32_t suffix = _child(builder, target, end - 1);
            type_t array = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, suffix)); // the checker's, there
            if (!is_array(builder->ir, array) && !is_fixed(builder->ir, array) && !is_span(builder->ir, array))
            {
                return false;
            }
            found->fixed = is_fixed(builder->ir, array);
            found->span = is_span(builder->ir, array);
            found->element = found->fixed ? fixed_element(builder->ir, array) : found->span ? span_element(builder->ir, array) : array_element(builder->ir, array);
            uint32_t first = builder->deferred_indexes.count;
            bool own = indexes == nullptr;
            if (own && !_path_indexes(builder, target, end, &builder->deferred_indexes))
            {
                return true; // refused: no index it lacks is read
            }
            indexes = own ? builder->deferred_indexes.data + first : indexes;
            uint32_t before = 0; // the element's own index follows the path's
            for (uint32_t index = _path_from(builder, target, end - 1); index < end - 1; index++)
            {
                before += _kind(builder, _child(builder, target, index)) == node_kind_t::bracket ? 1 : 0;
            }
            found->array = _written_place(builder, target, end - 1, indexes, writable);
            found->index = indexes[before];
            builder->deferred_indexes.count = own ? first : builder->deferred_indexes.count;
            return true;
        }

        // A compound write's target through an element (04, AQ282): no element's reference bound for writing is held
        // while the value is evaluated, which may read the same array or change it. The path's indexes, to suffix
        // `end`, are evaluated once, in order, before the value, onto `deferred_indexes` from `first`; the current
        // value is read through references bound for reading; the place written is bound for writing after the value,
        // so each index's bounds are checked again there and an array the value shrank traps at the write.
        struct _deferred_path_t
        {
            uint32_t target;
            uint32_t end;
            uint32_t first;
        };

        // The path to suffix `end`, its indexes evaluated. False once the builder has stopped.
        [[nodiscard]] static bool _deferred_path(_builder_t *builder, uint32_t target, uint32_t end, _deferred_path_t *path)
        {
            *path = {.target = target, .end = end, .first = builder->deferred_indexes.count};
            return _path_indexes(builder, target, end, &builder->deferred_indexes);
        }

        // The deferred path's place, bound for reading, or for writing, which ends the path's use of its indexes; its
        // last part, a `whole` element, reported at the path.
        static _place_t _deferred_place(_builder_t *builder, const _deferred_path_t &path, bool writable, bool whole = false)
        {
            _place_t place = _written_place(builder, path.target, path.end, builder->deferred_indexes.data + path.first, writable, false, 0, whole);
            builder->deferred_indexes.count = writable ? path.first : builder->deferred_indexes.count;
            return place;
        }

        // Whether a compound write's target is an element of an array reached through another element,
        // `bodies[0].items[1]`, whose element branch defers its path (AQ282).
        static bool _element_through_element(_builder_t *builder, uint32_t target)
        {
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0;
            if (end < 3 || _kind(builder, _child(builder, target, end - 1)) != node_kind_t::bracket || !_through_element(builder, target, end - 1))
            {
                return false;
            }
            type_t array = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, _child(builder, target, end - 1)));
            return is_array(builder->ir, array) || is_fixed(builder->ir, array) || is_span(builder->ir, array);
        }

        // A value stored into an array's element: a scalar's by array_store, a record's copied in from its place.
        static void _store_element(_builder_t *builder, const _element_target_t &target, value_t value, _place_t place, source::range_t range)
        {
            if (target.span && is_structure(target.element))
            {
                // A span's record element written whole where it stands, through its reference bound for writing (R23).
                _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, target.element, 0), .first = builder->path.count, .count = 0};
                _place_t places[2] = {bound, target.array};
                _emit_places(builder, opcode_t::element_reference, &target.index, 1, nullptr, 0, 1, range, places, 2);
                _copy(builder, bound, place, range);
                return;
            }
            if (target.span)
            {
                value_t operands[2] = {target.index, value};
                _emit_places(builder, opcode_t::span_store, operands, 2, nullptr, 0, 0, range, &target.array, 1);
                return;
            }
            if (is_structure(target.element))
            {
                _place_t places[2] = {target.array, place};
                _emit_places(builder, target.fixed ? opcode_t::fixed_store_record : opcode_t::array_store_record, &target.index, 1, nullptr, 0, 0, range, places, 2);
                return;
            }
            value_t operands[2] = {target.index, value};
            _emit_places(builder, target.fixed ? opcode_t::fixed_store : opcode_t::array_store, operands, 2, nullptr, 0, 0, range, &target.array, 1);
        }

        static value_t _load_element(_builder_t *builder, const _element_target_t &target, source::range_t range)
        {
            type_t element = target.element;
            opcode_t opcode = target.span ? opcode_t::span_load : target.fixed ? opcode_t::fixed_load : opcode_t::array_load;
            uint32_t instruction = _emit_places(builder, opcode, &target.index, 1, &element, 1, 0, range, &target.array, 1);
            return instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
        }

        // The map type of a map's index as a target, `scores[key]` (09, 005/07 R4); 0 for any other target.
        static type_t _map_target(const _builder_t *builder, uint32_t target)
        {
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0;
            if (end < 2 || _kind(builder, _child(builder, target, end - 1)) != node_kind_t::bracket)
            {
                return TYPE_NONE;
            }
            type_t map = _lowered(builder->model, builder->ir, semantic::type_of(builder->model, builder->file, _child(builder, target, end - 1))); // the checker's, there
            return is_map(builder->ir, map) ? map : TYPE_NONE;
        }

        // The parts of target `index` of `names` that are expressions, evaluated before the values (04, AQ618): its
        // path's indexes in order, then a map's key, a record's kept from what a value or another target changes, an
        // earlier one's write among them (AQ621). No place is bound, so a value may read what the write reaches
        // (AQ616).
        static void _target_parts(_builder_t *builder, uint32_t names, uint32_t index, uint32_t expressions)
        {
            uint32_t target = _child(builder, names, index);
            _target_t parts = {.first = builder->deferred_indexes.count, .key = {0}, .key_place = _no_place(builder), .property = 0, .handle = {0}};
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0;
            uint32_t from = _path_from(builder, target, end);
            if (from > 1)
            {
                parts.property = from;
                parts.handle = _handle_before(builder, target, from - 1);
                parts.first = builder->deferred_indexes.count;
            }
            type_t map = _map_target(builder, target);
            bool keyed = !same(map, TYPE_NONE);
            if (!_path_indexes(builder, target, keyed ? end - 1 : end, &builder->deferred_indexes))
            {
                return;
            }
            if (keyed)
            {
                type_t key = map_key(builder->ir, map);
                uint32_t written = _child(builder, _child(builder, target, end - 1), 0);
                if (is_structure(key))
                {
                    parts.key_place = _place(builder, written);
                    bool changes = _count(builder, names) > 1 || _later_changes(builder, written, expressions, 0, _count(builder, expressions));
                    parts.key_place = changes ? _kept(builder, parts.key_place, key, _range(builder, written)) : parts.key_place;
                }
                else
                {
                    parts.key = _value(builder, written);
                }
            }
            _push(builder, &builder->targets, parts);
        }

        // `scores[key] = value` (09, R4): an insert or a replace, of the key and the value as they were evaluated
        // (`value` a scalar's, `place` a record's), so a trap in either leaves the map as it was.
        static void _map_insert(_builder_t *builder, uint32_t target, type_t map, _place_t map_place, const _target_t &parts, value_t value, _place_t place)
        {
            source::range_t range = _range(builder, target);
            _place_t places[3] = {map_place, {}, {}};
            uint32_t place_count = 1;
            value_t operands[2] = {};
            uint32_t operand_count = 0;
            if (is_structure(map_key(builder->ir, map)))
            {
                places[place_count++] = parts.key_place;
            }
            else
            {
                operands[operand_count++] = parts.key;
            }
            type_t value_type = map_value(builder->ir, map);
            if (is_structure(value_type))
            {
                places[place_count++] = place;
            }
            else
            {
                operands[operand_count++] = value;
            }
            if (is_structure(value_type))
            {
                // A record value whose place holds the map's word, or a word of a storage the map lies in, copied
                // first, so no storage holds itself (07 R12, 06 R47: `tree.children[name] = tree`), by the IR
                // verifier's own test (`_apart_from`).
                places[place_count - 1] = _apart_from(builder, places[place_count - 1], map_place, value_type, range);
            }
            _emit_places(builder, opcode_t::map_insert, operands, operand_count, nullptr, 0, 0, range, places, place_count);
        }

        static void _assign(_builder_t *builder, uint32_t target, const _target_t &parts, value_t value, _place_t place);

        // A property's value got into a temporary, which `target`'s path then starts at, until `_release_property`
        // sets it again: `held_property` as it was, a statement inside this one's value being none of it.
        static _held_property_t _hold_property(_builder_t *builder, uint32_t target, uint32_t from, value_t handle)
        {
            _held_property_t before = builder->held_property;
            source::range_t range = _range(builder, target);
            range.end = _range(builder, _child(builder, target, from - 1)).end;
            semantic::symbol_t property = _symbol(builder, _child(builder, target, from - 1));
            uint32_t slot = _property_get(builder, property, handle, _no_place(builder), range).first_slot;
            builder->held_property = {.node = target, .from = from, .slot = slot};
            return before;
        }

        static void _release_property(_builder_t *builder, uint32_t target, value_t handle, _held_property_t before)
        {
            const _held_property_t held = builder->held_property;
            builder->held_property = before;
            _property_set(builder, _symbol(builder, _child(builder, target, held.from - 1)), handle, value_t{0}, {.slot = held.slot, .first = builder->path.count, .count = 0}, _range(builder, target));
        }

        // `thing.position = p`, a set alone; and `thing.position.x = 1.0`, got right before it is changed and set
        // (U7), so two parts written by one assignment both stand.
        static void _assign_property(_builder_t *builder, uint32_t target, const _target_t &parts, value_t value, _place_t place)
        {
            if (parts.property == _count(builder, target))
            {
                _property_set(builder, _symbol(builder, _child(builder, target, parts.property - 1)), parts.handle, value, place, _range(builder, target));
                return;
            }
            _held_property_t before = _hold_property(builder, target, parts.property, parts.handle);
            _assign(builder, target, parts, value, place);
            _release_property(builder, target, parts.handle, before);
        }

        // A target's write of a value: a scalar variable's, a struct's slot copied into, a field of one stored or
        // copied into (06), an array's element (005/06-1), a map's key's (005/07), or `_`, which drops it. A struct's
        // value is a place; a scalar's a value. Its parts are evaluated already, and its place is bound here (AQ616).
        static void _assign(_builder_t *builder, uint32_t target, const _target_t &parts, value_t value, _place_t place)
        {
            if (parts.property != 0 && builder->held_property.node != target)
            {
                _assign_property(builder, target, parts, value, place);
                return;
            }
            source::range_t range = _range(builder, target);
            const value_t *indexes = builder->deferred_indexes.data + parts.first;
            type_t map = _map_target(builder, target);
            if (!same(map, TYPE_NONE))
            {
                _map_insert(builder, target, map, _written_place(builder, target, _count(builder, target) - 1, indexes), parts, value, place);
                return;
            }
            _element_target_t element = {};
            if (_element_target(builder, target, &element, indexes))
            {
                _store_element(builder, element, value, place, range);
                return;
            }
            switch (_kind(builder, target))
            {
            case node_kind_t::name:
            case node_kind_t::receiver:
            {
                semantic::symbol_t symbol = _symbol(builder, target);
                uint32_t slot = _structure_slot(builder, symbol);
                if (slot != 0)
                {
                    _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, place, range);
                    return;
                }
                uint32_t variable = _variable(builder, symbol);
                if (variable != _NO_VARIABLE)
                {
                    _set_variable(builder, variable, value, range);
                }
                return;
            }
            case node_kind_t::postfix:
            {
                if (_swizzle_target(builder, target))
                {
                    _swizzle_write(builder, target, _swizzle_base(builder, target, indexes), place, range);
                    return;
                }
                _place_t field = _target_place(builder, target, indexes);
                if (is_structure(_type(builder, target)))
                {
                    _copy(builder, field, place, range);
                }
                else
                {
                    _store(builder, field, value, range);
                }
                return;
            }
            default:
                return; // `_`, which drops it
            }
        }

        // A value that `_` drops (04 "Discarding a result"): built for what it does. A constant does nothing, and one
        // that nothing gives a type, `_ = 3`, has none to be built in (AQ719); nor does a name that stands for a
        // function, however it is reached (AQ720).
        static void _drop(_builder_t *builder, uint32_t node)
        {
            bool constant = semantic::value_of(builder->model, builder->file, node)._value != 0;
            if (!constant && !semantic::is_signature(&builder->model->types, semantic::type_of(builder->model, builder->file, node)))
            {
                _values(builder, node);
            }
        }

        // One value of several, for its target: a struct's kept from the values after it (005/01 R5), a scalar's as
        // it is. A struct's written into a place inside an array's storage, its target through an element or its
        // root an element slot, is copied first when it meets the target's chain (AQ232: `_apart_from`).
        static void _push_value(_builder_t *builder, uint32_t node, bool several, uint32_t target)
        {
            if (target != 0 && _kind(builder, target) == node_kind_t::blank)
            {
                _drop(builder, node);
                _push(builder, &builder->scratch, value_t{0});
                _push(builder, &builder->places, _no_place(builder));
                return;
            }
            type_t type = _type(builder, node);
            if (is_structure(type))
            {
                _place_t place = _place(builder, node);
                bool element_step = false;
                _place_t root = target == 0 ? _no_place(builder) : _written_root(builder, target, _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0, &element_step);
                bool inside = element_step || (root.slot != 0 && root.slot < builder->function->slots.count && builder->function->slots.data[root.slot].kind == slot_kind_t::element);
                place = inside ? _apart_from(builder, place, root, type, _range(builder, node)) : place;
                _push(builder, &builder->places, several ? _kept(builder, place, type, _range(builder, node)) : place);
                _push(builder, &builder->scratch, value_t{0});
                return;
            }
            _push(builder, &builder->scratch, _value(builder, node));
            _push(builder, &builder->places, _no_place(builder));
        }

        // `a, b := x, y` and `a = x` (02, 04): each target's parts that are expressions, in order (AQ618), then every
        // value left to right, then each target's write in order, so `a, b = b, a` swaps; or one call's results, in
        // order. `_` drops a value.
        PYCO_SCRIPT_NOINLINE static void _assignment(_builder_t *builder, uint32_t names, uint32_t expressions)
        {
            uint32_t count = _count(builder, expressions);
            uint32_t targets = _count(builder, names);
            if (count == 1 && targets == 1 && _kind(builder, _child(builder, names, 0)) == node_kind_t::blank)
            {
                _drop(builder, _child(builder, expressions, 0));
                return;
            }
            uint32_t deferred_indexes = builder->deferred_indexes.count;
            uint32_t first = builder->targets.count;
            for (uint32_t index = 0; index < targets && !_stopped(builder); index++)
            {
                _target_parts(builder, names, index, expressions);
            }
            uint32_t base = builder->scratch.count;
            uint32_t places = builder->places.count;
            if (count == 1 && targets > 1)
            {
                _values_t results = _values(builder, _child(builder, expressions, 0));
                for (uint32_t index = 0; index < targets && index < results.count && !_stopped(builder); index++)
                {
                    bool structure = results.types && is_structure(results.types[index]);
                    _assign(builder, _child(builder, names, index), core::at(&builder->targets, first + index), structure ? value_t{0} : _result_value(results, index),
                            structure ? _result_place(builder, results, index) : _no_place(builder));
                }
            }
            else
            {
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    _push_value(builder, _child(builder, expressions, index), count > 1, index < targets ? _child(builder, names, index) : 0);
                }
                for (uint32_t index = 0; index < targets && index < count && !_stopped(builder); index++)
                {
                    _assign(builder, _child(builder, names, index), core::at(&builder->targets, first + index), core::at(&builder->scratch, base + index), core::at(&builder->places, places + index));
                }
            }
            builder->scratch.count = base;
            builder->places.count = places;
            builder->targets.count = first;
            builder->deferred_indexes.count = deferred_indexes;
        }

        // `name := value` of a struct: its value built in the name's own slot (AQ82); any other declaration as an
        // assignment is.
        static void _declaration(_builder_t *builder, uint32_t names, uint32_t expressions)
        {
            uint32_t slot = 0;
            if (_count(builder, names) == 1 && _count(builder, expressions) == 1 && _kind(builder, _child(builder, names, 0)) == node_kind_t::name)
            {
                slot = _structure_slot(builder, _symbol(builder, _child(builder, names, 0)));
            }
            if (slot == 0)
            {
                _assignment(builder, names, expressions);
                return;
            }
            _place_into(builder, _child(builder, expressions, 0), {.slot = slot, .first = builder->path.count, .count = 0});
        }

        // `v op= w` and `v op= s` of a vector (005/08 R6): the target read before the value (04), kept from it, then
        // the operation written into the target; a swizzle's target read where it is evaluated (R5), operated on in a
        // temporary and written back at its lanes.
        static void _vector_compound(_builder_t *builder, uint32_t node, uint32_t target, uint32_t written)
        {
            type_t type = _type(builder, target);
            uint32_t value = _child(builder, node, 1);
            source::range_t range = _token_range(builder, written);
            bool swizzle = _swizzle_target(builder, target);
            uint32_t end = swizzle ? _count(builder, target) - 1 : _count(builder, target);
            if (_kind(builder, target) == node_kind_t::postfix && end > 1 && _through_element(builder, target, end))
            {
                // Through an element (AQ282): the vector, or its lanes, read into a temporary through references bound
                // for reading, operated on there once the value is evaluated, and written back through ones bound for
                // writing.
                _deferred_path_t path = {};
                if (!_deferred_path(builder, target, end, &path))
                {
                    return;
                }
                _place_t read = _deferred_place(builder, path, false);
                _place_t current = _temporary(builder, type);
                if (swizzle)
                {
                    uint32_t lanes[4] = {};
                    uint32_t count = _lanes(builder, _child(builder, target, end), lanes);
                    _place_t places[2] = {current, read};
                    _emit_places(builder, opcode_t::swizzle_read, nullptr, 0, nullptr, 0, swizzle_immediate(lanes, count), _range(builder, target), places, 2);
                }
                else
                {
                    _copy(builder, current, read, _range(builder, target));
                }
                bool vector = _math(builder, _type(builder, value));
                _place_t right = vector ? _place(builder, value) : _no_place(builder);
                value_t scalar = vector ? value_t{0} : _value(builder, value);
                _vector_step(builder, _token(builder, written), type, current, value_t{0}, right, scalar, current, range);
                _place_t base = _deferred_place(builder, path, true);
                if (swizzle)
                {
                    _swizzle_write(builder, target, base, current, range);
                }
                else
                {
                    _copy(builder, base, current, range);
                }
                return;
            }
            _place_t base = swizzle ? _swizzle_base(builder, target) : _target_place(builder, target);
            _place_t current = base;
            if (swizzle)
            {
                uint32_t lanes[4] = {};
                uint32_t count = _lanes(builder, _child(builder, target, _count(builder, target) - 1), lanes);
                current = _temporary(builder, type);
                _place_t read[2] = {current, base};
                _emit_places(builder, opcode_t::swizzle_read, nullptr, 0, nullptr, 0, swizzle_immediate(lanes, count), _range(builder, target), read, 2);
            }
            else
            {
                current = _kept_from(builder, base, type, target, _whole_end(builder, target), value, _range(builder, target));
            }
            bool vector = _math(builder, _type(builder, value));
            _place_t right = vector ? _place(builder, value) : _no_place(builder);
            value_t scalar = vector ? value_t{0} : _value(builder, value);
            _place_t destination = swizzle ? current : base;
            _vector_step(builder, _token(builder, written), type, current, value_t{0}, right, scalar, destination, range);
            if (swizzle)
            {
                _swizzle_write(builder, target, base, current, range);
            }
        }

        // A deferred element target's array bound again, for writing, after the value (AQ282); any other as it was.
        static void _element_rebound(_builder_t *builder, uint32_t target, _element_target_t *element, bool deferred, const _deferred_path_t &path)
        {
            if (deferred)
            {
                PYCO_SCRIPT_UNUSED(_element_target(builder, target, element, builder->deferred_indexes.data + path.first, true));
                builder->deferred_indexes.count = path.first;
            }
        }

        // `text += piece` (10, 005/05 R5), wherever `text` stands: appended in place where it is the only holder of its
        // bytes, so nothing here holds them beside it when the append is made. The target is read before the piece is
        // evaluated and written after it (04, AQ679), so a piece that may write the target's own variable finds it
        // kept: the target then lets go of what it holds, and the kept string, its bytes' only holder where the target
        // was, is appended to and given back. Through an element, the path is bound for reading before the piece, which
        // checks its bounds in 04's order, and for writing after it: a piece may read the array, and a call may leave
        // it a second holder. A constant's and a name's evaluation do nothing, so one binding is enough for them.
        PYCO_SCRIPT_NOINLINE static void _string_append(_builder_t *builder, uint32_t node, uint32_t target, uint32_t written)
        {
            uint32_t value = _child(builder, node, 1);
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 1;
            bool idle = semantic::value_of(builder->model, builder->file, value)._value != 0 || _kind(builder, value) == node_kind_t::name;
            bool through = _through_element(builder, target, end);
            bool kept = !idle && _may_write(builder, value, _symbol(builder, semantic::path_name(builder->tree, target, end)));
            source::range_t range = _range(builder, target);
            type_t type = builder->ir->string_type;
            _deferred_path_t path = {};
            if (through && !_deferred_path(builder, target, end, &path))
            {
                return;
            }
            _place_t text = through ? _deferred_place(builder, path, idle, true) : _place(builder, target);
            _place_t before = kept ? _temporary(builder, type) : text;
            if (kept)
            {
                _copy(builder, before, text, range);
            }
            _place_t piece = _place(builder, value);
            PYCO_SCRIPT_ASSERT(!kept || _stopped(builder) || _holds(builder, {.slot = piece.slot, .first = piece.first, .count = 0}), "a piece whose evaluation writes the target's variable stands in a slot of its own");
            text = through && !idle ? _deferred_place(builder, path, true, true) : text;
            if (kept)
            {
                _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &text, 1);
            }
            const _place_t places[2] = {kept ? before : text, piece};
            _emit_places(builder, opcode_t::string_append, nullptr, 0, nullptr, 0, 0, _token_range(builder, written), places, 2);
            if (kept)
            {
                _copy(builder, text, before, range); // the kept string's last use, which moves it
            }
        }

        // `thing.value += 3`, `thing.position.x *= 2.0` and `thing.value++` (20): got where the target is evaluated,
        // once, the operation made on what was got, then set. A scalar is a value; a record's temporary is where the
        // target's path starts while `operation` makes the statement again. `value` is 0 for an increment. False for
        // any other target, and for one held already.
        static bool _property_operation(_builder_t *builder, uint32_t node, uint32_t target, uint32_t written, uint32_t value, void (*operation)(_builder_t *builder, uint32_t node))
        {
            uint32_t end = _kind(builder, target) == node_kind_t::postfix ? _count(builder, target) : 0;
            uint32_t from = _path_from(builder, target, end);
            if (from == 1 || builder->held_property.node == target)
            {
                return false;
            }
            value_t handle = _handle_before(builder, target, from - 1);
            type_t type = _type(builder, target);
            if (from == end && !is_structure(type))
            {
                semantic::symbol_t property = _symbol(builder, _child(builder, target, end - 1));
                source::range_t range = _range(builder, target);
                uint64_t one = same(type, TYPE_FLOAT32) ? core::bits_of(1.0f) : (same(type, TYPE_FLOAT64) ? core::bits_of(1.0) : 1);
                value_t left = _property_get(builder, property, handle, _no_place(builder), range).first;
                value_t right = value != 0 ? _value(builder, value) : _constant(builder, type, one);
                _property_set(builder, property, handle, _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written)), _no_place(builder), range);
                return true;
            }
            _held_property_t before = _hold_property(builder, target, from, handle);
            operation(builder, node);
            _release_property(builder, target, handle, before);
            return true;
        }

        // `target op= value` (04): the target read, the value, the operation at the operator's token, then the write;
        // a field's through its place (06), read once. Through an element, no reference bound for writing is held while
        // the value is evaluated (AQ282).
        PYCO_SCRIPT_NOINLINE static void _compound_assignment(_builder_t *builder, uint32_t node)
        {
            uint32_t target = _child(builder, node, 0);
            uint32_t written = syntax::operator_token(builder->tree, node, 1);
            if (_property_operation(builder, node, target, written, _child(builder, node, 1), _compound_assignment))
            {
                return;
            }
            if (is_string(builder->ir, _type(builder, target)))
            {
                _string_append(builder, node, target, written);
                return;
            }
            _element_target_t element = {};
            // An array reached through an element, `bodies[0].items[1]`, read through references bound for reading and
            // bound for writing only to store (AQ282).
            bool deferred = _element_through_element(builder, target);
            _deferred_path_t path = {};
            if (deferred && !_deferred_path(builder, target, _count(builder, target), &path))
            {
                return;
            }
            if (_element_target(builder, target, &element, deferred ? builder->deferred_indexes.data + path.first : nullptr, !deferred))
            {
                // `items[i] op= value` (09, 005/06-1): the index once, the element read, then stored back.
                type_t type = element.element;
                if (_math(builder, type))
                {
                    // A vector element (005/08), a `quat`'s or a matrix's (08-2): copied out, operated on in place,
                    // stored back.
                    _place_t current = _temporary(builder, type);
                    _place_t loaded[2] = {current, element.array};
                    if (element.span)
                    {
                        // A span's, copied out through its reference (R23, AQ267: an array's row named the span), and
                        // copied in through a writable one by `_store_element`.
                        _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, type, 0), .first = builder->path.count, .count = 0};
                        _place_t reached[2] = {bound, element.array};
                        _emit_places(builder, opcode_t::element_reference, &element.index, 1, nullptr, 0, 0, _range(builder, target), reached, 2);
                        _copy(builder, current, bound, _range(builder, target));
                    }
                    else
                    {
                        _emit_places(builder, element.fixed ? opcode_t::fixed_load_record : opcode_t::array_load_record, &element.index, 1, nullptr, 0, 0, _range(builder, target), loaded, 2);
                    }
                    uint32_t value = _child(builder, node, 1);
                    bool vector = _math(builder, _type(builder, value));
                    _place_t right = vector ? _place(builder, value) : _no_place(builder);
                    value_t scalar = vector ? value_t{0} : _value(builder, value);
                    _vector_step(builder, _token(builder, written), type, current, value_t{0}, right, scalar, current, _token_range(builder, written));
                    _element_rebound(builder, target, &element, deferred, path);
                    _store_element(builder, element, value_t{0}, current, _range(builder, target));
                    return;
                }
                value_t left = _load_element(builder, element, _range(builder, target));
                value_t right = _value(builder, _child(builder, node, 1));
                value_t made = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written));
                _element_rebound(builder, target, &element, deferred, path);
                _store_element(builder, element, made, _no_place(builder), _range(builder, target));
                return;
            }
            if (_math(builder, _type(builder, target)))
            {
                _vector_compound(builder, node, target, written); // 005/08 R6, 08-2
                return;
            }
            if (_kind(builder, target) == node_kind_t::postfix && _through_element(builder, target, _count(builder, target)))
            {
                // A scalar field through an element (AQ282): read through references bound for reading, the value
                // evaluated, then stored through ones bound for writing.
                type_t type = _type(builder, target);
                _deferred_path_t field = {};
                if (!_deferred_path(builder, target, _count(builder, target), &field))
                {
                    return;
                }
                value_t left = _load(builder, _deferred_place(builder, field, false), type, _range(builder, target));
                value_t right = _value(builder, _child(builder, node, 1));
                value_t made = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written));
                _store(builder, _deferred_place(builder, field, true), made, _range(builder, target));
                return;
            }
            if (_kind(builder, target) == node_kind_t::postfix)
            {
                type_t type = _type(builder, target);
                _place_t field = _target_place(builder, target);
                value_t left = _load(builder, field, type, _range(builder, target));
                value_t right = _value(builder, _child(builder, node, 1));
                _store(builder, field, _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written)), _range(builder, target));
                return;
            }
            uint32_t variable = _variable(builder, _symbol(builder, target));
            if (variable == _NO_VARIABLE)
            {
                return;
            }
            value_t left = core::at(&builder->values, variable);
            value_t right = _value(builder, _child(builder, node, 1));
            type_t type = core::at(&builder->variable_types, variable);
            _set_variable(builder, variable, _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), left, right, type, _token_range(builder, written)), _token_range(builder, written));
        }

        // `count++` and `count--` (04): `+= 1` and `-= 1`, at the `++` or `--`; a field's through its place.
        PYCO_SCRIPT_NOINLINE static void _increment(_builder_t *builder, uint32_t node)
        {
            uint32_t target = _child(builder, node, 0);
            uint32_t written = _node(builder, node).last_token;
            if (_property_operation(builder, node, target, written, 0, _increment))
            {
                return;
            }
            _element_target_t element = {};
            if (_element_target(builder, target, &element))
            {
                // `items[i]++` (005/06-1): the index once, the element loaded, then stored.
                type_t type = element.element;
                uint64_t one = same(type, TYPE_FLOAT32) ? core::bits_of(1.0f) : (same(type, TYPE_FLOAT64) ? core::bits_of(1.0) : 1);
                value_t value = _load_element(builder, element, _range(builder, target));
                value_t next = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), value, _constant(builder, type, one), type, _token_range(builder, written));
                _store_element(builder, element, next, _no_place(builder), _range(builder, target));
                return;
            }
            bool field = _kind(builder, target) == node_kind_t::postfix;
            uint32_t variable = field ? _NO_VARIABLE : _variable(builder, _symbol(builder, target));
            if (!field && variable == _NO_VARIABLE)
            {
                return;
            }
            type_t type = field ? _type(builder, target) : core::at(&builder->variable_types, variable);
            uint64_t one = same(type, TYPE_FLOAT32) ? core::bits_of(1.0f) : (same(type, TYPE_FLOAT64) ? core::bits_of(1.0) : 1);
            _place_t place = field ? _target_place(builder, target) : _no_place(builder);
            value_t value = field ? _load(builder, place, type, _range(builder, target)) : core::at(&builder->values, variable);
            value_t next = _binary_operation(builder, _arithmetic_opcode(_token(builder, written), type), value, _constant(builder, type, one), type, _token_range(builder, written));
            if (field)
            {
                _store(builder, place, next, _range(builder, target));
            }
            else
            {
                _set_variable(builder, variable, next, _range(builder, target));
            }
        }

        // The names an `if :=` or a guard binds (005/04 R3), from the value at `value` as its block or what follows the
        // guard begins, or with `fields`, each from its field of it, a result's success values: variables as `:=`
        // makes them, a scalar's loaded and a struct's slot copied into, `_` none.
        static void _bind_taken(_builder_t *builder, uint32_t bindings, _place_t whole, bool fields)
        {
            for (uint32_t index = 0; index < _count(builder, bindings) && !_stopped(builder) && builder->current != NO_BLOCK; index++)
            {
                uint32_t binding = _child(builder, bindings, index);
                if (_kind(builder, binding) != node_kind_t::name)
                {
                    continue;
                }
                _place_t value = fields ? _field_of(builder, whole, index) : whole;
                semantic::symbol_t symbol = _symbol(builder, binding);
                uint32_t slot = _structure_slot(builder, symbol);
                if (slot != 0)
                {
                    _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, value, _range(builder, binding));
                    continue;
                }
                uint32_t variable = _variable(builder, symbol);
                if (variable != _NO_VARIABLE)
                {
                    core::at(&builder->values, variable) = _load(builder, value, core::at(&builder->variable_types, variable), _range(builder, binding));
                }
            }
        }

        // `name := maybe else { ... }` (08): a branch on the optional's presence, its block where there is none, which
        // never falls through (E0807), in a selection whose merge is what follows, where the names take the value.
        PYCO_SCRIPT_NOINLINE static void _guard(_builder_t *builder, uint32_t node)
        {
            uint32_t declaration = _child(builder, node, 0);
            uint32_t block = _child(builder, node, 1);
            uint32_t value = _child(builder, _child(builder, declaration, 1), 0);
            source::range_t range = _range(builder, value);
            _place_t optional = _place(builder, value);
            value_t present = _holds_value(builder, optional, range); // a result's `ok` too, its error discarded (R3)
            uint32_t continuation = _join(builder, builder->region, _written(builder, node), 0, TYPE_NONE, 0);
            uint32_t selection = _open_region(builder, region_kind_t::selection, builder->current);
            _branch(builder, present, continuation, true, value_t{0}, range);
            _block(builder, block);
            _close_region(builder, selection, NO_BLOCK);
            if (_start_join(builder, continuation))
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
            bool fields = false;
            _place_t taken = _taken_from(builder, optional, range, &fields);
            _bind_taken(builder, _child(builder, declaration, 0), taken, fields);
        }

        // `if &value := scores[key]` and `if &mutable value := scores[key]` (09, 07 R20): the key, after the map path's
        // indexes, then the map's place itself, through its elements as a reference loop's subject is, made its own
        // first for `&mutable` (`map_own`), then the key's live position (`map_find`): whether it is 0 or more, the
        // branch's condition; the map's place and the position in `*entries` and `*position`.
        static value_t _found_in_map(_builder_t *builder, uint32_t condition, _place_t *entries, value_t *position)
        {
            const semantic::model_t *model = builder->model;
            uint32_t value = _child(builder, condition, 1);
            uint32_t end = _count(builder, value) - 1;
            uint32_t suffix = _child(builder, value, end);
            type_t map = _lowered(model, builder->ir, semantic::representation(&model->types, semantic::type_of(model, builder->file, suffix)));
            source::range_t range = _range(builder, value);
            bool writable = (_node(builder, condition).flags & syntax::NODE_MUTABLE) != 0;
            *entries = _no_place(builder);
            *position = value_t{0};
            if (_stopped(builder) || !is_map(builder->ir, map))
            {
                return value_t{0};
            }
            uint32_t first_index = builder->deferred_indexes.count;
            bool through = _through_element(builder, value, end);
            if (through && !_path_indexes(builder, value, end, &builder->deferred_indexes))
            {
                return value_t{0};
            }
            _place_t places[2] = {};
            uint32_t place_count = 1;
            value_t operands[1] = {};
            uint32_t operand_count = 0;
            _map_part(builder, _child(builder, suffix, 0), map_key(builder->ir, map), places, &place_count, operands, &operand_count);
            if (_stopped(builder))
            {
                return value_t{0};
            }
            places[0] = through ? _written_place(builder, value, end, builder->deferred_indexes.data + first_index, writable) : _written_place(builder, value, end, nullptr, writable);
            builder->deferred_indexes.count = first_index;
            *entries = places[0];
            if (writable)
            {
                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, entries, 1);
            }
            uint32_t instruction = _emit_places(builder, opcode_t::map_find, operands, operand_count, &TYPE_INT32, 1, 0, range, places, place_count);
            *position = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            return _binary_operation(builder, opcode_t::less_equal, _constant(builder, TYPE_INT32, 0), *position, TYPE_BOOL, range);
        }

        // A reference binding's name in its block (R20): a record value bound where it is (`element_reference` over the
        // map), a scalar's read at its position, and for `&mutable` every write of its variable stored there
        // (`map_value_store`), pushed onto the element variables, which the caller pops after the block.
        static void _bind_found(_builder_t *builder, uint32_t condition, _place_t entries, value_t position)
        {
            uint32_t binding = _child(builder, _child(builder, condition, 0), 0);
            if (_stopped(builder) || builder->current == NO_BLOCK || entries.slot == 0 || _kind(builder, binding) != node_kind_t::name)
            {
                return;
            }
            bool writable = (_node(builder, condition).flags & syntax::NODE_MUTABLE) != 0;
            source::range_t range = _range(builder, binding);
            semantic::symbol_t symbol = _symbol(builder, binding);
            type_t value = map_value(builder->ir, _place_type(builder, entries));
            if (is_structure(value))
            {
                uint32_t slot = _structure_slot(builder, symbol);
                if (slot != 0)
                {
                    _place_t places[2] = {{.slot = slot, .first = builder->path.count, .count = 0}, entries};
                    _emit_places(builder, opcode_t::element_reference, &position, 1, nullptr, 0, writable ? 1 : 0, range, places, 2);
                }
                return;
            }
            uint32_t variable = _variable(builder, symbol);
            if (variable == _NO_VARIABLE)
            {
                return;
            }
            uint32_t instruction = _emit_places(builder, opcode_t::map_value_at, &position, 1, &value, 1, 0, range, &entries, 1);
            core::at(&builder->values, variable) = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            if (writable)
            {
                _push(builder, &builder->element_variables, _element_variable_t{.variable = variable, .items = entries, .index = position, .fixed = false, .map = true});
            }
        }

        // `if`, its `else if`s and its `else` (04): each condition, a branch to its block and to the next part, which
        // a join of that one edge restores to what the branch saw, and every block that ends jumping to the merge.
        PYCO_SCRIPT_NOINLINE static void _if(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            _range_t variables = _written(builder, node);
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t selection = UINT32_MAX;
            for (uint32_t index = 0; index < count && !_stopped(builder) && builder->current != NO_BLOCK;)
            {
                uint32_t part = _child(builder, node, index);
                if (_kind(builder, part) == node_kind_t::block)
                {
                    _block(builder, part);
                    uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, part));
                    _edge_to_join(builder, edge, merge, value_t{0});
                    break;
                }
                _bound_t bound = {};
                bool found = _kind(builder, part) == node_kind_t::binding_condition && (_node(builder, part).flags & syntax::NODE_REFERENCE) != 0;
                _place_t entries = {};
                value_t position = {0};
                value_t condition = found ? _found_in_map(builder, part, &entries, &position) : _condition(builder, part, &bound);
                if (selection == UINT32_MAX)
                {
                    selection = _open_region(builder, region_kind_t::selection, builder->current);
                }
                bool last = index + 2 >= count;
                uint32_t otherwise = last ? merge : _join(builder, selection, variables, 0, TYPE_NONE, 0);
                _branch(builder, condition, otherwise, false, value_t{0}, _range(builder, part));
                uint32_t block = _child(builder, node, index + 1);
                uint32_t elements = builder->element_variables.count;
                if (found)
                {
                    _bind_found(builder, part, entries, position);
                }
                else
                {
                    _bind_case(builder, bound.pattern, bound.place, bound.type);
                }
                _block(builder, block);
                builder->element_variables.count = elements;
                uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _range(builder, block));
                _edge_to_join(builder, edge, merge, value_t{0});
                if (!last)
                {
                    _start_join(builder, otherwise);
                }
                index += 2;
            }
            if (selection != UINT32_MAX)
            {
                _close_region(builder, selection, NO_BLOCK);
            }
            if (_start_join(builder, merge) && selection != UINT32_MAX)
            {
                core::at(&builder->function->regions, selection).merge = builder->current;
            }
        }

        // A loop's keyword, `while` or `for`, where its step is (R3): after its label, when it has one.
        static source::range_t _keyword(const _builder_t *builder, uint32_t node)
        {
            uint32_t first = _child(builder, node, 0);
            uint32_t token = _kind(builder, first) == node_kind_t::label ? _node(builder, first).last_token + 1 : _node(builder, node).first_token;
            return _token_range(builder, token);
        }

        static void _push_loop(_builder_t *builder, const _loop_t &loop)
        {
            _push(builder, &builder->loops, loop);
        }

        // `[label:] while [condition] { }` (04): a header taking every variable the loop writes, its condition there
        // and a branch to the body or the merge, and the body's entry starting with the iteration's step (R5). With no
        // condition, or the model's `true` for it, the loop is endless (R4) and its header is its body's entry.
        PYCO_SCRIPT_NOINLINE static void _while(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t first = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
            uint32_t condition = first + 1 < count ? _child(builder, node, first) : 0;
            semantic::value_t folded = condition != 0 ? semantic::value_of(builder->model, builder->file, condition) : semantic::value_t{0};
            bool endless = condition == 0 || (folded._value != 0 && semantic::constant(builder->model, folded).bits == 1);
            _range_t variables = _written(builder, node);
            uint32_t parent = builder->region;
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _keyword(builder, node));
            _edge_to_header(builder, edge, header, value_t{0}, variables);
            _start(builder, header);
            for (uint32_t index = 0; index < variables.count && !_stopped(builder); index++)
            {
                uint32_t variable = core::at(&builder->written_variables, variables.first + index);
                core::at(&builder->values, variable) = _parameter(builder, header, core::at(&builder->variable_types, variable));
            }
            uint32_t merge = _join(builder, parent, variables, 0, TYPE_NONE, 0);
            uint32_t body = header;
            _bound_t bound = {.pattern = 0, .place = _no_place(builder), .type = TYPE_NONE};
            if (!endless)
            {
                value_t tested = _condition(builder, condition, &bound);
                body = _new_block(builder, loop, 0);
                uint32_t branch = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, _range(builder, condition));
                if (branch != UINT32_MAX)
                {
                    _edge_to_block(builder, branch, body, nullptr, 0);
                    _edge_to_join(builder, branch + 1, merge, value_t{0});
                }
                _start(builder, body);
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = body;
                row.continue_target = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, _keyword(builder, node));
            uint32_t test = endless && condition != 0 ? _binding_test(builder, condition) : 0;
            if (test != 0)
            {
                // The model's `true` for an `is` that binds: a constant subject, whose place the body reads.
                bound = {.pattern = _child(builder, test, 1), .place = _place(builder, _child(builder, test, 0)), .type = _type(builder, _child(builder, test, 0))};
            }
            _bind_case(builder, bound.pattern, bound.place, bound.type);
            uint32_t loops = builder->loops.count;
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = _NO_JOIN, .header = header, .header_variables = variables});
            _block(builder, _child(builder, node, count - 1));
            uint32_t back = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, _keyword(builder, node));
            _edge_to_header(builder, back, header, value_t{0}, variables);
            builder->loops.count = loops; // its own, which a refused push never added
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // A range's `by` step (09, plans/005-data 06 R13), read once before the loop: its magnitude in the type's
        // unsigned width, and its direction, known when the step is a constant and else a mask, all ones for a negative
        // step of a signed type and zero for any other. With it a loop's tests are the same compares whichever way it
        // counts: `~x < ~y` is `x > y` for every value, and `(x ^ mask) - mask` negates `x` under the mask.
        struct _stepping_t
        {
            value_t step;
            value_t mask;      // a run-time step of a signed type's
            value_t magnitude; // the step's, of `unsigned_type`
            type_t unsigned_type;
            bool constant;
            bool down; // a constant step below zero
        };

        // A run-time step that is zero traps with invalid_step before the loop's first test (R13); a constant zero is
        // the checker's E0908.
        static _stepping_t _stepping(_builder_t *builder, value_t step, type_t type, source::range_t range)
        {
            uint32_t width = bit_width(type);
            uint64_t all = width == 64 ? UINT64_MAX : (uint64_t{1} << width) - 1;
            _stepping_t stepping = {.step = step, .mask = {0}, .magnitude = {0}, .unsigned_type = _unsigned_of(type), .constant = false, .down = false};
            const value_row_t *row = step._value != 0 && !_stopped(builder) ? &builder->function->values.data[step._value] : nullptr;
            if (row != nullptr && row->kind == value_kind_t::constant && (row->bits & all) != 0)
            {
                // A constant known here but not to the checker, a local's value, can be zero: that one runs the check
                // below, which traps at run time as 09 says.
                uint64_t bits = row->bits & all;
                stepping.constant = true;
                stepping.down = is_signed(type) && (bits >> (width - 1)) != 0;
                stepping.magnitude = _constant(builder, stepping.unsigned_type, stepping.down ? (0 - bits) & all : bits);
                return stepping;
            }
            _trap_unless(builder, _binary_operation(builder, opcode_t::not_equal, step, _constant(builder, type, 0), TYPE_BOOL, range), trap_t::invalid_step, range);
            if (!is_signed(type))
            {
                stepping.magnitude = step;
                return stepping;
            }
            stepping.mask = _binary_operation(builder, opcode_t::shift_right, step, _constant(builder, type, width - 1), type, range);
            value_t absolute = _binary_operation(builder, opcode_t::wrapping_subtract, _binary_operation(builder, opcode_t::bit_xor, step, stepping.mask, type, range), stepping.mask, type, range);
            stepping.magnitude = _unary_operation(builder, opcode_t::wrapping_convert, absolute, stepping.unsigned_type, range);
            return stepping;
        }

        // Whether a stepped loop goes on at `value` (R13's first test): below `last` counting up, `..=` at it too, and
        // above it counting down.
        static value_t _stepped_test(_builder_t *builder, const _stepping_t &stepping, value_t value, value_t last, type_t type, bool inclusive, source::range_t range)
        {
            if (stepping.mask._value == 0)
            {
                opcode_t opcode = stepping.down ? (inclusive ? opcode_t::greater_equal : opcode_t::greater) : (inclusive ? opcode_t::less_equal : opcode_t::less);
                return _binary_operation(builder, opcode, value, last, TYPE_BOOL, range);
            }
            value_t from = _binary_operation(builder, opcode_t::bit_xor, value, stepping.mask, type, range);
            value_t to = _binary_operation(builder, opcode_t::bit_xor, last, stepping.mask, type, range);
            return _binary_operation(builder, inclusive ? opcode_t::less_equal : opcode_t::less, from, to, TYPE_BOOL, range);
        }

        // Whether a stepped loop leaves at its continue target (R13's second test): the distance from `value` to `last`
        // in the type's unsigned width, which the first test has made the right way round, no more than the step's
        // magnitude for `..<`, below it for `..=`; so no value past the end is computed.
        static value_t _stepped_leaves(_builder_t *builder, const _stepping_t &stepping, value_t value, value_t last, type_t type, bool inclusive, source::range_t range)
        {
            value_t distance = {0};
            if (stepping.mask._value == 0)
            {
                distance = stepping.down ? _binary_operation(builder, opcode_t::wrapping_subtract, value, last, type, range) : _binary_operation(builder, opcode_t::wrapping_subtract, last, value, type, range);
            }
            else
            {
                value_t up = _binary_operation(builder, opcode_t::wrapping_subtract, last, value, type, range);
                distance = _binary_operation(builder, opcode_t::wrapping_subtract, _binary_operation(builder, opcode_t::bit_xor, up, stepping.mask, type, range), stepping.mask, type, range);
            }
            if (!same(stepping.unsigned_type, type))
            {
                distance = _unary_operation(builder, opcode_t::wrapping_convert, distance, stepping.unsigned_type, range);
            }
            return _binary_operation(builder, inclusive ? opcode_t::less : opcode_t::less_equal, distance, stepping.magnitude, TYPE_BOOL, range);
        }

        // `[label:] for name in first ..< last { }` (04): the bounds once each, a guard, then the body's entry, which
        // is the loop's header, with the variable and every variable the body writes. The continue target advances with
        // `wrapping_add` where `i < last` holds, so no value past the end is computed (R4): `..<` loops while the next
        // is below `last`, and `..=` leaves when `i` is `last`.
        PYCO_SCRIPT_NOINLINE static void _for_string(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject);
        PYCO_SCRIPT_NOINLINE static void _for_array(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject);
        PYCO_SCRIPT_NOINLINE static void _for_map(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject);

        PYCO_SCRIPT_NOINLINE static void _for(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t index = _kind(builder, _child(builder, node, 0)) == node_kind_t::label ? 1 : 0;
            uint32_t bindings = _child(builder, node, index);
            uint32_t range = _child(builder, node, index + 1);
            if (_kind(builder, range) != node_kind_t::range)
            {
                if (is_array(builder->ir, _type(builder, range)) || is_fixed(builder->ir, _type(builder, range)) || is_span(builder->ir, _type(builder, range)))
                {
                    _for_array(builder, node, bindings, range);
                    return;
                }
                if (is_map(builder->ir, _type(builder, range)))
                {
                    _for_map(builder, node, bindings, range);
                    return;
                }
                _for_string(builder, node, bindings, range);
                return;
            }
            bool inclusive = (_node(builder, range).flags & syntax::NODE_INCLUSIVE) != 0;
            type_t type = _type(builder, range);
            value_t first = _value(builder, _child(builder, range, 0));
            value_t last = _value(builder, _child(builder, range, 1));
            source::range_t keyword = _keyword(builder, node);
            // A `by` step (R13): read after the bounds, a zero one trapping before the first test.
            bool stepped = _count(builder, range) > 2;
            _stepping_t stepping = stepped ? _stepping(builder, _value(builder, _child(builder, range, 2)), type, _range(builder, _child(builder, range, 2))) : _stepping_t{};
            value_t guard = stepped ? _stepped_test(builder, stepping, first, last, type, inclusive, _range(builder, range))
                                    : _binary_operation(builder, inclusive ? opcode_t::less_equal : opcode_t::less, first, last, TYPE_BOOL, _range(builder, range));
            _range_t variables = _written(builder, node);
            uint32_t counter = _variable(builder, _symbol(builder, _child(builder, bindings, 0)));
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &guard, 1, 2, 0, _range(builder, range));
            if (branch != UINT32_MAX)
            {
                _edge_to_header(builder, branch, header, first, variables);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, header);
            value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, type); // a refused header is not read
            if (counter != _NO_VARIABLE)
            {
                core::at(&builder->values, counter) = current;
            }
            for (uint32_t variable = 0; variable < variables.count && !_stopped(builder); variable++)
            {
                uint32_t written = core::at(&builder->written_variables, variables.first + variable);
                core::at(&builder->values, written) = _parameter(builder, header, core::at(&builder->variable_types, written));
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);
            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);
            uint32_t loops = builder->loops.count;
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_variables = variables});
            _block(builder, _child(builder, node, count - 1));
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, keyword);
            _edge_to_join(builder, edge, advance, value_t{0});
            builder->loops.count = loops; // its own, which a refused push never added
            if (_start_join(builder, advance))
            {
                core::at(&builder->function->regions, loop).continue_target = builder->current;
                if (stepped)
                {
                    // R13's second test, then the step added, which the test has kept within the range.
                    value_t leaves = _stepped_leaves(builder, stepping, current, last, type, inclusive, keyword);
                    value_t next = _binary_operation(builder, opcode_t::wrapping_add, current, stepping.step, type, keyword);
                    uint32_t back = _terminate(builder, opcode_t::branch, &leaves, 1, 2, 0, keyword);
                    if (back != UINT32_MAX)
                    {
                        _edge_to_header(builder, back + 1, header, next, variables);
                        _edge_to_join(builder, back, merge, value_t{0});
                    }
                }
                else
                {
                    value_t next = _binary_operation(builder, opcode_t::wrapping_add, current, _constant(builder, type, 1), type, keyword);
                    value_t tested = _binary_operation(builder, inclusive ? opcode_t::equal : opcode_t::less, inclusive ? current : next, last, TYPE_BOOL, keyword);
                    uint32_t back = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, keyword);
                    if (back != UINT32_MAX)
                    {
                        _edge_to_header(builder, inclusive ? back + 1 : back, header, next, variables);
                        _edge_to_join(builder, inclusive ? back : back + 1, merge, value_t{0});
                    }
                }
            }
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `[label:] for character in text { }` and `for offset, character in text` (10, 005/05): the string as the loop
        // began, kept in a temporary of its own (09: a by-value loop walks a snapshot, here one count), its length
        // once, a guard, then the body's entry, the loop's header, with the offset and every variable the body writes,
        // where the character there is decoded; the continue target goes on to the next offset while it is below the
        // length.
        PYCO_SCRIPT_NOINLINE static void _for_string(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject)
        {
            uint32_t count = _count(builder, node);
            type_t type = builder->ir->string_type;
            source::range_t keyword = _keyword(builder, node);
            source::range_t range = _range(builder, subject);
            _place_t text = _place(builder, subject);
            if (text.slot == 0 || !_holds(builder, text))
            {
                _place_t copy = _temporary(builder, type);
                _copy(builder, copy, text, range);
                text = copy;
            }
            uint32_t instruction = _emit_places(builder, opcode_t::string_length, nullptr, 0, &TYPE_INT32, 1, 0, range, &text, 1);
            value_t length = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            value_t zero = _constant(builder, TYPE_INT32, 0);
            value_t guard = _binary_operation(builder, opcode_t::less, zero, length, TYPE_BOOL, range);
            _range_t variables = _written(builder, node);
            bool offsets = _count(builder, bindings) == 2;
            uint32_t offset_variable = offsets ? _variable(builder, _symbol(builder, _child(builder, bindings, 0))) : _NO_VARIABLE;
            uint32_t character = _variable(builder, _symbol(builder, _child(builder, bindings, offsets ? 1 : 0)));
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &guard, 1, 2, 0, range);
            if (branch != UINT32_MAX)
            {
                _edge_to_header(builder, branch, header, zero, variables);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, header);
            value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, TYPE_INT32); // a refused header is not read
            for (uint32_t variable = 0; variable < variables.count && !_stopped(builder); variable++)
            {
                uint32_t written = core::at(&builder->written_variables, variables.first + variable);
                core::at(&builder->values, written) = _parameter(builder, header, core::at(&builder->variable_types, written));
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);
            instruction = _emit_places(builder, opcode_t::string_decode, &current, 1, &TYPE_INT32, 1, 0, keyword, &text, 1);
            value_t code_point = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            instruction = _emit_places(builder, opcode_t::string_next, &current, 1, &TYPE_INT32, 1, 0, keyword, &text, 1);
            value_t next = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            if (offset_variable != _NO_VARIABLE)
            {
                core::at(&builder->values, offset_variable) = current;
            }
            if (character != _NO_VARIABLE)
            {
                core::at(&builder->values, character) = code_point;
            }
            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);
            uint32_t loops = builder->loops.count;
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_variables = variables});
            _block(builder, _child(builder, node, count - 1));
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, keyword);
            _edge_to_join(builder, edge, advance, value_t{0});
            builder->loops.count = loops; // its own, which a refused push never added
            if (_start_join(builder, advance))
            {
                core::at(&builder->function->regions, loop).continue_target = builder->current;
                value_t tested = _binary_operation(builder, opcode_t::less, next, length, TYPE_BOOL, keyword);
                uint32_t back = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, keyword);
                if (back != UINT32_MAX)
                {
                    _edge_to_header(builder, back, header, next, variables);
                    _edge_to_join(builder, back + 1, merge, value_t{0});
                }
            }
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `[label:] for value in items { }` and `for index, value in items` (09 "Iteration", 005/06 R6): the array as
        // the loop began, kept in a counted temporary of its own (a by-value loop walks a snapshot), its length once, a
        // guard, then the body's entry, the loop's header, with the index and every variable the body writes, where the
        // element there is the value: a scalar's loaded, a record's copied into its variable's slot, so each step's
        // value is a copy, its counts released at the next step's copy and the frame's end. The continue target goes on
        // to the next index while it is below the length. A fixed array likewise (005/06 R2, R6), its length its
        // type's, each element by `fixed_load` or `fixed_load_record`; its snapshot a copy of its elements only when
        // the body writes in place from the variable it is reached from, which the checker marks (AQ188), else the
        // array itself.
        PYCO_SCRIPT_NOINLINE static void _for_array(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject)
        {
            uint32_t count = _count(builder, node);
            type_t type = _type(builder, subject);
            bool fixed = is_fixed(builder->ir, type);
            // A span is walked where its storage is, by value too, which the checker holds against writes (005/07 R24):
            // its length by `span_length`, a scalar by `span_load`, a record bound by its reference and, by value,
            // copied into its variable's slot.
            bool span = is_span(builder->ir, type);
            type_t element = fixed ? fixed_element(builder->ir, type) : span ? span_element(builder->ir, type) : array_element(builder->ir, type);
            source::range_t keyword = _keyword(builder, node);
            source::range_t range = _range(builder, subject);
            // A reference loop walks its array where it is, each record element bound in place (06 R4, R43), the
            // checker holding the array to the loop (E1101) and E0909 its subject to a place; a subject through an
            // element is that element itself, bound for writing for a `&mutable` loop.
            bool reference = (_node(builder, node).flags & syntax::NODE_REFERENCE) != 0;
            bool writable = reference && (_node(builder, node).flags & syntax::NODE_MUTABLE) != 0;
            _place_t items = reference && _through_element(builder, subject, _count(builder, subject)) ? _written_place(builder, subject, _count(builder, subject), nullptr, writable) : _place(builder, subject);
            // A fixed array whose body writes nothing in place from its variable is walked where it is (R6, AQ188).
            bool in_place = reference || span || (fixed && items.slot != 0 && semantic::resolution_of(builder->model, builder->file, node) == semantic::resolution_t::fixed_walk_in_place);
            if (!in_place && (items.slot == 0 || !_holds(builder, items)))
            {
                _place_t copy = _temporary(builder, type);
                _copy(builder, copy, items, range);
                items = copy;
            }
            uint32_t instruction = fixed ? UINT32_MAX : _emit_places(builder, span ? opcode_t::span_length : opcode_t::array_length, nullptr, 0, &TYPE_INT32, 1, 0, range, &items, 1);
            value_t length = fixed ? _constant(builder, TYPE_INT32, structure(builder->ir, type).length)
                                   : (instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result});
            value_t zero = _constant(builder, TYPE_INT32, 0);
            value_t guard = _binary_operation(builder, opcode_t::less, zero, length, TYPE_BOOL, range);
            _range_t variables = _written(builder, node);
            bool indexes = _count(builder, bindings) == 2;
            uint32_t index_variable = indexes ? _variable(builder, _symbol(builder, _child(builder, bindings, 0))) : _NO_VARIABLE;
            uint32_t value_binding = _child(builder, bindings, indexes ? 1 : 0);
            bool named = _kind(builder, value_binding) == node_kind_t::name;
            uint32_t value_variable = named && !is_structure(element) ? _variable(builder, _symbol(builder, value_binding)) : _NO_VARIABLE;
            uint32_t value_slot = named && is_structure(element) ? _structure_slot(builder, _symbol(builder, value_binding)) : 0;
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &guard, 1, 2, 0, range);
            if (branch != UINT32_MAX)
            {
                _edge_to_header(builder, branch, header, zero, variables);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, header);
            value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, TYPE_INT32); // a refused header is not read
            for (uint32_t variable = 0; variable < variables.count && !_stopped(builder); variable++)
            {
                uint32_t written = core::at(&builder->written_variables, variables.first + variable);
                core::at(&builder->values, written) = _parameter(builder, header, core::at(&builder->variable_types, written));
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);
            if (value_slot != 0)
            {
                _place_t places[2] = {{.slot = value_slot, .first = builder->path.count, .count = 0}, items};
                if (reference)
                {
                    _emit_places(builder, opcode_t::element_reference, &current, 1, nullptr, 0, writable ? 1 : 0, keyword, places, 2);
                }
                else if (span)
                {
                    _place_t bound = {.slot = _new_slot(builder, slot_kind_t::element, element, 0), .first = builder->path.count, .count = 0};
                    _place_t reached[2] = {bound, items};
                    _emit_places(builder, opcode_t::element_reference, &current, 1, nullptr, 0, 0, keyword, reached, 2);
                    _copy(builder, places[0], bound, keyword);
                }
                else
                {
                    _emit_places(builder, fixed ? opcode_t::fixed_load_record : opcode_t::array_load_record, &current, 1, nullptr, 0, 0, keyword, places, 2);
                }
            }
            else if (value_variable != _NO_VARIABLE)
            {
                instruction = _emit_places(builder, span ? opcode_t::span_load : fixed ? opcode_t::fixed_load : opcode_t::array_load, &current, 1, &element, 1, 0, keyword, &items, 1);
                core::at(&builder->values, value_variable) = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            }
            if (index_variable != _NO_VARIABLE)
            {
                core::at(&builder->values, index_variable) = current;
            }
            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);
            uint32_t loops = builder->loops.count;
            uint32_t elements = builder->element_variables.count;
            if (reference && writable && value_variable != _NO_VARIABLE)
            {
                // A scalar element (R43's Q1): every write of its variable stored into the element at this index.
                _push(builder, &builder->element_variables, _element_variable_t{.variable = value_variable, .items = items, .index = current, .fixed = fixed, .map = false, .span = span});
            }
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_variables = variables});
            _block(builder, _child(builder, node, count - 1));
            builder->element_variables.count = elements;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, keyword);
            _edge_to_join(builder, edge, advance, value_t{0});
            builder->loops.count = loops; // its own, which a refused push never added
            if (_start_join(builder, advance))
            {
                core::at(&builder->function->regions, loop).continue_target = builder->current;
                value_t next = _binary_operation(builder, opcode_t::wrapping_add, current, _constant(builder, TYPE_INT32, 1), TYPE_INT32, keyword);
                value_t tested = _binary_operation(builder, opcode_t::less, next, length, TYPE_BOOL, keyword);
                uint32_t back = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, keyword);
                if (back != UINT32_MAX)
                {
                    _edge_to_header(builder, back, header, next, variables);
                    _edge_to_join(builder, back + 1, merge, value_t{0});
                }
            }
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `[label:] for value in scores` and `for key, value in scores` (09 "Iteration", 005/07 R6): the map as the
        // loop began, kept in a counted temporary of its own (a by-value loop walks a snapshot, which copy on write
        // leaves as it was), then its first live entry's position by `map_next`, a guard, the body's entry, the loop's
        // header, with the position and every variable the body writes, where the entry's key and value are the
        // variables': a scalar's read, a record's copied into its variable's slot, so each step's are copies. The
        // continue target goes on to the next live entry after the position while there is one. A reference loop (R7)
        // walks the map itself, as below.
        PYCO_SCRIPT_NOINLINE static void _for_map(_builder_t *builder, uint32_t node, uint32_t bindings, uint32_t subject)
        {
            uint32_t count = _count(builder, node);
            type_t type = _type(builder, subject);
            type_t key = map_key(builder->ir, type);
            type_t value = map_value(builder->ir, type);
            source::range_t keyword = _keyword(builder, node);
            source::range_t range = _range(builder, subject);
            // A reference loop walks the map where it is (R7), the checker holding it to the loop (E1101) and E0909 its
            // subject to a place; a subject through an element is that element itself, bound for writing for a
            // `&mutable` loop, which makes the map its own before its first position (`map_own`): a copy compacts, so
            // a position taken on a shared block would name another entry once a write had copied it (the auditor's
            // condition of 2026-11-18).
            bool reference = (_node(builder, node).flags & syntax::NODE_REFERENCE) != 0;
            bool writable = reference && (_node(builder, node).flags & syntax::NODE_MUTABLE) != 0;
            _place_t entries = reference && _through_element(builder, subject, _count(builder, subject)) ? _written_place(builder, subject, _count(builder, subject), nullptr, writable) : _place(builder, subject);
            if (!reference && (entries.slot == 0 || !_holds(builder, entries)))
            {
                _place_t copy = _temporary(builder, type);
                _copy(builder, copy, entries, range);
                entries = copy;
            }
            if (writable)
            {
                _emit_places(builder, opcode_t::map_own, nullptr, 0, nullptr, 0, 0, range, &entries, 1);
            }
            value_t zero = _constant(builder, TYPE_INT32, 0);
            uint32_t instruction = _emit_places(builder, opcode_t::map_next, &zero, 1, &TYPE_INT32, 1, 0, range, &entries, 1);
            value_t first = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
            value_t guard = _binary_operation(builder, opcode_t::less_equal, zero, first, TYPE_BOOL, range);
            _range_t variables = _written(builder, node);
            bool keys = _count(builder, bindings) == 2;
            uint32_t key_binding = keys ? _child(builder, bindings, 0) : 0;
            uint32_t value_binding = _child(builder, bindings, keys ? 1 : 0);
            bool key_named = keys && _kind(builder, key_binding) == node_kind_t::name;
            bool value_named = _kind(builder, value_binding) == node_kind_t::name;
            uint32_t key_variable = key_named && !is_structure(key) ? _variable(builder, _symbol(builder, key_binding)) : _NO_VARIABLE;
            uint32_t key_slot = key_named && is_structure(key) ? _structure_slot(builder, _symbol(builder, key_binding)) : 0;
            uint32_t value_variable = value_named && !is_structure(value) ? _variable(builder, _symbol(builder, value_binding)) : _NO_VARIABLE;
            uint32_t value_slot = value_named && is_structure(value) ? _structure_slot(builder, _symbol(builder, value_binding)) : 0;
            uint32_t merge = _join(builder, builder->region, variables, 0, TYPE_NONE, 0);
            uint32_t loop = _open_region(builder, region_kind_t::loop, NO_BLOCK);
            uint32_t header = _new_block(builder, loop, 0);
            uint32_t branch = _terminate(builder, opcode_t::branch, &guard, 1, 2, 0, range);
            if (branch != UINT32_MAX)
            {
                _edge_to_header(builder, branch, header, first, variables);
                _edge_to_join(builder, branch + 1, merge, value_t{0});
            }
            _start(builder, header);
            value_t current = _stopped(builder) ? value_t{0} : _parameter(builder, header, TYPE_INT32); // a refused header is not read
            for (uint32_t variable = 0; variable < variables.count && !_stopped(builder); variable++)
            {
                uint32_t written = core::at(&builder->written_variables, variables.first + variable);
                core::at(&builder->values, written) = _parameter(builder, header, core::at(&builder->variable_types, written));
            }
            if (!_stopped(builder))
            {
                region_t &row = core::at(&builder->function->regions, loop);
                row.header = header;
                row.body = header;
            }
            _emit(builder, opcode_t::step, nullptr, 0, nullptr, 0, 0, keyword);
            // The key, then the value, each a scalar's read or a record's copied into its variable's slot; a reference
            // loop's record value bound where it is (R7, 06 R4), its key always by value, since a changed key would
            // sit under its old hash.
            for (uint32_t part = 0; part < 2; part++)
            {
                bool is_key = part == 0;
                uint32_t slot = is_key ? key_slot : value_slot;
                uint32_t variable = is_key ? key_variable : value_variable;
                opcode_t opcode = is_key ? opcode_t::map_key_at : opcode_t::map_value_at;
                if (slot != 0 && reference && !is_key)
                {
                    _place_t places[2] = {{.slot = slot, .first = builder->path.count, .count = 0}, entries};
                    _emit_places(builder, opcode_t::element_reference, &current, 1, nullptr, 0, writable ? 1 : 0, keyword, places, 2);
                }
                else if (slot != 0)
                {
                    _place_t places[2] = {{.slot = slot, .first = builder->path.count, .count = 0}, entries};
                    _emit_places(builder, opcode, &current, 1, nullptr, 0, 0, keyword, places, 2);
                }
                else if (variable != _NO_VARIABLE)
                {
                    type_t read = is_key ? key : value;
                    instruction = _emit_places(builder, opcode, &current, 1, &read, 1, 0, keyword, &entries, 1);
                    core::at(&builder->values, variable) = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                }
            }
            uint32_t advance = _join(builder, loop, variables, 0, TYPE_NONE, 0);
            uint32_t loops = builder->loops.count;
            uint32_t elements = builder->element_variables.count;
            if (writable && value_variable != _NO_VARIABLE)
            {
                // A scalar value (R7, as 06 R43's Q1): every write of its variable stored into the entry at this
                // position (`map_value_store`).
                _push(builder, &builder->element_variables, _element_variable_t{.variable = value_variable, .items = entries, .index = current, .fixed = false, .map = true});
            }
            _push_loop(builder, {.node = node, .region = loop, .merge = merge, .continue_join = advance, .header = NO_BLOCK, .header_variables = variables});
            _block(builder, _child(builder, node, count - 1));
            builder->element_variables.count = elements;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, keyword);
            _edge_to_join(builder, edge, advance, value_t{0});
            builder->loops.count = loops; // its own, which a refused push never added
            if (_start_join(builder, advance))
            {
                core::at(&builder->function->regions, loop).continue_target = builder->current;
                value_t after = _binary_operation(builder, opcode_t::wrapping_add, current, _constant(builder, TYPE_INT32, 1), TYPE_INT32, keyword);
                instruction = _emit_places(builder, opcode_t::map_next, &after, 1, &TYPE_INT32, 1, 0, keyword, &entries, 1);
                value_t next = instruction == UINT32_MAX ? value_t{0} : value_t{core::at(&builder->function->instructions, instruction).first_result};
                value_t tested = _binary_operation(builder, opcode_t::less_equal, zero, next, TYPE_BOOL, keyword);
                uint32_t back = _terminate(builder, opcode_t::branch, &tested, 1, 2, 0, keyword);
                if (back != UINT32_MAX)
                {
                    _edge_to_header(builder, back, header, next, variables);
                    _edge_to_join(builder, back + 1, merge, value_t{0});
                }
            }
            _close_region(builder, loop, NO_BLOCK);
            if (_start_join(builder, merge))
            {
                core::at(&builder->function->regions, loop).merge = builder->current;
            }
        }

        // `break` and `continue` (04): through each chain between it and its loop, innermost first, or straight to the
        // loop's merge or continue target. A labelled one past a loop records the jump on each region it leaves.
        PYCO_SCRIPT_NOINLINE static void _jump(_builder_t *builder, uint32_t node)
        {
            uint32_t labelled = _labelled_loop(builder, node);
            uint32_t loop = UINT32_MAX;
            for (uint32_t index = builder->loops.count; index > 0 && loop == UINT32_MAX; index--)
            {
                loop = labelled == 0 || core::at(&builder->loops, index - 1).node == labelled ? index - 1 : UINT32_MAX;
            }
            if (loop == UINT32_MAX)
            {
                return;
            }
            bool continued = _kind(builder, node) == node_kind_t::continue_statement;
            uint32_t scope = _chain_scope(builder, builder->scopes.count, loop);
            source::range_t range = _range(builder, node);
            if (scope != UINT32_MAX)
            {
                _enter_chain(builder, scope, continued ? _code_continue(loop) : _code_break(loop), range);
                return;
            }
            uint32_t from = builder->region;
            uint32_t edge = _terminate(builder, opcode_t::jump, nullptr, 0, 1, 0, range);
            _to_loop(builder, edge, loop, continued, loop + 1 == builder->loops.count ? 0 : REGION_EXIT_JUMP, from);
        }

        // `return` (05): its values, a forwarded call's results included, then through each chain to the function's
        // return, or straight out with every `&mutable` parameter's write-back. A struct result is copied into its
        // slot as its value is made, which only the caller's own temporary is (005/01 R5), so no later value or
        // deferred block can see it; a scalar's value is carried.
        // A result's case made into the function's result slot from its payload, built field by field (005/04 R4):
        // `ok` from a `return`'s success values, or `failed` from `fail`'s error, each a child of `node`, or, for one
        // child of several fields, a call's results.
        static void _make_result(_builder_t *builder, uint32_t node, uint32_t count, uint32_t which, source::range_t range)
        {
            uint32_t slot = builder->result_slots.count > 0 ? core::at(&builder->result_slots, 0) : 0;
            if (slot == 0 || _stopped(builder))
            {
                return;
            }
            _place_t result = {.slot = slot, .first = builder->path.count, .count = 0};
            type_t type = _place_type(builder, result);
            type_t payload = builder->ir->fields.data[structure(builder->ir, type).first_field + 1 + which];
            _place_t fields = _temporary(builder, payload);
            _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, range, &fields, 1);
            uint32_t written = structure(builder->ir, payload).field_count;
            if (count == 1 && written > 1)
            {
                _values_t values = _values(builder, _child(builder, node, 0));
                for (uint32_t index = 0; index < values.count && index < written && values.types && !_stopped(builder); index++)
                {
                    _place_t field = _field_of(builder, fields, index);
                    if (is_structure(field_type(builder->ir, payload, index)))
                    {
                        _copy(builder, field, _result_place(builder, values, index), range);
                    }
                    else
                    {
                        _store(builder, field, _result_value(values, index), range);
                    }
                }
            }
            else
            {
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    uint32_t value = _child(builder, node, index);
                    _place_t field = _field_of(builder, fields, index);
                    if (is_structure(field_type(builder->ir, payload, index)))
                    {
                        _copy(builder, field, _place(builder, value), _range(builder, value));
                    }
                    else
                    {
                        _store(builder, field, _value(builder, value), _range(builder, value));
                    }
                }
            }
            const _place_t places[2] = {result, {.slot = fields.slot, .first = builder->path.count, .count = 0}};
            _emit_places(builder, opcode_t::make_case, nullptr, 0, nullptr, 0, which, range, places, 2);
        }

        // `fail error` (08, 005/04 R4): `failed` from its error into the result's slot, then out as `return` goes,
        // through each chain.
        PYCO_SCRIPT_NOINLINE static void _fail(_builder_t *builder, uint32_t node)
        {
            uint32_t base = builder->scratch.count;
            source::range_t range = _range(builder, node);
            _make_result(builder, node, 1, semantic::RESULT_FAILED, range);
            _return_out(builder, base, range);
        }

        PYCO_SCRIPT_NOINLINE static void _return(_builder_t *builder, uint32_t node)
        {
            uint32_t count = _count(builder, node);
            uint32_t base = builder->scratch.count;
            source::range_t range = _range(builder, node);
            if (count > 0 && _wraps(builder, node))
            {
                // A result's several success values, its `ok` made from them (R4).
                _make_result(builder, node, count, semantic::RESULT_OK, range);
                _return_out(builder, base, range);
                return;
            }
            if (count == 1 && builder->declared_results > 1)
            {
                _values_t results = _values(builder, _child(builder, node, 0));
                for (uint32_t index = 0; index < results.count && results.types; index++)
                {
                    uint32_t slot = core::at(&builder->result_slots, index);
                    if (slot != 0)
                    {
                        _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, _result_place(builder, results, index), range);
                    }
                    else
                    {
                        _push(builder, &builder->scratch, _result_value(results, index));
                    }
                }
            }
            else
            {
                for (uint32_t index = 0; index < count && !_stopped(builder); index++)
                {
                    uint32_t value = _child(builder, node, index);
                    uint32_t slot = index < builder->result_slots.count ? core::at(&builder->result_slots, index) : 0;
                    if (slot != 0 && semantic::value_of(builder->model, builder->file, value)._value != 0)
                    {
                        // Written whole where it is given, so the program needn't hold the constant whole for a copy.
                        _place_into(builder, value, {.slot = slot, .first = builder->path.count, .count = 0});
                    }
                    else if (slot != 0)
                    {
                        _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, _place(builder, value), _range(builder, value));
                    }
                    else
                    {
                        _push(builder, &builder->scratch, _value(builder, value));
                    }
                }
            }
            _return_out(builder, base, range);
        }

        // A return's way out once its values are made, its scalars' from `base` on in `scratch`: through each chain to
        // the function's return, or straight out with every `&mutable` parameter's write-back.
        static void _return_out(_builder_t *builder, uint32_t base, source::range_t range)
        {
            uint32_t scope = _chain_scope(builder, builder->scopes.count, UINT32_MAX);
            if (scope != UINT32_MAX)
            {
                for (uint32_t index = 0; index < builder->scalar_results && base + index < builder->scratch.count; index++)
                {
                    core::at(&builder->values, _FIRST_RETURN_VARIABLE + index) = core::at(&builder->scratch, base + index);
                }
                builder->scratch.count = base;
                _enter_chain(builder, scope, _CODE_RETURN, range);
                return;
            }
            for (uint32_t index = 0; index < builder->return_variables.count - builder->scalar_results; index++)
            {
                _push(builder, &builder->scratch, _variable_value(builder, core::at(&builder->written_variables, builder->return_variables.first + builder->scalar_results + index)));
            }
            uint32_t region = builder->region;
            if (!_stopped(builder))
            {
                _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, range);
            }
            builder->scratch.count = base;
            _mark_return(builder, region);
        }

        // `defer { }` (04): its block, run at each exit after it, as its chain's next cleanup.
        PYCO_SCRIPT_NOINLINE static void _defer(_builder_t *builder, uint32_t node)
        {
            if (builder->scopes.count == 0)
            {
                return;
            }
            uint32_t scope = builder->scopes.count - 1;
            _scope_t &row = core::at(&builder->scopes, scope);
            if (row.defer_count == 0)
            {
                // Its chain's codes: its own continuation, the return, and each open loop's `break` and `continue`.
                row.first_mark = builder->marks.count;
                for (uint32_t code = 0; code < 2 + 2 * row.loops; code++)
                {
                    _push(builder, &builder->marks, uint8_t{0});
                }
            }
            const _scope_t open = core::at(&builder->scopes, scope);
            uint32_t cleanup = _join(builder, open.region, _written(builder, open.node), 0, TYPE_NONE, BLOCK_CLEANUP);
            // A nested block's defers are gone by its end, so this block's are the last.
            _push(builder, &builder->defers, _defer_t{.node = node, .cleanup = cleanup});
            if (!_stopped(builder))
            {
                core::at(&builder->scopes, scope).defer_count++;
            }
        }

        static void _statement_of(_builder_t *builder, uint32_t node);

        // A statement, its places' paths let go once it is built: no place outlives its statement.
        PYCO_SCRIPT_NOINLINE static void _statement(_builder_t *builder, uint32_t node)
        {
            uint32_t paths = builder->path.count;
            _statement_of(builder, node);
            builder->path.count = paths;
        }

        static void _statement_of(_builder_t *builder, uint32_t node)
        {
            switch (_kind(builder, node))
            {
            case node_kind_t::declaration:
                _declaration(builder, _child(builder, node, 0), _child(builder, node, 1));
                break;
            case node_kind_t::guard_declaration:
                _guard(builder, node);
                break;
            case node_kind_t::assignment:
                _assignment(builder, _child(builder, node, 0), _child(builder, node, 1));
                break;
            case node_kind_t::compound_assignment:
                _compound_assignment(builder, node);
                break;
            case node_kind_t::increment:
                _increment(builder, node);
                break;
            case node_kind_t::expression_statement:
                if (_kind(builder, _child(builder, node, 0)) == node_kind_t::match)
                {
                    _match(builder, _child(builder, node, 0), false);
                    break;
                }
                _values(builder, _stated(builder, node));
                break;
            case node_kind_t::if_statement:
                _if(builder, node);
                break;
            case node_kind_t::while_statement:
            case node_kind_t::for_statement:
                _make_loop_constants(builder, node);
                _kind(builder, node) == node_kind_t::while_statement ? _while(builder, node) : _for(builder, node);
                if (core::find(&builder->loop_constants, node) != nullptr)
                {
                    core::clear(&builder->made_constants);
                }
                break;
            case node_kind_t::break_statement:
            case node_kind_t::continue_statement:
                _jump(builder, node);
                break;
            case node_kind_t::return_statement:
                _return(builder, node);
                break;
            case node_kind_t::fail_statement:
                _fail(builder, node);
                break;
            case node_kind_t::defer_statement:
                _defer(builder, node);
                break;
            case node_kind_t::block:
                _block(builder, node);
                break;
            default:
                break; // a local constant computes nothing when it runs
            }
        }

        // A block's statements, until one ends what follows it, then its chain, when it has a `defer`, and the
        // continuation after the chain.
        static void _block(_builder_t *builder, uint32_t block)
        {
            uint32_t scope = builder->scopes.count;
            _push(builder, &builder->scopes, _scope_t{.node = block, .region = builder->region, .loops = builder->loops.count, .first_defer = builder->defers.count, .defer_count = 0, .first_mark = 0, .continuation = _NO_JOIN});
            uint32_t count = _count(builder, block);
            for (uint32_t index = 0; index < count && builder->current != NO_BLOCK && !_stopped(builder); index++)
            {
                _statement(builder, _child(builder, block, index));
            }
            if (_stopped(builder))
            {
                return;
            }
            const _scope_t row = core::at(&builder->scopes, scope);
            if (row.defer_count > 0)
            {
                if (builder->current != NO_BLOCK)
                {
                    _enter_chain(builder, scope, _CODE_FALLTHROUGH, _token_range(builder, _node(builder, block).last_token));
                }
                _build_chain(builder, scope);
                uint32_t continuation = core::at(&builder->scopes, scope).continuation;
                if (continuation == _NO_JOIN || !_start_join(builder, continuation))
                {
                    builder->current = NO_BLOCK;
                }
                builder->marks.count = row.first_mark;
            }
            builder->defers.count = row.first_defer;
            builder->scopes.count = scope;
        }

        // ---- functions ----------------------------------------------------------------------------------------------

        static void _destroy(_builder_t *builder)
        {
            core::destroy(&builder->variables);
            core::destroy(&builder->variable_types);
            core::destroy(&builder->variable_depths);
            core::destroy(&builder->values);
            core::destroy(&builder->written);
            core::destroy(&builder->written_variables);
            core::destroy(&builder->collected);
            core::destroy(&builder->open);
            core::destroy(&builder->walk_blocks);
            core::destroy(&builder->walk_loops);
            core::destroy(&builder->joins);
            core::destroy(&builder->pending);
            core::destroy(&builder->snapshots);
            core::destroy(&builder->loops);
            core::destroy(&builder->scopes);
            core::destroy(&builder->defers);
            core::destroy(&builder->marks);
            core::destroy(&builder->scratch);
            core::destroy(&builder->write_backs);
            core::destroy(&builder->positions);
            core::destroy(&builder->structure_slots);
            core::destroy(&builder->captured);
            core::destroy(&builder->zero_values);
            core::destroy(&builder->filled_values);
            core::destroy(&builder->loop_constants);
            core::destroy(&builder->made_values);
            core::destroy(&builder->made_constants);
            core::destroy(&builder->built_values);
            core::destroy(&builder->result_slots);
            core::destroy(&builder->parameter_variables);
            core::destroy(&builder->path);
            core::destroy(&builder->places);
            core::destroy(&builder->write_back_places);
            core::destroy(&builder->element_variables);
            core::destroy(&builder->deferred_arguments);
            core::destroy(&builder->deferred_indexes);
            core::destroy(&builder->targets);
            core::destroy(&builder->element_bindings);
            core::destroy(&builder->constant_slots);
            core::destroy(&builder->write_back_elements);
            core::destroy(&builder->call_types);
        }

        static void _clear(function_t *function)
        {
            core::destroy(&function->values);
            core::destroy(&function->blocks);
            core::destroy(&function->instructions);
            core::destroy(&function->operands);
            core::destroy(&function->edges);
            core::destroy(&function->arguments);
            core::destroy(&function->regions);
            core::destroy(&function->slots);
            core::destroy(&function->accesses);
            core::destroy(&function->path);
            core::destroy(&function->_constants);
        }

        // The function's variables before its pre-walk: the selector, the scalar return values, then its scalar
        // parameters, which start as the entry's parameters. A struct result or parameter is a slot instead (005/01
        // R3), numbered by its place among the struct results or parameters, which is its place among a call's.
        static void _parameters(_builder_t *builder, uint32_t parameters)
        {
            const function_t *function = builder->function;
            const type_t *types = builder->ir->types.data + function->signature.first_type;
            _declare_variable(builder, {0}, TYPE_UINT32, 0);
            uint32_t structures = 0;
            for (uint32_t index = 0; index < builder->declared_results; index++)
            {
                type_t type = types[function->signature.parameter_count + index];
                if (is_structure(type))
                {
                    _push(builder, &builder->result_slots, _new_slot(builder, slot_kind_t::result, type, structures++));
                    continue;
                }
                _push(builder, &builder->result_slots, 0u);
                _declare_variable(builder, {0}, type, 0);
                builder->scalar_results++;
            }
            // The return join's variables: the scalar return values, then each scalar `&mutable` parameter, whose
            // write-back it is.
            builder->return_variables.first = builder->written_variables.count;
            for (uint32_t index = 0; index < builder->scalar_results; index++)
            {
                _push(builder, &builder->written_variables, _FIRST_RETURN_VARIABLE + index);
            }
            const semantic::type_table_t *table = &builder->model->types;
            semantic::type_t signature = semantic::symbol(builder->model, function->symbol).type;
            // A method's parameter 0 is its receiver, the symbol after its own, which no parameter node declares.
            uint32_t receiver = semantic::symbol(builder->model, function->symbol).kind == semantic::symbol_kind_t::method ? 1 : 0;
            structures = 0;
            for (uint32_t index = 0; index < function->signature.parameter_count && !_stopped(builder); index++)
            {
                semantic::symbol_t symbol = index < receiver ? semantic::symbol_t{function->symbol._value + 1} : _symbol(builder, _child(builder, parameters, index - receiver));
                if (is_structure(types[index]))
                {
                    _declare_structure(builder, symbol, types[index], slot_kind_t::parameter, structures++);
                    _push(builder, &builder->parameter_variables, _NO_VARIABLE);
                    continue;
                }
                uint32_t variable = _declare_variable(builder, symbol, types[index], 0);
                _push(builder, &builder->parameter_variables, variable);
                if (variable != _NO_VARIABLE && semantic::parameter_mode(table, signature, index) == semantic::parameter_mode_t::mutable_reference)
                {
                    _push(builder, &builder->written_variables, variable);
                }
            }
            builder->return_variables.count = builder->written_variables.count - builder->return_variables.first;
            // An inline function's captures (006/01 R6, R17): its captures slot, after its results'; a struct capture
            // its field there, and a scalar one a variable, which no write reaches (R9), its field loaded at the entry.
            type_t captures = captures_type(builder->ir, function->symbol);
            if (same(captures, TYPE_NONE))
            {
                return;
            }
            builder->captures_slot = _new_slot(builder, slot_kind_t::captures, captures, 0);
            const semantic::symbol_row_t &row = semantic::symbol(builder->model, function->symbol);
            for (uint32_t field = 0; field < row.field_count && !_stopped(builder); field++)
            {
                semantic::symbol_t capture = core::at(&builder->model->captures, row.first_field + field);
                if (is_structure(field_type(builder->ir, captures, field)))
                {
                    if (!core::insert(&builder->captured, capture._value, field))
                    {
                        _refused(builder);
                    }
                    continue;
                }
                PYCO_SCRIPT_UNUSED(_declare_variable(builder, capture, field_type(builder->ir, captures, field), 0));
            }
        }

        // An inline function's scalar captures, each its field of the captures slot, loaded at the entry (R6).
        static void _load_captures(_builder_t *builder, source::range_t range)
        {
            if (builder->captures_slot == 0)
            {
                return;
            }
            const function_t *function = builder->function;
            type_t captures = captures_type(builder->ir, function->symbol);
            const semantic::symbol_row_t &row = semantic::symbol(builder->model, function->symbol);
            for (uint32_t field = 0; field < row.field_count && !_stopped(builder); field++)
            {
                type_t type = field_type(builder->ir, captures, field);
                uint32_t variable = _variable(builder, core::at(&builder->model->captures, row.first_field + field));
                if (is_structure(type) || variable == _NO_VARIABLE)
                {
                    continue;
                }
                _place_t place = _field_of(builder, {.slot = builder->captures_slot, .first = builder->path.count, .count = 0}, field);
                core::at(&builder->values, variable) = _load(builder, place, type, range);
            }
        }

        // A return of the return join's variables: the return values, then each `&mutable` parameter's write-back.
        static void _return_variables(_builder_t *builder, source::range_t range)
        {
            uint32_t base = builder->scratch.count;
            for (uint32_t index = 0; index < builder->return_variables.count; index++)
            {
                _push(builder, &builder->scratch, _variable_value(builder, core::at(&builder->written_variables, builder->return_variables.first + index)));
            }
            if (!_stopped(builder))
            {
                _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, range);
            }
            builder->scratch.count = base;
        }

        // The function's phases in order, each begun only while the builder has not stopped: past a refusal, what a
        // phase made may be short, and a later one would read it (AQ32's class). A refused function is cleared.
        static void _build_phases(_builder_t *builder, uint32_t parameters, uint32_t block)
        {
            _parameters(builder, parameters);
            if (_stopped(builder))
            {
                return;
            }
            _walk_block(builder, block, 1);
            if (_stopped(builder))
            {
                return;
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            // A return through a defer chain writes its struct results, then enters the chain, whose exit to the
            // function's return another exit reaches too (a `break`, a `continue`, a block's end, another return), so
            // no write a return makes dominates it. Each struct result is zeroed here, which dominates every return,
            // as R18 zeroes a struct ternary's temporary (AQ80).
            for (uint32_t index = 0; index < builder->result_slots.count && builder->returns_through_chain && !_stopped(builder); index++)
            {
                _place_t result = {.slot = core::at(&builder->result_slots, index), .first = builder->path.count, .count = 0};
                if (result.slot != 0)
                {
                    _emit_places(builder, opcode_t::zero, nullptr, 0, nullptr, 0, 0, _range(builder, block), &result, 1);
                }
            }
            for (uint32_t parameter = 0; parameter < builder->parameter_variables.count && !_stopped(builder); parameter++)
            {
                uint32_t variable = core::at(&builder->parameter_variables, parameter);
                if (variable != _NO_VARIABLE)
                {
                    core::at(&builder->values, variable) = _parameter(builder, entry, core::at(&builder->variable_types, variable));
                }
            }
            _load_captures(builder, _range(builder, block));
            if (_stopped(builder))
            {
                return;
            }
            _block(builder, block);
            if (_stopped(builder))
            {
                return;
            }
            source::range_t end = _token_range(builder, _node(builder, block).last_token);
            // Falling off the end returns, when the function has no results; one with results never can (E0501), so a
            // reachable end there is left without a terminator, which the verifier reports as an internal error.
            if (builder->current != NO_BLOCK && builder->declared_results == 0)
            {
                _return_variables(builder, end);
            }
            if (builder->return_join != _NO_JOIN && _start_join(builder, builder->return_join))
            {
                _return_variables(builder, end);
            }
        }

        // A held scalar's method table function (006/02 R5): its receiver the struct of the scalar alone, whose field
        // is loaded and given to the method by value, then the member's parameters as they came, a struct's by its
        // slot; the method's results returned, its struct results written straight into this function's, and when the
        // member is `mutable` the method's write-back of its receiver, its first, stored back into the struct, the
        // member's own write-backs after it returned as they came. Every range is empty, since it has no source.
        static void _build_adapter(_builder_t *builder)
        {
            const function_t *function = builder->function;
            program_t *ir = builder->ir;
            uint32_t method = 0;
            const uint32_t *hosts = core::find(&ir->_by_host, function->symbol._value);
            if (hosts == nullptr && !function_of(ir, function->symbol, &method))
            {
                return;
            }
            method = hosts != nullptr ? *hosts : method;
            const signature_t signature = function->signature;
            const signature_t called = hosts != nullptr ? ir->host_functions.data[method].signature : ir->functions.data[method].signature;
            uint32_t declared = signature.result_count - signature.write_back_count;
            _declare_variable(builder, {0}, TYPE_UINT32, 0);
            core::array_t<value_t> operands = {.allocator = builder->allocator};
            core::array_t<_place_t> places = {.allocator = builder->allocator};
            core::array_t<type_t> result_types = {.allocator = builder->allocator};
            // The parameters' slots first, the receiver's then each struct's, and the struct results' after them. A
            // held interface's record (R21) is given by its place in the struct, the method's receiver by address.
            uint32_t structures = 0;
            _place_t receiver = {.slot = _new_slot(builder, slot_kind_t::parameter, ir->types.data[signature.first_type], structures++), .first = builder->path.count, .count = 0};
            type_t held = field_type(ir, ir->types.data[signature.first_type], 0);
            if (is_structure(held))
            {
                _push(builder, &places, _no_place(builder)); // the held record's place, once the entry has begun
            }
            for (uint32_t index = 1; index < signature.parameter_count; index++)
            {
                type_t type = ir->types.data[signature.first_type + index];
                if (is_structure(type))
                {
                    _push(builder, &places, _place_t{.slot = _new_slot(builder, slot_kind_t::parameter, type, structures++), .first = builder->path.count, .count = 0});
                }
            }
            structures = 0;
            for (uint32_t index = 0; index < declared; index++)
            {
                type_t type = ir->types.data[signature.first_type + signature.parameter_count + index];
                if (is_structure(type))
                {
                    _push(builder, &places, _place_t{.slot = _new_slot(builder, slot_kind_t::result, type, structures++), .first = builder->path.count, .count = 0});
                }
                else
                {
                    _push(builder, &result_types, type);
                }
            }
            for (uint32_t index = called.result_count - called.write_back_count; index < called.result_count; index++)
            {
                _push(builder, &result_types, ir->types.data[called.first_type + called.parameter_count + index]);
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            if (is_structure(held) && places.count > 0)
            {
                places.data[0] = _field_of(builder, receiver, 0);
            }
            else
            {
                _push(builder, &operands, _load(builder, _field_of(builder, receiver, 0), held, {}));
            }
            for (uint32_t index = 1; index < signature.parameter_count && !_stopped(builder); index++)
            {
                type_t type = ir->types.data[signature.first_type + index];
                if (!is_structure(type))
                {
                    _push(builder, &operands, _parameter(builder, entry, type));
                }
            }
            uint32_t instruction = UINT32_MAX;
            if (!_stopped(builder))
            {
                instruction = _emit_places(builder, hosts != nullptr ? opcode_t::host_call : opcode_t::call, operands.data, operands.count, result_types.data, result_types.count, method, {}, places.data, places.count);
            }
            if (instruction != UINT32_MAX && !_stopped(builder))
            {
                uint32_t first = core::at(&builder->function->instructions, instruction).first_result;
                uint32_t scalars = result_types.count - called.write_back_count;
                uint32_t base = builder->scratch.count;
                for (uint32_t index = 0; index < scalars; index++)
                {
                    _push(builder, &builder->scratch, value_t{first + index});
                }
                // The receiver's write-back, the method's first, when the member is `mutable`; the member's own after
                // it.
                bool writes = called.write_back_count > signature.write_back_count;
                if (writes)
                {
                    _store(builder, _field_of(builder, receiver, 0), {first + scalars}, {});
                }
                for (uint32_t index = writes ? 1 : 0; index < called.write_back_count; index++)
                {
                    _push(builder, &builder->scratch, value_t{first + scalars + index});
                }
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, {});
                }
                builder->scratch.count = base;
            }
            core::destroy(&operands);
            core::destroy(&places);
            core::destroy(&result_types);
        }

        // A built-in type's method's table function (006/02 R16): its receiver the held record's place, then the
        // member's parameters, a scalar's a variable and a record's a slot; the method's operation lowered on them as
        // its call's is (`_method_operation`, `_sort_by_with` for `sort_by`, its key the parameter passed), a struct
        // result built straight into its result slot; then its results returned. Every range is empty, since it has no
        // source.
        static void _build_built_in_adapter(_builder_t *builder)
        {
            const function_t *function = builder->function;
            const signature_t signature = function->signature;
            const type_t *types = builder->ir->types.data + signature.first_type;
            uint32_t declared = signature.result_count - signature.write_back_count;
            _declare_variable(builder, {0}, TYPE_UINT32, 0);
            core::array_t<uint32_t> result_slots = {.allocator = builder->allocator};
            core::array_t<_method_operand_t> parameters = {.allocator = builder->allocator};
            uint32_t structures = 0;
            for (uint32_t index = 0; index < declared; index++)
            {
                type_t type = types[signature.parameter_count + index];
                _push(builder, &result_slots, is_structure(type) ? _new_slot(builder, slot_kind_t::result, type, structures++) : 0u);
            }
            structures = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                _place_t place = is_structure(types[index]) ? _place_t{.slot = _new_slot(builder, slot_kind_t::parameter, types[index], structures++), .first = builder->path.count, .count = 0} : _no_place(builder);
                _push(builder, &parameters, _method_operand_t{.value = {0}, .place = place});
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            for (uint32_t index = 0; index < signature.parameter_count && !_stopped(builder); index++)
            {
                if (!is_structure(types[index]))
                {
                    parameters.data[index].value = _parameter(builder, entry, types[index]);
                }
            }
            if (!_stopped(builder))
            {
                type_t collection = types[0];
                _place_t receiver = parameters.data[0].place;
                _values_t made = {{0}, 0, 0, nullptr};
                if (function->built_in_method == semantic::resolution_t::array_sort_by)
                {
                    type_t keys = _lowered(builder->model, builder->ir, function->made_form);
                    _function_source_t source = {.passed = parameters.data[1].place, .made = UINT32_MAX, .captures = _no_place(builder)};
                    if (is_array(builder->ir, keys) && is_function_value(builder->ir, types[1]))
                    {
                        _sort_by_with(builder, collection, receiver, types[1], keys, source, {});
                    }
                }
                else
                {
                    type_t result = declared == 1 ? types[signature.parameter_count] : TYPE_NONE;
                    _place_t destination = declared == 1 && result_slots.data[0] != 0 ? _place_t{.slot = result_slots.data[0], .first = builder->path.count, .count = 0} : _no_place(builder);
                    made = _method_operation(builder, function->built_in_method, collection, receiver, parameters.data + 1, destination, result, {});
                }
                uint32_t base = builder->scratch.count;
                for (uint32_t index = 0; index < declared && !_stopped(builder) && builder->current != NO_BLOCK; index++)
                {
                    uint32_t slot = result_slots.data[index];
                    if (slot == 0)
                    {
                        _push(builder, &builder->scratch, made.first);
                    }
                    else if (made.first_slot != slot)
                    {
                        _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, {.slot = made.first_slot, .first = builder->path.count, .count = 0}, {});
                    }
                }
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, {});
                }
                builder->scratch.count = base;
            }
            core::destroy(&result_slots);
            core::destroy(&parameters);
        }

        // A built-in's made function (006/01 R18, R22, R24): its parameters, each by value, a scalar's a variable and a
        // struct's a slot; the built-in's own lowering on them, as its call's (`_built_in_values`), a struct result
        // built straight into its result slot; then its results returned. Every range is empty, since it has no source.
        // A constant's run's made function (plans/006-abstraction 04 R4): no parameters, its results the constant's
        // type, its body `return <expression>`, the expression lowered as a return's value is in any body, so what
        // folds inside it folds as there (R9).
        static void _build_constant(_builder_t *builder, uint32_t expression)
        {
            _parameters(builder, 0);
            if (_stopped(builder))
            {
                return;
            }
            // Its variables, as a body's walk declares them: a `match`'s bindings (R23).
            _walk_expression(builder, expression, 1);
            if (_stopped(builder))
            {
                return;
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            uint32_t base = builder->scratch.count;
            source::range_t range = _range(builder, expression);
            uint32_t slot = builder->result_slots.count > 0 ? core::at(&builder->result_slots, 0) : 0;
            if (slot != 0)
            {
                _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, _place(builder, expression), range);
            }
            else
            {
                _push(builder, &builder->scratch, _value(builder, expression));
            }
            if (!_stopped(builder))
            {
                _return_out(builder, base, range);
            }
        }

        // A function of the host's as a function of the program's own (B7): its parameters given to the call as they
        // came, a struct's by its slot, and its results and its write-backs returned as the call gave them, a struct's
        // result written straight into this function's. Every range is empty, since it has no source.
        static void _build_host_adapter(_builder_t *builder, uint32_t host_function)
        {
            const signature_t signature = builder->function->signature;
            const type_t *types = builder->ir->types.data + signature.first_type;
            uint32_t declared = signature.result_count - signature.write_back_count;
            _declare_variable(builder, {0}, TYPE_UINT32, 0);
            core::array_t<value_t> operands = {.allocator = builder->allocator};
            core::array_t<_place_t> places = {.allocator = builder->allocator};
            core::array_t<type_t> result_types = {.allocator = builder->allocator};
            uint32_t structures = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                if (is_structure(types[index]))
                {
                    _push(builder, &places, _place_t{.slot = _new_slot(builder, slot_kind_t::parameter, types[index], structures++), .first = builder->path.count, .count = 0});
                }
            }
            structures = 0;
            for (uint32_t index = 0; index < signature.result_count; index++)
            {
                type_t type = types[signature.parameter_count + index];
                if (index < declared && is_structure(type))
                {
                    _push(builder, &places, _place_t{.slot = _new_slot(builder, slot_kind_t::result, type, structures++), .first = builder->path.count, .count = 0});
                }
                else
                {
                    _push(builder, &result_types, type);
                }
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            for (uint32_t index = 0; index < signature.parameter_count && !_stopped(builder); index++)
            {
                if (!is_structure(types[index]))
                {
                    _push(builder, &operands, _parameter(builder, entry, types[index]));
                }
            }
            uint32_t instruction = _stopped(builder) ? UINT32_MAX : _emit_places(builder, opcode_t::host_call, operands.data, operands.count, result_types.data, result_types.count, host_function, {}, places.data, places.count);
            if (instruction != UINT32_MAX && !_stopped(builder))
            {
                uint32_t first = core::at(&builder->function->instructions, instruction).first_result;
                uint32_t base = builder->scratch.count;
                for (uint32_t index = 0; index < result_types.count; index++)
                {
                    _push(builder, &builder->scratch, value_t{first + index});
                }
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, {});
                }
                builder->scratch.count = base;
            }
            core::destroy(&operands);
            core::destroy(&places);
            core::destroy(&result_types);
        }

        // A held scalar's method table function is built by `_build_adapter`.
        static void _build_made(_builder_t *builder)
        {
            if (builder->function->built_in_method != semantic::resolution_t::none)
            {
                _build_built_in_adapter(builder);
                return;
            }
            if (!same(builder->function->adapted, TYPE_NONE))
            {
                _build_adapter(builder);
                return;
            }
            if (const uint32_t *hosts = core::find(&builder->ir->_by_host, builder->function->symbol._value))
            {
                _build_host_adapter(builder, *hosts);
                return;
            }
            function_t *function = builder->function;
            const semantic::symbol_row_t &row = semantic::symbol(builder->model, function->symbol);
            semantic::type_t form = function->made_form;
            const signature_t signature = function->signature;
            const type_t *types = builder->ir->types.data + signature.first_type;
            uint32_t declared = signature.result_count - signature.write_back_count;
            _declare_variable(builder, {0}, TYPE_UINT32, 0);
            core::array_t<uint32_t> result_slots = {.allocator = builder->allocator};
            core::array_t<value_t> values = {.allocator = builder->allocator};
            core::array_t<_place_t> places = {.allocator = builder->allocator};
            uint32_t structures = 0;
            for (uint32_t index = 0; index < declared; index++)
            {
                type_t type = types[signature.parameter_count + index];
                _push(builder, &result_slots, is_structure(type) ? _new_slot(builder, slot_kind_t::result, type, structures++) : 0u);
            }
            structures = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                type_t type = types[index];
                _push(builder, &places, is_structure(type) ? _place_t{.slot = _new_slot(builder, slot_kind_t::parameter, type, structures++), .first = builder->path.count, .count = 0} : _no_place(builder));
                _push(builder, &values, value_t{0});
            }
            uint32_t entry = _new_block(builder, 0, 0);
            _start(builder, entry);
            for (uint32_t index = 0; index < signature.parameter_count && !_stopped(builder); index++)
            {
                if (!is_structure(types[index]))
                {
                    values.data[index] = _parameter(builder, entry, types[index]);
                }
            }
            if (!_stopped(builder) && form._value != 0)
            {
                builder->destination = declared == 1 && result_slots.data[0] != 0 ? _place_t{.slot = result_slots.data[0], .first = builder->path.count, .count = 0} : _no_place(builder);
                _values_t made = _built_in_values(builder, row.built_in, 0, 0, form, values.data, places.data);
                builder->destination = _no_place(builder);
                uint32_t base = builder->scratch.count;
                for (uint32_t index = 0; index < declared && !_stopped(builder) && builder->current != NO_BLOCK; index++)
                {
                    uint32_t slot = result_slots.data[index];
                    if (slot == 0)
                    {
                        _push(builder, &builder->scratch, declared == 1 ? made.first : _result_value(made, index));
                        continue;
                    }
                    _place_t result = declared == 1 ? _place_t{.slot = made.first_slot, .first = builder->path.count, .count = 0} : _result_place(builder, made, index);
                    if (result.slot != slot)
                    {
                        _copy(builder, {.slot = slot, .first = builder->path.count, .count = 0}, result, {});
                    }
                }
                if (!_stopped(builder) && builder->current != NO_BLOCK)
                {
                    _terminate(builder, opcode_t::return_values, builder->scratch.data + base, builder->scratch.count - base, 0, 0, {});
                }
                builder->scratch.count = base;
            }
            core::destroy(&result_slots);
            core::destroy(&values);
            core::destroy(&places);
        }

        built_t build_function(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, uint32_t index)
        {
            function_t *function = &core::at(&ir->functions, index);
            if (function->built)
            {
                return built_t::built;
            }
            const semantic::symbol_row_t &row = semantic::symbol(model, function->symbol);
            const semantic::symbol_row_t &outer = semantic::symbol(model, _outermost(model, function->symbol));
            uint32_t file = has_place(row) ? place_of(row).file : 0; // none for the host's, whose body is made
            const syntax::tree_t *tree = core::at(&program->files, file);
            const allocator_t *allocator = ir->allocator;
            _builder_t builder = {
                .model = model,
                .program = program,
                .registry = registry,
                .ir = ir,
                .function = function,
                .tree = tree,
                .file = (outer.flags & semantic::SYMBOL_INSTANCE) ? outer.first_field : file, // an instance's table, an inline function's in it too (03 R11, AQ458)
                .allocator = allocator,
                .refused = false,
                .limited = false,
                .faulted = false,
                .limit = 0,
                .counted = 0,
                .current = NO_BLOCK,
                .region = 0,
                .declared_results = function->signature.result_count - function->signature.write_back_count,
                .scalar_results = 0,
                .returns_through_chain = false,
                .destination = {.slot = 0, .first = 0, .count = 0},
                .unwrapped = 0,
                .unconverted = 0,
                .uncast = 0,
                .variables = {.allocator = allocator, .seed = ir->map_seed},
                .variable_types = {.allocator = allocator},
                .variable_depths = {.allocator = allocator},
                .values = {.allocator = allocator},
                .written = {.allocator = allocator, .seed = ir->map_seed},
                .written_variables = {.allocator = allocator},
                .collected = {.allocator = allocator},
                .open = {.allocator = allocator},
                .walk_blocks = {.allocator = allocator},
                .walk_loops = {.allocator = allocator},
                .joins = {.allocator = allocator},
                .pending = {.allocator = allocator},
                .snapshots = {.allocator = allocator},
                .loops = {.allocator = allocator},
                .scopes = {.allocator = allocator},
                .defers = {.allocator = allocator},
                .marks = {.allocator = allocator},
                .scratch = {.allocator = allocator},
                .write_backs = {.allocator = allocator},
                .positions = {.allocator = allocator},
                .return_variables = {0, 0},
                .return_join = _NO_JOIN,
                .extra = {0},
                .structure_slots = {.allocator = allocator, .seed = ir->map_seed},
                .zero_values = {.allocator = allocator, .seed = ir->map_seed},
                .filled_values = {.allocator = allocator, .seed = ir->map_seed},
                .loop_constants = {.allocator = allocator, .seed = ir->map_seed},
                .made_values = {.allocator = allocator},
                .made_constants = {.allocator = allocator, .seed = ir->map_seed},
                .walk_outermost = 0,
                .built_values = {.allocator = allocator, .seed = ir->map_seed},
                .writing = 0,
                .result_slots = {.allocator = allocator},
                .parameter_variables = {.allocator = allocator},
                .path = {.allocator = allocator},
                .places = {.allocator = allocator},
                .write_back_places = {.allocator = allocator},
                .element_variables = {.allocator = allocator},
                .deferred_arguments = {.allocator = allocator},
                .deferred_indexes = {.allocator = allocator},
                .targets = {.allocator = allocator},
                .element_bindings = {.allocator = allocator},
                .constant_slots = {.allocator = allocator},
                .write_back_elements = {.allocator = allocator},
                .call_types = {.allocator = allocator},
                .captures_slot = 0,
                .captured = {.allocator = allocator, .seed = ir->map_seed},
            };
            // The first value is none, the first slot is none, the entry is block 0, and the function's region is
            // region 0.
            _new_value(&builder, {.kind = value_kind_t::none, .type = TYPE_NONE, .owner = 0, .index = 0, .bits = 0});
            _push(&builder, &function->slots, slot_t{.kind = slot_kind_t::none, .type = TYPE_NONE, .index = 0});
            _push(&builder, &function->regions, region_t{.kind = region_kind_t::function, .parent = 0, .header = 0, .merge = NO_BLOCK, .body = NO_BLOCK, .continue_target = NO_BLOCK, .exits = 0});
            if (function->no_source)
            {
                // A built-in's, its whole IR a call's lowering: the base limit alone (R22).
                builder.limit = FUNCTION_OPERANDS_BASE;
                _build_made(&builder);
            }
            else if (function->constant._value != 0)
            {
                // A constant's run's (plans/006-abstraction 04 R4): its expression (`semantic::run_expression`), its
                // limit by that expression's bytes as a body's is by its own.
                uint32_t expression = semantic::run_expression(tree, row);
                source::range_t extent = syntax::range(tree, expression);
                builder.limit = FUNCTION_OPERANDS_BASE + static_cast<uint64_t>(FUNCTION_OPERANDS_PER_BYTE) * (extent.end._value - extent.start._value);
                _build_constant(&builder, expression);
            }
            else
            {
                uint32_t count = syntax::child_count(tree, place_of(row).node);
                uint32_t block = syntax::child(tree, place_of(row).node, count - 1);
                // Its parameters follow what it has of annotations (19), a method's type and that type's own parameters
                // (14), its name, and its type parameters; an inline function's are its first child (006/01).
                uint32_t parameters = syntax::child(tree, place_of(row).node, 0);
                for (uint32_t part = 1; part < count && syntax::kind(core::at(&tree->nodes, parameters)) != syntax::node_kind_t::parameters; part++)
                {
                    parameters = syntax::child(tree, place_of(row).node, part);
                }
                source::range_t extent = {.start = function->name.start, .end = syntax::range(tree, block).end};
                builder.limit = FUNCTION_OPERANDS_BASE + static_cast<uint64_t>(FUNCTION_OPERANDS_PER_BYTE) * (extent.end._value - extent.start._value);
                _build_phases(&builder, parameters, block);
            }
            bool refused = builder.refused;
            bool limited = builder.limited;
            bool faulted = builder.faulted;
            _destroy(&builder);
            if (faulted || refused)
            {
                _clear(function);
                return faulted ? built_t::faulted : built_t::refused;
            }
            if (limited)
            {
                _clear(function);
                report_limit(diagnostics, ir, function, code_t::e9908);
                return built_t::built;
            }
            function->built = true;
            return built_t::built;
        }

        built_t build_program(const semantic::model_t *model, const semantic::program_t *program, const source::registry_t *registry, diagnostics::list_t *diagnostics, program_t *ir, const build_options_t &options)
        {
            if (!declare(model, program, registry, ir, options))
            {
                return built_t::refused;
            }
            for (uint32_t index = 0; index < ir->functions.count; index++)
            {
                built_t built = build_function(model, program, registry, diagnostics, ir, index);
                if (built != built_t::built)
                {
                    return built;
                }
            }
            return _describe(model, program, registry, ir, options) ? built_t::built : built_t::refused;
        }
    } // namespace ir
} // namespace pyco_script
