// api/c_header.cpp - the C header's functions (pyco-script/pyco_script_c.h, plans/007-boundary 08): each one call of
// the function of pyco_script.h that it is named after, and nothing decided here but that a null pointer to options is
// every default, and one to a declaration or a member is none. Below them, each struct, member and value of the C
// header held to C++'s, so the two can't come apart: a struct made by either is read by the other where it stands.

#include <pyco-script/pyco_script.h>
#include <pyco-script/pyco_script_c.h>

#include <string.h>

using namespace pyco_script;

namespace
{
    // A small struct handed over by value, as the other header's of the same bytes.
    template <typename to, typename from> to _same(const from &value)
    {
        static_assert(sizeof(to) == sizeof(from) && alignof(to) == alignof(from));
        to made;
        memcpy(static_cast<void *>(&made), &value, sizeof(made));
        return made;
    }

    template <typename to, typename from> const to &_or_defaults(const from *options)
    {
        static constexpr to DEFAULTS = {};
        return options != nullptr ? *reinterpret_cast<const to *>(options) : DEFAULTS;
    }

    template <typename to, typename from> const to &_or_none(const from *of)
    {
        return _or_defaults<to>(of);
    }
} // namespace

uint32_t pyco_script_c_version(void)
{
    return PYCO_SCRIPT_C_VERSION;
}

// ---- allocation ----

const pyco_script_allocator_t *pyco_script_heap_allocator(void)
{
    return reinterpret_cast<const pyco_script_allocator_t *>(heap_allocator());
}

void pyco_script_initialize_arena(pyco_script_arena_t *arena, void *buffer, size_t capacity)
{
    pyco_script::initialize(reinterpret_cast<arena_t *>(arena), buffer, capacity);
}

const pyco_script_allocator_t *pyco_script_allocator_of(pyco_script_arena_t *arena)
{
    return reinterpret_cast<const pyco_script_allocator_t *>(allocator_of(reinterpret_cast<arena_t *>(arena)));
}

void pyco_script_reset_arena(pyco_script_arena_t *arena)
{
    pyco_script::reset(reinterpret_cast<arena_t *>(arena));
}

// ---- offering things to scripts ----

pyco_script_host_t *pyco_script_create_host(const pyco_script_allocator_t *allocator)
{
    return reinterpret_cast<pyco_script_host_t *>(create_host(reinterpret_cast<const allocator_t *>(allocator)));
}

void pyco_script_destroy_host(pyco_script_host_t *host)
{
    pyco_script::destroy(reinterpret_cast<host_t *>(host));
}

bool pyco_script_is_valid(const pyco_script_host_t *host)
{
    return pyco_script::is_valid(reinterpret_cast<const host_t *>(host));
}

pyco_script_text_t pyco_script_host_errors(const pyco_script_host_t *host)
{
    return _same<pyco_script_text_t>(host_errors(reinterpret_cast<const host_t *>(host)));
}

pyco_script_module_t pyco_script_add_module(pyco_script_host_t *host, const char *path)
{
    return _same<pyco_script_module_t>(add_module(reinterpret_cast<host_t *>(host), path));
}

bool pyco_script_add_type(pyco_script_module_t module, const pyco_script_type_row_t *type)
{
    return pyco_script::add_type(_same<module_t>(module), reinterpret_cast<const type_row_t *>(type));
}

bool pyco_script_add_enum(pyco_script_module_t module, const pyco_script_enum_row_t *enumeration)
{
    return pyco_script::add_enum(_same<module_t>(module), reinterpret_cast<const enum_row_t *>(enumeration));
}

bool pyco_script_add_handle(pyco_script_module_t module, const pyco_script_handle_row_t *handle)
{
    return pyco_script::add_handle(_same<module_t>(module), reinterpret_cast<const handle_row_t *>(handle));
}

bool pyco_script_add_constant(pyco_script_module_t module, const pyco_script_constant_row_t *constant)
{
    return pyco_script::add_constant(_same<module_t>(module), reinterpret_cast<const constant_row_t *>(constant));
}

// ---- functions ----

bool pyco_script_add_function(pyco_script_module_t module, const pyco_script_function_row_t *function)
{
    return pyco_script::add_function(_same<module_t>(module), reinterpret_cast<const function_row_t *>(function));
}

bool pyco_script_add_method(pyco_script_module_t module, const pyco_script_function_row_t *method)
{
    return pyco_script::add_method(_same<module_t>(module), reinterpret_cast<const function_row_t *>(method));
}

bool pyco_script_add_property(pyco_script_module_t module, const pyco_script_property_row_t *property)
{
    return pyco_script::add_property(_same<module_t>(module), reinterpret_cast<const property_row_t *>(property));
}

bool pyco_script_add_event(pyco_script_module_t module, const pyco_script_event_row_t *event)
{
    return pyco_script::add_event(_same<module_t>(module), reinterpret_cast<const event_row_t *>(event));
}

pyco_script_host_trap_t pyco_script_add_trap(pyco_script_module_t module, const char *name)
{
    return _same<pyco_script_host_trap_t>(add_trap(_same<module_t>(module), name));
}

// ---- entry points ----

bool pyco_script_expect_entry(pyco_script_host_t *host, const pyco_script_entry_row_t *entry)
{
    return pyco_script::expect_entry(reinterpret_cast<host_t *>(host), reinterpret_cast<const entry_row_t *>(entry));
}

// ---- annotations ----

bool pyco_script_add_annotation(pyco_script_host_t *host, const pyco_script_annotation_row_t *annotation)
{
    return pyco_script::add_annotation(reinterpret_cast<host_t *>(host), reinterpret_cast<const annotation_row_t *>(annotation));
}

bool pyco_script_expect_annotated(pyco_script_host_t *host, const char *annotation, const pyco_script_entry_row_t *entry)
{
    return pyco_script::expect_annotated(reinterpret_cast<host_t *>(host), annotation, reinterpret_cast<const entry_row_t *>(entry));
}

// ---- a type to make values of ----

pyco_script_host_type_t pyco_script_type_of_host(pyco_script_host_t *host, const pyco_script_shared_type_t *type)
{
    return _same<pyco_script_host_type_t>(type_of(reinterpret_cast<host_t *>(host), reinterpret_cast<const shared_type_t *>(type)));
}

