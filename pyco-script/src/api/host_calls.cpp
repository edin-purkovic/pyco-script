// api/host_calls.cpp - what a host offers its scripts, through the public API (pyco-script/pyco_script.h, "offering
// things to scripts", plans/007-boundary 01): each call given to the host's registry (host/registry.h), where every
// rule and every refusal's words are. A compile reads what was taken (compiler.cpp).

#include "api.h"

namespace pyco_script
{
    host_t *create_host(const allocator_t *allocator)
    {
        host_t *host = static_cast<host_t *>(core::allocate(allocator, sizeof(host_t), alignof(host_t)));
        if (host && !host::create(allocator, &host->registry))
        {
            core::free(allocator, host, sizeof(host_t), alignof(host_t));
            return nullptr;
        }
        return host;
    }

    void destroy(host_t *host)
    {
        if (host)
        {
            const allocator_t *allocator = host->registry.allocator;
            host::destroy(&host->registry);
            core::free(allocator, host, sizeof(host_t), alignof(host_t));
        }
    }

    bool is_valid(const host_t *host)
    {
        return host && host::is_valid(&host->registry);
    }

    text_t host_errors(const host_t *host)
    {
        return api::text(host ? host::errors(&host->registry) : core::text("there is no host: its allocator refused it, or it was never created\n"));
    }

    // A module's place in its host's registry; UINT32_MAX for the zero module, a refused one's, of which the registry
    // takes nothing and says nothing.
    static uint32_t _module(module_t module)
    {
        return module._index - 1;
    }

    module_t add_module(host_t *host, const char *path)
    {
        uint32_t index = host ? host::add_module(&host->registry, path) : UINT32_MAX;
        return index == UINT32_MAX ? module_t{} : module_t{._host = host, ._index = index + 1};
    }

    bool add_type(module_t module, const type_row_t *type)
    {
        return module._host && host::add_type(&module._host->registry, _module(module), type);
    }

    bool add_enum(module_t module, const enum_row_t *enumeration)
    {
        return module._host && host::add_enum(&module._host->registry, _module(module), enumeration);
    }

    bool add_handle(module_t module, const handle_row_t *handle)
    {
        return module._host && host::add_handle(&module._host->registry, _module(module), handle);
    }

    bool add_constant(module_t module, const constant_row_t *constant)
    {
        return module._host && host::add_constant(&module._host->registry, _module(module), constant);
    }

    bool expect_entry(host_t *host, const entry_row_t *entry)
    {
        return host && host::expect_entry(&host->registry, entry);
    }

    bool add_function(module_t module, const function_row_t *function)
    {
        return module._host && host::add_function(&module._host->registry, _module(module), function);
    }

    bool add_annotation(host_t *host, const annotation_row_t *annotation)
    {
        return host != nullptr && host::add_annotation(&host->registry, annotation);
    }

    bool expect_annotated(host_t *host, const char *annotation, const entry_row_t *entry)
    {
        return host != nullptr && host::expect_entry(&host->registry, entry, annotation != nullptr ? annotation : "");
    }

    bool add_event(module_t module, const event_row_t *event)
    {
        return module._host && host::add_event(&module._host->registry, _module(module), event);
    }

    bool add_method(module_t module, const function_row_t *method)
    {
        return module._host && host::add_method(&module._host->registry, _module(module), method);
    }

    bool add_property(module_t module, const property_row_t *property)
    {
        return module._host && host::add_property(&module._host->registry, _module(module), property);
    }

    host_trap_t add_trap(module_t module, const char *name)
    {
        return {._name = module._host ? host::add_trap(&module._host->registry, _module(module), name) : 0};
    }

    host_type_t type_of(host_t *host, const shared_type_t *type)
    {
        return {._name = host ? host::type_of(&host->registry, type) : 0};
    }

    host_type_t type_spelled(const char *spelling)
    {
        return {._name = bytecode::name_hash(core::text(spelling))};
    }

    bool api::add_later(module_t module, const char *type, const char *name, host::later_kind_t kind)
    {
        host::registry_t *registry = &module._host->registry;
        uint32_t member_of = UINT32_MAX;
        if (type != nullptr)
        {
            core::string_builder_t written = {.bytes = {.allocator = registry->allocator}};
            bool kept = core::append(&written, registry->modules.data[_module(module)].path) && core::append_byte(&written, '.') && core::append(&written, core::text(type));
            const uint32_t *found = kept ? core::find(&registry->type_names, core::view(&written)) : nullptr;
            member_of = found ? *found : UINT32_MAX;
            core::destroy(&written.bytes);
            if (!found)
            {
                return false;
            }
        }
        return host::add_later(registry, _module(module), member_of, name, kind);
    }
} // namespace pyco_script