pyco_script_host_type_t pyco_script_type_spelled(const char *spelling)
{
    return _same<pyco_script_host_type_t>(type_spelled(spelling));
}

// ---- compiling ----

pyco_script_compiler_t *pyco_script_create_compiler(const pyco_script_compiler_options_t *options)
{
    return reinterpret_cast<pyco_script_compiler_t *>(create_compiler(_or_defaults<compiler_options_t>(options)));
}

void pyco_script_destroy_compiler(pyco_script_compiler_t *compiler)
{
    pyco_script::destroy(reinterpret_cast<compiler_t *>(compiler));
}

pyco_script_compiled_t pyco_script_compile(pyco_script_compiler_t *compiler, const pyco_script_compile_options_t *options, pyco_script_program_t **program)
{
    return static_cast<pyco_script_compiled_t>(compile(reinterpret_cast<compiler_t *>(compiler), _or_defaults<compile_options_t>(options), reinterpret_cast<program_t **>(program)));
}

pyco_script_compiled_t pyco_script_compile_text(pyco_script_compiler_t *compiler, pyco_script_text_t text, const pyco_script_compile_options_t *options, pyco_script_program_t **program)
{
    return static_cast<pyco_script_compiled_t>(compile_text(reinterpret_cast<compiler_t *>(compiler), _same<text_t>(text), _or_defaults<compile_options_t>(options), reinterpret_cast<program_t **>(program)));
}

uint32_t pyco_script_diagnostic_count(const pyco_script_compiler_t *compiler)
{
    return pyco_script::diagnostic_count(reinterpret_cast<const compiler_t *>(compiler));
}

void pyco_script_diagnostic(const pyco_script_compiler_t *compiler, uint32_t index, pyco_script_diagnostic_t *diagnostic)
{
    *reinterpret_cast<diagnostic_t *>(diagnostic) = pyco_script::diagnostic(reinterpret_cast<const compiler_t *>(compiler), index);
}

pyco_script_text_t pyco_script_diagnostics_text(pyco_script_compiler_t *compiler)
{
    return _same<pyco_script_text_t>(diagnostics_text(reinterpret_cast<compiler_t *>(compiler)));
}

pyco_script_text_t pyco_script_diagnostics_json(pyco_script_compiler_t *compiler)
{
    return _same<pyco_script_text_t>(diagnostics_json(reinterpret_cast<compiler_t *>(compiler)));
}

pyco_script_text_t pyco_script_unsupported_feature(const pyco_script_compiler_t *compiler)
{
    return _same<pyco_script_text_t>(unsupported_feature(reinterpret_cast<const compiler_t *>(compiler)));
}

pyco_script_text_t pyco_script_fault(const pyco_script_compiler_t *compiler)
{
    return _same<pyco_script_text_t>(fault(reinterpret_cast<const compiler_t *>(compiler)));
}

void pyco_script_destroy_program(pyco_script_program_t *program)
{
    pyco_script::destroy(reinterpret_cast<program_t *>(program));
}

// ---- calling ----

pyco_script_function_t pyco_script_find(const pyco_script_program_t *program, const char *name, const char *signature, pyco_script_reason_t *why)
{
    return _same<pyco_script_function_t>(find(reinterpret_cast<const program_t *>(program), name, signature, reinterpret_cast<reason_t *>(why)));
}

pyco_script_function_t pyco_script_find_row(const pyco_script_program_t *program, const pyco_script_entry_row_t *entry, pyco_script_reason_t *why)
{
    return _same<pyco_script_function_t>(find(reinterpret_cast<const program_t *>(program), reinterpret_cast<const entry_row_t *>(entry), reinterpret_cast<reason_t *>(why)));
}

pyco_script_context_t *pyco_script_create_context(const pyco_script_context_options_t *options)
{
    return reinterpret_cast<pyco_script_context_t *>(create_context(_or_defaults<context_options_t>(options)));
}

void pyco_script_destroy_context(pyco_script_context_t *context)
{
    pyco_script::destroy(reinterpret_cast<context_t *>(context));
}

void pyco_script_set_limits(pyco_script_context_t *context, uint32_t recursion_limit, uint64_t step_budget, uint64_t work_budget)
{
    pyco_script::set_limits(reinterpret_cast<context_t *>(context), recursion_limit, step_budget, work_budget);
}

void pyco_script_interrupt(pyco_script_context_t *context)
{
    pyco_script::interrupt(reinterpret_cast<context_t *>(context));
}

pyco_script_call_status_t pyco_script_call(pyco_script_context_t *context, pyco_script_function_t function, const pyco_script_argument_t *values, uint32_t count, const pyco_script_call_options_t *options)
{
    return static_cast<pyco_script_call_status_t>(call(reinterpret_cast<context_t *>(context), _same<function_t>(function), reinterpret_cast<const argument_t *>(values), count, _or_defaults<call_options_t>(options)));
}

// ---- one function over many elements ----

pyco_script_call_status_t pyco_script_run_batch(pyco_script_context_t *context, pyco_script_function_t function, uint32_t count, const pyco_script_batch_value_t *values, uint32_t value_count, const pyco_script_call_options_t *options)
{
    return static_cast<pyco_script_call_status_t>(run_batch(reinterpret_cast<context_t *>(context), _same<function_t>(function), count, reinterpret_cast<const batch_value_t *>(values), value_count, _or_defaults<call_options_t>(options)));
}

pyco_script_call_status_t pyco_script_run_counted(pyco_script_context_t *context, pyco_script_function_t function, const pyco_script_counted_value_t *values, uint32_t value_count, const pyco_script_call_options_t *options)
{
    return static_cast<pyco_script_call_status_t>(run_counted(reinterpret_cast<context_t *>(context), _same<function_t>(function), reinterpret_cast<const counted_value_t *>(values), value_count, _or_defaults<call_options_t>(options)));
}

uint32_t pyco_script_elements_done(const pyco_script_context_t *context)
{
    return pyco_script::elements_done(reinterpret_cast<const context_t *>(context));
}

void pyco_script_spent(const pyco_script_context_t *context, pyco_script_spent_t *spent)
{
    *spent = _same<pyco_script_spent_t>(pyco_script::spent(reinterpret_cast<const context_t *>(context)));
}

void pyco_script_release_results(pyco_script_context_t *context)
{
    pyco_script::release_results(reinterpret_cast<context_t *>(context));
}

// ---- values made for an entry ----

bool pyco_script_make_text(pyco_script_context_t *context, pyco_script_text_t text, pyco_script_string_t *string, pyco_script_reason_t *why)
{
    return pyco_script::make_text(reinterpret_cast<context_t *>(context), _same<text_t>(text), reinterpret_cast<string_t *>(string), reinterpret_cast<reason_t *>(why));
}

bool pyco_script_make_array(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array, pyco_script_reason_t *why)
{
    return pyco_script::make_array(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), elements, count, element_size, array, reinterpret_cast<reason_t *>(why));
}

bool pyco_script_insert_entry(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map, pyco_script_reason_t *why)
{
    return pyco_script::insert_entry(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), key, key_size, value, value_size, map, reinterpret_cast<reason_t *>(why));
}

// ---- values of the host's own ----

pyco_script_host_type_t pyco_script_type_of_program(const pyco_script_program_t *program, const pyco_script_shared_type_t *type, pyco_script_reason_t *why)
{
    return _same<pyco_script_host_type_t>(type_of(reinterpret_cast<const program_t *>(program), reinterpret_cast<const shared_type_t *>(type), reinterpret_cast<reason_t *>(why)));
}

bool pyco_script_is_one_type(const pyco_script_program_t *program, pyco_script_host_type_t one, pyco_script_host_type_t other)
{
    return pyco_script::is_one_type(reinterpret_cast<const program_t *>(program), _same<host_type_t>(one), _same<host_type_t>(other));
}

pyco_script_layout_t pyco_script_layout_of(const pyco_script_program_t *program, pyco_script_host_type_t type)
{
    return _same<pyco_script_layout_t>(layout_of(reinterpret_cast<const program_t *>(program), _same<host_type_t>(type)));
}

bool pyco_script_initialize_value(const pyco_script_program_t *program, pyco_script_host_type_t type, void *value, uint32_t size, pyco_script_reason_t *why)
{
    return pyco_script::initialize(reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), value, size, reinterpret_cast<reason_t *>(why));
}

bool pyco_script_copy(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, const void *from, uint32_t size, pyco_script_reason_t *why)
{
    return pyco_script::copy(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), to, from, size, reinterpret_cast<reason_t *>(why));
}

bool pyco_script_assign_value(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, const void *from, uint32_t size, pyco_script_reason_t *why)
{
    return pyco_script::assign(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), to, from, size, reinterpret_cast<reason_t *>(why));
}

bool pyco_script_assign_text(pyco_script_context_t *context, pyco_script_string_t *to, pyco_script_text_t text, pyco_script_reason_t *why)
{
    return pyco_script::assign(reinterpret_cast<context_t *>(context), reinterpret_cast<string_t *>(to), _same<text_t>(text), reinterpret_cast<reason_t *>(why));
}

bool pyco_script_destroy_value(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *value, uint32_t size, pyco_script_reason_t *why)
{
    return pyco_script::destroy(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), value, size, reinterpret_cast<reason_t *>(why));
}

void pyco_script_take(void *to, void *from, uint32_t size)
{
    pyco_script::take(to, from, size);
}

bool pyco_script_copy_across(pyco_script_context_t *context, const pyco_script_program_t *program, pyco_script_host_type_t type, void *to, uint32_t size, const pyco_script_program_t *old_program, pyco_script_host_type_t old_type, const void *from, uint32_t old_size, pyco_script_reason_t *why)
{
    return pyco_script::copy_across(reinterpret_cast<context_t *>(context), reinterpret_cast<const program_t *>(program), _same<host_type_t>(type), to, size, reinterpret_cast<const program_t *>(old_program), _same<host_type_t>(old_type), from, old_size, reinterpret_cast<reason_t *>(why));
}

bool pyco_script_has_layout(const pyco_script_program_t *program, const pyco_script_type_row_t *type, pyco_script_reason_t *why)
{
    return pyco_script::has_layout(reinterpret_cast<const program_t *>(program), reinterpret_cast<const type_row_t *>(type), reinterpret_cast<reason_t *>(why));
}

// ---- what a string, an array and a map hold ----

pyco_script_text_t pyco_script_text_of(pyco_script_string_t string)
{
    return _same<pyco_script_text_t>(text_of(_same<string_t>(string)));
}

const void *pyco_script_elements_of(const void *array, uint32_t *count)
{
    return pyco_script::elements_of(array, count);
}

uint32_t pyco_script_entry_count(const void *map)
{
    return pyco_script::entry_count(map);
}

bool pyco_script_next_entry(const void *map, uint64_t *position, const void **key, const void **value)
{
    return pyco_script::next_entry(map, position, key, value);
}

// ---- inside a function a script called ----

pyco_script_scalar_t pyco_script_argument(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_type_t type)
{
    return _same<pyco_script_scalar_t>(argument(reinterpret_cast<host_call_t *>(call), index, static_cast<value_type_t>(type)));
}

void pyco_script_give(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_t result)
{
    pyco_script::give(reinterpret_cast<host_call_t *>(call), index, _same<value_t>(result));
}

pyco_script_function_t pyco_script_argument_function(pyco_script_host_call_t *call, uint32_t index)
{
    return _same<pyco_script_function_t>(argument_function(reinterpret_cast<host_call_t *>(call), index));
}

const void *pyco_script_argument_bytes(pyco_script_host_call_t *call, uint32_t index, uint32_t size)
{
    return pyco_script::argument_bytes(reinterpret_cast<host_call_t *>(call), index, size);
}

bool pyco_script_copy_argument(pyco_script_host_call_t *call, uint32_t index, void *to, uint32_t size)
{
    return pyco_script::copy_argument(reinterpret_cast<host_call_t *>(call), index, to, size);
}

bool pyco_script_hold_argument(pyco_script_host_call_t *call, uint32_t index, void *to, uint32_t size)
{
    return pyco_script::hold_argument(reinterpret_cast<host_call_t *>(call), index, to, size);
}

void pyco_script_give_bytes(pyco_script_host_call_t *call, uint32_t index, const void *result, uint32_t size)
{
    pyco_script::give_bytes(reinterpret_cast<host_call_t *>(call), index, result, size);
}

void pyco_script_give_text(pyco_script_host_call_t *call, uint32_t index, pyco_script_text_t text)
{
    pyco_script::give_text(reinterpret_cast<host_call_t *>(call), index, _same<text_t>(text));
}

void pyco_script_write(pyco_script_host_call_t *call, uint32_t index, pyco_script_value_t value)
{
    pyco_script::write(reinterpret_cast<host_call_t *>(call), index, _same<value_t>(value));
}

void pyco_script_write_bytes(pyco_script_host_call_t *call, uint32_t index, const void *value, uint32_t size)
{
    pyco_script::write_bytes(reinterpret_cast<host_call_t *>(call), index, value, size);
}

void *pyco_script_lent_bytes(pyco_script_host_call_t *call, uint32_t index, uint32_t size)
{
    return pyco_script::lent_bytes(reinterpret_cast<host_call_t *>(call), index, size);
}

void *pyco_script_lent_elements(pyco_script_host_call_t *call, uint32_t index, uint32_t element_size, uint32_t *count)
{
    return pyco_script::lent_elements(reinterpret_cast<host_call_t *>(call), index, element_size, count);
}

void pyco_script_write_element(pyco_script_host_call_t *call, uint32_t index, uint32_t element, const void *value, uint32_t size)
{
    pyco_script::write_element(reinterpret_cast<host_call_t *>(call), index, element, value, size);
}

bool pyco_script_call_make_text(pyco_script_host_call_t *call, pyco_script_text_t text, pyco_script_string_t *string)
{
    return pyco_script::make_text(reinterpret_cast<host_call_t *>(call), _same<text_t>(text), reinterpret_cast<string_t *>(string));
}

bool pyco_script_call_make_array(pyco_script_host_call_t *call, pyco_script_host_type_t type, const void *elements, uint32_t count, uint32_t element_size, void *array)
{
    return pyco_script::make_array(reinterpret_cast<host_call_t *>(call), _same<host_type_t>(type), elements, count, element_size, array);
}

bool pyco_script_call_insert_entry(pyco_script_host_call_t *call, pyco_script_host_type_t type, const void *key, uint32_t key_size, const void *value, uint32_t value_size, void *map)
{
    return pyco_script::insert_entry(reinterpret_cast<host_call_t *>(call), _same<host_type_t>(type), key, key_size, value, value_size, map);
}

void pyco_script_raise(pyco_script_host_call_t *call, pyco_script_host_trap_t trap)
{
    pyco_script::raise(reinterpret_cast<host_call_t *>(call), _same<host_trap_t>(trap));
}

void pyco_script_raise_out_of_memory(pyco_script_host_call_t *call)
{
    pyco_script::raise_out_of_memory(reinterpret_cast<host_call_t *>(call));
}

pyco_script_context_t *pyco_script_context_of(pyco_script_host_call_t *call)
{
    return reinterpret_cast<pyco_script_context_t *>(context_of(reinterpret_cast<host_call_t *>(call)));
}

void *pyco_script_user_data(pyco_script_host_call_t *call)
{
    return pyco_script::user_data(reinterpret_cast<host_call_t *>(call));
}

void pyco_script_called_from(pyco_script_host_call_t *call, pyco_script_position_t *position)
{
    *reinterpret_cast<position_t *>(position) = pyco_script::called_from(reinterpret_cast<host_call_t *>(call));
}

// ---- traps ----

void pyco_script_trap(const pyco_script_context_t *context, pyco_script_trap_t *trap)
{
    *reinterpret_cast<trap_t *>(trap) = pyco_script::trap(reinterpret_cast<const context_t *>(context));
}

uint32_t pyco_script_trap_frame_count(const pyco_script_context_t *context)
{
    return pyco_script::trap_frame_count(reinterpret_cast<const context_t *>(context));
}

void pyco_script_trap_frame(const pyco_script_context_t *context, uint32_t index, pyco_script_trap_t *frame)
{
    *reinterpret_cast<trap_t *>(frame) = pyco_script::trap_frame(reinterpret_cast<const context_t *>(context), index);
}

pyco_script_text_t pyco_script_trap_message(const pyco_script_context_t *context)
{
    return _same<pyco_script_text_t>(trap_message(reinterpret_cast<const context_t *>(context)));
}

bool pyco_script_trap_message_lost(const pyco_script_context_t *context)
{
    return pyco_script::trap_message_lost(reinterpret_cast<const context_t *>(context));
}

pyco_script_text_t pyco_script_render_trap(pyco_script_context_t *context)
{
    return _same<pyco_script_text_t>(render_trap(reinterpret_cast<context_t *>(context)));
}

// ---- what a program declares ----

uint32_t pyco_script_declaration_count(const pyco_script_program_t *program)
{
    return pyco_script::declaration_count(reinterpret_cast<const program_t *>(program));
}

void pyco_script_declaration_at(const pyco_script_program_t *program, uint32_t index, pyco_script_declaration_t *declaration)
{
    *reinterpret_cast<declaration_t *>(declaration) = pyco_script::declaration_at(reinterpret_cast<const program_t *>(program), index);
}

void pyco_script_declaration_of(const pyco_script_program_t *program, pyco_script_host_type_t type, pyco_script_declaration_t *declaration)
{
    *reinterpret_cast<declaration_t *>(declaration) = pyco_script::declaration_of(reinterpret_cast<const program_t *>(program), _same<host_type_t>(type));
}

void pyco_script_declared_at(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, pyco_script_position_t *position)
{
    *reinterpret_cast<position_t *>(position) = pyco_script::declared_at(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration));
}

void pyco_script_type_info(const pyco_script_program_t *program, pyco_script_host_type_t type, pyco_script_type_info_t *information)
{
    *reinterpret_cast<type_info_t *>(information) = pyco_script::type_info(reinterpret_cast<const program_t *>(program), _same<host_type_t>(type));
}

const void *pyco_script_value_of(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration)
{
    return pyco_script::value_of(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration));
}

void pyco_script_member_at_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, uint32_t index, pyco_script_member_t *member)
{
    *reinterpret_cast<member_t *>(member) = pyco_script::member_at(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration), index);
}

void pyco_script_member_at_of_member(const pyco_script_program_t *program, const pyco_script_member_t *of, uint32_t index, pyco_script_member_t *member)
{
    *reinterpret_cast<member_t *>(member) = pyco_script::member_at(reinterpret_cast<const program_t *>(program), _or_none<member_t>(of), index);
}

uint32_t pyco_script_annotation_count_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration)
{
    return pyco_script::annotation_count(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration));
}

uint32_t pyco_script_annotation_count_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member)
{
    return pyco_script::annotation_count(reinterpret_cast<const program_t *>(program), _or_none<member_t>(member));
}

void pyco_script_annotation_at_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, uint32_t index, pyco_script_annotation_t *annotation)
{
    *reinterpret_cast<annotation_t *>(annotation) = pyco_script::annotation_at(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration), index);
}

void pyco_script_annotation_at_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member, uint32_t index, pyco_script_annotation_t *annotation)
{
    *reinterpret_cast<annotation_t *>(annotation) = pyco_script::annotation_at(reinterpret_cast<const program_t *>(program), _or_none<member_t>(member), index);
}

void pyco_script_annotation_named_of_declaration(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const char *name, uint32_t which, pyco_script_annotation_t *annotation)
{
    *reinterpret_cast<annotation_t *>(annotation) = pyco_script::annotation_named(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration), name, which);
}

void pyco_script_annotation_named_of_member(const pyco_script_program_t *program, const pyco_script_member_t *member, const char *name, uint32_t which, pyco_script_annotation_t *annotation)
{
    *reinterpret_cast<annotation_t *>(annotation) = pyco_script::annotation_named(reinterpret_cast<const program_t *>(program), _or_none<member_t>(member), name, which);
}

pyco_script_function_t pyco_script_find_declared(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const char *signature, pyco_script_reason_t *why)
{
    return _same<pyco_script_function_t>(find(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration), signature, reinterpret_cast<reason_t *>(why)));
}

pyco_script_function_t pyco_script_find_declared_row(const pyco_script_program_t *program, const pyco_script_declaration_t *declaration, const pyco_script_entry_row_t *entry, pyco_script_reason_t *why)
{
    return _same<pyco_script_function_t>(find(reinterpret_cast<const program_t *>(program), _or_none<declaration_t>(declaration), reinterpret_cast<const entry_row_t *>(entry), reinterpret_cast<reason_t *>(why)));
}

// ---- the two headers held to each other -----------------------------------------------------------------------------

#define SAME_STRUCT(name) static_assert(sizeof(pyco_script_##name) == sizeof(name) && alignof(pyco_script_##name) == alignof(name), "the C header's " #name " is of another size")
#define SAME_MEMBER(name, member) static_assert(offsetof(pyco_script_##name, member) == offsetof(name, member) && sizeof(pyco_script_##name::member) == sizeof(name::member), "the C header's " #name " has " #member " at another place, or of another size")
#define SAME_VALUE(constant, value) static_assert(constant == static_cast<uint32_t>(value), "the C header's " #constant " is another value")

SAME_STRUCT(allocator_t);
SAME_MEMBER(allocator_t, allocate);
SAME_MEMBER(allocator_t, reallocate);
SAME_MEMBER(allocator_t, free);
SAME_MEMBER(allocator_t, user_data);
SAME_STRUCT(arena_t);
SAME_MEMBER(arena_t, allocator);
SAME_MEMBER(arena_t, buffer);
SAME_MEMBER(arena_t, capacity);
SAME_MEMBER(arena_t, used);
SAME_MEMBER(arena_t, last);
SAME_STRUCT(text_t);
SAME_MEMBER(text_t, data);
SAME_MEMBER(text_t, length);
SAME_STRUCT(scalar_t);
SAME_MEMBER(scalar_t, boolean);
SAME_MEMBER(scalar_t, int8);
SAME_MEMBER(scalar_t, int16);
SAME_MEMBER(scalar_t, int32);
SAME_MEMBER(scalar_t, int64);
SAME_MEMBER(scalar_t, uint8);
SAME_MEMBER(scalar_t, uint16);
SAME_MEMBER(scalar_t, uint32);
SAME_MEMBER(scalar_t, uint64);
SAME_MEMBER(scalar_t, float32);
SAME_MEMBER(scalar_t, float64);
SAME_STRUCT(value_t);
SAME_MEMBER(value_t, type);
SAME_MEMBER(value_t, as);
SAME_STRUCT(position_t);
SAME_MEMBER(position_t, file);
SAME_MEMBER(position_t, line);
SAME_MEMBER(position_t, column);
SAME_MEMBER(position_t, end_line);
SAME_MEMBER(position_t, end_column);
SAME_STRUCT(vector2_t);
SAME_MEMBER(vector2_t, x);
SAME_MEMBER(vector2_t, y);
SAME_STRUCT(vector3_t);
SAME_MEMBER(vector3_t, x);
SAME_MEMBER(vector3_t, y);
SAME_MEMBER(vector3_t, z);
SAME_STRUCT(vector4_t);
SAME_MEMBER(vector4_t, x);
SAME_MEMBER(vector4_t, y);
SAME_MEMBER(vector4_t, z);
SAME_MEMBER(vector4_t, w);
SAME_STRUCT(integer_vector2_t);
SAME_MEMBER(integer_vector2_t, x);
SAME_MEMBER(integer_vector2_t, y);
SAME_STRUCT(integer_vector3_t);
SAME_MEMBER(integer_vector3_t, x);
SAME_MEMBER(integer_vector3_t, y);
SAME_MEMBER(integer_vector3_t, z);
SAME_STRUCT(integer_vector4_t);
SAME_MEMBER(integer_vector4_t, x);
SAME_MEMBER(integer_vector4_t, y);
SAME_MEMBER(integer_vector4_t, z);
SAME_MEMBER(integer_vector4_t, w);
SAME_STRUCT(quaternion_t);
SAME_MEMBER(quaternion_t, x);
SAME_MEMBER(quaternion_t, y);
SAME_MEMBER(quaternion_t, z);
SAME_MEMBER(quaternion_t, w);
SAME_STRUCT(matrix3_t);
SAME_MEMBER(matrix3_t, columns);
SAME_STRUCT(matrix4_t);
SAME_MEMBER(matrix4_t, columns);
SAME_STRUCT(string_t);
SAME_MEMBER(string_t, _block);
SAME_STRUCT(module_t);
SAME_MEMBER(module_t, _host);
SAME_MEMBER(module_t, _index);
SAME_STRUCT(shared_type_t);
SAME_MEMBER(shared_type_t, text);
SAME_MEMBER(shared_type_t, form);
SAME_MEMBER(shared_type_t, length);
SAME_MEMBER(shared_type_t, identity);
SAME_MEMBER(shared_type_t, element);
SAME_MEMBER(shared_type_t, value);
SAME_STRUCT(field_row_t);
SAME_MEMBER(field_row_t, name);
SAME_MEMBER(field_row_t, type);
SAME_MEMBER(field_row_t, offset);
SAME_MEMBER(field_row_t, size);
SAME_STRUCT(type_row_t);
SAME_MEMBER(type_row_t, name);
SAME_MEMBER(type_row_t, size);
SAME_MEMBER(type_row_t, alignment);
SAME_MEMBER(type_row_t, fields);
SAME_MEMBER(type_row_t, field_count);
SAME_MEMBER(type_row_t, identity);
SAME_MEMBER(type_row_t, spelling);
SAME_STRUCT(case_row_t);
SAME_MEMBER(case_row_t, name);
SAME_MEMBER(case_row_t, value);
SAME_STRUCT(enum_row_t);
SAME_MEMBER(enum_row_t, name);
SAME_MEMBER(enum_row_t, integer);
SAME_MEMBER(enum_row_t, cases);
SAME_MEMBER(enum_row_t, case_count);
SAME_MEMBER(enum_row_t, identity);
SAME_MEMBER(enum_row_t, spelling);
SAME_STRUCT(handle_row_t);
SAME_MEMBER(handle_row_t, name);
SAME_MEMBER(handle_row_t, identity);
SAME_MEMBER(handle_row_t, spelling);
SAME_STRUCT(constant_row_t);
SAME_MEMBER(constant_row_t, name);
SAME_MEMBER(constant_row_t, type);
SAME_MEMBER(constant_row_t, value);
SAME_MEMBER(constant_row_t, size);
SAME_STRUCT(host_trap_t);
SAME_MEMBER(host_trap_t, _name);
SAME_STRUCT(parameter_row_t);
SAME_MEMBER(parameter_row_t, name);
SAME_MEMBER(parameter_row_t, type);
SAME_MEMBER(parameter_row_t, mode);
SAME_MEMBER(parameter_row_t, in_place);
SAME_STRUCT(function_type_t);
SAME_MEMBER(function_type_t, parameters);
SAME_MEMBER(function_type_t, parameter_count);
SAME_MEMBER(function_type_t, results);
SAME_MEMBER(function_type_t, result_count);
SAME_STRUCT(function_row_t);
SAME_MEMBER(function_row_t, name);
SAME_MEMBER(function_row_t, signature);
SAME_MEMBER(function_row_t, parameters);
SAME_MEMBER(function_row_t, parameter_count);
SAME_MEMBER(function_row_t, results);
SAME_MEMBER(function_row_t, result_count);
SAME_MEMBER(function_row_t, called);
SAME_MEMBER(function_row_t, function_data);
SAME_MEMBER(function_row_t, effect);
SAME_MEMBER(function_row_t, traps);
SAME_MEMBER(function_row_t, trap_count);
SAME_STRUCT(event_row_t);
SAME_MEMBER(event_row_t, name);
SAME_MEMBER(event_row_t, signature);
SAME_MEMBER(event_row_t, parameters);
SAME_MEMBER(event_row_t, parameter_count);
SAME_MEMBER(event_row_t, received);
SAME_MEMBER(event_row_t, function_data);
SAME_STRUCT(property_row_t);
SAME_MEMBER(property_row_t, name);
SAME_MEMBER(property_row_t, get);
SAME_MEMBER(property_row_t, set);
SAME_STRUCT(entry_row_t);
SAME_MEMBER(entry_row_t, name);
SAME_MEMBER(entry_row_t, signature);
SAME_MEMBER(entry_row_t, parameters);
SAME_MEMBER(entry_row_t, parameter_count);
SAME_MEMBER(entry_row_t, results);
SAME_MEMBER(entry_row_t, result_count);
SAME_MEMBER(entry_row_t, any_results);
SAME_MEMBER(entry_row_t, optional);
SAME_STRUCT(annotation_parameter_row_t);
SAME_MEMBER(annotation_parameter_row_t, name);
SAME_MEMBER(annotation_parameter_row_t, type);
SAME_MEMBER(annotation_parameter_row_t, offset);
SAME_MEMBER(annotation_parameter_row_t, size);
SAME_MEMBER(annotation_parameter_row_t, left_out);
SAME_MEMBER(annotation_parameter_row_t, left_out_size);
SAME_STRUCT(annotation_row_t);
SAME_MEMBER(annotation_row_t, name);
SAME_MEMBER(annotation_row_t, size);
SAME_MEMBER(annotation_row_t, alignment);
SAME_MEMBER(annotation_row_t, parameters);
SAME_MEMBER(annotation_row_t, parameter_count);
SAME_MEMBER(annotation_row_t, targets);
SAME_MEMBER(annotation_row_t, repeatable);
SAME_STRUCT(host_type_t);
SAME_MEMBER(host_type_t, _name);
SAME_STRUCT(source_files_t);
SAME_MEMBER(source_files_t, user_data);
SAME_MEMBER(source_files_t, list);
SAME_MEMBER(source_files_t, read);
SAME_STRUCT(compiler_options_t);
SAME_MEMBER(compiler_options_t, allocator);
SAME_STRUCT(compile_options_t);
SAME_MEMBER(compile_options_t, root);
SAME_MEMBER(compile_options_t, files);
SAME_MEMBER(compile_options_t, unoptimized);
SAME_MEMBER(compile_options_t, without_debug_info);
SAME_MEMBER(compile_options_t, without_declarations);
SAME_MEMBER(compile_options_t, work_budgets);
SAME_MEMBER(compile_options_t, warnings_as_errors);
SAME_MEMBER(compile_options_t, compile_time_steps);
SAME_MEMBER(compile_options_t, host);
SAME_STRUCT(diagnostic_t);
SAME_MEMBER(diagnostic_t, code);
SAME_MEMBER(diagnostic_t, severity);
SAME_MEMBER(diagnostic_t, position);
SAME_MEMBER(diagnostic_t, message);
SAME_STRUCT(function_t);
SAME_MEMBER(function_t, _of);
SAME_MEMBER(function_t, _index);
SAME_MEMBER(function_t, _call);
SAME_STRUCT(reason_t);
SAME_MEMBER(reason_t, length);
SAME_MEMBER(reason_t, text);
SAME_STRUCT(context_options_t);
SAME_MEMBER(context_options_t, allocator);
SAME_MEMBER(context_options_t, recursion_limit);
SAME_MEMBER(context_options_t, step_budget);
SAME_MEMBER(context_options_t, work_budget);
SAME_MEMBER(context_options_t, register_capacity);
SAME_MEMBER(context_options_t, user_data);
SAME_MEMBER(context_options_t, hash_seed);
SAME_STRUCT(argument_t);
SAME_MEMBER(argument_t, address);
SAME_MEMBER(argument_t, size);
SAME_MEMBER(argument_t, kind);
SAME_STRUCT(call_options_t);
SAME_MEMBER(call_options_t, run_allocator);
SAME_MEMBER(call_options_t, step_budget);
SAME_MEMBER(call_options_t, work_budget);
SAME_STRUCT(spent_t);
SAME_MEMBER(spent_t, steps);
SAME_MEMBER(spent_t, work);
SAME_MEMBER(spent_t, work_counted);
SAME_STRUCT(batch_value_t);
SAME_MEMBER(batch_value_t, value);
SAME_MEMBER(batch_value_t, stride);
SAME_STRUCT(counted_value_t);
SAME_MEMBER(counted_value_t, value);
SAME_MEMBER(counted_value_t, count);
SAME_STRUCT(layout_t);
SAME_MEMBER(layout_t, size);
SAME_MEMBER(layout_t, alignment);
SAME_STRUCT(trap_t);
SAME_MEMBER(trap_t, kind);
SAME_MEMBER(trap_t, name);
SAME_MEMBER(trap_t, function);
SAME_MEMBER(trap_t, offset);
SAME_MEMBER(trap_t, position);
SAME_MEMBER(trap_t, has_source);
SAME_MEMBER(trap_t, has_element);
SAME_MEMBER(trap_t, element);
SAME_STRUCT(declaration_t);
SAME_MEMBER(declaration_t, name);
SAME_MEMBER(declaration_t, module);
SAME_MEMBER(declaration_t, documentation);
SAME_MEMBER(declaration_t, kind);
SAME_MEMBER(declaration_t, exported);
SAME_MEMBER(declaration_t, entry);
SAME_MEMBER(declaration_t, generic);
SAME_MEMBER(declaration_t, instance);
SAME_MEMBER(declaration_t, type);
SAME_MEMBER(declaration_t, member_count);
SAME_MEMBER(declaration_t, _index);
SAME_STRUCT(member_t);
SAME_MEMBER(member_t, name);
SAME_MEMBER(member_t, written);
SAME_MEMBER(member_t, documentation);
SAME_MEMBER(member_t, kind);
SAME_MEMBER(member_t, type);
SAME_MEMBER(member_t, offset);
SAME_MEMBER(member_t, value);
SAME_MEMBER(member_t, mode);
SAME_MEMBER(member_t, member_count);
SAME_MEMBER(member_t, _index);
SAME_MEMBER(member_t, _noted);
SAME_STRUCT(type_info_t);
SAME_MEMBER(type_info_t, name);
SAME_MEMBER(type_info_t, kind);
SAME_MEMBER(type_info_t, scalar);
SAME_MEMBER(type_info_t, length);
SAME_MEMBER(type_info_t, parts);
SAME_MEMBER(type_info_t, size);
SAME_MEMBER(type_info_t, alignment);
SAME_MEMBER(type_info_t, has_default);
SAME_MEMBER(type_info_t, zero_is_default);
SAME_STRUCT(annotation_t);
SAME_MEMBER(annotation_t, name);
SAME_MEMBER(annotation_t, values);
SAME_MEMBER(annotation_t, size);

SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_NONE, value_type_t::none);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_BOOLEAN, value_type_t::boolean);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_INT8, value_type_t::int8);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_INT16, value_type_t::int16);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_INT32, value_type_t::int32);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_INT64, value_type_t::int64);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_UINT8, value_type_t::uint8);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_UINT16, value_type_t::uint16);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_UINT32, value_type_t::uint32);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_UINT64, value_type_t::uint64);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_FLOAT32, value_type_t::float32);
SAME_VALUE(PYCO_SCRIPT_VALUE_TYPE_FLOAT64, value_type_t::float64);
SAME_VALUE(PYCO_SCRIPT_PARAMETER_MODE_VALUE, parameter_mode_t::value);
SAME_VALUE(PYCO_SCRIPT_PARAMETER_MODE_REFERENCE, parameter_mode_t::reference);
SAME_VALUE(PYCO_SCRIPT_PARAMETER_MODE_MUTABLE_REFERENCE, parameter_mode_t::mutable_reference);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_WRITTEN, shared_form_t::written);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_DECLARED, shared_form_t::declared);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_OPTIONAL, shared_form_t::optional);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_FIXED, shared_form_t::fixed);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_ARRAY, shared_form_t::array);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_MAP, shared_form_t::map);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_SPAN, shared_form_t::span);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_RESULT, shared_form_t::result);
SAME_VALUE(PYCO_SCRIPT_SHARED_FORM_FUNCTION, shared_form_t::function);
SAME_VALUE(PYCO_SCRIPT_EFFECT_WRITES, effect_t::writes);
SAME_VALUE(PYCO_SCRIPT_EFFECT_READS, effect_t::reads);
SAME_VALUE(PYCO_SCRIPT_EFFECT_PURE, effect_t::pure);
SAME_VALUE(PYCO_SCRIPT_EFFECT_MAY_CALL_SCRIPT, effect_t::may_call_script);
SAME_VALUE(PYCO_SCRIPT_COMPILED_NONE, compiled_t::none);
SAME_VALUE(PYCO_SCRIPT_COMPILED_COMPILED, compiled_t::compiled);
SAME_VALUE(PYCO_SCRIPT_COMPILED_FAILED, compiled_t::failed);
SAME_VALUE(PYCO_SCRIPT_COMPILED_UNSUPPORTED, compiled_t::unsupported);
SAME_VALUE(PYCO_SCRIPT_COMPILED_REFUSED, compiled_t::refused);
SAME_VALUE(PYCO_SCRIPT_COMPILED_FAULTED, compiled_t::faulted);
SAME_VALUE(PYCO_SCRIPT_COMPILED_BAD_HOST, compiled_t::bad_host);
SAME_VALUE(PYCO_SCRIPT_SEVERITY_NONE, severity_t::none);
SAME_VALUE(PYCO_SCRIPT_SEVERITY_ERROR, severity_t::error);
SAME_VALUE(PYCO_SCRIPT_SEVERITY_WARNING, severity_t::warning);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_NONE, call_status_t::none);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_RETURNED, call_status_t::returned);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_TRAPPED, call_status_t::trapped);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_MISMATCHED, call_status_t::mismatched);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_BROKEN_PROMISE, call_status_t::broken_promise);
SAME_VALUE(PYCO_SCRIPT_CALL_STATUS_BUSY, call_status_t::busy);
SAME_VALUE(PYCO_SCRIPT_ARGUMENT_KIND_VALUE, argument_kind_t::value);
SAME_VALUE(PYCO_SCRIPT_ARGUMENT_KIND_TEXT, argument_kind_t::text);
SAME_VALUE(PYCO_SCRIPT_ARGUMENT_KIND_OWNED, argument_kind_t::owned);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_NONE, trap_kind_t::none);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_INTEGER_OVERFLOW, trap_kind_t::integer_overflow);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_DIVISION_BY_ZERO, trap_kind_t::division_by_zero);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_SHIFT_OUT_OF_RANGE, trap_kind_t::shift_out_of_range);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_CONVERSION_OUT_OF_RANGE, trap_kind_t::conversion_out_of_range);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_ASSERTION_FAILED, trap_kind_t::assertion_failed);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_BUDGET_EXHAUSTED, trap_kind_t::budget_exhausted);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_STACK_OVERFLOW, trap_kind_t::stack_overflow);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_OUT_OF_MEMORY, trap_kind_t::out_of_memory);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_NONE_UNWRAPPED, trap_kind_t::none_unwrapped);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_FAILURE_UNWRAPPED, trap_kind_t::failure_unwrapped);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_INDEX_OUT_OF_BOUNDS, trap_kind_t::index_out_of_bounds);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_STRING_BOUNDARY, trap_kind_t::string_boundary);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_ARRAY_EMPTY, trap_kind_t::array_empty);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_EMPTY_SEPARATOR, trap_kind_t::empty_separator);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_INVALID_STEP, trap_kind_t::invalid_step);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_NEGATIVE_COUNT, trap_kind_t::negative_count);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_EMPTY_INTERFACE, trap_kind_t::empty_interface);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_HOST_TRAP, trap_kind_t::host_trap);
SAME_VALUE(PYCO_SCRIPT_TRAP_KIND_BROKEN_PROMISE, trap_kind_t::broken_promise);
SAME_VALUE(PYCO_SCRIPT_DECLARED_NONE, declared_t::none);
SAME_VALUE(PYCO_SCRIPT_DECLARED_FUNCTION, declared_t::function);
SAME_VALUE(PYCO_SCRIPT_DECLARED_METHOD, declared_t::method);
SAME_VALUE(PYCO_SCRIPT_DECLARED_CONSTANT, declared_t::constant);
SAME_VALUE(PYCO_SCRIPT_DECLARED_STRUCTURE, declared_t::structure);
SAME_VALUE(PYCO_SCRIPT_DECLARED_ENUMERATION, declared_t::enumeration);
SAME_VALUE(PYCO_SCRIPT_DECLARED_INTERFACE, declared_t::interface);
SAME_VALUE(PYCO_SCRIPT_DECLARED_TYPE, declared_t::type);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_NONE, member_kind_t::none);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_FIELD, member_kind_t::field);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_ENUM_CASE, member_kind_t::enum_case);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_PAYLOAD_FIELD, member_kind_t::payload_field);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_PARAMETER, member_kind_t::parameter);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_RESULT, member_kind_t::result);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_MEMBER, member_kind_t::member);
SAME_VALUE(PYCO_SCRIPT_MEMBER_KIND_TYPE_PARAMETER, member_kind_t::type_parameter);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_NONE, type_kind_t::none);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_SCALAR, type_kind_t::scalar);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_STRING, type_kind_t::string);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_STRUCTURE, type_kind_t::structure);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_ENUMERATION, type_kind_t::enumeration);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_ARRAY, type_kind_t::array);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_FIXED_ARRAY, type_kind_t::fixed_array);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_MAP, type_kind_t::map);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_OPTIONAL, type_kind_t::optional);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_RESULT, type_kind_t::result);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_VECTOR, type_kind_t::vector);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_HANDLE, type_kind_t::handle);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_INTERFACE, type_kind_t::interface);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_FUNCTION, type_kind_t::function);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_DISTINCT, type_kind_t::distinct);
SAME_VALUE(PYCO_SCRIPT_TYPE_KIND_SPAN, type_kind_t::span);

static_assert(PYCO_SCRIPT_ON_FUNCTION == ON_FUNCTION);
static_assert(PYCO_SCRIPT_ON_METHOD == ON_METHOD);
static_assert(PYCO_SCRIPT_ON_CONSTANT == ON_CONSTANT);
static_assert(PYCO_SCRIPT_ON_STRUCT == ON_STRUCT);
static_assert(PYCO_SCRIPT_ON_ENUM == ON_ENUM);
static_assert(PYCO_SCRIPT_ON_CASE == ON_CASE);
static_assert(PYCO_SCRIPT_ON_INTERFACE == ON_INTERFACE);
static_assert(PYCO_SCRIPT_ON_MEMBER == ON_MEMBER);
static_assert(PYCO_SCRIPT_ON_TYPE == ON_TYPE);
static_assert(PYCO_SCRIPT_ON_FIELD == ON_FIELD);
static_assert(PYCO_SCRIPT_ON_PARAMETER == ON_PARAMETER);
static_assert(PYCO_SCRIPT_SAME_FOR_ALL == SAME_FOR_ALL);
