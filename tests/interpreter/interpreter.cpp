// interpreter/interpreter.cpp - the IR interpreter (interpreter.h). Each frame holds a slot per value of its function,
// a constant's read from the function itself; an edge's arguments move to its target's parameters in parallel; and a
// call pushes a frame on the interpreter's own stack, so no recursion of the program's reaches C's.
//
// A struct's slot (005/01 R3) is its scalars in field order, by field index, never the runtime's bytes: a frame's own
// slots in the machine's `leaves` above its caller's, and a parameter's or a result's bound to the place in its
// caller's leaves the call names, which never moves, since leaves are indices. A frame's leaves go when it returns.
//
// A string's leaf (005/05 R1) points at a string of the run's, its count, length and capacity and then its bytes, or is
// 0 for "". A copy retains its source before it releases its destination, and a frame's own slots release theirs as
// it returns, and every frame's and the host's as the run ends, so a trap leaks nothing (R3, R11). A program's strings
// are made as the run starts, with a count no copy changes.
//
// An array's leaf (005/06 R1) points at an array of the run's: its count, length and capacity, its element's type and
// leaves a element, a slice's owner and first element, then its elements' leaves, or is 0 for the empty array. It is
// counted as a string is; at its last count a slice lets go of its owner and an array of its elements; a write first
// makes it its own (R5). A program's arrays are made as the run starts, their counts no copy changes.

#include "interpreter.h"

namespace pyco_script
{
    namespace interpreter
    {
        struct _frame_t
        {
            uint32_t function;
            uint32_t base; // its values' slots in the value stack
            uint32_t block;
            uint32_t instruction; // the next one to run
            uint32_t call;        // the caller's call instruction its results go to; unused for the entry
            uint32_t bindings;    // its function's slots' first leaves, from here on in `bindings`
            uint32_t leaves;      // its own slots' leaves, from here on in `leaves`
        };

        struct _string_t
        {
            uint32_t count; // _PROGRAMS' for a program's string, which no copy changes
            uint32_t length;
            uint32_t capacity; // its bytes, after it
        };

        constexpr uint32_t _PROGRAMS = UINT32_MAX;

        // A struct's counted leaf as `string_leaves` lists it: its leaf times 4 and its kind, a string's, an array's or
        // a map's word.
        constexpr uint32_t _COUNTED_STRING = 0;
        constexpr uint32_t _COUNTED_ARRAY = 1;
        constexpr uint32_t _COUNTED_MAP = 2;
        constexpr uint32_t _COUNTED_INTERFACE = 3; // an interface value's block (006/02 R2), its table's leaf after it

        static uint32_t _counted(uint32_t leaf, uint32_t kind)
        {
            return 4 * leaf + kind;
        }

        static uint32_t _counted_leaf(uint32_t code)
        {
            return code >> 2;
        }

        static uint32_t _counted_kind(uint32_t code)
        {
            return code & 3;
        }

        // An array of the run's (005/06): its own elements' leaves after it, `capacity` elements of `stride` leaves,
        // or a slice's `owner` and its first element there.
        struct _array_t
        {
            uint32_t count;
            uint32_t length;
            uint32_t capacity;
            uint32_t stride; // its element's leaves
            ir::type_t element;
            uint32_t first;  // a slice's first element in its owner
            _array_t *owner; // a slice's, which never is another slice
        };

        constexpr uint64_t _ARRAY_LIMIT = (uint64_t{1} << 31) - 1; // R1: a length past it traps with out_of_memory
        constexpr uint64_t _STRING_LIMIT = uint64_t{1} << 31; // R1: a string reaching it traps with out_of_memory

        struct _machine_t
        {
            const ir::program_t *program;
            const allocator_t *allocator;
            core::array_t<uint64_t> pool;          // each program string's leaf
            core::array_t<uint64_t> array_pool;    // each program array's leaf (005/06)
            core::array_t<uint64_t> map_pool;      // each program map's leaf (005/07)
            core::array_t<uint32_t> string_first;  // each struct's string leaves' first, from here on in `string_leaves`
            core::array_t<uint32_t> string_count;  // and how many
            core::array_t<uint32_t> string_leaves; // each counted leaf of a struct, from its first: `_counted(leaf, kind)`
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> values;
            core::array_t<uint64_t> moved; // an edge's arguments, read before any parameter is written
            // Each slot's binding (06 R4): its first leaf's index in `leaves` shifted up one, or with the low bit set
            // the address of its first leaf in an array's storage, an element slot's or a parameter's given one, which
            // `leaves` growing never moves.
            core::array_t<uint64_t> bindings;
            core::array_t<uint64_t> leaves;
            // AQ201: the run's own count of unpaid work, the input's over its runs and its limit, and whether a
            // form's count would have passed it.
            uint64_t *unpaid_bytes;
            uint64_t *unpaid_by_class;
            uint64_t *unpaid;
            uint64_t unpaid_limit;
            bool unpaid_spent;
        };

        // AQ201: `bytes` of a form's work that no step and no counted allocation pays for, added before the work;
        // false when the input's count would pass its limit, the run then ending `unpaid` with nothing of it done.
        static bool _pay(_machine_t *machine, unpaid_class_t kind, uint64_t bytes)
        {
            uint64_t weighted = bytes * UNPAID_WEIGHTS[static_cast<uint32_t>(kind)];
            if (machine->unpaid != nullptr && weighted > machine->unpaid_limit - (*machine->unpaid < machine->unpaid_limit ? *machine->unpaid : machine->unpaid_limit))
            {
                machine->unpaid_spent = true;
                return false;
            }
            machine->unpaid_by_class[static_cast<uint32_t>(kind)] += bytes;
            bytes = weighted;
            *machine->unpaid_bytes += bytes;
            if (machine->unpaid != nullptr)
            {
                *machine->unpaid += bytes;
            }
            return true;
        }

        // A function value's captures' leaf when its function takes none (006/01 R14): no binding's.
        constexpr uint64_t _NO_CAPTURES = UINT64_MAX;

        // A binding's first leaf.
        static uint64_t *_place_of(const _machine_t *machine, uint64_t binding)
        {
            return (binding & 1) != 0 ? reinterpret_cast<uint64_t *>(static_cast<uintptr_t>(binding & ~uint64_t{1})) : machine->leaves.data + (binding >> 1);
        }

        // The binding of the leaf an instruction's access at `index` reaches, which a call passes on to its callee.
        static uint64_t _binding_at(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::access_t &access = function.accesses.data[row.first_access + index];
            uint32_t leaf = 0;
            ir::access_type(machine->program, &function, access, &leaf);
            uint64_t binding = machine->bindings.data[frame.bindings + access.slot];
            return (binding & 1) != 0 ? binding + sizeof(uint64_t) * leaf : binding + (uint64_t{leaf} << 1);
        }

        // The leaf an instruction's access at `index` reaches.
        static uint64_t *_leaf(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            return _place_of(machine, _binding_at(machine, frame, row, index));
        }

        static ir::type_t _access_type(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            uint32_t leaf = 0;
            return ir::access_type(machine->program, &function, function.accesses.data[row.first_access + index], &leaf);
        }

        // ---- strings (005/05) ---------------------------------------------------------------------------------------

        static _string_t *_string(uint64_t leaf)
        {
            return reinterpret_cast<_string_t *>(static_cast<uintptr_t>(leaf));
        }

        static uint8_t *_bytes(uint64_t leaf)
        {
            return reinterpret_cast<uint8_t *>(_string(leaf) + 1);
        }

        static uint32_t _length(uint64_t leaf)
        {
            return leaf == 0 ? 0 : _string(leaf)->length;
        }

        // A string of the run's of `length` bytes, room for `capacity`, counted once; 0 when the allocator refused.
        static uint64_t _new_string(const _machine_t *machine, uint32_t length, uint32_t capacity)
        {
            _string_t *made = static_cast<_string_t *>(core::allocate(machine->allocator, sizeof(_string_t) + capacity, alignof(_string_t)));
            if (made == nullptr)
            {
                return 0;
            }
            *made = {.count = 1, .length = length, .capacity = capacity};
            return reinterpret_cast<uintptr_t>(made);
        }

        static void _retain(uint64_t leaf)
        {
            if (leaf != 0 && _string(leaf)->count != _PROGRAMS)
            {
                _string(leaf)->count++;
            }
        }

        static void _release(const _machine_t *machine, uint64_t leaf)
        {
            if (leaf != 0 && _string(leaf)->count != _PROGRAMS && --_string(leaf)->count == 0)
            {
                core::free(machine->allocator, _string(leaf), sizeof(_string_t) + _string(leaf)->capacity, alignof(_string_t));
            }
        }

        // The leaves of a type's strings, from its first: none for a scalar or a struct that holds none.
        static core::view_t<const uint32_t> _strings_of(const _machine_t *machine, ir::type_t type)
        {
            if (!ir::holds_strings(machine->program, type))
            {
                return {.data = nullptr, .count = 0};
            }
            uint32_t index = type._value - ir::TYPE_COUNT;
            return {.data = machine->string_leaves.data + machine->string_first.data[index], .count = machine->string_count.data[index]};
        }

        // ---- arrays (005/06) ----------------------------------------------------------------------------------------

        static _array_t *_array(uint64_t leaf)
        {
            return reinterpret_cast<_array_t *>(static_cast<uintptr_t>(leaf));
        }

        static uint32_t _array_length(uint64_t leaf)
        {
            return leaf == 0 ? 0 : _array(leaf)->length;
        }

        // An array's first element's leaves: its own after it, or its owner's from its first.
        static uint64_t *_elements(_array_t *array)
        {
            return array->owner != nullptr ? reinterpret_cast<uint64_t *>(array->owner + 1) + uint64_t{array->first} * array->stride : reinterpret_cast<uint64_t *>(array + 1);
        }

        // A span's elements (005/07 R23): its slot's two leaves, the binding of its first element's leaves and its
        // length. A binding, not an address: a fixed array's leaves are a frame's, which move when a call grows the
        // leaves, so they are named by their index as `_place_of` reads it, and storage's by its address.
        static uint64_t *_span_elements(const _machine_t *machine, const uint64_t *span)
        {
            return _place_of(machine, span[0]);
        }

        // The binding `leaves` leaves past `binding`'s.
        static uint64_t _advanced(uint64_t binding, uint64_t leaves)
        {
            return (binding & 1) != 0 ? binding + sizeof(uint64_t) * leaves : binding + (leaves << 1);
        }

        static uint64_t _array_bytes(const _array_t *array)
        {
            return sizeof(_array_t) + (array->owner != nullptr ? 0 : sizeof(uint64_t) * uint64_t{array->capacity} * array->stride);
        }

        // An array of the run's of `length` elements of `element`, room for `capacity`, every leaf zero, counted once;
        // 0 when the allocator refused.
        static uint64_t _new_array(const _machine_t *machine, ir::type_t element, uint32_t length, uint32_t capacity)
        {
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(machine->program, element) : 1;
            uint64_t bytes = sizeof(_array_t) + sizeof(uint64_t) * uint64_t{capacity} * stride;
            _array_t *made = static_cast<_array_t *>(core::allocate(machine->allocator, static_cast<size_t>(bytes), alignof(_array_t)));
            if (made == nullptr)
            {
                return 0;
            }
            *made = {.count = 1, .length = length, .capacity = capacity, .stride = stride, .element = element, .first = 0, .owner = nullptr};
            memset(made + 1, 0, static_cast<size_t>(bytes - sizeof(_array_t)));
            return reinterpret_cast<uintptr_t>(made);
        }

        static void _retain_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves);
        static void _release_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves);

        static void _retain_array(uint64_t leaf)
        {
            if (leaf != 0 && _array(leaf)->count != _PROGRAMS)
            {
                _array(leaf)->count++;
            }
        }

        struct _map_t;

        // What a release has let go of and not yet walked (06 R25, 07 R12): storages queued through their `owner` word,
        // maps through their `next`, each walked by `_drain_released`, so a tree of any depth through arrays and maps
        // is released in no native recursion.
        struct _block_t;

        struct _released_t
        {
            _array_t *arrays;
            _map_t *maps;
            _block_t *blocks; // interface values' blocks, through their `next` (006/02 R7)
        };

        // An array's count down; at 0 a slice frees its header and lets go of its owner (owners never chain), a storage
        // whose elements hold nothing counted is freed, and one whose elements do is queued through its `owner` word,
        // free at count 0, for `_drain_released` to walk and free once the leaves in hand are done (06 R25): so the
        // oracle too releases a tree of any depth in no native recursion, as the VM does.
        static void _release_word(const _machine_t *machine, uint64_t leaf, _released_t *queue)
        {
            if (leaf == 0 || _array(leaf)->count == _PROGRAMS || --_array(leaf)->count != 0)
            {
                return;
            }
            _array_t *array = _array(leaf);
            if (array->owner != nullptr)
            {
                _array_t *owner = array->owner;
                core::free(machine->allocator, array, static_cast<size_t>(_array_bytes(array)), alignof(_array_t));
                if (owner->count == _PROGRAMS || --owner->count != 0)
                {
                    return;
                }
                array = owner;
            }
            if (ir::is_structure(array->element) && ir::holds_strings(machine->program, array->element) && array->length > 0)
            {
                array->owner = queue->arrays;
                queue->arrays = array;
                return;
            }
            core::free(machine->allocator, array, static_cast<size_t>(_array_bytes(array)), alignof(_array_t));
        }

        static void _release_all_into(const _machine_t *machine, ir::type_t type, const uint64_t *leaves, _released_t *queue);

        static void _drain_maps(const _machine_t *machine, _released_t *queue);

        // The queued storages, each one's elements released as records, which may queue more, then freed, its `owner`
        // null again as a storage's is before its bytes are read or freed; and the queued maps likewise
        // (`_drain_maps`), until neither list holds anything.
        static void _drain_blocks(const _machine_t *machine, _released_t *queue);

        static void _drain_released(const _machine_t *machine, _released_t *queue)
        {
            while (queue->arrays != nullptr || queue->maps != nullptr || queue->blocks != nullptr)
            {
                if (queue->blocks != nullptr)
                {
                    _drain_blocks(machine, queue);
                    continue;
                }
                if (queue->arrays == nullptr)
                {
                    _drain_maps(machine, queue);
                    continue;
                }
                _array_t *storage = queue->arrays;
                queue->arrays = storage->owner;
                storage->owner = nullptr;
                for (uint32_t index = 0; index < storage->length; index++)
                {
                    _release_all_into(machine, storage->element, _elements(storage) + uint64_t{index} * storage->stride, queue);
                }
                core::free(machine->allocator, storage, static_cast<size_t>(_array_bytes(storage)), alignof(_array_t));
            }
        }

        static void _release_array(const _machine_t *machine, uint64_t leaf)
        {
            _released_t queue = {};
            _release_word(machine, leaf, &queue);
            _drain_released(machine, &queue);
        }

        static int32_t _order(uint64_t first, uint64_t second);

        // ---- maps (005/07) ------------------------------------------------------------------------------------------

        // A map of the run's (005/07 R1): its entries in insertion order after it, `capacity` of them, each its key's
        // leaves then its value's; then its own index, `slots` uint32 naming an entry plus 1, probed linearly from its
        // own hash of a key (a string's by its bytes), which no result reads. A removal takes its entry out and moves
        // the later ones down, its index rebuilt, so its first `length` entries are its keys in order: the oracle's
        // meaning, never the VM's layout.
        struct _map_t
        {
            uint32_t count;
            uint32_t length;
            uint32_t capacity;
            uint32_t slots; // a power of two, at least twice the capacity
            ir::type_t key;
            ir::type_t value;
            uint32_t key_stride;   // its key's leaves
            uint32_t value_stride; // its value's leaves
            _map_t *next;          // the next map a release has queued, while this one is queued (07 R12)
        };

        static _map_t *_map(uint64_t leaf)
        {
            return reinterpret_cast<_map_t *>(static_cast<uintptr_t>(leaf));
        }

        static uint32_t _map_length(uint64_t leaf)
        {
            return leaf == 0 ? 0 : _map(leaf)->length;
        }

        static uint32_t _entry_stride(const _map_t *map)
        {
            return map->key_stride + map->value_stride;
        }

        static uint64_t *_map_entries(_map_t *map)
        {
            return reinterpret_cast<uint64_t *>(map + 1);
        }

        static uint64_t *_map_entry(_map_t *map, uint32_t at)
        {
            return _map_entries(map) + uint64_t{at} * _entry_stride(map);
        }

        static uint32_t *_map_index(_map_t *map)
        {
            return reinterpret_cast<uint32_t *>(_map_entries(map) + uint64_t{map->capacity} * _entry_stride(map));
        }

        static uint64_t _map_bytes(const _map_t *map)
        {
            return sizeof(_map_t) + sizeof(uint64_t) * uint64_t{map->capacity} * (map->key_stride + map->value_stride) + sizeof(uint32_t) * uint64_t{map->slots};
        }

        static uint32_t _stride_of(const _machine_t *machine, ir::type_t type)
        {
            return ir::is_structure(type) ? ir::leaf_count(machine->program, type) : 1;
        }

        // A map of the run's of `key` to `value`, room for `capacity` entries, none yet, counted once; 0 when the
        // allocator refused.
        static uint64_t _new_map(const _machine_t *machine, ir::type_t key, ir::type_t value, uint32_t capacity)
        {
            uint32_t slots = 8;
            while (slots < 2 * uint64_t{capacity})
            {
                slots *= 2;
            }
            _map_t shape = {.count = 1, .length = 0, .capacity = capacity, .slots = slots, .key = key, .value = value, .key_stride = _stride_of(machine, key), .value_stride = _stride_of(machine, value), .next = nullptr};
            uint64_t bytes = _map_bytes(&shape);
            _map_t *made = static_cast<_map_t *>(core::allocate(machine->allocator, static_cast<size_t>(bytes), alignof(_map_t)));
            if (made == nullptr)
            {
                return 0;
            }
            *made = shape;
            memset(made + 1, 0, static_cast<size_t>(bytes - sizeof(_map_t)));
            return reinterpret_cast<uintptr_t>(made);
        }

        // The oracle's own hash of a key's leaves: each scalar leaf's bits, a string's bytes, FNV-1a's (R3: keys hold
        // no float, no optional and nothing counted but strings, and an enum's other cases' leaves are zero, so equal
        // keys' leaves are equal but for their strings' words).
        static uint64_t _key_hash(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            uint64_t hash = 0xCBF29CE484222325ull;
            core::view_t<const uint32_t> counted = ir::is_structure(type) ? _strings_of(machine, type) : core::view_t<const uint32_t>{.data = nullptr, .count = 0};
            uint32_t next = 0;
            for (uint32_t leaf = 0; leaf < _stride_of(machine, type); leaf++)
            {
                if (next < counted.count && _counted_leaf(counted.data[next]) == leaf)
                {
                    next++;
                    for (uint32_t at = 0; at < _length(leaves[leaf]); at++)
                    {
                        hash = (hash ^ _bytes(leaves[leaf])[at]) * 0x100000001B3ull;
                    }
                    hash = (hash ^ 0xFF) * 0x100000001B3ull;
                    continue;
                }
                for (uint32_t byte = 0; byte < 8; byte++)
                {
                    hash = (hash ^ ((leaves[leaf] >> (8 * byte)) & 0xFF)) * 0x100000001B3ull;
                }
            }
            return hash;
        }

        // Whether two keys of `type` are equal: their scalar leaves alike and their strings' bytes (R3's kinds).
        static bool _keys_equal(const _machine_t *machine, ir::type_t type, const uint64_t *left, const uint64_t *right)
        {
            core::view_t<const uint32_t> counted = ir::is_structure(type) ? _strings_of(machine, type) : core::view_t<const uint32_t>{.data = nullptr, .count = 0};
            uint32_t next = 0;
            for (uint32_t leaf = 0; leaf < _stride_of(machine, type); leaf++)
            {
                if (next < counted.count && _counted_leaf(counted.data[next]) == leaf)
                {
                    next++;
                    if (_order(left[leaf], right[leaf]) != 0)
                    {
                        return false;
                    }
                    continue;
                }
                if (left[leaf] != right[leaf])
                {
                    return false;
                }
            }
            return true;
        }

        // The entry holding `key`, or UINT32_MAX.
        static uint32_t _map_find(const _machine_t *machine, _map_t *map, const uint64_t *key)
        {
            uint32_t mask = map->slots - 1;
            uint32_t slot = static_cast<uint32_t>(_key_hash(machine, map->key, key)) & mask;
            while (_map_index(map)[slot] != 0)
            {
                uint32_t at = _map_index(map)[slot] - 1;
                if (_keys_equal(machine, map->key, _map_entry(map, at), key))
                {
                    return at;
                }
                slot = (slot + 1) & mask;
            }
            return UINT32_MAX;
        }

        // Its index rebuilt from its first `length` entries.
        static void _map_reindex(const _machine_t *machine, _map_t *map)
        {
            memset(_map_index(map), 0, sizeof(uint32_t) * map->slots);
            uint32_t mask = map->slots - 1;
            for (uint32_t at = 0; at < map->length; at++)
            {
                uint32_t slot = static_cast<uint32_t>(_key_hash(machine, map->key, _map_entry(map, at))) & mask;
                while (_map_index(map)[slot] != 0)
                {
                    slot = (slot + 1) & mask;
                }
                _map_index(map)[slot] = at + 1;
            }
        }

        static void _retain_map(uint64_t leaf)
        {
            if (leaf != 0 && _map(leaf)->count != _PROGRAMS)
            {
                _map(leaf)->count++;
            }
        }

        static void _release_all_into(const _machine_t *machine, ir::type_t type, const uint64_t *leaves, _released_t *queue);

        static void _release_entries(const _machine_t *machine, _map_t *map, _released_t *queue);

        // A map's count down; at 0 it is queued, as a storage whose elements hold counted leaves is (07 R12), when
        // its keys or its values are records, else freed: `_drain_maps` releases its entries and frees it, so a type
        // holding a map of itself, a chain of any depth, is released in no native recursion.
        static void _release_map_word(const _machine_t *machine, uint64_t leaf, _released_t *queue)
        {
            if (leaf == 0 || _map(leaf)->count == _PROGRAMS || --_map(leaf)->count != 0)
            {
                return;
            }
            _map_t *map = _map(leaf);
            if ((ir::is_structure(map->key) || ir::is_structure(map->value)) && map->length > 0)
            {
                map->next = queue->maps;
                queue->maps = map;
                return;
            }
            core::free(machine->allocator, map, static_cast<size_t>(_map_bytes(map)), alignof(_map_t));
        }

        // The queued maps, each one's keys and values released as records, which may queue more, then freed.
        static void _drain_maps(const _machine_t *machine, _released_t *queue)
        {
            while (queue->maps != nullptr)
            {
                _map_t *map = queue->maps;
                queue->maps = map->next;
                map->next = nullptr;
                _release_entries(machine, map, queue);
            }
        }

        // A queued map's keys and values released, then the map freed.
        static void _release_entries(const _machine_t *machine, _map_t *map, _released_t *queue)
        {
            for (uint32_t at = 0; at < map->length; at++)
            {
                uint64_t *entry = _map_entry(map, at);
                if (ir::is_structure(map->key))
                {
                    _release_all_into(machine, map->key, entry, queue);
                }
                if (ir::is_structure(map->value))
                {
                    _release_all_into(machine, map->value, entry + map->key_stride, queue);
                }
            }
            core::free(machine->allocator, map, static_cast<size_t>(_map_bytes(map)), alignof(_map_t));
        }

        static void _drain_released(const _machine_t *machine, _released_t *queue);

        static void _release_map(const _machine_t *machine, uint64_t leaf)
        {
            _released_t queue = {};
            _release_map_word(machine, leaf, &queue);
            _drain_released(machine, &queue);
        }

        // ---- interface values (plans/006-abstraction 02) ------------------------------------------------------------

        // An interface value's block (02 R1, R2): its count, its held value's type and leaves, `stride` of them after
        // it, and the next block a release has queued while it is queued (R7). The value's slot is two leaves: the
        // block's address, or 0, a zero slot counted as nothing (R2); then its method table's index plus 1, or 0. The
        // oracle's meaning, never the VM's layout: a held value is its leaves, a scalar one leaf, as a struct of that
        // one field holds it, which a member's receiver is (R5).
        struct _block_t
        {
            uint32_t count;
            uint32_t stride;
            ir::type_t held;
            _block_t *next;
        };

        static _block_t *_block(uint64_t leaf)
        {
            return reinterpret_cast<_block_t *>(static_cast<uintptr_t>(leaf));
        }

        static uint64_t *_held_leaves(_block_t *block)
        {
            return reinterpret_cast<uint64_t *>(block + 1);
        }

        static uint64_t _block_bytes(const _block_t *block)
        {
            return sizeof(_block_t) + sizeof(uint64_t) * uint64_t{block->stride};
        }

        // A block of the run's for a value of `held`, its leaves zero, counted once; 0 when the allocator refused.
        static uint64_t _new_block(const _machine_t *machine, ir::type_t held)
        {
            uint32_t stride = ir::is_structure(held) ? ir::leaf_count(machine->program, held) : 1;
            _block_t *made = static_cast<_block_t *>(core::allocate(machine->allocator, sizeof(_block_t) + sizeof(uint64_t) * uint64_t{stride}, alignof(_block_t)));
            if (made == nullptr)
            {
                return 0;
            }
            *made = {.count = 1, .stride = stride, .held = held, .next = nullptr};
            memset(made + 1, 0, sizeof(uint64_t) * uint64_t{stride});
            return reinterpret_cast<uintptr_t>(made);
        }

        static void _retain_block(uint64_t leaf)
        {
            if (leaf != 0)
            {
                _block(leaf)->count++;
            }
        }

        // A block's count down; at 0 one whose held value holds counted leaves is queued through its `next`, for
        // `_drain_blocks` to release and free (R7), so a chain of any depth through interface values (`node :: struct {
        // next ?shape }`) is released in no native recursion; any other is freed.
        static void _release_block_word(const _machine_t *machine, uint64_t leaf, _released_t *queue)
        {
            if (leaf == 0 || --_block(leaf)->count != 0)
            {
                return;
            }
            _block_t *block = _block(leaf);
            if (ir::is_structure(block->held) && ir::holds_strings(machine->program, block->held))
            {
                block->next = queue->blocks;
                queue->blocks = block;
                return;
            }
            core::free(machine->allocator, block, static_cast<size_t>(_block_bytes(block)), alignof(_block_t));
        }

        // The queued blocks, each one's held value released as a record, which may queue more, then freed.
        static void _drain_blocks(const _machine_t *machine, _released_t *queue)
        {
            while (queue->blocks != nullptr)
            {
                _block_t *block = queue->blocks;
                queue->blocks = block->next;
                block->next = nullptr;
                _release_all_into(machine, block->held, _held_leaves(block), queue);
                core::free(machine->allocator, block, static_cast<size_t>(_block_bytes(block)), alignof(_block_t));
            }
        }

        static void _retain_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves);

        // The block of the interface value at `slot` made its own before a `mutable` member changes it (R6): a block
        // another value holds too is copied, its held value's counted leaves retained, the copy's count 1, the old
        // one's lowered, and the slot's block leaf the copy's. False when the allocator refused, the slot as it was.
        static bool _own_block(const _machine_t *machine, uint64_t *slot)
        {
            _block_t *block = _block(slot[0]);
            if (block->count == 1)
            {
                return true;
            }
            uint64_t made = _new_block(machine, block->held);
            if (made == 0)
            {
                return false;
            }
            memcpy(_held_leaves(_block(made)), _held_leaves(block), sizeof(uint64_t) * uint64_t{block->stride});
            if (ir::is_structure(block->held))
            {
                _retain_all(machine, block->held, _held_leaves(_block(made)));
            }
            block->count--; // another holds it still, so it stays
            slot[0] = made;
            return true;
        }

        // The map at `*slot` made its own with room for `room` entries (R8): itself when its count is 1 and its room
        // holds; grown by doubling from 4 when it is its own; else a new map of its entries, its counted keys and
        // values retained, the old released. Null past R1's key limit (`*limited`) or when the allocator refused, the
        // map then as it was.
        static _map_t *_own_map(const _machine_t *machine, uint64_t *slot, ir::type_t key, ir::type_t value, uint64_t room, bool *limited)
        {
            *limited = room > _ARRAY_LIMIT;
            if (*limited)
            {
                return nullptr;
            }
            _map_t *map = *slot == 0 ? nullptr : _map(*slot);
            if (map != nullptr && map->count == 1 && map->capacity >= room)
            {
                return map;
            }
            uint32_t length = map == nullptr ? 0 : map->length;
            uint64_t capacity = map != nullptr && map->count == 1 && map->capacity >= 4 ? map->capacity : 4;
            uint64_t wanted = room > length ? room : length;
            while (capacity < wanted)
            {
                PYCO_SCRIPT_ASSERT(capacity <= _ARRAY_LIMIT, "a map's room within R1's bound (AQ223)");
                capacity *= 2;
            }
            if (capacity > _ARRAY_LIMIT)
            {
                *limited = true;
                return nullptr;
            }
            uint64_t made = _new_map(machine, key, value, static_cast<uint32_t>(capacity));
            if (made == 0)
            {
                return nullptr;
            }
            _map_t *own = _map(made);
            if (length > 0)
            {
                memcpy(_map_entries(own), _map_entries(map), sizeof(uint64_t) * uint64_t{length} * _entry_stride(map));
                for (uint32_t at = 0; at < length; at++)
                {
                    uint64_t *entry = _map_entry(own, at);
                    if (ir::is_structure(key))
                    {
                        _retain_all(machine, key, entry);
                    }
                    if (ir::is_structure(value))
                    {
                        _retain_all(machine, value, entry + own->key_stride);
                    }
                }
            }
            own->length = length;
            _map_reindex(machine, own);
            _release_map(machine, *slot);
            *slot = made;
            return own;
        }

        static void _retain_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            core::view_t<const uint32_t> counted = _strings_of(machine, type);
            for (uint32_t index = 0; index < counted.count; index++)
            {
                uint64_t leaf = leaves[_counted_leaf(counted.data[index])];
                switch (_counted_kind(counted.data[index]))
                {
                case _COUNTED_ARRAY:
                    _retain_array(leaf);
                    break;
                case _COUNTED_MAP:
                    _retain_map(leaf);
                    break;
                case _COUNTED_INTERFACE:
                    _retain_block(leaf);
                    break;
                default:
                    _retain(leaf);
                    break;
                }
            }
        }

        static void _release_all_into(const _machine_t *machine, ir::type_t type, const uint64_t *leaves, _released_t *queue)
        {
            core::view_t<const uint32_t> counted = _strings_of(machine, type);
            for (uint32_t index = 0; index < counted.count; index++)
            {
                uint64_t leaf = leaves[_counted_leaf(counted.data[index])];
                switch (_counted_kind(counted.data[index]))
                {
                case _COUNTED_ARRAY:
                    _release_word(machine, leaf, queue);
                    break;
                case _COUNTED_MAP:
                    _release_map_word(machine, leaf, queue);
                    break;
                case _COUNTED_INTERFACE:
                    _release_block_word(machine, leaf, queue);
                    break;
                default:
                    _release(machine, leaf);
                    break;
                }
            }
        }

        static void _release_all(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            _released_t queue = {};
            _release_all_into(machine, type, leaves, &queue);
            _drain_released(machine, &queue);
        }

        // A struct constant's own leaves, its type's less its references', which the oracle reads within, asserted
        // (AQ183): it reads the program's leaves by their first, which the IR verifier holds a run of its own. A
        // repeated one lists one element, and a zeros one nothing (plans/006-abstraction 05 R16).
        static uint32_t _listed_leaves(const ir::program_t *program, const ir::structure_constant_t &node)
        {
            uint32_t leaves = ir::leaf_count(program, node.type);
            return (node.marks & ir::CONSTANT_ZEROS) != 0 ? 0 : (node.marks & ir::CONSTANT_REPEATED) != 0 ? leaves / ir::structure(program, node.type).length : leaves;
        }

        static uint64_t _own_leaves(const ir::program_t *program, const ir::structure_constant_t &node)
        {
            uint64_t own = _listed_leaves(program, node);
            for (uint32_t index = 0; index < node.reference_count; index++)
            {
                own -= ir::leaf_count(program, program->constant_references.data[node.first_reference + index].type);
            }
            return own;
        }

        // A constant's counted leaves, indexes among the program's strings and arrays, made their leaves. A struct
        // constant's leaves written whole at `to` (005/06 R36): a node's own leaves in order, each field held apart
        // copied from its node, or zeroed, on an explicit stack, since nodes nest as deep as structs do. A repeated
        // one's element is copied to each other element's place once it is whole, so its entry stays until then. False
        // when the stack is refused.
        static bool _expand_constant(_machine_t *machine, uint32_t constant, uint64_t *to)
        {
            const ir::program_t *program = machine->program;
            struct open_t
            {
                uint32_t constant;
                uint64_t *to;
                uint32_t reference; // the next of its references
                uint32_t own;       // its own leaves copied so far
                uint32_t at;        // where it stands in its leaves as a whole
            };
            core::array_t<open_t> open = {.allocator = machine->allocator};
            bool kept = core::push(&open, open_t{.constant = constant, .to = to, .reference = 0, .own = 0, .at = 0});
            while (kept && open.count > 0)
            {
                open_t top = open.data[open.count - 1];
                const ir::structure_constant_t &node = program->constants.data[top.constant];
                uint32_t whole = _listed_leaves(program, node);
                uint32_t until = whole;
                const ir::constant_reference_t *held = nullptr;
                if ((node.marks & ir::CONSTANT_ZEROS) != 0)
                {
                    memset(top.to, 0, sizeof(uint64_t) * ir::leaf_count(program, node.type));
                    open.count--;
                    continue;
                }
                if (top.reference < node.reference_count)
                {
                    held = &program->constant_references.data[node.first_reference + top.reference];
                    until = held->leaf;
                }
                uint64_t own = _own_leaves(program, node);
                PYCO_SCRIPT_ASSERT(uint64_t{top.own} + (until - top.at) <= own && uint64_t{node.first_leaf} + own <= program->leaves.count, "a constant's own leaves read within its run of the program's (AQ183)");
                memmove(top.to + top.at, program->leaves.data + node.first_leaf + top.own, sizeof(uint64_t) * (until - top.at));
                open.data[open.count - 1].own += until - top.at;
                if (!held)
                {
                    PYCO_SCRIPT_ASSERT(open.data[open.count - 1].own == own, "a constant's own leaves read whole (AQ183)");
                    for (uint32_t element = 1; (node.marks & ir::CONSTANT_REPEATED) != 0 && element < ir::structure(program, node.type).length; element++)
                    {
                        memcpy(top.to + uint64_t{element} * whole, top.to, sizeof(uint64_t) * whole);
                    }
                    open.count--;
                    continue;
                }
                uint32_t leaves = ir::leaf_count(program, held->type);
                open.data[open.count - 1].at = until + leaves;
                open.data[open.count - 1].reference++;
                if (held->constant == ir::CONSTANT_ZERO)
                {
                    memset(top.to + until, 0, sizeof(uint64_t) * leaves);
                    continue;
                }
                kept = core::push(&open, open_t{.constant = held->constant, .to = top.to + until, .reference = 0, .own = 0, .at = 0});
            }
            core::destroy(&open);
            return kept;
        }

        // One element, key or value of a program's table, its leaves written whole at `to`: listed as they are, or, one
        // past the inline bytes, its node's (plans/006-abstraction 05 R16). `*leaf` goes past what the table holds of
        // it. False when a stack is refused.
        static bool _table_part(_machine_t *machine, ir::type_t type, uint64_t *leaf, uint64_t *to)
        {
            const ir::program_t *program = machine->program;
            uint32_t leaves = ir::leaf_count(program, type);
            bool apart = ir::is_structure(type) && ir::structure(program, type).bytes > ir::CONSTANT_INLINE_BYTES;
            PYCO_SCRIPT_ASSERT(*leaf + (apart ? 1 : leaves) <= program->leaves.count, "a table's leaves within the program's (AQ183)");
            const uint64_t *from = program->leaves.data + *leaf;
            *leaf += apart ? 1 : leaves;
            if (!apart)
            {
                memcpy(to, from, sizeof(uint64_t) * leaves);
                return true;
            }
            if (*from == ir::CONSTANT_ZERO)
            {
                memset(to, 0, sizeof(uint64_t) * leaves);
                return true;
            }
            return _expand_constant(machine, static_cast<uint32_t>(*from), to);
        }

        static void _translate_all(const _machine_t *machine, ir::type_t type, uint64_t *leaves)
        {
            core::view_t<const uint32_t> counted = _strings_of(machine, type);
            for (uint32_t index = 0; index < counted.count; index++)
            {
                uint64_t *leaf = &leaves[_counted_leaf(counted.data[index])];
                uint32_t kind = _counted_kind(counted.data[index]);
                // An interface value's leaf is zero in a constant, which holds no block (006/02 R2).
                if (kind == _COUNTED_INTERFACE)
                {
                    PYCO_SCRIPT_ASSERT(*leaf == 0, "a constant's interface value zero");
                    continue;
                }
                const core::array_t<uint64_t> &pool = kind == _COUNTED_ARRAY ? machine->array_pool : kind == _COUNTED_MAP ? machine->map_pool : machine->pool;
                // Leaf 0 the empty string or array, as a run's word is; any other its index plus 1 (rule 1, 06-2b).
                *leaf = *leaf != 0 && *leaf - 1 < pool.count ? pool.data[*leaf - 1] : 0;
            }
        }

        // The array at `*slot` made its own with room for `room` elements, as the VM's `_unique` makes it (R5):
        // itself when its count is 1, it has no owner and its room holds; grown by doubling from 4 when it is its own;
        // else a new array of its elements, a counted one retained, the old released. Null past R1's length limit
        // (`*limited`) or when the allocator refused.
        static _array_t *_own_array(const _machine_t *machine, uint64_t *slot, ir::type_t element, uint64_t room, bool *limited)
        {
            // A room past the limit refused before the doubling, which `reserve`'s count could overflow.
            *limited = room > _ARRAY_LIMIT;
            if (*limited)
            {
                return nullptr;
            }
            _array_t *array = *slot == 0 ? nullptr : _array(*slot);
            if (array != nullptr && array->count == 1 && array->owner == nullptr && array->capacity >= room)
            {
                return array;
            }
            uint32_t length = array == nullptr ? 0 : array->length;
            uint64_t capacity = array != nullptr && array->count == 1 && array->owner == nullptr && array->capacity >= 4 ? array->capacity : 4;
            uint64_t wanted = room > length ? room : length;
            while (capacity < wanted)
            {
                // Refused before the doubling past R1's bound, so a refusal put back fails at once (AQ223).
                PYCO_SCRIPT_ASSERT(capacity <= _ARRAY_LIMIT, "a storage's room within R1's bound (AQ223)");
                capacity *= 2;
            }
            if (room > _ARRAY_LIMIT || capacity > _ARRAY_LIMIT)
            {
                *limited = true;
                return nullptr;
            }
            uint64_t made = _new_array(machine, element, length, static_cast<uint32_t>(capacity));
            if (made == 0)
            {
                return nullptr;
            }
            if (length > 0)
            {
                uint32_t stride = _array(made)->stride;
                memcpy(_elements(_array(made)), _elements(array), sizeof(uint64_t) * uint64_t{length} * stride);
                for (uint32_t index = 0; index < length && ir::is_structure(element); index++)
                {
                    _retain_all(machine, element, _elements(_array(made)) + uint64_t{index} * stride);
                }
            }
            _release_array(machine, *slot);
            *slot = made;
            return _array(made);
        }

        // Each struct's string leaves, walked on a stack of the fields open, and each program string made.
        static bool _prepare_strings(_machine_t *machine)
        {
            const ir::program_t *program = machine->program;
            struct open_t
            {
                ir::type_t type;
                uint32_t leaf;
            };
            core::array_t<open_t> open = {.allocator = machine->allocator};
            bool kept = core::resize(&machine->string_first, program->structures.count) && core::resize(&machine->string_count, program->structures.count);
            for (uint32_t index = 0; index < program->structures.count && kept; index++)
            {
                machine->string_first.data[index] = machine->string_leaves.count;
                kept = !program->structures.data[index].strings || core::push(&open, {.type = {ir::TYPE_COUNT + index}, .leaf = 0});
                while (kept && open.count > 0)
                {
                    open_t top = open.data[--open.count];
                    const ir::structure_t &row = ir::structure(program, top.type);
                    if (row.kind == ir::structure_kind_t::string || row.kind == ir::structure_kind_t::array || row.kind == ir::structure_kind_t::map || row.kind == ir::structure_kind_t::interface)
                    {
                        // An interface value's first leaf, its block's (006/02 R2).
                        uint32_t kind = row.kind == ir::structure_kind_t::array       ? _COUNTED_ARRAY
                                        : row.kind == ir::structure_kind_t::map       ? _COUNTED_MAP
                                        : row.kind == ir::structure_kind_t::interface ? _COUNTED_INTERFACE
                                                                                      : _COUNTED_STRING;
                        kept = core::push(&machine->string_leaves, _counted(top.leaf, kind));
                        continue;
                    }
                    // A fixed array's elements, each its one field's, last first (005/06 R2). The oracle's list walks
                    // the length, once a type: the library's never does.
                    if (row.kind == ir::structure_kind_t::fixed)
                    {
                        ir::type_t element = program->fields.data[row.first_field];
                        uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
                        for (uint32_t at = row.length; at > 0 && kept && ir::holds_strings(program, element); at--)
                        {
                            kept = core::push(&open, {.type = element, .leaf = top.leaf + (at - 1) * stride});
                        }
                        continue;
                    }
                    // Its fields pushed last first, so they are listed in leaf order.
                    for (uint32_t field = row.field_count; field > 0 && kept; field--)
                    {
                        ir::type_t type = program->fields.data[row.first_field + field - 1];
                        kept = !ir::holds_strings(program, type) || core::push(&open, {.type = type, .leaf = top.leaf + program->field_leaves.data[row.first_field + field - 1]});
                    }
                }
                machine->string_count.data[index] = machine->string_leaves.count - machine->string_first.data[index];
            }
            core::destroy(&open);
            for (uint32_t index = 0; index < program->strings.count && kept; index++)
            {
                const ir::string_constant_t &constant = program->strings.data[index];
                uint64_t leaf = constant.length == 0 ? 0 : _new_string(machine, constant.length, constant.length);
                kept = (constant.length == 0 || leaf != 0) && core::push(&machine->pool, leaf);
                if (kept && leaf != 0)
                {
                    _string(leaf)->count = _PROGRAMS;
                    memcpy(_bytes(leaf), program->string_bytes.data + constant.first, constant.length);
                }
                else if (leaf != 0)
                {
                    _release(machine, leaf);
                }
            }
            // The program's maps (005/07 R1) made first, their entries' leaves as the program holds them, so an array's
            // translation finds every map; translated, and indexed by their keys, once every array is made, below.
            for (uint32_t index = 0; index < program->maps.count && kept; index++)
            {
                const ir::map_constant_t &constant = program->maps.data[index];
                uint64_t leaf = _new_map(machine, ir::map_key(program, constant.map), ir::map_value(program, constant.map), constant.length);
                kept = leaf != 0 && core::push(&machine->map_pool, leaf);
                if (!kept && leaf != 0)
                {
                    core::free(machine->allocator, _map(leaf), static_cast<size_t>(_map_bytes(_map(leaf))), alignof(_map_t));
                }
                if (kept)
                {
                    _map_t *map = _map(leaf);
                    map->count = _PROGRAMS;
                    map->length = constant.length;
                    uint64_t at = constant.first_leaf;
                    for (uint32_t entry = 0; entry < constant.length && kept; entry++)
                    {
                        kept = _table_part(machine, map->key, &at, _map_entry(map, entry)) && _table_part(machine, map->value, &at, _map_entry(map, entry) + map->key_stride);
                    }
                }
            }
            // The program's arrays (005/06 R1), each of the program's count, its counted leaves translated, an earlier
            // array's leaf among them.
            for (uint32_t index = 0; index < program->arrays.count && kept; index++)
            {
                const ir::array_constant_t &constant = program->arrays.data[index];
                uint64_t leaf = constant.length == 0 ? 0 : _new_array(machine, constant.element, constant.length, constant.length);
                kept = (constant.length == 0 || leaf != 0) && core::push(&machine->array_pool, leaf);
                if (!kept && leaf != 0)
                {
                    core::free(machine->allocator, _array(leaf), static_cast<size_t>(_array_bytes(_array(leaf))), alignof(_array_t));
                }
                if (kept && leaf != 0)
                {
                    _array_t *array = _array(leaf);
                    array->count = _PROGRAMS;
                    uint64_t at = constant.first_leaf;
                    for (uint32_t element = 0; element < constant.length && kept; element++)
                    {
                        kept = _table_part(machine, constant.element, &at, _elements(array) + uint64_t{element} * array->stride);
                        if (kept && ir::is_structure(constant.element))
                        {
                            _translate_all(machine, constant.element, _elements(array) + uint64_t{element} * array->stride);
                        }
                    }
                }
            }
            // Each map's keys and values translated, then its index built from its keys.
            for (uint32_t index = 0; index < machine->map_pool.count && kept; index++)
            {
                _map_t *map = _map(machine->map_pool.data[index]);
                for (uint32_t entry = 0; entry < map->length; entry++)
                {
                    if (ir::is_structure(map->key))
                    {
                        _translate_all(machine, map->key, _map_entry(map, entry));
                    }
                    if (ir::is_structure(map->value))
                    {
                        _translate_all(machine, map->value, _map_entry(map, entry) + map->key_stride);
                    }
                }
                _map_reindex(machine, map);
            }
            return kept;
        }

        // The order of two strings' bytes: below 0, 0 or above 0, as memcmp's, the shorter first on a common prefix.
        static int32_t _order(uint64_t first, uint64_t second)
        {
            uint32_t first_length = _length(first);
            uint32_t second_length = _length(second);
            uint32_t common = first_length < second_length ? first_length : second_length;
            int32_t order = common == 0 ? 0 : memcmp(_bytes(first), _bytes(second), common);
            if (order != 0)
            {
                return order;
            }
            return first_length < second_length ? -1 : (first_length > second_length ? 1 : 0);
        }

        static bool _continues(uint64_t leaf, uint32_t offset)
        {
            return offset < _length(leaf) && (_bytes(leaf)[offset] & 0xC0) == 0x80;
        }

        // Whether two records of `type` at leaves `left` and `right` are equal (11 "Equality"): field by field in
        // declaration order, each scalar by core's `equal`, so a float is IEEE's, but an optional by its presence and
        // then, when both are present, its value (005/04 R6), so an empty one's value is never read, and a string by
        // its bytes (005/05). On a stack of the records open, their next field and their first leaves (K3). Each pair
        // of a dynamic array's elements it reaches spends one of `*steps`, the differing pair included, in the VM's
        // order, depth first, and past `budget` it stops, `*exhausted` set (R33); a fixed array's own elements count
        // nothing (R35).
        static bool _equal_records(_machine_t *machine, ir::type_t type, const uint64_t *left, const uint64_t *right, uint64_t *steps, uint64_t budget, bool *equal, bool *exhausted)
        {
            // A record open, its next field and its first leaf on each side; or, `elements` set, two arrays' elements
            // of `type`, `count` of them, `next` the next pair (06 R25: an element's record is opened above its array,
            // never by a nested walk, so a type that holds an array of itself compares at any depth).
            struct open_t
            {
                ir::type_t type;
                uint32_t next;
                uint32_t count;
                bool elements;
                const uint64_t *left;
                const uint64_t *right;
                _map_t *maps[2]; // two maps' entries, `count` of them, `next` the next left key (005/07 R9), else null
            };
            const ir::program_t *program = machine->program;
            // AQ201: the record's own leaves, before its walk; each string pair's shorter length below, and a nested
            // array's records at each pair.
            if (!_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{ir::leaf_count(program, type)}))
            {
                return false;
            }
            core::array_t<open_t> open = {.allocator = machine->allocator};
            bool kept = core::push(&open, {.type = type, .next = 0, .count = 0, .elements = false, .left = left, .right = right, .maps = {nullptr, nullptr}});
            *equal = true;
            while (kept && open.count > 0 && *equal)
            {
                open_t &top = open.data[open.count - 1];
                if (top.maps[0] != nullptr)
                {
                    // Each key of the left looked up in the right, a step a key (R9), then the values compared.
                    if (top.next == top.count)
                    {
                        open.count--;
                        continue;
                    }
                    if (++*steps > budget)
                    {
                        *exhausted = true;
                        *equal = false;
                        break;
                    }
                    _map_t *one = top.maps[0];
                    _map_t *other = top.maps[1];
                    const uint64_t *entry = _map_entry(one, top.next++);
                    uint32_t found = _map_find(machine, other, entry);
                    if (found == UINT32_MAX)
                    {
                        *equal = false;
                        continue;
                    }
                    const uint64_t *mine = entry + one->key_stride;
                    const uint64_t *theirs = _map_entry(other, found) + other->key_stride;
                    if (ir::is_structure(one->value))
                    {
                        kept = _pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{ir::leaf_count(program, one->value)}) &&
                               core::push(&open, {.type = one->value, .next = 0, .count = 0, .elements = false, .left = mine, .right = theirs, .maps = {nullptr, nullptr}});
                        continue;
                    }
                    uint64_t bits[2] = {*mine, *theirs};
                    uint64_t result = 0;
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(one->value), ir::scalar_kind(one->value), {.data = bits, .count = 2}, &result));
                    *equal = result != 0;
                    continue;
                }
                if (top.elements)
                {
                    // Element by element, each pair a step (R33), in the VM's order.
                    if (top.next == top.count)
                    {
                        open.count--;
                        continue;
                    }
                    if (++*steps > budget)
                    {
                        *exhausted = true;
                        *equal = false;
                        break;
                    }
                    ir::type_t element = top.type;
                    uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
                    const uint64_t *one = top.left + uint64_t{top.next} * stride;
                    const uint64_t *other = top.right + uint64_t{top.next} * stride;
                    top.next++;
                    if (ir::is_structure(element))
                    {
                        kept = _pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{ir::leaf_count(program, element)}) &&
                               core::push(&open, {.type = element, .next = 0, .count = 0, .elements = false, .left = one, .right = other});
                        continue;
                    }
                    uint64_t bits[2] = {*one, *other};
                    uint64_t result = 0;
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(element), ir::scalar_kind(element), {.data = bits, .count = 2}, &result));
                    *equal = result != 0;
                    continue;
                }
                const ir::structure_t &row = ir::structure(program, top.type);
                const uint64_t *base_left = top.left;
                const uint64_t *base_right = top.right;
                if (row.kind == ir::structure_kind_t::string)
                {
                    uint32_t lengths[2] = {_length(base_left[0]), _length(base_right[0])};
                    kept = _pay(machine, unpaid_class_t::copied, lengths[0] < lengths[1] ? lengths[0] : lengths[1]);
                    *equal = kept && _order(base_left[0], base_right[0]) == 0;
                    open.count--;
                    continue;
                }
                if (row.kind == ir::structure_kind_t::map)
                {
                    // By their lengths, then each key of the left in the right, in any order (005/07 R9), with no
                    // shortcut by a shared block.
                    open.count--;
                    *equal = _map_length(base_left[0]) == _map_length(base_right[0]);
                    if (*equal && _map_length(base_left[0]) > 0)
                    {
                        kept = core::push(&open, {.type = top.type, .next = 0, .count = _map_length(base_left[0]), .elements = false, .left = nullptr, .right = nullptr, .maps = {_map(base_left[0]), _map(base_right[0])}});
                    }
                    continue;
                }
                if (row.kind == ir::structure_kind_t::array)
                {
                    // By their lengths, then element by element, never by their leaves alone, since an element may be
                    // a NaN (005/06 R10), two arrays of one storage as any two (11: each pair a step).
                    open.count--;
                    uint64_t first = base_left[0];
                    uint64_t second = base_right[0];
                    ir::type_t element = program->fields.data[row.first_field];
                    *equal = _array_length(first) == _array_length(second);
                    if (*equal && _array_length(first) > 0)
                    {
                        kept = core::push(&open, {.type = element, .next = 0, .count = _array_length(first), .elements = true, .left = _elements(_array(first)), .right = _elements(_array(second))});
                    }
                    continue;
                }
                if (row.kind == ir::structure_kind_t::span)
                {
                    // As an array: by their lengths, then element by element where their storage holds them (R23).
                    open.count--;
                    ir::type_t element = program->fields.data[row.first_field];
                    *equal = base_left[1] == base_right[1];
                    if (*equal && base_left[1] > 0)
                    {
                        kept = core::push(&open, {.type = element, .next = 0, .count = static_cast<uint32_t>(base_left[1]), .elements = true, .left = _span_elements(machine, base_left), .right = _span_elements(machine, base_right)});
                    }
                    continue;
                }
                if (top.next == 0 && row.kind == ir::structure_kind_t::optional)
                {
                    // Its presence, then its value only where both have one.
                    uint32_t presence = program->field_leaves.data[row.first_field + ir::OPTIONAL_PRESENCE];
                    *equal = base_left[presence] == base_right[presence];
                    if (base_left[presence] == 0 || !*equal)
                    {
                        open.count--;
                        continue;
                    }
                    top.next = row.field_count - 1; // its value alone, below
                    ir::type_t value = program->fields.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    uint32_t at = program->field_leaves.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    if (ir::is_structure(value))
                    {
                        kept = core::push(&open, {.type = value, .next = 0, .count = 0, .elements = false, .left = base_left + at, .right = base_right + at});
                        continue;
                    }
                    uint64_t bits[2] = {base_left[at], base_right[at]};
                    uint64_t result = 0;
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(value), ir::scalar_kind(value), {.data = bits, .count = 2}, &result)); // equality never traps
                    *equal = result != 0;
                    continue;
                }
                // A fixed array's elements in order, as its fields (005/06 R2): its one field's type, each at its index
                // times the element's leaves.
                bool fixed = row.kind == ir::structure_kind_t::fixed;
                if (top.next == (fixed ? row.length : row.field_count))
                {
                    open.count--;
                    continue;
                }
                uint32_t field = top.next++;
                ir::type_t field_type = program->fields.data[row.first_field + (fixed ? 0 : field)];
                uint32_t stride = ir::is_structure(field_type) ? ir::leaf_count(program, field_type) : 1;
                uint32_t at = fixed ? field * stride : program->field_leaves.data[row.first_field + field];
                if (ir::is_structure(field_type))
                {
                    kept = core::push(&open, {.type = field_type, .next = 0, .count = 0, .elements = false, .left = base_left + at, .right = base_right + at});
                    continue;
                }
                uint64_t bits[2] = {base_left[at], base_right[at]};
                uint64_t result = 0;
                PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(field_type), ir::scalar_kind(field_type), {.data = bits, .count = 2}, &result));
                *equal = result != 0;
            }
            core::destroy(&open);
            return kept;
        }

        static uint64_t _read(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::value_row_t &row = function.values.data[value._value];
            return row.kind == ir::value_kind_t::constant ? row.bits : machine->values.data[frame.base + value._value];
        }

        static ir::type_t _type(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            return machine->program->functions.data[frame.function].values.data[value._value].type;
        }

        // A slice's bound as its type's value (plans/005-data 06 R24): an integer of any type, read whole by its width
        // and signedness, never cut to 32 bits.
        static core::exact_integer_t _bound(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            ir::type_t type = _type(machine, frame, value);
            uint64_t bits = _read(machine, frame, value);
            uint32_t unused = 64 - ir::bit_width(type);
            if (ir::is_signed(type))
            {
                return core::exact_from_signed(static_cast<int64_t>(bits << unused) >> unused);
            }
            return core::exact_from_unsigned((bits << unused) >> unused);
        }

        // Whether a slice of `length` from `first` to `last` is in range (05's R20, 06's R24): 0 <= first <= end <=
        // length, each exact, the end one past `last` for `..=`; then its start and end.
        static bool _slice_within(const core::exact_integer_t &first, const core::exact_integer_t &last, bool inclusive, uint32_t length, uint32_t *start, uint32_t *end)
        {
            core::exact_integer_t past = last;
            if (inclusive)
            {
                PYCO_SCRIPT_UNUSED(core::add(last, core::exact_from_signed(1), &past));
            }
            if (core::compare(first, core::exact_from_signed(0)) < 0 || core::compare(first, past) > 0 || core::compare(past, core::exact_from_unsigned(length)) > 0)
            {
                return false;
            }
            *start = static_cast<uint32_t>(first.magnitude.low);
            *end = static_cast<uint32_t>(past.magnitude.low);
            return true;
        }

        static void _structures(const ir::program_t *program, uint32_t function, uint32_t *parameters, uint32_t *results);

        // A frame for `function`, its entry's parameters given `arguments`, its own slots' leaves zero, and its
        // parameters' and results' slots bound to `places`' leaves, the struct parameters' in order, then the results'.
        static bool _enter(_machine_t *machine, uint32_t function, const uint64_t *arguments, uint32_t count, uint32_t call, const uint64_t *places, uint32_t parameters)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &callee = program->functions.data[function];
            uint32_t struct_parameters = 0;
            uint32_t struct_results = 0;
            _structures(program, function, &struct_parameters, &struct_results);
            uint32_t base = machine->values.count;
            uint32_t bindings = machine->bindings.count;
            uint32_t leaves = machine->leaves.count;
            if (!core::resize(&machine->values, base + callee.values.count) || !core::resize(&machine->bindings, bindings + callee.slots.count))
            {
                return false;
            }
            for (uint32_t slot = 1; slot < callee.slots.count; slot++)
            {
                const ir::slot_t &row = callee.slots.data[slot];
                if (row.kind == ir::slot_kind_t::parameter || row.kind == ir::slot_kind_t::result)
                {
                    machine->bindings.data[bindings + slot] = places[row.kind == ir::slot_kind_t::parameter ? row.index : parameters + row.index];
                    continue;
                }
                // An inline function's captures, the caller's place a call through its value passes last (006/01 R6).
                if (row.kind == ir::slot_kind_t::captures)
                {
                    machine->bindings.data[bindings + slot] = places[parameters + struct_results];
                    continue;
                }
                if (row.kind == ir::slot_kind_t::element)
                {
                    machine->bindings.data[bindings + slot] = 0; // bound at its `element_reference`, before any access
                    continue;
                }
                machine->bindings.data[bindings + slot] = uint64_t{machine->leaves.count} << 1;
                if (!core::resize(&machine->leaves, machine->leaves.count + ir::leaf_count(program, row.type)))
                {
                    return false;
                }
            }
            const ir::block_t &entry = callee.blocks.data[0];
            for (uint32_t index = 0; index < count && index < entry.parameter_count; index++)
            {
                machine->values.data[base + entry.first_parameter + index] = arguments[index];
            }
            return core::push(&machine->frames, _frame_t{.function = function, .base = base, .block = 0, .instruction = entry.first_instruction, .call = call, .bindings = bindings, .leaves = leaves});
        }

        // Releases the strings of a frame's own slots (R3); its parameters' and results' are its caller's.
        static void _release_frame(const _machine_t *machine, const _frame_t &frame)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            for (uint32_t slot = 1; slot < function.slots.count; slot++)
            {
                const ir::slot_t &row = function.slots.data[slot];
                if (row.kind == ir::slot_kind_t::local || row.kind == ir::slot_kind_t::temporary)
                {
                    _release_all(machine, row.type, _place_of(machine, machine->bindings.data[frame.bindings + slot]));
                }
            }
        }

        // The struct parameters and results of a function's signature.
        static void _structures(const ir::program_t *program, uint32_t function, uint32_t *parameters, uint32_t *results)
        {
            const ir::signature_t &signature = program->functions.data[function].signature;
            const ir::type_t *types = program->types.data + signature.first_type;
            *parameters = 0;
            *results = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                *parameters += ir::is_structure(types[index]) ? 1 : 0;
            }
            for (uint32_t index = 0; index < signature.result_count - signature.write_back_count; index++)
            {
                *results += ir::is_structure(types[signature.parameter_count + index]) ? 1 : 0;
            }
        }

        // Takes the edge: its arguments read first, then written to its target's parameters, so a swap moves right.
        static bool _take(_machine_t *machine, _frame_t *frame, uint32_t edge)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            const ir::edge_t &row = function.edges.data[edge];
            const ir::block_t &target = function.blocks.data[row.target];
            core::clear(&machine->moved);
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                if (!core::push(&machine->moved, _read(machine, *frame, function.arguments.data[row.first_argument + index])))
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                machine->values.data[frame->base + target.first_parameter + index] = machine->moved.data[index];
            }
            frame->block = row.target;
            frame->instruction = target.first_instruction;
            return true;
        }

        static void _trapped(outcome_t *outcome, ir::trap_t trap, source::range_t range, uint32_t function)
        {
            outcome->trap = trap;
            outcome->range = range;
            outcome->function = function;
        }

        // An operation core's evaluator computes: its operands' kinds as its form reads them.
        static core::scalar_trap_t _evaluate(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint64_t *result)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::operation_info_t &info = ir::operation_info(row.opcode);
            const ir::value_t *operands = function.operands.data + row.first_operand;
            uint64_t bits[3] = {};
            for (uint32_t index = 0; index < row.operand_count && index < 3; index++)
            {
                bits[index] = _read(machine, frame, operands[index]);
            }
            ir::type_t first = _type(machine, frame, operands[0]);
            core::scalar_kind_t kind = ir::scalar_kind(first);
            core::scalar_kind_t other = kind;
            if (info.form == ir::form_t::shift)
            {
                other = ir::scalar_kind(_type(machine, frame, operands[1]));
            }
            else if (info.form == ir::form_t::conversion)
            {
                kind = ir::scalar_kind(function.values.data[row.first_result].type);
                other = ir::scalar_kind(first);
            }
            return core::evaluate(info.evaluation, kind, other, {.data = bits, .count = row.operand_count}, result);
        }

        // `string_append`, `string_join` and `string_slice` (005/05): the bytes made below R1's bound, or its trap,
        // read before the destination's string is released, since an operand may be it. False when the allocator
        // refused.
        static bool _string_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            uint64_t first = *_leaf(machine, *frame, row, 1);
            uint64_t second = form == ir::form_t::join ? *_leaf(machine, *frame, row, 2) : 0;
            if (form == ir::form_t::slice)
            {
                // In range when 0 <= start <= end <= length, the end one past `last` for `..=`, and each a boundary
                // (R20), an empty slice's too.
                uint32_t start = 0;
                uint32_t end = 0;
                if (!_slice_within(_bound(machine, *frame, operands[0]), _bound(machine, *frame, operands[1]), row.immediate == 1, _length(first), &start, &end))
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                if (_continues(first, static_cast<uint32_t>(start)) || _continues(first, static_cast<uint32_t>(end)))
                {
                    _trapped(outcome, ir::trap_t::string_boundary, row.range, frame->function);
                    return true;
                }
                uint32_t taken = static_cast<uint32_t>(end - start);
                uint64_t made = taken == 0 ? 0 : _new_string(machine, taken, taken);
                if (taken > 0 && made == 0)
                {
                    return false;
                }
                if (taken > 0)
                {
                    memcpy(_bytes(made), _bytes(first) + start, taken);
                }
                _release(machine, *destination);
                *destination = made;
                return true;
            }
            uint64_t left = form == ir::form_t::join ? first : *destination;
            uint64_t right = form == ir::form_t::join ? second : first;
            uint64_t length = uint64_t{_length(left)} + _length(right);
            if (length >= _STRING_LIMIT)
            {
                _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                return true;
            }
            if (length == 0 || (form == ir::form_t::append && _length(right) == 0))
            {
                if (form == ir::form_t::join)
                {
                    _release(machine, *destination);
                    *destination = 0;
                }
                return true;
            }
            // An append grows the destination in place when it holds the only count, doubling (R5); anything else
            // makes a new string.
            uint32_t right_length = _length(right);
            if (form == ir::form_t::append && left != 0 && _string(left)->count == 1)
            {
                _string_t *held = _string(left);
                if (held->capacity < length)
                {
                    uint32_t capacity = core::grown_capacity(held->capacity, length);
                    void *grown = core::reallocate(machine->allocator, held, sizeof(_string_t) + held->capacity, sizeof(_string_t) + capacity, alignof(_string_t));
                    if (grown == nullptr)
                    {
                        return false;
                    }
                    held = static_cast<_string_t *>(grown);
                    held->capacity = capacity;
                    // `text += text`: the piece was the destination's own string, now moved with it.
                    right = right == left ? reinterpret_cast<uintptr_t>(held) : right;
                    *destination = reinterpret_cast<uintptr_t>(held);
                }
                memcpy(reinterpret_cast<uint8_t *>(held + 1) + held->length, _bytes(right), right_length);
                held->length = static_cast<uint32_t>(length);
                return true;
            }
            uint32_t capacity = form == ir::form_t::append ? core::grown_capacity(0, length) : static_cast<uint32_t>(length);
            uint64_t made = _new_string(machine, static_cast<uint32_t>(length), capacity);
            if (made == 0)
            {
                return false;
            }
            if (_length(left) > 0)
            {
                memcpy(_bytes(made), _bytes(left), _length(left));
            }
            if (right_length > 0)
            {
                memcpy(_bytes(made) + _length(left), _bytes(right), right_length);
            }
            _release(machine, *destination);
            *destination = made;
            return true;
        }

        // A string's leaf's bytes.
        static core::string_view_t _view(uint64_t leaf)
        {
            return {.data = leaf == 0 ? nullptr : reinterpret_cast<const char *>(_bytes(leaf)), .length = _length(leaf)};
        }

        // `trim()` (005/05-2): the source's bytes between core's trim range, a new string, the destination's released
        // after, since the source may be it. False when the allocator refused. A fixed array's operation (005/06 R2):
        // its index compared in full against the length (R8), outside it `index_out_of_bounds`, then the element at the
        // index's leaves inline in the slot, a record's copied whole with its counts. Nothing is made, so nothing is
        // refused.
        static void _fixed_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint32_t fixed_access = form == ir::form_t::fixed_record_load ? 1 : 0;
            ir::type_t fixed = _access_type(machine, *frame, row, fixed_access);
            ir::type_t element = ir::fixed_element(program, fixed);
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
            if (form == ir::form_t::fixed_fill || form == ir::form_t::fixed_record_fill)
            {
                // Every element written whole, a record's counts retained before the old ones are released (R35).
                uint64_t *first = _leaf(machine, *frame, row, 0);
                uint64_t *from = form == ir::form_t::fixed_record_fill ? _leaf(machine, *frame, row, 1) : nullptr;
                for (uint64_t place = 0; place < ir::structure(program, fixed).length; place++)
                {
                    uint64_t *to = first + place * stride;
                    if (from == nullptr)
                    {
                        *to = _read(machine, *frame, operands[0]);
                        continue;
                    }
                    _retain_all(machine, element, from);
                    _release_all(machine, element, to);
                    memmove(to, from, sizeof(uint64_t) * stride);
                }
                return;
            }
            // An index's canonical bits as a uint64, so a negative one of a signed type is past every length.
            uint64_t index = _read(machine, *frame, operands[0]);
            if (index >= ir::structure(program, fixed).length)
            {
                _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                return;
            }
            uint64_t *at = _leaf(machine, *frame, row, fixed_access) + index * stride;
            switch (form)
            {
            case ir::form_t::fixed_load:
                machine->values.data[frame->base + row.first_result] = *at;
                return;
            case ir::form_t::fixed_store:
                *at = _read(machine, *frame, operands[1]);
                return;
            case ir::form_t::fixed_record_load:
            {
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _retain_all(machine, element, at);
                _release_all(machine, element, to);
                memmove(to, at, sizeof(uint64_t) * stride);
                return;
            }
            default: // fixed_record_store
            {
                uint64_t *from = _leaf(machine, *frame, row, 1);
                _retain_all(machine, element, from);
                _release_all(machine, element, at);
                memmove(at, from, sizeof(uint64_t) * stride);
                return;
            }
            }
        }

        // An array's operation (005/06): its trap decided first, an index's bounds or an empty pop (R16), then its
        // array made its own where it writes it (R5), then its work, a record's element copied whole with its counts.
        // False when the allocator refused. `sort`'s order (09): an integer's by its type, a float's by `<` with every
        // NaN after every number and equal to every other NaN and -0.0 equal to 0.0, a string's by its bytes.
        struct _order_t
        {
            ir::type_t element;
            bool string;
            _machine_t *machine; // AQ201: a string pair's shorter length counted at each comparison
        };

        static bool _sorts_before(const uint64_t &first, const uint64_t &second, void *user_data)
        {
            const _order_t *order = static_cast<const _order_t *>(user_data);
            if (order->string)
            {
                uint32_t shorter = _length(first) < _length(second) ? _length(first) : _length(second);
                return !order->machine->unpaid_spent && _pay(order->machine, unpaid_class_t::copied, shorter) && _order(first, second) < 0;
            }
            if (ir::is_float(order->element))
            {
                double a = 0;
                double b = 0;
                if (ir::bit_width(order->element) == 32)
                {
                    float narrow[2] = {};
                    uint32_t bits[2] = {static_cast<uint32_t>(first), static_cast<uint32_t>(second)};
                    memcpy(narrow, bits, sizeof(narrow));
                    a = static_cast<double>(narrow[0]);
                    b = static_cast<double>(narrow[1]);
                }
                else
                {
                    memcpy(&a, &first, sizeof(a));
                    memcpy(&b, &second, sizeof(b));
                }
                bool a_nan = a != a;
                bool b_nan = b != b;
                return !a_nan && (b_nan || a < b);
            }
            return ir::is_signed(order->element) ? static_cast<int64_t>(first) < static_cast<int64_t>(second) : first < second;
        }

        // Whether `element`s at `one` and `other` are equal, a record's walk spending the run's steps (R33). False when
        // refused; `*exhausted` set past the budget.
        static bool _elements_equal(_machine_t *machine, ir::type_t element, const uint64_t *one, const uint64_t *other, uint64_t *steps, uint64_t budget, bool *equal, bool *exhausted)
        {
            if (ir::is_structure(element))
            {
                return _equal_records(machine, element, one, other, steps, budget, equal, exhausted);
            }
            uint64_t bits[2] = {*one, *other};
            uint64_t result = 0;
            PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(element), ir::scalar_kind(element), {.data = bits, .count = 2}, &result)); // equality never traps
            *equal = result != 0;
            return true;
        }

        // The elements a method over a whole collection reads or writes (09, plans/008-speed 06 V7): a dynamic array's,
        // a fixed array's, or a span's where they stand.
        struct _whole_t
        {
            ir::type_t element;
            uint32_t stride; // an element's leaves
            uint64_t length;
            uint64_t *at; // the collection's own leaves
            uint64_t *elements;
            bool dynamic;
        };

        static _whole_t _whole_of(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row)
        {
            const ir::program_t *program = machine->program;
            const uint32_t access = row.opcode != ir::opcode_t::array_fill && row.access_count == 2 ? 1 : 0;
            const ir::type_t type = _access_type(machine, frame, row, access);
            const bool fixed = ir::is_fixed(program, type);
            const bool span = ir::is_span(program, type);
            uint64_t *at = _leaf(machine, frame, row, access);
            const ir::type_t element = fixed ? ir::fixed_element(program, type) : span ? ir::span_element(program, type) : ir::array_element(program, type);
            const uint64_t length = fixed ? ir::structure(program, type).length : span ? at[1] : _array_length(*at);
            return {.element = element,
                    .stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1,
                    .length = length,
                    .at = at,
                    .elements = length == 0 ? nullptr : fixed ? at : span ? _span_elements(machine, at) : _elements(_array(*at)),
                    .dynamic = !fixed && !span};
        }

        // 09's other methods (005/06-2c), on a dynamic array or, for the five it has, a fixed array: each decides its
        // trap first (an index's bounds, `insert`'s up to the length; a negative count; the budget, `sort`'s count
        // charged before it starts, `contains`' and `index_of`'s a step a pair), then a writing one makes its array its
        // own. A record's counts move with it, a copy retaining what it writes. False when the allocator refused.
        // AQ201: the bytes a form's work moves or walks unpaid, by `unpaid_of`'s formula, read before the form runs,
        // at its upper bound. A record compare's and a string sort's are counted in their walks instead, piece by
        // piece, each before its piece, since their bound is the walk itself.
        // AQ204: `*counted` the counted leaves' bytes its retains and releases walk (`_retain_all`, `_release_all`), at
        // their upper bound: a copy's source retained and its destination released, so twice its type's.
        static uint64_t _unpaid_bytes(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, unpaid_class_t *kind, uint64_t *counted)
        {
            *kind = unpaid_class_t::copied;
            *counted = 0;
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame.function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::form_t form = ir::operation_info(row.opcode).form;
            constexpr uint64_t LEAF = sizeof(uint64_t);
            switch (unpaid_of(form))
            {
            case unpaid_t::leaves:
            {
                // An interface value's held value copied into its block and retained (006/02 R2), a scalar one leaf.
                if (form == ir::form_t::interface_make)
                {
                    ir::type_t held = program->method_tables.data[row.immediate].held;
                    *counted = ir::is_structure(held) ? LEAF * _strings_of(machine, held).count : 0;
                    return ir::is_structure(held) ? LEAF * ir::leaf_count(program, held) : LEAF;
                }
                // A case's enum made or its payload unpacked, a constant's type, a record element's, or the access's.
                ir::type_t type = form == ir::form_t::copy_constant ? program->constants.data[row.immediate].type : _access_type(machine, frame, row, 0);
                if (form == ir::form_t::array_record_store || form == ir::form_t::array_record_push || form == ir::form_t::fixed_record_store)
                {
                    type = _access_type(machine, frame, row, 1);
                }
                *counted = 2 * LEAF * _strings_of(machine, type).count;
                return LEAF * ir::leaf_count(program, type);
            }
            case unpaid_t::fill:
            {
                ir::type_t fixed = _access_type(machine, frame, row, 0);
                ir::type_t element = ir::fixed_element(program, fixed);
                *counted = 2 * LEAF * _strings_of(machine, fixed).count; // each element retained, the old released
                return LEAF * uint64_t{ir::structure(program, fixed).length} * (ir::is_structure(element) ? ir::leaf_count(program, element) : 1);
            }
            case unpaid_t::search:
            {
                // `contains` and `find` the text and the pattern, the two-way search's bound; `starts_with` and
                // `ends_with` the pattern; `trim` the text; an ordering the shorter.
                uint32_t texts = form == ir::form_t::find ? 1 : 0;
                uint32_t text = _length(*_leaf(machine, frame, row, texts));
                if (form == ir::form_t::trim)
                {
                    *kind = unpaid_class_t::searched;
                    return _length(*_leaf(machine, frame, row, 1));
                }
                uint32_t pattern = _length(*_leaf(machine, frame, row, texts + 1));
                if (row.opcode == ir::opcode_t::string_contains || form == ir::form_t::find)
                {
                    *kind = unpaid_class_t::searched;
                    return uint64_t{text} + pattern;
                }
                if (row.opcode == ir::opcode_t::string_starts_with || row.opcode == ir::opcode_t::string_ends_with)
                {
                    return pattern;
                }
                return text < pattern ? text : pattern;
            }
            case unpaid_t::method:
            {
                ir::opcode_t opcode = row.opcode;
                if (ir::is_whole_method(opcode))
                {
                    // Each element read, or written and what it held released, the value retained for it.
                    const _whole_t whole = _whole_of(machine, frame, row);
                    const bool fills = opcode == ir::opcode_t::array_fill;
                    *kind = fills ? *kind : unpaid_class_t::walked;
                    *counted = fills && ir::is_structure(whole.element) ? 2 * whole.length * LEAF * _strings_of(machine, whole.element).count : 0;
                    return whole.length * LEAF * whole.stride;
                }
                bool destination = opcode == ir::opcode_t::array_last || opcode == ir::opcode_t::array_index_of || opcode == ir::opcode_t::array_reversed || (opcode == ir::opcode_t::array_remove && row.access_count == 2);
                ir::type_t type = _access_type(machine, frame, row, destination ? 1 : 0);
                bool fixed = ir::is_fixed(program, type);
                ir::type_t element = fixed ? ir::fixed_element(program, type) : ir::array_element(program, type);
                uint64_t stride = LEAF * (ir::is_structure(element) ? ir::leaf_count(program, element) : 1);
                uint64_t element_counted = LEAF * (ir::is_structure(element) ? _strings_of(machine, element).count : 0);
                uint64_t word = fixed ? 0 : *_leaf(machine, frame, row, destination ? 1 : 0);
                uint64_t length = fixed ? ir::structure(program, type).length : _array_length(word);
                uint64_t index = row.operand_count > 0 ? _read(machine, frame, operands[0]) : 0;
                switch (opcode)
                {
                case ir::opcode_t::array_insert:
                    *counted = element_counted; // the element inserted, retained
                    return index <= length ? (length - index) * stride : 0;
                case ir::opcode_t::array_remove:
                    *counted = element_counted; // the destination's old value released
                    return index < length ? (length - index - 1) * stride + (ir::is_structure(element) ? stride : 0) : 0;
                case ir::opcode_t::array_clear:
                    // Its own storage's elements released, the `counted` class's (AQ204); nothing else walked.
                    *counted = word != 0 && _array(word)->count == 1 && _array(word)->owner == nullptr ? length * element_counted : 0;
                    return 0;
                case ir::opcode_t::array_last:
                    *counted = 2 * element_counted;
                    return stride;
                case ir::opcode_t::array_swap:
                    return 2 * stride;
                case ir::opcode_t::array_reversed:
                    *counted = 2 * length * element_counted; // each element retained, the destination's released
                    return fixed ? length * stride : 0; // a dynamic array's is an allocation
                case ir::opcode_t::array_contains:
                case ir::opcode_t::array_index_of:
                    *kind = unpaid_class_t::walked;
                    return fixed && !ir::is_structure(element) ? length * stride : 0; // records counted in their walk
                default: // sort's steps, a string pair's bytes in its comparisons; reserve an allocation
                    return 0;
                }
            }
            case unpaid_t::map:
                return 0; // `_map_unpaid`'s classes, paid beside this
            case unpaid_t::frame:
            {
                // The slots a call's callee makes, or a returning function releases; a call through a function value's
                // callee its value's (006/01 R14).
                // A member call's its table's function for the member (006/02 R6), the empty value's none.
                const uint64_t *interface_value = form == ir::form_t::member_call ? _leaf(machine, frame, row, 0) : nullptr;
                if (interface_value != nullptr && interface_value[0] == 0)
                {
                    return 0;
                }
                const ir::function_t &which = form == ir::form_t::call            ? program->functions.data[row.immediate]
                                              : form == ir::form_t::call_indirect ? program->functions.data[static_cast<uint32_t>(*_leaf(machine, frame, row, 0))]
                                              : form == ir::form_t::member_call
                                                  ? program->functions.data[program->method_table_functions.data[program->method_tables.data[interface_value[1] - 1].first_function + row.immediate]]
                                                  : function;
                uint64_t leaves = 0;
                uint64_t released = 0;
                for (uint32_t slot = 1; slot < which.slots.count; slot++)
                {
                    ir::slot_kind_t slot_kind = which.slots.data[slot].kind;
                    bool own = slot_kind == ir::slot_kind_t::local || slot_kind == ir::slot_kind_t::temporary;
                    leaves += own ? ir::leaf_count(program, which.slots.data[slot].type) : 0;
                    released += own ? _strings_of(machine, which.slots.data[slot].type).count : 0;
                }
                *counted = form == ir::form_t::return_values ? LEAF * released : 0; // a return releases its slots
                // A `mutable` member's shared block copied before its call, its held value's counted leaves retained
                // (006/02 R6).
                if (row.opcode == ir::opcode_t::member_call_mutable && _block(interface_value[0])->count != 1)
                {
                    const _block_t *block = _block(interface_value[0]);
                    leaves += block->stride;
                    *counted += ir::is_structure(block->held) ? LEAF * _strings_of(machine, block->held).count : 0;
                }
                return LEAF * leaves;
            }
            case unpaid_t::compare:
                // A string search or ordering by its lengths; a record's walk counted as it goes.
                if (row.opcode == ir::opcode_t::equal_structures || row.opcode == ir::opcode_t::not_equal_structures)
                {
                    return 0;
                }
                {
                    uint32_t text = _length(*_leaf(machine, frame, row, 0));
                    uint32_t pattern = _length(*_leaf(machine, frame, row, 1));
                    if (row.opcode == ir::opcode_t::string_contains)
                    {
                        *kind = unpaid_class_t::searched;
                        return uint64_t{text} + pattern;
                    }
                    if (row.opcode == ir::opcode_t::string_starts_with || row.opcode == ir::opcode_t::string_ends_with)
                    {
                        return pattern;
                    }
                    return text < pattern ? text : pattern;
                }
            case unpaid_t::allocation:
                // A parser allocates nothing and scans its text (10-2), as `trim` does; the rest pay by their bytes.
                if (form == ir::form_t::strings_call && (row.immediate == static_cast<uint32_t>(core::strings_function_t::parse_int) || row.immediate == static_cast<uint32_t>(core::strings_function_t::parse_float)))
                {
                    uint64_t scanned = _length(*_leaf(machine, frame, row, 1));
                    *kind = unpaid_class_t::searched;
                    return scanned;
                }
                return 0;
            case unpaid_t::unlisted:
            case unpaid_t::constant:
            case unpaid_t::step:
                return 0;
            }
            return 0;
        }

        // A map's operation's unpaid work (plans/005-data 07 R13), by the VM's work and at its bound, in R13's classes
        // and `copied` and `counted`, before it runs (AQ201): a key's strings' bytes hashed and every live key's leaves
        // probed for a search; a copy on write's entries and their counted leaves; an insert's entry appended and its
        // share of the index's growth, two slots, and a replaced value; a removal's later entries moved, at most all of
        // them, and its value moved out; a value or a part copied out; the keys or the values copied; and the counted
        // leaves each retain and release walks. Each class's bytes into `bytes`, by unpaid_class_t.
        static void _map_unpaid(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint64_t *bytes)
        {
            const ir::program_t *program = machine->program;
            constexpr uint64_t LEAF = sizeof(uint64_t);
            ir::opcode_t opcode = row.opcode;
            bool destination = opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_keys || opcode == ir::opcode_t::map_values ||
                               ((opcode == ir::opcode_t::map_key_at || opcode == ir::opcode_t::map_value_at) && row.access_count == 2);
            uint32_t map_access = destination ? 1 : 0;
            ir::type_t type = _access_type(machine, frame, row, map_access);
            ir::type_t key = ir::map_key(program, type);
            ir::type_t value = ir::map_value(program, type);
            uint64_t key_leaves = LEAF * (ir::is_structure(key) ? ir::leaf_count(program, key) : 1);
            uint64_t value_leaves = LEAF * (ir::is_structure(value) ? ir::leaf_count(program, value) : 1);
            uint64_t key_counted = LEAF * (ir::is_structure(key) ? _strings_of(machine, key).count : 0);
            uint64_t value_counted = LEAF * (ir::is_structure(value) ? _strings_of(machine, value).count : 0);
            uint64_t word = *_leaf(const_cast<_machine_t *>(machine), frame, row, map_access);
            uint64_t length = _map_length(word);
            bool shared = word != 0 && _map(word)->count != 1;
            bool search = opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_contains || opcode == ir::opcode_t::map_insert || opcode == ir::opcode_t::map_find;
            if (search && ir::is_structure(key))
            {
                // Its strings' bytes, each a counted leaf of the key's slot that is a string.
                const uint64_t *leaves = _leaf(const_cast<_machine_t *>(machine), frame, row, map_access + 1);
                core::view_t<const uint32_t> counted = _strings_of(machine, key);
                for (uint32_t index = 0; index < counted.count; index++)
                {
                    if (_counted_kind(counted.data[index]) == _COUNTED_STRING)
                    {
                        bytes[static_cast<uint32_t>(unpaid_class_t::hashed)] += _length(leaves[_counted_leaf(counted.data[index])]);
                    }
                }
            }
            bytes[static_cast<uint32_t>(unpaid_class_t::probed)] += search ? length * key_leaves : 0;
            uint64_t &copied = bytes[static_cast<uint32_t>(unpaid_class_t::copied)];
            uint64_t &rebuilt = bytes[static_cast<uint32_t>(unpaid_class_t::rebuilt)];
            uint64_t &counted = bytes[static_cast<uint32_t>(unpaid_class_t::counted)];
            bool owning = opcode == ir::opcode_t::map_insert || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_own || opcode == ir::opcode_t::map_value_store;
            if (owning && shared)
            {
                copied += length * (key_leaves + value_leaves);
                counted += length * (key_counted + value_counted);
                // A program's map is seeded 0 and its copy the run's seed, so the VM hashes each key again (AQ248):
                // their strings paid, whatever the run's seed, which the oracle does not hold.
                core::view_t<const uint32_t> strings = ir::is_structure(key) && _map(word)->count == _PROGRAMS ? _strings_of(machine, key) : core::view_t<const uint32_t>{};
                for (uint64_t entry = 0; entry < length && strings.count > 0; entry++)
                {
                    const uint64_t *leaves = _map_entry(_map(word), static_cast<uint32_t>(entry));
                    for (uint32_t index = 0; index < strings.count; index++)
                    {
                        if (_counted_kind(strings.data[index]) == _COUNTED_STRING)
                        {
                            bytes[static_cast<uint32_t>(unpaid_class_t::hashed)] += _length(leaves[_counted_leaf(strings.data[index])]);
                        }
                    }
                }
            }
            switch (opcode)
            {
            case ir::opcode_t::map_lookup:
                copied += value_leaves;
                counted += 2 * value_counted;
                break;
            case ir::opcode_t::map_insert:
                copied += value_leaves;
                rebuilt += key_leaves + value_leaves + 2 * LEAF;
                counted += key_counted + 2 * value_counted;
                break;
            case ir::opcode_t::map_remove:
                copied += value_leaves;
                rebuilt += length * (key_leaves + value_leaves);
                counted += key_counted + value_counted;
                break;
            case ir::opcode_t::map_clear:
                counted += word != 0 && !shared ? length * (key_counted + value_counted) : 0;
                break;
            case ir::opcode_t::map_value_store:
                copied += value_leaves; // a scalar value (R7)
                break;
            case ir::opcode_t::map_keys:
            case ir::opcode_t::map_values:
                copied += length * (opcode == ir::opcode_t::map_keys ? key_leaves : value_leaves);
                counted += length * (opcode == ir::opcode_t::map_keys ? key_counted : value_counted);
                break;
            case ir::opcode_t::map_key_at:
            case ir::opcode_t::map_value_at:
                copied += destination ? (opcode == ir::opcode_t::map_key_at ? key_leaves : value_leaves) : 0;
                counted += destination ? 2 * (opcode == ir::opcode_t::map_key_at ? key_counted : value_counted) : 0;
                break;
            default:
                break;
            }
        }

        // A map's operation (005/07, operations.inc): a lookup, an insert or replace, a removal, `contains`, `clear`,
        // `keys()`, `values()`, and a by-value loop's next live entry, key and value. A writing one makes its map its
        // own first (R8), so a shared map is copied once; past R1's key limit it traps with `out_of_memory`, the map as
        // it was. The oracle's entries are its live ones, so a position is an entry's index among them.
        static bool _map_call(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::opcode_t opcode = row.opcode;
            bool destination = opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_keys || opcode == ir::opcode_t::map_values ||
                               ((opcode == ir::opcode_t::map_key_at || opcode == ir::opcode_t::map_value_at) && row.access_count == 2);
            uint32_t map_access = destination ? 1 : 0;
            ir::type_t type = _access_type(machine, *frame, row, map_access);
            ir::type_t key_type = ir::map_key(program, type);
            ir::type_t value_type = ir::map_value(program, type);
            bool key_record = ir::is_structure(key_type);
            bool value_record = ir::is_structure(value_type);
            uint32_t key_stride = _stride_of(machine, key_type);
            uint32_t value_stride = _stride_of(machine, value_type);
            uint64_t *at = _leaf(machine, *frame, row, map_access);
            uint32_t length = _map_length(*at);
            uint32_t access = map_access + 1;
            uint32_t operand = 0;
            // The key, for the operations that take one: a record's slot, or a scalar's value read into `key_bits`.
            uint64_t key_bits = 0;
            const uint64_t *key = nullptr;
            if (opcode == ir::opcode_t::map_lookup || opcode == ir::opcode_t::map_remove || opcode == ir::opcode_t::map_contains || opcode == ir::opcode_t::map_insert || opcode == ir::opcode_t::map_find)
            {
                if (key_record)
                {
                    key = _leaf(machine, *frame, row, access++);
                }
                else
                {
                    key_bits = _read(machine, *frame, operands[operand++]);
                    key = &key_bits;
                }
            }
            uint32_t found = key != nullptr && length > 0 ? _map_find(machine, _map(*at), key) : UINT32_MAX;
            switch (opcode)
            {
            case ir::opcode_t::map_contains:
                machine->values.data[frame->base + row.first_result] = found != UINT32_MAX ? 1 : 0;
                return true;
            case ir::opcode_t::map_find:
                // The key's live position, or -1 (R20): the oracle's entries are all live, a position each.
                machine->values.data[frame->base + row.first_result] = found != UINT32_MAX ? found : static_cast<uint64_t>(int64_t{-1});
                return true;
            case ir::opcode_t::map_lookup:
            {
                // The `?V` written whole: its value's leaves, then its presence (005/04 R5).
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                uint64_t *to = _leaf(machine, *frame, row, 0);
                uint32_t leaves = ir::leaf_count(program, optional);
                const uint64_t *value = found != UINT32_MAX ? _map_entry(_map(*at), found) + key_stride : nullptr;
                if (value != nullptr && value_record)
                {
                    _retain_all(machine, value_type, value);
                }
                _release_all(machine, optional, to);
                memset(to, 0, sizeof(uint64_t) * leaves);
                if (value != nullptr)
                {
                    memcpy(to, value, sizeof(uint64_t) * value_stride);
                    to[leaves - 1] = 1;
                }
                return true;
            }
            case ir::opcode_t::map_next:
            {
                // The first live entry at or after the position, or -1: the oracle's entries are all live.
                int64_t position = static_cast<int32_t>(_read(machine, *frame, operands[0]));
                int64_t next = position >= 0 && position < length ? position : -1;
                machine->values.data[frame->base + row.first_result] = static_cast<uint64_t>(next);
                return true;
            }
            case ir::opcode_t::map_key_at:
            case ir::opcode_t::map_value_at:
            {
                bool is_key = opcode == ir::opcode_t::map_key_at;
                // A position naming no live entry, which `map_next` never gives but the verifier can't rule out, traps.
                int64_t position = static_cast<int32_t>(_read(machine, *frame, operands[0]));
                if (position < 0 || position >= length)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                const uint64_t *part = _map_entry(_map(*at), static_cast<uint32_t>(position)) + (is_key ? 0 : key_stride);
                ir::type_t part_type = is_key ? key_type : value_type;
                if (!ir::is_structure(part_type))
                {
                    machine->values.data[frame->base + row.first_result] = part[0];
                    return true;
                }
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _retain_all(machine, part_type, part);
                _release_all(machine, part_type, to);
                memcpy(to, part, sizeof(uint64_t) * (is_key ? key_stride : value_stride));
                return true;
            }
            case ir::opcode_t::map_keys:
            case ir::opcode_t::map_values:
            {
                // A new array of the keys or the values in order, each counted one retained.
                bool is_key = opcode == ir::opcode_t::map_keys;
                ir::type_t part_type = is_key ? key_type : value_type;
                uint32_t stride = is_key ? key_stride : value_stride;
                uint64_t made = 0;
                if (length > 0)
                {
                    made = _new_array(machine, part_type, length, length);
                    if (made == 0)
                    {
                        return false;
                    }
                    for (uint32_t entry = 0; entry < length; entry++)
                    {
                        uint64_t *to = _elements(_array(made)) + uint64_t{entry} * stride;
                        memcpy(to, _map_entry(_map(*at), entry) + (is_key ? 0 : key_stride), sizeof(uint64_t) * stride);
                        if (ir::is_structure(part_type))
                        {
                            _retain_all(machine, part_type, to);
                        }
                    }
                }
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _release_array(machine, *to);
                *to = made;
                return true;
            }
            case ir::opcode_t::map_clear:
                if (*at != 0 && _map(*at)->count != 1)
                {
                    // Shared storage let go of; its own emptied in place, its room kept (09).
                    _release_map(machine, *at);
                    *at = 0;
                    return true;
                }
                if (*at != 0)
                {
                    _map_t *map = _map(*at);
                    for (uint32_t entry = 0; entry < map->length; entry++)
                    {
                        if (key_record)
                        {
                            _release_all(machine, key_type, _map_entry(map, entry));
                        }
                        if (value_record)
                        {
                            _release_all(machine, value_type, _map_entry(map, entry) + key_stride);
                        }
                    }
                    map->length = 0;
                    _map_reindex(machine, map);
                }
                return true;
            case ir::opcode_t::map_own:
            case ir::opcode_t::map_value_store:
            {
                // A reference loop's (R7): the map made its own, a shared one copied, an empty one left so; then a
                // store's live position checked, outside the entries `index_out_of_bounds`, and its value replaced.
                if (*at != 0 && _map(*at)->count != 1)
                {
                    bool limited = false;
                    if (_own_map(machine, at, key_type, value_type, length, &limited) == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                            return true;
                        }
                        return false;
                    }
                }
                if (opcode == ir::opcode_t::map_own)
                {
                    return true;
                }
                uint64_t position = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(_read(machine, *frame, operands[0]))));
                if (position >= _map_length(*at))
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                _map_entry(_map(*at), static_cast<uint32_t>(position))[key_stride] = _read(machine, *frame, operands[1]);
                return true;
            }
            default:
                break;
            }
            // The writing ones, `insert` and `remove`: a removal of an absent key changes nothing.
            if (opcode == ir::opcode_t::map_remove && found == UINT32_MAX)
            {
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _release_all(machine, optional, to);
                memset(to, 0, sizeof(uint64_t) * ir::leaf_count(program, optional));
                return true;
            }
            bool limited = false;
            uint64_t room = opcode == ir::opcode_t::map_insert && found == UINT32_MAX ? uint64_t{length} + 1 : length;
            _map_t *own = _own_map(machine, at, key_type, value_type, room, &limited);
            if (own == nullptr)
            {
                if (limited)
                {
                    _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                    return true;
                }
                return false;
            }
            if (opcode == ir::opcode_t::map_remove)
            {
                // Its value moved out to the `?V`, its key released, the later entries moved down.
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                uint64_t *to = _leaf(machine, *frame, row, 0);
                uint32_t leaves = ir::leaf_count(program, optional);
                uint64_t *entry = _map_entry(own, found);
                _release_all(machine, optional, to);
                memset(to, 0, sizeof(uint64_t) * leaves);
                memcpy(to, entry + key_stride, sizeof(uint64_t) * value_stride);
                to[leaves - 1] = 1;
                if (key_record)
                {
                    _release_all(machine, key_type, entry);
                }
                memmove(entry, entry + key_stride + value_stride, sizeof(uint64_t) * uint64_t{own->length - found - 1} * (key_stride + value_stride));
                own->length--;
                _map_reindex(machine, own);
                return true;
            }
            // An insert: the value, then a present key's value replaced in its place or a new entry appended.
            const uint64_t *value = nullptr;
            uint64_t value_bits = 0;
            if (value_record)
            {
                value = _leaf(machine, *frame, row, access++);
            }
            else
            {
                value_bits = _read(machine, *frame, operands[operand++]);
                value = &value_bits;
            }
            if (value_record)
            {
                _retain_all(machine, value_type, value);
            }
            if (found != UINT32_MAX)
            {
                uint64_t *old = _map_entry(own, found) + key_stride;
                if (value_record)
                {
                    _release_all(machine, value_type, old);
                }
                memcpy(old, value, sizeof(uint64_t) * value_stride);
                return true;
            }
            uint64_t *entry = _map_entry(own, own->length);
            memcpy(entry, key, sizeof(uint64_t) * key_stride);
            memcpy(entry + key_stride, value, sizeof(uint64_t) * value_stride);
            if (key_record)
            {
                _retain_all(machine, key_type, key);
            }
            own->length++;
            uint32_t mask = own->slots - 1;
            uint32_t slot = static_cast<uint32_t>(_key_hash(machine, key_type, entry)) & mask;
            while (_map_index(own)[slot] != 0)
            {
                slot = (slot + 1) & mask;
            }
            _map_index(own)[slot] = own->length;
            return true;
        }

        // `sort_by`'s order (006/01 R13): two indexes by their keys, compared as `sort` compares them, by core's one
        // routine; then the elements moved by it, through a scratch copy, their counts with them.
        struct _key_order_t
        {
            _order_t order;
            const uint64_t *keys;
        };

        static bool _key_before(uint32_t first, uint32_t second, void *user_data)
        {
            _key_order_t *by = static_cast<_key_order_t *>(user_data);
            return _sorts_before(by->keys[first], by->keys[second], &by->order);
        }

        static bool _sort_by_keys(_machine_t *machine, uint64_t *elements, uint32_t length, uint32_t stride, _key_order_t *by)
        {
            core::array_t<uint32_t> order = {.allocator = machine->allocator};
            core::array_t<uint64_t> moved = {.allocator = machine->allocator};
            bool kept = core::resize(&order, length) && core::resize(&moved, length * stride) && core::stable_order(order.data, length, _key_before, by, machine->allocator) && !machine->unpaid_spent;
            for (uint32_t index = 0; index < length && kept; index++)
            {
                memcpy(moved.data + uint64_t{index} * stride, elements + uint64_t{order.data[index]} * stride, sizeof(uint64_t) * stride);
            }
            if (kept && length > 0)
            {
                memcpy(elements, moved.data, sizeof(uint64_t) * length * stride);
            }
            core::destroy(&order);
            core::destroy(&moved);
            return kept;
        }

        // `sum`, `min`, `max` and `fill`, each the loop that 09 says it is: a scalar's operation for each element, and
        // for each component of one, in their order. False when refused.
        static bool _whole_method(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            _whole_t whole = _whole_of(machine, *frame, row);
            const bool record = ir::is_structure(whole.element);
            if (row.opcode == ir::opcode_t::array_fill)
            {
                if (whole.dynamic && whole.length > 0)
                {
                    bool limited = false;
                    _array_t *own = _own_array(machine, whole.at, whole.element, whole.length, &limited);
                    if (own == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                        }
                        return limited;
                    }
                    whole.elements = _elements(own);
                }
                const uint64_t scalar = record ? 0 : _read(machine, *frame, function.operands.data[row.first_operand]);
                const uint64_t *from = record ? _leaf(machine, *frame, row, 1) : &scalar;
                for (uint64_t index = 0; index < whole.length; index++)
                {
                    uint64_t *to = whole.elements + index * whole.stride;
                    if (record)
                    {
                        _retain_all(machine, whole.element, from);
                        _release_all(machine, whole.element, to);
                    }
                    memcpy(to, from, sizeof(uint64_t) * whole.stride);
                }
                return true;
            }
            const bool sums = row.opcode == ir::opcode_t::array_sum;
            const core::operation_t operation = sums ? core::operation_t::add : row.opcode == ir::opcode_t::array_least ? core::operation_t::minimum : core::operation_t::maximum;
            const ir::type_t component = !record ? whole.element : ir::is_vector(program, whole.element) ? ir::vector_component(program, whole.element) : ir::TYPE_FLOAT32;
            const core::scalar_kind_t kind = ir::scalar_kind(component);
            uint64_t made[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            for (uint64_t index = 0; index < whole.length; index++)
            {
                for (uint32_t leaf = 0; leaf < whole.stride; leaf++)
                {
                    const uint64_t bits[2] = {made[leaf], whole.elements[index * whole.stride + leaf]};
                    if (!sums && index == 0)
                    {
                        made[leaf] = bits[1];
                    }
                    else if (core::evaluate(operation, kind, kind, {.data = bits, .count = 2}, &made[leaf]) != core::scalar_trap_t::none)
                    {
                        _trapped(outcome, ir::trap_t::integer_overflow, row.range, frame->function);
                        return true;
                    }
                }
            }
            if (sums && !record)
            {
                machine->values.data[frame->base + row.first_result] = made[0];
                return true;
            }
            uint64_t *to = _leaf(machine, *frame, row, 0);
            memcpy(to, made, sizeof(uint64_t) * whole.stride);
            if (!sums)
            {
                to[whole.stride] = whole.length > 0 ? 1 : 0; // a `?T`'s presence, after its value (005/04 R5)
            }
            return true;
        }

        static bool _array_call(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome, uint64_t budget)
        {
            if (ir::is_whole_method(row.opcode))
            {
                return _whole_method(machine, frame, row, outcome);
            }
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::opcode_t opcode = row.opcode;
            bool destination = opcode == ir::opcode_t::array_last || opcode == ir::opcode_t::array_index_of || opcode == ir::opcode_t::array_reversed || (opcode == ir::opcode_t::array_remove && row.access_count == 2);
            uint32_t array_access = destination ? 1 : 0;
            ir::type_t type = _access_type(machine, *frame, row, array_access);
            bool fixed = ir::is_fixed(program, type);
            ir::type_t element = fixed ? ir::fixed_element(program, type) : ir::array_element(program, type);
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
            uint64_t *at = _leaf(machine, *frame, row, array_access);
            uint32_t length = fixed ? ir::structure(program, type).length : _array_length(*at);
            uint64_t *elements = fixed ? at : (length > 0 ? _elements(_array(*at)) : nullptr);
            if (opcode == ir::opcode_t::array_contains || opcode == ir::opcode_t::array_index_of)
            {
                bool record = ir::is_structure(element);
                const uint64_t *value = record ? _leaf(machine, *frame, row, opcode == ir::opcode_t::array_contains ? 1 : 2) : nullptr;
                uint64_t scalar = record ? 0 : _read(machine, *frame, operands[0]);
                uint32_t found = length;
                for (uint32_t index = 0; index < length; index++)
                {
                    bool equal = false;
                    // A dynamic array's own pairs one step each; a fixed array's nothing, as a struct's fields (R33).
                    bool exhausted = !fixed && ++outcome->steps > budget;
                    if (!exhausted && !_elements_equal(machine, element, elements + uint64_t{index} * stride, record ? value : &scalar, &outcome->steps, budget, &equal, &exhausted))
                    {
                        return false;
                    }
                    if (exhausted)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                        return true;
                    }
                    if (equal)
                    {
                        found = index;
                        break;
                    }
                }
                if (opcode == ir::opcode_t::array_contains)
                {
                    machine->values.data[frame->base + row.first_result] = found < length ? 1 : 0;
                    return true;
                }
                uint64_t *to = _leaf(machine, *frame, row, 0);
                to[0] = found < length ? found : 0; // `?int32`: its value, then its presence (005/04 R5)
                to[1] = found < length ? 1 : 0;
                return true;
            }
            if (opcode == ir::opcode_t::array_last)
            {
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                uint64_t *to = _leaf(machine, *frame, row, 0);
                uint32_t leaves = ir::leaf_count(program, optional);
                if (length > 0)
                {
                    _retain_all(machine, element, elements + uint64_t{length - 1} * stride);
                }
                _release_all(machine, optional, to);
                memset(to, 0, sizeof(uint64_t) * leaves);
                if (length > 0)
                {
                    memcpy(to, elements + uint64_t{length - 1} * stride, sizeof(uint64_t) * stride);
                    to[leaves - 1] = 1;
                }
                return true;
            }
            if (opcode == ir::opcode_t::array_reversed)
            {
                uint64_t *to = _leaf(machine, *frame, row, 0);
                if (fixed)
                {
                    // Through a scratch copy, since the destination may be the source.
                    core::array_t<uint64_t> copy = {.allocator = machine->allocator};
                    if (!core::resize(&copy, length * stride))
                    {
                        return false;
                    }
                    for (uint32_t index = 0; index < length; index++)
                    {
                        memcpy(copy.data + uint64_t{index} * stride, elements + uint64_t{length - 1 - index} * stride, sizeof(uint64_t) * stride);
                        _retain_all(machine, element, copy.data + uint64_t{index} * stride);
                    }
                    _release_all(machine, type, to);
                    memcpy(to, copy.data, sizeof(uint64_t) * length * stride);
                    core::destroy(&copy);
                    return true;
                }
                uint64_t made = 0;
                if (length > 0)
                {
                    made = _new_array(machine, element, length, length);
                    if (made == 0)
                    {
                        return false;
                    }
                    uint64_t *made_elements = _elements(_array(made));
                    for (uint32_t index = 0; index < length; index++)
                    {
                        memcpy(made_elements + uint64_t{index} * stride, elements + uint64_t{length - 1 - index} * stride, sizeof(uint64_t) * stride);
                        _retain_all(machine, element, made_elements + uint64_t{index} * stride);
                    }
                }
                _release_array(machine, *to);
                *to = made;
                return true;
            }
            // The writing ones: each trap first.
            uint64_t index = row.operand_count > 0 ? _read(machine, *frame, operands[0]) : 0;
            uint64_t room = length;
            switch (opcode)
            {
            case ir::opcode_t::array_insert:
                // An index's canonical bits as a uint64, so a negative one of a signed type is past every length.
                if (index > length)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                room = uint64_t{length} + 1;
                break;
            case ir::opcode_t::array_remove:
                if (index >= length)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                break;
            case ir::opcode_t::array_swap:
                if (index >= length || _read(machine, *frame, operands[1]) >= length)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                break;
            case ir::opcode_t::array_reserve:
            {
                // A count of any integer type, its value in full: below 0 `negative_count`, past R1's bound
                // `out_of_memory` as a growth past it is.
                core::exact_integer_t count = _bound(machine, *frame, operands[0]);
                if (core::compare(count, core::exact_from_signed(0)) < 0)
                {
                    _trapped(outcome, ir::trap_t::negative_count, row.range, frame->function);
                    return true;
                }
                uint64_t wanted = count.magnitude.high != 0 ? UINT64_MAX : count.magnitude.low;
                room = wanted > length ? wanted : length;
                break;
            }
            case ir::opcode_t::array_sort:
            case ir::opcode_t::array_sort_by:
            {
                // `sort_by`'s keys as many as its elements, which no built program misses (006/01 R13).
                if (opcode == ir::opcode_t::array_sort_by && _array_length(*_leaf(machine, *frame, row, 1)) != length)
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                // Charged before it starts (R33): length times ceil(log2(length)), none under two elements, a fixed
                // array's as a dynamic one's, since a sort's work passes its data's size.
                uint64_t levels = 0;
                while ((uint64_t{1} << levels) < length)
                {
                    levels++;
                }
                // The charge added, then held to the budget, as every engine does.
                outcome->steps += length < 2 ? 0 : uint64_t{length} * levels;
                if (outcome->steps > budget)
                {
                    _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                    return true;
                }
                break;
            }
            case ir::opcode_t::array_clear:
                if (!fixed && *at != 0 && (_array(*at)->count != 1 || _array(*at)->owner != nullptr))
                {
                    // Shared storage let go of; its own kept, with its capacity (09).
                    _release_array(machine, *at);
                    *at = 0;
                    return true;
                }
                break;
            default:
                break;
            }
            if (!fixed && (length > 0 || room > 0 || opcode == ir::opcode_t::array_insert))
            {
                bool limited = false;
                _array_t *own = _own_array(machine, at, element, room, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                        return true;
                    }
                    return false;
                }
                elements = _elements(own);
            }
            _array_t *held = fixed || *at == 0 ? nullptr : _array(*at);
            switch (opcode)
            {
            case ir::opcode_t::array_insert:
            {
                memmove(elements + (index + 1) * stride, elements + index * stride, sizeof(uint64_t) * (length - index) * stride);
                if (ir::is_structure(element))
                {
                    const uint64_t *from = _leaf(machine, *frame, row, 1);
                    _retain_all(machine, element, from);
                    memcpy(elements + index * stride, from, sizeof(uint64_t) * stride);
                }
                else
                {
                    elements[index] = _read(machine, *frame, operands[1]);
                }
                held->length = length + 1;
                return true;
            }
            case ir::opcode_t::array_remove:
            {
                if (ir::is_structure(element))
                {
                    // Moved out, its counts with it.
                    uint64_t *to = _leaf(machine, *frame, row, 0);
                    _release_all(machine, element, to);
                    memcpy(to, elements + index * stride, sizeof(uint64_t) * stride);
                }
                else
                {
                    machine->values.data[frame->base + row.first_result] = elements[index];
                }
                memmove(elements + index * stride, elements + (index + 1) * stride, sizeof(uint64_t) * (length - index - 1) * stride);
                held->length = length - 1;
                return true;
            }
            case ir::opcode_t::array_clear:
                for (uint32_t which = 0; which < length; which++)
                {
                    _release_all(machine, element, elements + uint64_t{which} * stride);
                }
                if (held != nullptr)
                {
                    held->length = 0;
                }
                return true;
            case ir::opcode_t::array_swap:
            {
                uint64_t other = _read(machine, *frame, operands[1]);
                for (uint32_t leaf = 0; leaf < stride; leaf++)
                {
                    uint64_t kept = elements[index * stride + leaf];
                    elements[index * stride + leaf] = elements[other * stride + leaf];
                    elements[other * stride + leaf] = kept;
                }
                return true;
            }
            case ir::opcode_t::array_sort:
            {
                _order_t order = {.element = element, .string = ir::is_string(program, element), .machine = machine};
                return core::stable_sort<uint64_t>({.data = elements, .count = length}, _sorts_before, &order, machine->allocator) && !machine->unpaid_spent;
            }
            case ir::opcode_t::array_sort_by:
            {
                ir::type_t keys = _access_type(machine, *frame, row, 1);
                ir::type_t key = ir::array_element(program, keys);
                uint64_t word = *_leaf(machine, *frame, row, 1);
                _key_order_t by = {.order = {.element = key, .string = ir::is_string(program, key), .machine = machine}, .keys = length > 0 ? _elements(_array(word)) : nullptr};
                return _sort_by_keys(machine, elements, length, stride, &by);
            }
            default: // array_reserve: its room made above
                return true;
            }
        }

        // A fixed array's slice (09, AQ184): its bounds' bits as uint64s, `first <= end <= length` or
        // `index_out_of_bounds`, then a new array of a copy of the elements kept, each retained; empty, the zero leaf;
        // the destination's released after. False when the allocator refused.
        static bool _fixed_slice(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::type_t fixed = _access_type(machine, *frame, row, 1);
            ir::type_t element = ir::fixed_element(program, fixed);
            uint64_t first = _read(machine, *frame, operands[0]);
            uint64_t end = _read(machine, *frame, operands[1]);
            if (first > end || end > ir::structure(program, fixed).length)
            {
                _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                return true;
            }
            uint64_t made = 0;
            if (end > first)
            {
                uint32_t length = static_cast<uint32_t>(end - first);
                made = _new_array(machine, element, length, length);
                if (made == 0)
                {
                    return false;
                }
                uint32_t stride = _array(made)->stride;
                const uint64_t *from = _leaf(machine, *frame, row, 1) + first * stride;
                uint64_t *to = _elements(_array(made));
                memcpy(to, from, sizeof(uint64_t) * uint64_t{length} * stride);
                for (uint32_t index = 0; index < length && ir::is_structure(element); index++)
                {
                    _retain_all(machine, element, to + uint64_t{index} * stride);
                }
            }
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            _release_array(machine, *destination);
            *destination = made;
            return true;
        }

        // An element by reference (06 R4, R43): the index compared in full, outside the length `index_out_of_bounds`;
        // then, bound for writing, a dynamic array made its own (R5), which may run out of memory; then the element
        // slot bound to the element where it stands in the storage, or in the fixed array's own leaves. An optional's
        // value (006/05, AQ626) at no index, where it stands, absent `none_unwrapped`. False when the allocator
        // refused.
        static bool _element_reference(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            ir::type_t type = _access_type(machine, *frame, row, 1);
            if (row.opcode == ir::opcode_t::case_reference)
            {
                // A case's payload where its enum's leaves hold it, all zeros where the tag is another's (008/02 S16).
                const uint32_t leaves = program->field_leaves.data[ir::structure(program, type).first_field + 1 + static_cast<uint32_t>(row.immediate)];
                machine->bindings.data[frame->bindings + function.accesses.data[row.first_access].slot] = _advanced(_binding_at(machine, *frame, row, 1), leaves);
                return true;
            }
            if (ir::is_optional(program, type))
            {
                uint64_t *at = _leaf(machine, *frame, row, 1);
                if (at[ir::leaf_count(program, ir::optional_payload(type))] == 0)
                {
                    _trapped(outcome, ir::trap_t::none_unwrapped, row.range, frame->function);
                    return true;
                }
                machine->bindings.data[frame->bindings + function.accesses.data[row.first_access].slot] = _binding_at(machine, *frame, row, 1);
                return true;
            }
            if (ir::is_span(program, type))
            {
                // A span's element at an index (R23), where the span's storage holds it; outside `index_out_of_bounds`.
                const uint64_t *span = _leaf(machine, *frame, row, 1);
                uint64_t index = _read(machine, *frame, function.operands.data[row.first_operand]);
                if (index >= span[1])
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                const ir::access_t &bound = function.accesses.data[row.first_access];
                machine->bindings.data[frame->bindings + bound.slot] = _advanced(span[0], index * ir::leaf_count(program, ir::span_element(program, type)));
                return true;
            }
            if (ir::is_map(program, type))
            {
                // A map's value at a live entry's position (005/07 R7): bound for writing, the map made its own first,
                // which a `&mutable` loop's `map_own` already did; outside the entries `index_out_of_bounds`.
                uint64_t *at = _leaf(machine, *frame, row, 1);
                ir::type_t key = ir::map_key(program, type);
                ir::type_t value = ir::map_value(program, type);
                if (row.immediate != 0 && *at != 0 && _map(*at)->count != 1)
                {
                    bool limited = false;
                    if (_own_map(machine, at, key, value, _map_length(*at), &limited) == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                            return true;
                        }
                        return false;
                    }
                }
                uint64_t position = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(_read(machine, *frame, function.operands.data[row.first_operand]))));
                if (position >= _map_length(*at))
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                _map_t *map = _map(*at);
                const ir::access_t &bound = function.accesses.data[row.first_access];
                machine->bindings.data[frame->bindings + bound.slot] = reinterpret_cast<uintptr_t>(_map_entry(map, static_cast<uint32_t>(position)) + map->key_stride) | 1;
                return true;
            }
            bool fixed = ir::is_fixed(program, type);
            ir::type_t element = fixed ? ir::fixed_element(program, type) : ir::array_element(program, type);
            uint64_t *at = _leaf(machine, *frame, row, 1);
            uint32_t length = fixed ? ir::structure(program, type).length : _array_length(*at);
            uint64_t index = _read(machine, *frame, function.operands.data[row.first_operand]);
            if (index >= length)
            {
                _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                return true;
            }
            // The first element's binding: a fixed array's as its own is, by its place in the frames' leaves, which a
            // call's own may move (AQ642); a dynamic array's storage by its address.
            uint32_t stride = ir::leaf_count(program, element);
            uint64_t elements = fixed ? _binding_at(machine, *frame, row, 1) : 0;
            if (!fixed && row.immediate != 0)
            {
                bool limited = false;
                _array_t *own = _own_array(machine, at, element, length, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                        return true;
                    }
                    return false;
                }
                elements = reinterpret_cast<uintptr_t>(_elements(own)) | 1;
            }
            else if (!fixed)
            {
                elements = reinterpret_cast<uintptr_t>(_elements(_array(*at))) | 1;
            }
            const ir::access_t &bound = function.accesses.data[row.first_access];
            machine->bindings.data[frame->bindings + bound.slot] = _advanced(elements, index * stride);
            return true;
        }

        // A span's operation (005/07 R23, R28). Made: its source an array (made its own first when writable), a
        // fixed array in place, or a span. Sliced: its source a span alone, its two 64-bit bounds compared in full,
        // the part outside the source `index_out_of_bounds`. Its length; a scalar element loaded or stored at an index
        // compared in full.
        // A vector's operation (005/08 R16), a `quat`'s and a matrix's too (08-2): each one's leaves its components'
        // canonical bits, every source read whole before the destination is written (R11), computed by core's one
        // routine (core/vectors.h, R10), so this oracle holds no formula of its own; a trap the first component's in
        // order (Q4), nothing written then.
        // 21's `math` on a vector or a `quat` (plans/005-data 09 R15), by core/math.h's routines on its components'
        // floats, so this oracle holds no formula of its own either: `vector_math` by its function, `vector_normalize`
        // and `vector_cross` into the destination, and `vector_dot`, `vector_length` and `vector_distance` to a
        // `float`.
        // 21's matrix and quaternion functions (09-4, R26) by core::evaluate_matrix on the places' leaves, each a
        // component's canonical bits, and the angle's or t's: `matrix_math` into its destination, `matrix_determinant`
        // to a `float`.
        static void _matrix_math(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            core::matrix_function_t math = static_cast<core::matrix_function_t>(row.immediate);
            bool determinant = row.opcode == ir::opcode_t::matrix_determinant;
            uint32_t first_source = determinant ? 0 : 1;
            uint64_t sources[2][16] = {};
            memcpy(sources[0], _leaf(machine, *frame, row, first_source), core::matrix_first_count(math) * sizeof(uint64_t));
            if (core::matrix_second_count(math) != 0)
            {
                memcpy(sources[1], _leaf(machine, *frame, row, first_source + 1), core::matrix_second_count(math) * sizeof(uint64_t));
            }
            uint64_t scalar = core::matrix_takes_scalar(math) ? _read(machine, *frame, function.operands.data[row.first_operand]) : 0;
            uint64_t made[16] = {};
            core::evaluate_matrix(math, sources[0], sources[1], scalar, made);
            if (determinant)
            {
                machine->values.data[frame->base + row.first_result] = made[0];
                return;
            }
            memcpy(_leaf(machine, *frame, row, 0), made, core::matrix_result_count(math) * sizeof(uint64_t));
        }

        static void _vector_math(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row)
        {
            if (ir::vector_shape(row.opcode) == ir::vector_shape_t::matrix)
            {
                _matrix_math(machine, frame, row);
                return;
            }
            const ir::program_t *program = machine->program;
            bool reduce = ir::vector_shape(row.opcode) == ir::vector_shape_t::reduce;
            uint32_t first_source = reduce ? 0 : 1;
            uint32_t count = ir::math_components(program, _access_type(machine, *frame, row, first_source));
            float32_t sources[3][4] = {};
            for (uint32_t access = first_source; access < row.access_count && access - first_source < 3; access++)
            {
                const uint64_t *leaf = _leaf(machine, *frame, row, access);
                for (uint32_t component = 0; component < count && component < 4; component++)
                {
                    sources[access - first_source][component] = core::float32_of(static_cast<uint32_t>(leaf[component]));
                }
            }
            float32_t made[4] = {};
            switch (row.opcode)
            {
            case ir::opcode_t::vector_dot:
            case ir::opcode_t::vector_length:
            case ir::opcode_t::vector_distance:
            {
                float32_t value = row.opcode == ir::opcode_t::vector_dot      ? core::vector_dot(count, sources[0], sources[1])
                                  : row.opcode == ir::opcode_t::vector_length ? core::vector_length(count, sources[0])
                                                                              : core::vector_distance(count, sources[0], sources[1]);
                machine->values.data[frame->base + row.first_result] = core::bits_of(value);
                return;
            }
            case ir::opcode_t::vector_normalize:
                core::vector_normalize(count, sources[0], made);
                break;
            case ir::opcode_t::vector_cross:
                core::vector_cross(sources[0], sources[1], made);
                break;
            default:
                core::math_vector(static_cast<core::math_function_t>(row.immediate), count, sources[0], sources[1], sources[2], made);
                break;
            }
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            for (uint32_t component = 0; component < count && component < 4; component++)
            {
                destination[component] = core::bits_of(made[component]);
            }
        }

        static void _vector_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            if (ir::is_math_operation(row.opcode))
            {
                _vector_math(machine, frame, row);
                return;
            }
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::vector_shape_t shape = ir::vector_shape(row.opcode);
            ir::type_t first = _access_type(machine, *frame, row, 0);
            // A `quat`'s and a matrix's leaves are their components, a matrix's columns' in order (08-2).
            uint32_t count = ir::math_components(program, first);
            ir::type_t component = ir::is_vector(program, first) ? ir::vector_component(program, first) : ir::TYPE_FLOAT32;
            uint64_t sources[3][core::VECTOR_COMPONENTS_MAXIMUM] = {};
            for (uint32_t access = 1; access < row.access_count && access <= 3; access++)
            {
                memcpy(sources[access - 1], _leaf(machine, *frame, row, access), ir::math_components(program, _access_type(machine, *frame, row, access)) * sizeof(uint64_t));
            }
            uint64_t made[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            core::scalar_trap_t trap = core::scalar_trap_t::none;
            switch (shape)
            {
            case ir::vector_shape_t::equal:
            {
                uint64_t left[core::VECTOR_COMPONENTS_MAXIMUM] = {};
                memcpy(left, _leaf(machine, *frame, row, 0), count * sizeof(uint64_t));
                uint64_t equal = 0;
                PYCO_SCRIPT_UNUSED(core::evaluate_vector(core::vector_operation_t::equal, ir::scalar_kind(component), left, sources[0], nullptr, count, &equal));
                machine->values.data[frame->base + row.first_result] = equal;
                return;
            }
            case ir::vector_shape_t::convert:
            {
                ir::type_t source = _access_type(machine, *frame, row, 1);
                trap = core::evaluate_vector_convert(ir::scalar_kind(ir::vector_component(program, first)), ir::scalar_kind(ir::vector_component(program, source)), sources[0], count, made);
                break;
            }
            case ir::vector_shape_t::swizzle_read:
                for (uint32_t index = 0; index < count; index++)
                {
                    made[index] = sources[0][ir::swizzle_lane(row.immediate, index)];
                }
                break;
            case ir::vector_shape_t::swizzle_write:
            {
                // Only the lanes written; the target's others kept.
                uint64_t *target = _leaf(machine, *frame, row, 0);
                for (uint32_t index = 0; index < ir::swizzle_count(row.immediate); index++)
                {
                    target[ir::swizzle_lane(row.immediate, index)] = sources[0][index];
                }
                return;
            }
            case ir::vector_shape_t::scalar:
            {
                uint64_t scalar = _read(machine, *frame, operands[0]);
                trap = core::evaluate_vector(ir::vector_operation(row.opcode), ir::scalar_kind(component), sources[0], &scalar, nullptr, count, made);
                break;
            }
            case ir::vector_shape_t::product:
            case ir::vector_shape_t::resize:
                // 15's products and the resize, by the routine's one formula (08-2).
                core::evaluate_product(ir::vector_product(program, row.opcode, _access_type(machine, *frame, row, 1)), sources[0], sources[1], made);
                break;
            default:
                trap = core::evaluate_vector(ir::vector_operation(row.opcode), ir::scalar_kind(component), sources[0], sources[1], sources[2], count, made);
                break;
            }
            if (trap != core::scalar_trap_t::none)
            {
                _trapped(outcome, ir::trap_of(trap), row.range, frame->function);
                return;
            }
            memcpy(_leaf(machine, *frame, row, 0), made, count * sizeof(uint64_t));
        }

        static bool _span_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::type_t element = ir::span_element(program, _access_type(machine, *frame, row, 0));
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
            uint64_t *span = _leaf(machine, *frame, row, 0);
            if (row.opcode == ir::opcode_t::span_make || row.opcode == ir::opcode_t::span_slice)
            {
                ir::type_t source = _access_type(machine, *frame, row, 1);
                uint64_t *from = _leaf(machine, *frame, row, 1);
                bool dynamic = ir::is_array(program, source);
                uint64_t length = ir::is_span(program, source) ? from[1] : dynamic ? _array_length(*from) : ir::structure(program, source).length;
                uint64_t first = 0;
                uint64_t end = length;
                if (row.opcode == ir::opcode_t::span_slice)
                {
                    first = _read(machine, *frame, operands[0]);
                    end = _read(machine, *frame, operands[1]);
                    bool signed_bounds = ir::is_signed(function.values.data[operands[0]._value].type);
                    bool negative = signed_bounds && (static_cast<int64_t>(first) < 0 || static_cast<int64_t>(end) < 0);
                    if (negative || first > end || end > length)
                    {
                        _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                        return true;
                    }
                }
                // The first element's binding: a span's own, a fixed array's leaves where its frame holds them, or a
                // dynamic array's storage by its address (`_span_elements`).
                uint64_t elements = ir::is_span(program, source) ? from[0] : dynamic ? 1 : _binding_at(machine, *frame, row, 1);
                if (dynamic && length > 0 && row.immediate != 0)
                {
                    bool limited = false;
                    _array_t *own = _own_array(machine, from, element, static_cast<uint32_t>(length), &limited);
                    if (own == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                            return true;
                        }
                        return false;
                    }
                    elements = reinterpret_cast<uintptr_t>(_elements(own)) | 1;
                }
                else if (dynamic && length > 0)
                {
                    elements = reinterpret_cast<uintptr_t>(_elements(_array(*from))) | 1;
                }
                span[0] = _advanced(elements, first * stride);
                span[1] = end - first;
                return true;
            }
            if (row.opcode == ir::opcode_t::span_length)
            {
                machine->values.data[frame->base + row.first_result] = span[1];
                return true;
            }
            uint64_t index = _read(machine, *frame, operands[0]);
            if (index >= span[1])
            {
                _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                return true;
            }
            if (row.opcode == ir::opcode_t::span_load)
            {
                machine->values.data[frame->base + row.first_result] = _span_elements(machine, span)[index];
                return true;
            }
            _span_elements(machine, span)[index] = _read(machine, *frame, operands[1]);
            return true;
        }

        static bool _array_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            ir::form_t form = ir::operation_info(row.opcode).form;
            uint32_t array_access = form == ir::form_t::array_record_load || form == ir::form_t::array_record_pop ? 1 : 0;
            uint64_t *at = _leaf(machine, *frame, row, array_access);
            ir::type_t element = ir::array_element(program, _access_type(machine, *frame, row, array_access));
            uint32_t length = _array_length(*at);
            bool indexed = form == ir::form_t::array_load || form == ir::form_t::array_store || form == ir::form_t::array_record_load || form == ir::form_t::array_record_store;
            // An index's canonical bits as a uint64, so a negative one of a signed type is past every length.
            uint64_t index = indexed ? _read(machine, *frame, operands[0]) : 0;
            if (indexed && index >= length)
            {
                _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                return true;
            }
            if ((form == ir::form_t::array_pop || form == ir::form_t::array_record_pop) && length == 0)
            {
                _trapped(outcome, ir::trap_t::array_empty, row.range, frame->function);
                return true;
            }
            uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
            switch (form)
            {
            case ir::form_t::array_measure:
                machine->values.data[frame->base + row.first_result] = length;
                return true;
            case ir::form_t::array_load:
                machine->values.data[frame->base + row.first_result] = _elements(_array(*at))[index];
                return true;
            case ir::form_t::array_record_load:
            {
                uint64_t *from = _elements(_array(*at)) + index * stride;
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _retain_all(machine, element, from);
                _release_all(machine, element, to);
                memmove(to, from, sizeof(uint64_t) * stride);
                return true;
            }
            case ir::form_t::array_slice:
            {
                uint64_t source = *_leaf(machine, *frame, row, 1);
                uint32_t first = 0;
                uint32_t end = 0;
                if (!_slice_within(_bound(machine, *frame, operands[0]), _bound(machine, *frame, operands[1]), row.immediate == 1, _array_length(source), &first, &end))
                {
                    _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                    return true;
                }
                uint64_t made = 0;
                if (end > first)
                {
                    _array_t *from = _array(source);
                    _array_t *owner = from->owner != nullptr ? from->owner : from;
                    _array_t *slice = static_cast<_array_t *>(core::allocate(machine->allocator, sizeof(_array_t), alignof(_array_t)));
                    if (slice == nullptr)
                    {
                        return false;
                    }
                    *slice = {.count = 1, .length = static_cast<uint32_t>(end - first), .capacity = static_cast<uint32_t>(end - first), .stride = from->stride, .element = from->element,
                              .first = (from->owner != nullptr ? from->first : 0) + static_cast<uint32_t>(first), .owner = owner};
                    _retain_array(reinterpret_cast<uintptr_t>(owner));
                    made = reinterpret_cast<uintptr_t>(slice);
                }
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _release_array(machine, *to);
                *to = made;
                return true;
            }
            case ir::form_t::array_split:
            {
                core::string_view_t whole = _view(*_leaf(machine, *frame, row, 1));
                core::string_view_t needle = _view(*_leaf(machine, *frame, row, 2));
                if (needle.length == 0)
                {
                    _trapped(outcome, ir::trap_t::empty_separator, row.range, frame->function);
                    return true;
                }
                uint32_t pieces = 1;
                for (uint32_t start = 0, found = 0; core::find_bytes({.data = whole.data + start, .length = whole.length - start}, needle, &found); start += found + needle.length)
                {
                    pieces++;
                }
                uint64_t made = _new_array(machine, element, pieces, pieces);
                if (made == 0)
                {
                    return false;
                }
                uint32_t start = 0;
                for (uint32_t piece = 0; piece < pieces; piece++)
                {
                    uint32_t found = whole.length - start;
                    if (piece + 1 < pieces)
                    {
                        core::find_bytes({.data = whole.data + start, .length = whole.length - start}, needle, &found);
                    }
                    uint64_t text = found == 0 ? 0 : _new_string(machine, found, found);
                    if (found > 0 && text == 0)
                    {
                        _array(made)->length = piece;
                        _release_array(machine, made);
                        return false;
                    }
                    if (found > 0)
                    {
                        memcpy(_bytes(text), whole.data + start, found);
                    }
                    _elements(_array(made))[piece] = text;
                    start += found + needle.length;
                }
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _release_array(machine, *to);
                *to = made;
                return true;
            }
            default:
                break;
            }
            // The writes: the array made its own first, with room for one more for a push.
            bool pushing = form == ir::form_t::array_push || form == ir::form_t::array_record_push;
            bool limited = false;
            _array_t *own = _own_array(machine, at, element, pushing ? uint64_t{length} + 1 : length, &limited);
            if (own == nullptr)
            {
                if (limited)
                {
                    _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                    return true;
                }
                return false;
            }
            uint64_t *elements = _elements(own);
            switch (form)
            {
            case ir::form_t::array_store:
                elements[index] = _read(machine, *frame, operands[1]);
                return true;
            case ir::form_t::array_push:
                elements[length] = _read(machine, *frame, operands[0]);
                own->length = length + 1;
                return true;
            case ir::form_t::array_pop:
                own->length = length - 1;
                machine->values.data[frame->base + row.first_result] = elements[length - 1];
                return true;
            case ir::form_t::array_record_store:
            {
                uint64_t *from = _leaf(machine, *frame, row, 1);
                _retain_all(machine, element, from);
                _release_all(machine, element, elements + index * stride);
                memmove(elements + index * stride, from, sizeof(uint64_t) * stride);
                return true;
            }
            case ir::form_t::array_record_push:
            {
                uint64_t *from = _leaf(machine, *frame, row, 1);
                _retain_all(machine, element, from);
                memcpy(elements + uint64_t{length} * stride, from, sizeof(uint64_t) * stride);
                own->length = length + 1;
                return true;
            }
            default: // array_record_pop: moved out, its counts with it
            {
                own->length = length - 1;
                uint64_t *to = _leaf(machine, *frame, row, 0);
                _release_all(machine, element, to);
                memcpy(to, elements + uint64_t{length - 1} * stride, sizeof(uint64_t) * stride);
                return true;
            }
            }
        }

        static bool _trim(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            PYCO_SCRIPT_UNUSED(outcome); // a string no longer than its source is below R1's bound
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            uint64_t source = *_leaf(machine, *frame, row, 1);
            uint32_t first = 0;
            uint32_t end = 0;
            core::trim_range(_view(source), &first, &end);
            uint32_t taken = end - first;
            uint64_t made = taken == 0 ? 0 : _new_string(machine, taken, taken);
            if (taken > 0 && made == 0)
            {
                return false;
            }
            if (taken > 0)
            {
                memcpy(_bytes(made), _bytes(source) + first, taken);
            }
            _release(machine, *destination);
            *destination = made;
            return true;
        }

        // ---- text forms (005/05 R25, R27) ---------------------------------------------------------------------------
        //
        // The IR interpreter's writer of a value's text form, one of the three R25 compares: its text type's names and
        // its value's leaves as this machine holds them, scalars by core's formatter by the instruction's specifier.

        struct _text_writer_t
        {
            const _machine_t *machine; // a span's elements' binding read by it (005/07 R23)
            const ir::program_t *program;
            const uint64_t *leaves;
            core::string_builder_t *out;
            uint64_t limit;
            bool too_long;
        };

        static bool _text_fits(_text_writer_t *writer)
        {
            writer->too_long = writer->too_long || writer->out->bytes.count > writer->limit;
            return !writer->too_long;
        }

        static bool _text_write(_text_writer_t *writer, core::string_view_t text)
        {
            return core::append(writer->out, text) && _text_fits(writer);
        }

        static bool _text_name(_text_writer_t *writer, uint32_t first, uint32_t length)
        {
            return _text_write(writer, ir::text_name(writer->program, first, length));
        }

        static bool _text_scalar(_text_writer_t *writer, ir::type_t type, uint64_t bits, const core::format_specifier_t *specifier)
        {
            core::string_builder_t *out = writer->out;
            bool written = false;
            if (ir::same(type, ir::TYPE_BOOL))
            {
                written = core::append(out, bits != 0 ? core::text("true") : core::text("false"));
            }
            else if (ir::same(type, ir::TYPE_FLOAT32))
            {
                written = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (ir::same(type, ir::TYPE_FLOAT64))
            {
                written = core::append_float(out, core::float64_of(bits), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (ir::is_signed(type))
            {
                written = core::append_integer(out, static_cast<int64_t>(bits), specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            else
            {
                written = core::append_unsigned(out, bits, specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            return written && _text_fits(writer);
        }

        // A string's leaf: its bytes directly, or quoted inside a value, its escapes core's (README's expectations).
        static bool _text_string(_text_writer_t *writer, uint64_t leaf, bool direct)
        {
            core::string_view_t text = {.data = reinterpret_cast<const char *>(leaf == 0 ? nullptr : _bytes(leaf)), .length = _length(leaf)};
            if (direct)
            {
                return _text_write(writer, text);
            }
            return _text_write(writer, core::text("\"")) && core::append_escaped(writer->out, text) && _text_fits(writer) && _text_write(writer, core::text("\""));
        }

        // The leaf a struct's field at `index` begins at, from the struct's first.
        static uint32_t _field_leaf(const ir::program_t *program, ir::type_t type, uint32_t index)
        {
            return program->field_leaves.data[ir::structure(program, type).first_field + index];
        }

        // A container of a value's text form left open while its children are written (06 R46: a type that holds an
        // array of itself nests as deep as its data, so the writer keeps its open containers on a stack of its own
        // and never recurses): a structure's fields by name, an enum's payload's positionally, or an array's or a
        // fixed array's elements, each at its multiple of the stride in the leaves it reads. Once its children are
        // written come its closer and the `)`s of what wrapped it, its distinct types and an optional's `some(`.
        enum class _text_open_kind_t : uint8_t
        {
            named,
            positional,
            elements,
            entries, // a map's (005/07): its children twice its length, each entry's key then its value
        };

        struct _text_open_t
        {
            _text_open_kind_t kind;
            const ir::text_type_t *type; // a structure's or a payload's, its children's text types
            const uint64_t *leaves;      // the leaves its children are read from: an array's own, else its parent's
            uint32_t at;                 // its first leaf there
            uint32_t element;            // an array's or a fixed array's element text type; a map's key's leaves
            uint32_t stride;             // an array's or a fixed array's
            uint32_t next;               // the next child
            uint32_t count;              // its children
            uint32_t closings;           // the `)`s after its closer
        };

        static bool _text_close(_text_writer_t *writer, uint32_t closings)
        {
            bool written = true;
            for (uint32_t closing = 0; closing < closings && written; closing++)
            {
                written = _text_write(writer, core::text(")"));
            }
            return written;
        }

        // Begins a value of text type `index` at leaf `at` of `leaves` (`bits` a scalar's at the top), `closings` the
        // `)`s owed once it is written: its distinct types written as their names and `(`, then a leaf written whole
        // with its `)`s, or its container written up to its first child and pushed onto `open`. An optional's value
        // is begun in the same loop.
        static bool _text_begin(_text_writer_t *writer, core::array_t<_text_open_t> *open, uint32_t index, const uint64_t *leaves, uint32_t at, uint64_t bits, bool top, bool direct, const core::format_specifier_t *specifier, uint32_t closings)
        {
            const ir::program_t *program = writer->program;
            for (;;)
            {
                const ir::text_type_t *type = &ir::text_type(program, index);
                while (type->kind == ir::text_kind_t::distinct)
                {
                    if (!_text_name(writer, type->name_first, type->name_length) || !_text_write(writer, core::text("(")))
                    {
                        return false;
                    }
                    closings++;
                    direct = false;
                    specifier = nullptr;
                    type = &ir::text_type(program, type->base);
                }
                switch (type->kind)
                {
                case ir::text_kind_t::scalar:
                    return _text_scalar(writer, type->type, top ? bits : leaves[at], specifier) && _text_close(writer, closings);
                case ir::text_kind_t::enumeration:
                {
                    uint64_t value = top ? bits : leaves[at];
                    for (uint32_t which = 0; which < type->child_count; which++)
                    {
                        const ir::text_child_t &child = ir::text_child(program, *type, which);
                        if (child.value == value)
                        {
                            return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text(".")) && _text_name(writer, child.name_first, child.name_length) && _text_close(writer, closings);
                        }
                    }
                    return _text_scalar(writer, type->type, value, nullptr) && _text_close(writer, closings);
                }
                case ir::text_kind_t::handle:
                {
                    // A host's handle (plans/007-boundary 01): its name, and its 64 bits as sixteen digits, the highest
                    // first.
                    char digits[19] = {'(', '0', 'x'};
                    uint64_t left = top ? bits : leaves[at];
                    for (uint32_t digit = 18; digit > 2; digit--, left /= 16)
                    {
                        digits[digit] = "0123456789abcdef"[left % 16];
                    }
                    return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, {.data = digits, .length = 19}) && _text_write(writer, core::text(")")) && _text_close(writer, closings);
                }
                case ir::text_kind_t::string:
                    return _text_string(writer, leaves[at], direct) && _text_close(writer, closings);
                case ir::text_kind_t::interface:
                case ir::text_kind_t::function:
                    PYCO_SCRIPT_ASSERT(false, "no value of an interface or of a function is written as text (10)");
                    return false;
                case ir::text_kind_t::vector:
                {
                    // `vec3(1.0, 2.0, 3.0)` (10, 005/08 Q11): its name, then its components in order.
                    bool written = _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text("("));
                    return written && core::push(open, _text_open_t{.kind = _text_open_kind_t::positional, .type = type, .leaves = leaves, .at = at, .element = 0, .stride = 0, .next = 0, .count = type->child_count, .closings = closings});
                }
                case ir::text_kind_t::structure:
                {
                    bool written = _text_name(writer, type->name_first, type->name_length) && _text_write(writer, type->child_count == 0 ? core::text(" {}") : core::text(" { "));
                    if (type->child_count == 0)
                    {
                        return written && _text_close(writer, closings);
                    }
                    return written && core::push(open, _text_open_t{.kind = _text_open_kind_t::named, .type = type, .leaves = leaves, .at = at, .element = 0, .stride = 0, .next = 0, .count = type->child_count, .closings = closings});
                }
                case ir::text_kind_t::cases:
                case ir::text_kind_t::result:
                {
                    // The tag at the enum's first leaf, then its case's payload's fields, positionally.
                    uint64_t tag = leaves[at];
                    PYCO_SCRIPT_ASSERT(tag < type->child_count, "an enum's tag one of its cases");
                    const ir::text_child_t &chosen = ir::text_child(program, *type, static_cast<uint32_t>(tag));
                    const ir::text_type_t *payload = &ir::text_type(program, chosen.text_type);
                    uint32_t base = at + _field_leaf(program, type->type, 1 + static_cast<uint32_t>(tag));
                    bool result = type->kind == ir::text_kind_t::result;
                    bool written = result ? _text_write(writer, tag == 0 ? core::text("ok(") : core::text("failed("))
                                          : _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text(".")) && _text_name(writer, chosen.name_first, chosen.name_length);
                    if (!result && payload->child_count == 0)
                    {
                        return written && _text_close(writer, closings);
                    }
                    written = written && (result || _text_write(writer, core::text("(")));
                    return written && core::push(open, _text_open_t{.kind = _text_open_kind_t::positional, .type = payload, .leaves = leaves, .at = base, .element = 0, .stride = 0, .next = 0, .count = payload->child_count, .closings = closings});
                }
                case ir::text_kind_t::optional:
                {
                    if (leaves[at + _field_leaf(program, type->type, ir::OPTIONAL_PRESENCE)] == 0)
                    {
                        return _text_write(writer, core::text("none")) && _text_close(writer, closings);
                    }
                    uint32_t child = ir::text_child(program, *type, 0).text_type;
                    if (ir::text_type(program, child).kind == ir::text_kind_t::optional)
                    {
                        if (!_text_write(writer, core::text("some(")))
                        {
                            return false;
                        }
                        closings++;
                    }
                    // Its value, begun here.
                    at = at + _field_leaf(program, type->type, ir::OPTIONAL_PAYLOAD);
                    index = child;
                    bits = 0;
                    top = false;
                    direct = false;
                    specifier = nullptr;
                    continue;
                }
                case ir::text_kind_t::array:
                {
                    // `[a, b]` by its element's text type, each element read from the array's own leaves; the empty
                    // array with its type, `[]int{}` (005/06 R12).
                    uint64_t leaf = leaves[at];
                    if (_array_length(leaf) == 0)
                    {
                        return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    _array_t *array = _array(leaf);
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::elements, .type = type, .leaves = _elements(array), .at = 0, .element = ir::text_child(program, *type, 0).text_type, .stride = array->stride, .next = 0, .count = array->length, .closings = closings});
                }
                case ir::text_kind_t::fixed:
                {
                    // `[a, b]` as an array's, its elements' leaves in place after one another; of length 0 its type,
                    // `[0]int{}` (005/06 R12).
                    uint32_t length = ir::structure(program, type->type).length;
                    if (length == 0)
                    {
                        return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    ir::type_t element = ir::fixed_element(program, type->type);
                    uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::elements, .type = type, .leaves = leaves, .at = at, .element = ir::text_child(program, *type, 0).text_type, .stride = stride, .next = 0, .count = length, .closings = closings});
                }
                case ir::text_kind_t::span:
                {
                    // As an array's, its elements where its storage holds them; the empty one an empty dynamic
                    // array's, `[]int{}` (005/07 R26).
                    uint64_t length = leaves[at + 1];
                    if (length == 0)
                    {
                        return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    ir::type_t element = ir::span_element(program, type->type);
                    uint32_t stride = ir::is_structure(element) ? ir::leaf_count(program, element) : 1;
                    return _text_write(writer, core::text("[")) && core::push(open, _text_open_t{.kind = _text_open_kind_t::elements, .type = type, .leaves = _span_elements(writer->machine, leaves + at), .at = 0,
                                                                                               .element = ir::text_child(program, *type, 0).text_type, .stride = stride, .next = 0,
                                                                                               .count = static_cast<uint32_t>(length), .closings = closings});
                }
                case ir::text_kind_t::map:
                {
                    // `["ana": 4, "cy": 1]` in insertion order, each key then `: ` then its value read from the map's
                    // own entries; the empty map with its type, `[string: int]{}` (005/07).
                    uint64_t leaf = leaves[at];
                    if (_map_length(leaf) == 0)
                    {
                        return _text_name(writer, type->name_first, type->name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    _map_t *map = _map(leaf);
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::entries, .type = type, .leaves = _map_entries(map), .at = 0, .element = map->key_stride, .stride = _entry_stride(map), .next = 0, .count = 2 * map->length, .closings = closings});
                }
                case ir::text_kind_t::payload:
                case ir::text_kind_t::distinct:
                    PYCO_SCRIPT_ASSERT(false, "a value's text type");
                    return false;
                }
                return false;
            }
        }

        // A value of text type `index` (see _text_begin), at leaf `at` of the writer's leaves: a loop over its open
        // containers, the top one's next child begun above it, or, its children written, its closer and its `)`s.
        // The stack is bounded by the text's limit, since every container writes a byte as it opens.
        static bool _text_value(_text_writer_t *writer, uint32_t index, uint32_t at, uint64_t bits, bool top, bool direct, const core::format_specifier_t *specifier)
        {
            const ir::program_t *program = writer->program;
            core::array_t<_text_open_t> open = {.allocator = writer->out->bytes.allocator};
            bool written = _text_begin(writer, &open, index, writer->leaves, at, bits, top, direct, specifier, 0);
            while (written && open.count > 0)
            {
                _text_open_t container = open.data[open.count - 1];
                if (container.next == container.count)
                {
                    open.count--;
                    bool bracketed = container.kind == _text_open_kind_t::elements || container.kind == _text_open_kind_t::entries;
                    core::string_view_t closer = bracketed ? core::text("]") : (container.kind == _text_open_kind_t::named ? core::text(" }") : core::text(")"));
                    written = _text_write(writer, closer) && _text_close(writer, container.closings);
                    continue;
                }
                uint32_t which = container.next;
                open.data[open.count - 1].next++;
                if (container.kind == _text_open_kind_t::entries)
                {
                    // Entry `which / 2`'s key, or its value after `: `; `element` is the key's leaves, so its value's
                    // first.
                    uint32_t entry = which / 2;
                    bool is_value = which % 2 == 1;
                    written = is_value ? _text_write(writer, core::text(": ")) : (entry == 0 || _text_write(writer, core::text(", ")));
                    uint32_t text_type = ir::text_child(program, *container.type, is_value ? 1 : 0).text_type;
                    written = written && _text_begin(writer, &open, text_type, container.leaves, entry * container.stride + (is_value ? container.element : 0), 0, false, false, nullptr, 0);
                    continue;
                }
                written = which == 0 || _text_write(writer, core::text(", "));
                if (container.kind == _text_open_kind_t::elements)
                {
                    written = written && _text_begin(writer, &open, container.element, container.leaves, container.at + which * container.stride, 0, false, false, nullptr, 0);
                    continue;
                }
                const ir::text_child_t &child = ir::text_child(program, *container.type, which);
                written = written && (container.kind != _text_open_kind_t::named || (_text_write(writer, core::text(".")) && _text_name(writer, child.name_first, child.name_length) && _text_write(writer, core::text(" = "))));
                written = written && _text_begin(writer, &open, child.text_type, container.leaves, container.at + _field_leaf(program, container.type->type, which), 0, false, false, nullptr, 0);
            }
            core::destroy(&open);
            return written;
        }

        // `string_text` (R25, R27): the value's text form written below what R1's bound leaves the destination, then
        // appended as `string_append` appends; past the bound, `out_of_memory`. False when the allocator refused.
        static bool _text_operation(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            core::format_specifier_t specifier = ir::unpack_specifier(row.specifier);
            core::string_builder_t written = {.bytes = {.allocator = machine->allocator}};
            bool record = row.access_count == 2;
            _text_writer_t writer = {.machine = machine, .program = machine->program, .leaves = record ? _leaf(machine, *frame, row, 1) : nullptr, .out = &written, .limit = _STRING_LIMIT - 1 - _length(*destination), .too_long = false};
            uint32_t at = 0;
            uint64_t bits = record ? 0 : _read(machine, *frame, function.operands.data[row.first_operand]);
            bool made = _text_value(&writer, row.immediate, at, bits, !record, true, &specifier);
            if (!made)
            {
                core::destroy(&written);
                if (writer.too_long)
                {
                    _trapped(outcome, ir::trap_t::out_of_memory, row.range, frame->function);
                    return true;
                }
                return false;
            }
            uint32_t piece = written.bytes.count;
            uint64_t held = *destination;
            uint32_t before = _length(held);
            bool kept = true;
            if (piece > 0 && held != 0 && _string(held)->count == 1)
            {
                _string_t *string = _string(held);
                if (string->capacity < uint64_t{before} + piece)
                {
                    uint32_t capacity = core::grown_capacity(string->capacity, uint64_t{before} + piece);
                    void *grown = core::reallocate(machine->allocator, string, sizeof(_string_t) + string->capacity, sizeof(_string_t) + capacity, alignof(_string_t));
                    kept = grown != nullptr;
                    string = kept ? static_cast<_string_t *>(grown) : string;
                    if (kept)
                    {
                        string->capacity = capacity;
                        *destination = reinterpret_cast<uintptr_t>(string);
                    }
                }
                if (kept)
                {
                    memcpy(reinterpret_cast<uint8_t *>(string + 1) + before, written.bytes.data, piece);
                    string->length = before + piece;
                }
            }
            else if (piece > 0)
            {
                uint64_t made_string = _new_string(machine, before + piece, core::grown_capacity(0, uint64_t{before} + piece));
                kept = made_string != 0;
                if (kept)
                {
                    if (before > 0)
                    {
                        memcpy(_bytes(made_string), _bytes(held), before);
                    }
                    memcpy(_bytes(made_string) + before, written.bytes.data, piece);
                    _release(machine, held);
                    *destination = made_string;
                }
            }
            core::destroy(&written);
            return kept;
        }

        // A value's leaves as an outcome holds them, appended to `out`: a scalar's bits; a string's bytes into the
        // outcome's text, its leaf their first offset there above its length (005/05); an array's elements' leaves
        // into the outcome's elements, together, after each element's own arrays, its leaf their first there above
        // its length (005/06, post-order, as the evaluator writes it).
        //
        // One loop over a walk of its own (06 R46: a type that holds an array of itself nests as deep as its data, so
        // no walk over a value recurses). An entry is a value's leaves and its next leaf, or an open array and its
        // next element. An open array's elements' leaves are gathered in a scratch stack, each array's above its
        // parent's, and its own leaf goes at the place it was met: in the scratch while another array is open, else
        // in `out`.
        struct _leaf_entry_t
        {
            _array_t *array;                      // an open array's, else nullptr
            _map_t *map;                          // an open map's, its entries its elements, each key then value
            const uint64_t *leaves;               // a value's
            core::view_t<const uint32_t> counted; // a value's strings and arrays, by leaf
            uint32_t leaf;                        // a value's next leaf, an array's next element
            uint32_t next;                        // a value's next entry of `counted`
            uint32_t count;                       // a value's leaves, an array's length
            uint32_t start;                       // an array's: its gathered leaves' first in the scratch
            uint32_t place;                       // an array's: its own leaf's
        };

        static _leaf_entry_t _value_entry(const _machine_t *machine, ir::type_t type, const uint64_t *leaves)
        {
            bool structure = ir::is_structure(type);
            return _leaf_entry_t{.array = nullptr,
                                 .map = nullptr,
                                 .leaves = leaves,
                                 .counted = structure ? _strings_of(machine, type) : core::view_t<const uint32_t>{.data = nullptr, .count = 0},
                                 .leaf = 0,
                                 .next = 0,
                                 .count = structure ? ir::leaf_count(machine->program, type) : 1,
                                 .start = 0,
                                 .place = 0};
        }

        static bool _outcome_leaves(const _machine_t *machine, ir::type_t type, const uint64_t *leaves, outcome_t *outcome, core::array_t<uint64_t> *out)
        {
            core::array_t<_leaf_entry_t> walk = {.allocator = outcome->allocator};
            core::array_t<uint64_t> scratch = {.allocator = outcome->allocator};
            uint32_t arrays = 0; // the arrays open, whose leaves go to the scratch
            bool kept = core::push(&walk, _value_entry(machine, type, leaves));
            while (kept && walk.count > 0)
            {
                _leaf_entry_t top = walk.data[walk.count - 1];
                core::array_t<uint64_t> *into = arrays > 0 ? &scratch : out;
                if (top.array != nullptr || top.map != nullptr)
                {
                    if (top.leaf == top.count)
                    {
                        // Closed: its gathered leaves to the elements, its own leaf at its place.
                        uint32_t first = outcome->elements.count;
                        for (uint32_t at = top.start; at < scratch.count && kept; at++)
                        {
                            kept = core::push(&outcome->elements, scratch.data[at]);
                        }
                        scratch.count = top.start;
                        walk.count--;
                        arrays--;
                        (arrays > 0 ? &scratch : out)->data[top.place] = (uint64_t{first} << 32) | top.count;
                        continue;
                    }
                    walk.data[walk.count - 1].leaf++;
                    if (top.map != nullptr)
                    {
                        // An entry: its key's leaves, then its value's (005/07), the value pushed first so the key goes
                        // first.
                        uint64_t *entry = _map_entry(top.map, top.leaf);
                        kept = core::push(&walk, _value_entry(machine, top.map->value, entry + top.map->key_stride)) && core::push(&walk, _value_entry(machine, top.map->key, entry));
                        continue;
                    }
                    kept = core::push(&walk, _value_entry(machine, top.array->element, _elements(top.array) + uint64_t{top.leaf} * top.array->stride));
                    continue;
                }
                if (top.leaf == top.count)
                {
                    walk.count--;
                    continue;
                }
                uint32_t leaf = top.leaf;
                uint64_t bits = top.leaves[leaf];
                bool counted = top.next < top.counted.count && _counted_leaf(top.counted.data[top.next]) == leaf;
                uint32_t kind = counted ? _counted_kind(top.counted.data[top.next]) : _COUNTED_STRING;
                bool string = counted && kind == _COUNTED_STRING;
                bool array = counted && kind == _COUNTED_ARRAY;
                bool map = counted && kind == _COUNTED_MAP;
                walk.data[walk.count - 1].leaf++;
                walk.data[walk.count - 1].next += counted ? 1 : 0;
                if (counted && kind == _COUNTED_INTERFACE)
                {
                    // An interface value as whether it holds one, then its table's leaf, its table's index plus 1 or 0,
                    // then the held value's leaves, never an address (006/02, AQ434): the form the evaluator and the
                    // VM give it too.
                    kept = core::push(into, uint64_t{bits != 0 ? 1u : 0u}) && core::push(into, top.leaves[leaf + 1]);
                    walk.data[walk.count - 1].leaf++;
                    if (kept && bits != 0)
                    {
                        kept = core::push(&walk, _value_entry(machine, _block(bits)->held, _held_leaves(_block(bits))));
                    }
                    continue;
                }
                if (string)
                {
                    uint32_t length = _length(bits);
                    uint32_t offset = outcome->text.count;
                    kept = core::resize(&outcome->text, offset + length) && core::push(into, (uint64_t{offset} << 32) | length);
                    if (kept && length > 0)
                    {
                        memcpy(outcome->text.data + offset, _bytes(bits), length);
                    }
                    continue;
                }
                if (!array && !map)
                {
                    kept = core::push(into, bits);
                    continue;
                }
                // An array's elements, or a map's entries in its order (005/07), gathered as its elements: its leaf
                // their first among `elements` above their count.
                uint32_t length = array ? _array_length(bits) : _map_length(bits);
                uint32_t place = into->count;
                kept = core::push(into, uint64_t{outcome->elements.count} << 32); // the empty one's leaf as it stands
                if (kept && length > 0)
                {
                    kept = core::push(&walk, _leaf_entry_t{.array = array ? _array(bits) : nullptr,
                                                           .map = map ? _map(bits) : nullptr,
                                                           .leaves = nullptr,
                                                           .counted = {.data = nullptr, .count = 0},
                                                           .leaf = 0,
                                                           .next = 0,
                                                           .count = length,
                                                           .start = scratch.count,
                                                           .place = place});
                    arrays += kept ? 1 : 0;
                }
            }
            core::destroy(&scratch);
            core::destroy(&walk);
            return kept;
        }

        // ---- 22's `strings` functions (005-data 10 R4, R5) ----------------------------------------------------------

        // A []string's part, by its index, as core's `join` reads it: its elements' leaves, one a string.
        static core::string_view_t _string_part(const void *holder, uint32_t index)
        {
            return _view(static_cast<const uint64_t *>(holder)[index]);
        }

        static ir::trap_t _text_trap(core::text_trap_t trap)
        {
            return trap == core::text_trap_t::negative_count ? ir::trap_t::negative_count : trap == core::text_trap_t::conversion_out_of_range ? ir::trap_t::conversion_out_of_range : ir::trap_t::out_of_memory;
        }

        // A `strings_call` by core's routines, as the VM runs it: the result planned and its trap decided before
        // anything is made (a count below zero, a `fill` that is no scalar value, a size past R1's bound), then made
        // and written by core, the destination's leaves released after, since a source may be it. `from_bytes` checks
        // the bytes by 05's one check after copying them, its leaves holding one byte each. False when the allocator
        // refused.
        static bool _strings_call(_machine_t *machine, _frame_t *frame, const ir::instruction_t &row, outcome_t *outcome)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame->function];
            const ir::value_t *operands = function.operands.data + row.first_operand;
            core::strings_function_t code = static_cast<core::strings_function_t>(row.immediate);
            uint64_t *destination = _leaf(machine, *frame, row, 0);
            uint64_t source = *_leaf(machine, *frame, row, 1);
            // Each call's work paid as the evaluator's is (005/11 AQ354): a byte conversion by the leaves it moves, a
            // word a byte here, `copied`, and `from_bytes`'s check of UTF-8 a scan; the rest by their text and result,
            // `copied`, `join` its parts walked a word each (its source an array, so no text), and a case's change a
            // scan. A parse's scan is its row's form's (`_unpaid_bytes`).
            if (code == core::strings_function_t::from_bytes)
            {
                uint32_t length = _array_length(source);
                if (!_pay(machine, unpaid_class_t::copied, sizeof(uint64_t) * uint64_t{length}) || !_pay(machine, unpaid_class_t::searched, length))
                {
                    return false;
                }
                uint64_t made = length == 0 ? 0 : _new_string(machine, length, length);
                if (length > 0 && made == 0)
                {
                    return false;
                }
                for (uint32_t index = 0; index < length; index++)
                {
                    _bytes(made)[index] = static_cast<uint8_t>(_elements(_array(source))[index]);
                }
                bool valid = length == 0 || core::valid_utf8_length(reinterpret_cast<const char *>(_bytes(made)), length) == length;
                if (!valid)
                {
                    _release(machine, made);
                    made = 0;
                }
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                uint64_t *value = destination + _field_leaf(program, optional, ir::OPTIONAL_PAYLOAD);
                _release(machine, *value);
                *value = made;
                destination[_field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = valid ? 1 : 0;
                return true;
            }
            if (code == core::strings_function_t::parse_int || code == core::strings_function_t::parse_float)
            {
                // The `?T` by core's parser of 22's grammars (10-2), its value's canonical bits, none's value 0.
                ir::type_t optional = _access_type(machine, *frame, row, 0);
                ir::type_t type = ir::optional_value(program, optional);
                core::string_view_t text = _view(source); // its scan paid by the row's form, `searched` (_unpaid_bytes)
                uint64_t bits = 0;
                bool parsed = false;
                if (ir::same(type, ir::TYPE_FLOAT32))
                {
                    float32_t value = 0;
                    parsed = core::parse_float32(text, &value);
                    uint32_t narrow = 0;
                    memcpy(&narrow, &value, sizeof(narrow));
                    bits = narrow;
                }
                else if (ir::same(type, ir::TYPE_FLOAT64))
                {
                    float64_t value = 0;
                    parsed = core::parse_float64(text, &value);
                    memcpy(&bits, &value, sizeof(bits));
                }
                else
                {
                    parsed = core::parse_integer(text, ir::is_signed(type), ir::bit_width(type), &bits);
                }
                destination[_field_leaf(program, optional, ir::OPTIONAL_PAYLOAD)] = parsed ? bits : 0;
                destination[_field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = parsed ? 1 : 0;
                return true;
            }
            if (code == core::strings_function_t::to_bytes)
            {
                core::string_view_t text = _view(source);
                if (!_pay(machine, unpaid_class_t::copied, sizeof(uint64_t) * uint64_t{text.length}))
                {
                    return false;
                }
                uint64_t made = text.length == 0 ? 0 : _new_array(machine, ir::TYPE_UINT8, text.length, text.length);
                if (text.length > 0 && made == 0)
                {
                    return false;
                }
                for (uint32_t index = 0; index < text.length; index++)
                {
                    _elements(_array(made))[index] = static_cast<uint8_t>(text.data[index]);
                }
                _release_array(machine, *destination);
                *destination = made;
                return true;
            }
            core::string_view_t text = code == core::strings_function_t::join ? core::string_view_t{} : _view(source);
            const uint64_t limit = _STRING_LIMIT - 1;
            core::text_trap_t trap = core::text_trap_t::none;
            uint64_t size = text.length;
            uint64_t kept = source;
            bool same = false;
            int64_t count = 0;
            core::text_pad_t pad = {};
            core::text_parts_t parts = {};
            core::string_view_t separator = {};
            bool upper = code == core::strings_function_t::to_upper;
            switch (code)
            {
            case core::strings_function_t::to_upper:
            case core::strings_function_t::to_lower:
                same = !core::changes_case(text, upper);
                break;
            case core::strings_function_t::repeat:
                count = static_cast<int32_t>(static_cast<uint32_t>(_read(machine, *frame, operands[0])));
                trap = core::plan_repeat(text.length, count, limit, &size);
                same = count == 1;
                break;
            case core::strings_function_t::join:
            {
                uint32_t length = _array_length(source);
                const uint64_t *elements = length == 0 ? nullptr : _elements(_array(source));
                parts = {.holder = elements, .part = _string_part, .count = length};
                separator = _view(*_leaf(machine, *frame, row, 2));
                trap = core::plan_join(parts, separator, limit, &size);
                same = length == 1;
                kept = same ? elements[0] : 0;
                break;
            }
            case core::strings_function_t::pad_left:
            case core::strings_function_t::pad_right:
            {
                int64_t width = static_cast<int32_t>(static_cast<uint32_t>(_read(machine, *frame, operands[0])));
                int64_t fill = static_cast<int32_t>(static_cast<uint32_t>(_read(machine, *frame, operands[1])));
                trap = core::plan_pad(text, width, fill, limit, &pad, &size);
                same = pad.copies == 0;
                break;
            }
            case core::strings_function_t::from_bytes:
            case core::strings_function_t::to_bytes:
            case core::strings_function_t::parse_int:
            case core::strings_function_t::parse_float:
                break; // above
            }
            if (trap != core::text_trap_t::none)
            {
                _trapped(outcome, _text_trap(trap), row.range, frame->function);
                return true;
            }
            bool scanned = code == core::strings_function_t::to_upper || code == core::strings_function_t::to_lower;
            if (!_pay(machine, unpaid_class_t::copied, uint64_t{text.length} + (same ? 0 : size)) || !_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{parts.count}) ||
                (scanned && !_pay(machine, unpaid_class_t::searched, text.length)))
            {
                return false;
            }
            uint64_t made = 0;
            if (same)
            {
                made = kept;
                _retain(made);
            }
            else if (size > 0)
            {
                made = _new_string(machine, static_cast<uint32_t>(size), static_cast<uint32_t>(size));
                if (made == 0)
                {
                    return false;
                }
                char *out = reinterpret_cast<char *>(_bytes(made));
                if (code == core::strings_function_t::to_upper || code == core::strings_function_t::to_lower)
                {
                    core::change_case(text, upper, out);
                }
                else if (code == core::strings_function_t::repeat)
                {
                    core::write_repeat(text, static_cast<uint64_t>(count), out);
                }
                else if (code == core::strings_function_t::join)
                {
                    core::write_join(parts, separator, out);
                }
                else
                {
                    core::write_pad(text, pad, code == core::strings_function_t::pad_left, out);
                }
            }
            _release(machine, *destination);
            *destination = made;
            return true;
        }

        unpaid_t unpaid_of(ir::form_t form)
        {
            switch (form)
            {
            case ir::form_t::unary:
            case ir::form_t::binary:
            case ir::form_t::ternary:
            case ir::form_t::shift:
            case ir::form_t::comparison:
            case ir::form_t::overflow:
            case ir::form_t::fits:
            case ir::form_t::conversion:
            case ir::form_t::jump:
            case ir::form_t::branch:
            case ir::form_t::switch_branch:
            case ir::form_t::trap:
            case ir::form_t::trap_message: // once a run, at its end
            case ir::form_t::load:
            case ir::form_t::store:
            case ir::form_t::measure:
            case ir::form_t::byte:
            case ir::form_t::decode:
            case ir::form_t::array_measure:
            case ir::form_t::array_load:
            case ir::form_t::array_store:
            case ir::form_t::array_push:
            case ir::form_t::array_pop:
            case ir::form_t::array_slice:
            case ir::form_t::fixed_load:
            case ir::form_t::fixed_store:
            case ir::form_t::element_reference: // the bounds, then the array made its own, an allocation (06-3)
            case ir::form_t::map_measure:
            case ir::form_t::span_call: // a span made (its array made its own, an allocation), read or written (R23)
            case ir::form_t::vector_call: // at most sixteen components (005/08)
                return unpaid_t::constant;
            case ir::form_t::map_call:
                return unpaid_t::map; // R13's classes, `_map_unpaid`'s
            case ir::form_t::step:
                return unpaid_t::step;
            case ir::form_t::append:
            case ir::form_t::join:
            case ir::form_t::slice:
            case ir::form_t::text:
            case ir::form_t::array_split:
            case ir::form_t::fixed_slice:
            case ir::form_t::strings_call: // 005-data 10
                return unpaid_t::allocation;
            case ir::form_t::call:
            case ir::form_t::call_indirect:
            case ir::form_t::member_call: // its block's copy for a `mutable` member, `leaves`' class (006/02 R6)
            case ir::form_t::return_values:
                return unpaid_t::frame;
            case ir::form_t::function_make:
                return unpaid_t::constant; // two leaves written (006/01 R14)
            case ir::form_t::host_call: // the host's own work, which no count of a script's holds (007-boundary 02 T4)
                return unpaid_t::constant;
            case ir::form_t::interface_make: // the held value copied into its block and counted (006/02 R2)
                return unpaid_t::leaves;
            case ir::form_t::copy:
            case ir::form_t::copy_constant:
            case ir::form_t::zero:
            case ir::form_t::move:
            case ir::form_t::make_case:
            case ir::form_t::make_case_of:
            case ir::form_t::unpack_case:
            case ir::form_t::array_record_load:
            case ir::form_t::array_record_store:
            case ir::form_t::array_record_push:
            case ir::form_t::array_record_pop:
            case ir::form_t::fixed_record_load:
            case ir::form_t::fixed_record_store:
                return unpaid_t::leaves;
            case ir::form_t::compare:
                return unpaid_t::compare;
            case ir::form_t::find:
            case ir::form_t::trim:
                return unpaid_t::search;
            case ir::form_t::array_call:
                return unpaid_t::method;
            case ir::form_t::fixed_fill:
            case ir::form_t::fixed_record_fill:
                return unpaid_t::fill;
            }
            return unpaid_t::unlisted;
        }

        // ---- the host's functions (plans/007-boundary 02 B9) --------------------------------------------------------

        // A value of `type` read from its leaves into those at `to`, each string, array and map made anew and counted
        // once. It recurses as deep as its type nests, which the record depth bounds, since a host's type is made of
        // types declared before it. False when refused.
        static bool _import(const _machine_t *machine, ir::type_t type, uint64_t *to, host_caller::reading_t *from)
        {
            const ir::program_t *program = machine->program;
            if (!ir::is_structure(type))
            {
                *to = host_caller::next(from);
                return true;
            }
            const ir::structure_t &row = ir::structure(program, type);
            bool kept = true;
            switch (row.kind)
            {
            case ir::structure_kind_t::string:
            {
                core::string_view_t text = host_caller::text_at(*from, host_caller::next(from));
                *to = text.length == 0 ? 0 : _new_string(machine, text.length, text.length);
                if (*to != 0)
                {
                    memcpy(_bytes(*to), text.data, text.length);
                }
                return *to != 0 || text.length == 0;
            }
            case ir::structure_kind_t::array:
            {
                uint32_t count = 0;
                host_caller::reading_t elements = host_caller::elements_at(*from, host_caller::next(from), &count);
                ir::type_t element = ir::array_element(program, type);
                *to = count == 0 ? 0 : _new_array(machine, element, count, count);
                kept = *to != 0 || count == 0;
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    kept = _import(machine, element, _elements(_array(*to)) + uint64_t{index} * _array(*to)->stride, &elements);
                }
                return kept;
            }
            case ir::structure_kind_t::map:
            {
                uint32_t count = 0;
                host_caller::reading_t entries = host_caller::elements_at(*from, host_caller::next(from), &count);
                bool limited = false;
                *to = 0;
                _map_t *made = count == 0 ? nullptr : _own_map(machine, to, ir::map_key(program, type), ir::map_value(program, type), count, &limited);
                kept = made != nullptr || count == 0;
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    uint64_t *entry = _map_entry(made, index);
                    kept = _import(machine, made->key, entry, &entries) && _import(machine, made->value, entry + made->key_stride, &entries);
                    made->length = index + 1;
                }
                if (made != nullptr)
                {
                    _map_reindex(machine, made);
                }
                return kept;
            }
            case ir::structure_kind_t::enumeration: // its tag first, then every case's, all but its own zero
            case ir::structure_kind_t::structure:
            case ir::structure_kind_t::payload:
            case ir::structure_kind_t::optional:
            case ir::structure_kind_t::vector:
            case ir::structure_kind_t::quaternion:
            case ir::structure_kind_t::matrix:
                for (uint32_t field = 0; field < row.field_count && kept; field++)
                {
                    ir::type_t part = program->fields.data[row.first_field + field];
                    kept = _import(machine, part, to, from);
                    to += _stride_of(machine, part);
                }
                return kept; // an optional's presence its last field
            case ir::structure_kind_t::fixed:
                for (uint32_t index = 0; index < row.length && kept; index++)
                {
                    ir::type_t element = ir::fixed_element(program, type);
                    kept = _import(machine, element, to, from);
                    to += _stride_of(machine, element);
                }
                return kept;
            case ir::structure_kind_t::span:
            case ir::structure_kind_t::function:
            case ir::structure_kind_t::interface:
                break;
            }
            return false; // no type a host's value holds
        }

        // `count` values of `type`, side by side at `leaves`, as a value's leaves are given.
        static bool _export(const _machine_t *machine, ir::type_t type, const uint64_t *leaves, uint32_t count, core::array_t<uint64_t> *out, host_caller::value_t *value)
        {
            outcome_t holding = {.allocator = value->leaves.allocator};
            holding.text = value->text;
            holding.elements = value->elements;
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = _outcome_leaves(machine, type, leaves + uint64_t{index} * _stride_of(machine, type), &holding, out);
            }
            value->text = holding.text;
            value->elements = holding.elements;
            return kept;
        }

        // The leaves at `at` written over by those read, what they held released.
        static bool _import_over(const _machine_t *machine, ir::type_t type, uint64_t *at, host_caller::reading_t *from)
        {
            core::array_t<uint64_t> made = {.allocator = machine->allocator};
            bool kept = core::resize(&made, _stride_of(machine, type));
            if (kept)
            {
                memset(made.data, 0, sizeof(uint64_t) * made.count);
                kept = _import(machine, type, made.data, from);
                if (ir::is_structure(type))
                {
                    _release_all(machine, type, at);
                }
                memcpy(at, made.data, sizeof(uint64_t) * made.count);
            }
            core::destroy(&made);
            return kept;
        }

        // A call of the host's function the row names: each argument given to the caller as its leaves, and what comes
        // back written where the call writes it. False when refused.
        static bool _host_call(_machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, outcome_t *outcome, const limits_t &limits)
        {
            const host_caller::caller_t *host = limits.host;
            const ir::program_t *program = machine->program;
            const ir::function_t &function = program->functions.data[frame.function];
            const ir::signature_t signature = program->host_functions.data[row.immediate].signature;
            const ir::type_t *types = program->types.data + signature.first_type;
            const semantic::parameter_mode_t *modes = program->modes.data + signature.first_mode;
            uint32_t values = signature.parameter_count + signature.result_count - signature.write_back_count;
            PYCO_SCRIPT_ASSERT(host != nullptr && values <= host_caller::VALUES_MAXIMUM, "a program that calls its host's functions is run with a caller");
            host_caller::value_t passed[host_caller::VALUES_MAXIMUM] = {};
            bool kept = true;
            uint32_t operand = 0;
            uint32_t access = 0;
            for (uint32_t index = 0; index < values; index++)
            {
                passed[index] = {.leaves = {.allocator = machine->allocator}, .text = {.allocator = machine->allocator}, .elements = {.allocator = machine->allocator}};
            }
            for (uint32_t index = 0; index < values && kept; index++)
            {
                bool result = index >= signature.parameter_count;
                if (!ir::is_structure(types[index]))
                {
                    kept = core::push(&passed[index].leaves, result ? uint64_t{0} : _read(machine, frame, function.operands.data[row.first_operand + operand]));
                    operand += result ? 0 : 1;
                    continue;
                }
                const uint64_t *leaves = _leaf(machine, frame, row, access++);
                if (ir::is_span(program, types[index]))
                {
                    core::array_t<uint64_t> gathered = {.allocator = machine->allocator};
                    kept = _export(machine, ir::span_element(program, types[index]), _span_elements(machine, leaves), static_cast<uint32_t>(leaves[1]), &gathered, &passed[index]) &&
                           core::push(&passed[index].leaves, (uint64_t{passed[index].elements.count} << 32) | leaves[1]);
                    for (uint32_t leaf = 0; leaf < gathered.count && kept; leaf++)
                    {
                        kept = core::push(&passed[index].elements, gathered.data[leaf]);
                    }
                    core::destroy(&gathered);
                }
                else if (ir::is_function_value(program, types[index]))
                {
                    const ir::function_t &named = program->functions.data[leaves[0]];
                    const uint32_t captures = leaves[1] == _NO_CAPTURES ? 0 : ir::captures_slot(&named);
                    PYCO_SCRIPT_ASSERT((leaves[1] == _NO_CAPTURES) == (ir::captures_slot(&named) == 0), "a function's captures are given with it, when it takes some");
                    kept = core::push(&passed[index].leaves, leaves[0]) && (captures == 0 || _export(machine, named.slots.data[captures].type, _place_of(machine, leaves[1]), 1, &passed[index].leaves, &passed[index]));
                }
                else if (!result)
                {
                    kept = _export(machine, types[index], leaves, 1, &passed[index].leaves, &passed[index]);
                }
            }
            bytecode::trap_t trap = bytecode::trap_t::none;
            // What crosses is walked leaf by leaf, there and back (evaluator.cpp's `_host_call`).
            uint64_t crossing = 0;
            for (uint32_t index = 0; index < values; index++)
            {
                crossing += sizeof(uint64_t) * (uint64_t{passed[index].leaves.count} + passed[index].elements.count) + passed[index].text.count;
            }
            kept = kept && _pay(machine, unpaid_class_t::walked, crossing);
            host_caller::standing_t standing = {.depth = machine->frames.count, .recursion_limit = limits.recursion_limit, .deepest = outcome->deepest, .steps = outcome->steps, .step_budget = limits.step_budget};
            kept = kept && host->call(host->state, frame.function, row.range, row.immediate, passed, &standing, &trap);
            outcome->steps = standing.steps;
            outcome->deepest = standing.deepest;
            access = 0;
            uint32_t scalar = 0;
            uint32_t back = signature.result_count - signature.write_back_count;
            for (uint32_t index = signature.parameter_count; index < values; index++)
            {
                back -= ir::is_structure(types[index]) ? 1 : 0; // the scalar results, which the write-backs follow
            }
            for (uint32_t index = 0; index < values && kept && trap == bytecode::trap_t::none; index++)
            {
                bool result = index >= signature.parameter_count;
                bool writes = result || modes[index] == semantic::parameter_mode_t::mutable_reference;
                bool structure = ir::is_structure(types[index]);
                uint64_t *leaves = structure ? _leaf(machine, frame, row, access++) : nullptr;
                host_caller::reading_t from = host_caller::reading(&passed[index]);
                if (!structure)
                {
                    if (writes)
                    {
                        machine->values.data[frame.base + row.first_result + (result ? scalar++ : back++)] = passed[index].leaves.data[0];
                    }
                }
                else if (writes && ir::is_span(program, types[index]))
                {
                    uint32_t count = 0;
                    ir::type_t element = ir::span_element(program, types[index]);
                    host_caller::reading_t elements = host_caller::elements_at(from, from.leaves[0], &count);
                    for (uint32_t which = 0; which < count && kept; which++)
                    {
                        kept = _import_over(machine, element, _span_elements(machine, leaves) + uint64_t{which} * _stride_of(machine, element), &elements);
                    }
                }
                else if (writes)
                {
                    kept = _import_over(machine, types[index], leaves, &from);
                }
            }
            for (uint32_t index = 0; index < values; index++)
            {
                host_caller::destroy(&passed[index]);
            }
            if (trap != bytecode::trap_t::none)
            {
                _trapped(outcome, static_cast<ir::trap_t>(static_cast<uint32_t>(trap)), row.range, frame.function);
            }
            return kept;
        }

        ran_t run(const ir::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome)
        {
            // The outcome on the caller's allocator, which outlives the run; the run's machine on a tracker capped at
            // RUN_BYTES_MOST (AQ198), every block of it given back before the run returns.
            const allocator_t *outlives = outcome->allocator;
            core::tracking_allocator_t capped_run = {.parent = limits.run_parent == nullptr ? outlives : limits.run_parent, .limit_bytes = RUN_BYTES_MOST};
            const allocator_t *allocator = core::allocator_of(&capped_run);
            outcome->trap = ir::trap_t::none;
            outcome->range = {};
            outcome->function = function;
            outcome->results = {.allocator = outlives};
            outcome->types = {.allocator = outlives};
            outcome->text = {.allocator = outlives};
            outcome->elements = {.allocator = outlives};
            outcome->message = {.bytes = {.allocator = outlives}};
            outcome->has_message = false;
            outcome->steps = 0;
            outcome->deepest = 0;
            outcome->unpaid_bytes = 0;
            memset(outcome->unpaid_by_class, 0, sizeof(outcome->unpaid_by_class));
            _machine_t machine = {.program = program,
                                  .allocator = allocator,
                                  .pool = {.allocator = allocator},
                                  .array_pool = {.allocator = allocator},
                                  .map_pool = {.allocator = allocator},
                                  .string_first = {.allocator = allocator},
                                  .string_count = {.allocator = allocator},
                                  .string_leaves = {.allocator = allocator},
                                  .frames = {.allocator = allocator},
                                  .values = {.allocator = allocator},
                                  .moved = {.allocator = allocator},
                                  .bindings = {.allocator = allocator},
                                  .leaves = {.allocator = allocator},
                                  .unpaid_bytes = &outcome->unpaid_bytes,
                                  .unpaid_by_class = outcome->unpaid_by_class,
                                  .unpaid = limits.unpaid,
                                  .unpaid_limit = limits.unpaid_limit,
                                  .unpaid_spent = false};
            ran_t ran = _prepare_strings(&machine) ? ran_t::ran : ran_t::refused;
            const ir::function_t &entry = program->functions.data[function];
            // The entry's struct parameters and results are the host's: leaves of their own, below every frame's, a
            // parameter's zero (its type's zero), a result's read when the entry returns.
            core::array_t<uint64_t> places = {.allocator = allocator}; // the host's struct places' bindings
            uint32_t structure_parameters = 0;
            uint32_t structure_results = 0;
            _structures(program, function, &structure_parameters, &structure_results);
            const ir::type_t *signature_types = program->types.data + entry.signature.first_type;
            for (uint32_t index = 0; index < entry.signature.parameter_count + entry.signature.result_count && ran == ran_t::ran; index++)
            {
                if (ir::is_structure(signature_types[index]) && index < entry.signature.parameter_count + entry.signature.result_count - entry.signature.write_back_count)
                {
                    bool kept = core::push(&places, uint64_t{machine.leaves.count} << 1) && core::resize(&machine.leaves, machine.leaves.count + ir::leaf_count(program, signature_types[index]));
                    ran = kept ? ran : ran_t::refused;
                }
            }
            // The host's call of the entry counts one level, then one step (R5).
            if (!entry.built)
            {
                ran = ran_t::unbuilt;
            }
            else if (limits.recursion_limit < 1)
            {
                _trapped(outcome, ir::trap_t::stack_overflow, entry.name, function);
            }
            else if (limits.step_budget < 1)
            {
                _trapped(outcome, ir::trap_t::budget_exhausted, entry.name, function);
            }
            else if (ran == ran_t::ran && !_enter(&machine, function, arguments.data, arguments.count, 0, places.data, structure_parameters))
            {
                ran = ran_t::refused;
            }
            outcome->steps = 1;
            outcome->deepest = 1;
            uint32_t last_inlined = 0; // the last row's
            while (ran == ran_t::ran && outcome->trap == ir::trap_t::none && machine.frames.count > 0)
            {
                _frame_t *frame = &machine.frames.data[machine.frames.count - 1];
                const ir::function_t &running = program->functions.data[frame->function];
                uint32_t at = frame->instruction++;
                const ir::instruction_t &row = running.instructions.data[at];
                last_inlined = row.inlined;
                const ir::operation_info_t &info = ir::operation_info(row.opcode);
                const ir::value_t *operands = running.operands.data + row.first_operand;
                // AQ201: the form's unpaid work counted before it runs.
                unpaid_class_t unpaid_class = unpaid_class_t::copied;
                uint64_t counted = 0;
                uint64_t unpaid = _unpaid_bytes(&machine, *frame, row, &unpaid_class, &counted);
                if (!_pay(&machine, unpaid_class, unpaid) || !_pay(&machine, unpaid_class_t::counted, counted))
                {
                    ran = ran_t::refused;
                    break;
                }
                // A map's operation pays in several classes (005/07 R13), each before it runs.
                if (info.form == ir::form_t::map_call)
                {
                    uint64_t classes[UNPAID_CLASSES] = {};
                    _map_unpaid(&machine, *frame, row, classes);
                    bool paid = true;
                    for (uint32_t index = 0; index < UNPAID_CLASSES && paid; index++)
                    {
                        paid = _pay(&machine, static_cast<unpaid_class_t>(index), classes[index]);
                    }
                    if (!paid)
                    {
                        ran = ran_t::refused;
                        break;
                    }
                }
                switch (info.form)
                {
                case ir::form_t::step:
                    // An inlined call's level, asked before its step as a call's is, and told as one's (008/03 T1).
                    if (row.opcode == ir::opcode_t::call_inlined)
                    {
                        const uint32_t level = machine.frames.count + ir::inlined_levels(&running, row.immediate);
                        if (level > limits.recursion_limit)
                        {
                            _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);
                            break;
                        }
                        outcome->deepest = level > outcome->deepest && outcome->steps < limits.step_budget ? level : outcome->deepest;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                    }
                    break;
                case ir::form_t::function_make:
                {
                    // A function value (006/01 R14): its function's index, then its captures' place, or none.
                    uint64_t *value = _leaf(&machine, *frame, row, 0);
                    value[0] = row.immediate;
                    value[1] = row.access_count == 2 ? _binding_at(&machine, *frame, row, 1) : _NO_CAPTURES;
                    break;
                }
                case ir::form_t::interface_make:
                {
                    // An interface value made (006/02 R2): a block of the held value, its counted leaves retained, then
                    // both leaves written, and what the slot held released after, so `a = shape(a.held)` keeps it.
                    const ir::method_table_t &table = program->method_tables.data[row.immediate];
                    uint64_t made = _new_block(&machine, table.held);
                    if (made == 0)
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    uint64_t *held = _held_leaves(_block(made));
                    if (ir::is_structure(table.held))
                    {
                        memcpy(held, _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, table.held));
                        _retain_all(&machine, table.held, held);
                    }
                    else
                    {
                        held[0] = _read(&machine, *frame, operands[0]);
                    }
                    uint64_t *value = _leaf(&machine, *frame, row, 0);
                    uint64_t old = value[0];
                    value[0] = made;
                    value[1] = uint64_t{row.immediate} + 1;
                    _released_t queue = {};
                    _release_block_word(&machine, old, &queue);
                    _drain_released(&machine, &queue);
                    break;
                }
                case ir::form_t::host_call:
                    ran = _host_call(&machine, *frame, row, outcome, limits) ? ran : ran_t::refused;
                    break;
                case ir::form_t::call:
                case ir::form_t::call_indirect:
                case ir::form_t::member_call:
                {
                    // A member call of an empty value traps first, with no step counted (006/02 R4).
                    bool member = info.form == ir::form_t::member_call;
                    if (member && _leaf(&machine, *frame, row, 0)[0] == 0)
                    {
                        _trapped(outcome, ir::trap_t::empty_interface, row.range, frame->function);
                        break;
                    }
                    // The depth first: a call not made is no step.
                    if (machine.frames.count + 1 > limits.recursion_limit)
                    {
                        _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);
                        break;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                        break;
                    }
                    // For a `mutable` member, the block made its own after the step (006/02 R6).
                    if (row.opcode == ir::opcode_t::member_call_mutable && !_own_block(&machine, _leaf(&machine, *frame, row, 0)))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    // A call through a function value calls its value's function, passing its captures' place last. A
                    // member call calls its table's function for the member, passing the held value's place first.
                    bool indirect = info.form == ir::form_t::call_indirect;
                    const uint64_t *value = indirect || member ? _leaf(&machine, *frame, row, 0) : nullptr;
                    uint32_t callee = indirect ? static_cast<uint32_t>(value[0])
                                      : member ? program->method_table_functions.data[program->method_tables.data[value[1] - 1].first_function + row.immediate]
                                               : row.immediate;
                    uint64_t captures = indirect ? value[1] : _NO_CAPTURES;
                    uint32_t first_named = indirect || member ? 1 : 0;
                    if (!program->functions.data[callee].built)
                    {
                        ran = ran_t::unbuilt;
                        break;
                    }
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, *frame, operands[index])) ? ran : ran_t::refused;
                    }
                    // The arguments and the places are copied out, since entering may move the stacks.
                    core::array_t<uint64_t> passed = {.allocator = allocator};
                    core::array_t<uint64_t> named = {.allocator = allocator};
                    uint32_t receiver = member ? 1 : 0;
                    bool copied = ran == ran_t::ran && core::resize(&passed, machine.moved.count) && core::resize(&named, receiver + row.access_count - first_named + 1);
                    for (uint32_t index = 0; copied && index < machine.moved.count; index++)
                    {
                        passed.data[index] = machine.moved.data[index];
                    }
                    if (copied && member)
                    {
                        // The held value's leaves in its block, by their address, which `leaves` growing never moves.
                        named.data[0] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(_held_leaves(_block(value[0])))) | 1;
                    }
                    for (uint32_t index = first_named; copied && index < row.access_count; index++)
                    {
                        named.data[receiver + index - first_named] = _binding_at(&machine, *frame, row, index);
                    }
                    if (copied)
                    {
                        named.data[receiver + row.access_count - first_named] = captures;
                    }
                    uint32_t parameters = 0;
                    uint32_t results = 0;
                    _structures(program, callee, &parameters, &results);
                    if (!copied || !_enter(&machine, callee, passed.data, passed.count, at, named.data, parameters))
                    {
                        ran = ran_t::refused;
                    }
                    core::destroy(&passed);
                    core::destroy(&named);
                    outcome->deepest = machine.frames.count > outcome->deepest ? machine.frames.count : outcome->deepest;
                    break;
                }
                case ir::form_t::jump:
                    ran = _take(&machine, frame, row.first_edge) ? ran : ran_t::refused;
                    break;
                case ir::form_t::branch:
                    ran = _take(&machine, frame, row.first_edge + (_read(&machine, *frame, operands[0]) != 0 ? 0 : 1)) ? ran : ran_t::refused;
                    break;
                case ir::form_t::switch_branch:
                {
                    uint64_t selector = _read(&machine, *frame, operands[0]);
                    uint32_t taken = row.edge_count - 1;
                    for (uint32_t index = 0; index + 1 < row.edge_count && taken == row.edge_count - 1; index++)
                    {
                        taken = _read(&machine, *frame, operands[1 + index]) == selector ? index : taken;
                    }
                    ran = _take(&machine, frame, row.first_edge + taken) ? ran : ran_t::refused;
                    break;
                }
                case ir::form_t::return_values:
                {
                    const _frame_t returning = *frame;
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, returning, operands[index])) ? ran : ran_t::refused;
                    }
                    _release_frame(&machine, returning);
                    machine.frames.count--;
                    machine.values.count = returning.base;
                    machine.bindings.count = returning.bindings;
                    machine.leaves.count = returning.leaves;
                    if (machine.frames.count == 0)
                    {
                        // Each declared result in order, a struct's scalars from its place, then the write-backs.
                        uint32_t scalar = 0;
                        uint32_t structure = 0;
                        for (uint32_t index = 0; index < entry.signature.result_count && ran == ran_t::ran; index++)
                        {
                            ir::type_t type = signature_types[entry.signature.parameter_count + index];
                            bool kept = core::push(&outcome->types, type);
                            if (ir::is_structure(type) && index < entry.signature.result_count - entry.signature.write_back_count)
                            {
                                uint64_t *first = _place_of(&machine, places.data[structure_parameters + structure++]);
                                kept = kept && _outcome_leaves(&machine, type, first, outcome, &outcome->results);
                            }
                            else
                            {
                                kept = kept && scalar < machine.moved.count && core::push(&outcome->results, machine.moved.data[scalar++]);
                            }
                            ran = kept ? ran : ran_t::refused;
                        }
                        break;
                    }
                    const _frame_t &caller = machine.frames.data[machine.frames.count - 1];
                    const ir::instruction_t &call = program->functions.data[caller.function].instructions.data[returning.call];
                    for (uint32_t index = 0; index < call.result_count && index < machine.moved.count; index++)
                    {
                        machine.values.data[caller.base + call.first_result + index] = machine.moved.data[index];
                    }
                    break;
                }
                case ir::form_t::trap:
                    _trapped(outcome, static_cast<ir::trap_t>(row.immediate), row.range, frame->function);
                    break;
                case ir::form_t::trap_message:
                {
                    // Its message's bytes copied out before the frames release their strings (005/05 R28).
                    core::string_view_t message = _view(*_leaf(&machine, *frame, row, 0));
                    core::clear(&outcome->message);
                    if (!core::append(&outcome->message, message))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    outcome->has_message = true;
                    _trapped(outcome, static_cast<ir::trap_t>(row.immediate), row.range, frame->function);
                    break;
                }
                case ir::form_t::load:
                    machine.values.data[frame->base + row.first_result] = *_leaf(&machine, *frame, row, 0);
                    break;
                case ir::form_t::store:
                    *_leaf(&machine, *frame, row, 0) = _read(&machine, *frame, operands[0]);
                    break;
                case ir::form_t::copy:
                {
                    // The source's strings retained before the destination's are released, so `a = a` keeps them.
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    uint64_t *from = _leaf(&machine, *frame, row, 1);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    _retain_all(&machine, type, from);
                    _release_all(&machine, type, to);
                    memmove(to, from, sizeof(uint64_t) * ir::leaf_count(program, type));
                    break;
                }
                case ir::form_t::move:
                {
                    // The source's leaves to the destination, and the source zero, so no count changes.
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    uint64_t *from = _leaf(&machine, *frame, row, 1);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    if (to != from)
                    {
                        _release_all(&machine, type, to);
                        memmove(to, from, sizeof(uint64_t) * ir::leaf_count(program, type));
                        memset(from, 0, sizeof(uint64_t) * ir::leaf_count(program, type));
                    }
                    break;
                }
                case ir::form_t::copy_constant:
                {
                    // A string's leaf in a constant is its index among the program's strings. A constant is a node
                    // (005/06 R36): its own leaves, and each field held apart copied from its node or zeroed.
                    const ir::structure_constant_t &constant = program->constants.data[row.immediate];
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    _release_all(&machine, constant.type, to);
                    if (!_expand_constant(&machine, row.immediate, to))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    _translate_all(&machine, constant.type, to);
                    break;
                }
                case ir::form_t::zero:
                {
                    // Every scalar's zero is its canonical bits 0: false, 0 and +0.0, and a string's "".
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    _release_all(&machine, type, to);
                    memset(to, 0, sizeof(uint64_t) * ir::leaf_count(program, type));
                    break;
                }
                case ir::form_t::make_case_of:
                {
                    // The same of a payload that is one scalar, or of an optional's (008/02 S15).
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    const ir::type_t type = _access_type(&machine, *frame, row, 0);
                    const ir::structure_t &made = ir::structure(program, type);
                    const bool some = made.kind == ir::structure_kind_t::optional;
                    const uint64_t value = _read(&machine, *frame, running.operands.data[row.first_operand]);
                    _release_all(&machine, type, to);
                    memset(to, 0, sizeof(uint64_t) * made.leaves);
                    to[some ? program->field_leaves.data[made.first_field + ir::OPTIONAL_PRESENCE] : 0] = row.immediate;
                    to[program->field_leaves.data[made.first_field + (some ? static_cast<uint32_t>(ir::OPTIONAL_PAYLOAD) : 1 + static_cast<uint32_t>(row.immediate))]] = value;
                    break;
                }
                case ir::form_t::make_case:
                {
                    // The tag, the case's payload into its own field, and every other case's payload zero (R9); an
                    // optional's payload, its value, from the one given, and its presence 1 (005/04 R5).
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    const ir::structure_t &enumeration = ir::structure(program, type);
                    if (row.access_count == 2)
                    {
                        _retain_all(&machine, _access_type(&machine, *frame, row, 1), _leaf(&machine, *frame, row, 1));
                    }
                    _release_all(&machine, type, to);
                    if (enumeration.kind == ir::structure_kind_t::optional)
                    {
                        uint64_t *value = to + program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PAYLOAD];
                        memmove(value, _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                        to[program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PRESENCE]] = 1;
                        break;
                    }
                    memset(to, 0, sizeof(uint64_t) * enumeration.leaves);
                    *to = row.immediate;
                    if (row.access_count == 2)
                    {
                        uint64_t *payload = to + program->field_leaves.data[enumeration.first_field + 1 + row.immediate];
                        memmove(payload, _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                    }
                    break;
                }
                case ir::form_t::unpack_case:
                {
                    // The case's payload when the tag is that case, and zeros otherwise (R9's (i)).
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    uint64_t *from = _leaf(&machine, *frame, row, 1);
                    const ir::structure_t &enumeration = ir::structure(program, _access_type(&machine, *frame, row, 1));
                    ir::type_t payload = _access_type(&machine, *frame, row, 0);
                    uint32_t count = ir::leaf_count(program, payload);
                    if (*from == row.immediate)
                    {
                        _retain_all(&machine, payload, from + program->field_leaves.data[enumeration.first_field + 1 + row.immediate]);
                    }
                    _release_all(&machine, payload, to);
                    if (*from == row.immediate)
                    {
                        memmove(to, from + program->field_leaves.data[enumeration.first_field + 1 + row.immediate], sizeof(uint64_t) * count);
                    }
                    else
                    {
                        memset(to, 0, sizeof(uint64_t) * count);
                    }
                    break;
                }
                case ir::form_t::compare:
                {
                    uint64_t *left = _leaf(&machine, *frame, row, 0);
                    uint64_t *right = _leaf(&machine, *frame, row, 1);
                    if (row.opcode == ir::opcode_t::string_contains || row.opcode == ir::opcode_t::string_starts_with || row.opcode == ir::opcode_t::string_ends_with)
                    {
                        // 10's methods (005/05-2), by core's routines.
                        core::string_view_t text = _view(*left);
                        core::string_view_t sought = _view(*right);
                        uint32_t offset = 0;
                        bool holds = row.opcode == ir::opcode_t::string_contains ? core::find_bytes(text, sought, &offset) : row.opcode == ir::opcode_t::string_starts_with ? core::starts_with(text, sought) : core::ends_with(text, sought);
                        machine.values.data[frame->base + row.first_result] = holds ? 1 : 0;
                        break;
                    }
                    if (row.opcode != ir::opcode_t::equal_structures && row.opcode != ir::opcode_t::not_equal_structures)
                    {
                        // A string ordering, by bytes.
                        int32_t order = _order(*left, *right);
                        bool holds = row.opcode == ir::opcode_t::string_less ? order < 0 : row.opcode == ir::opcode_t::string_less_equal ? order <= 0 : row.opcode == ir::opcode_t::string_greater ? order > 0 : order >= 0;
                        machine.values.data[frame->base + row.first_result] = holds ? 1 : 0;
                        break;
                    }
                    bool equal = true;
                    bool exhausted = false;
                    if (!_equal_records(&machine, _access_type(&machine, *frame, row, 0), left, right, &outcome->steps, limits.step_budget, &equal, &exhausted))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (exhausted)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function); // R33: at the comparison
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = (equal == (row.opcode == ir::opcode_t::equal_structures)) ? 1 : 0;
                    break;
                }
                case ir::form_t::append:
                case ir::form_t::join:
                case ir::form_t::slice:
                    ran = _string_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::text:
                    ran = _text_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::find:
                {
                    // The first occurrence's offset, present, or an empty `?int`, its value 0 (005/04 R5).
                    uint64_t *to = _leaf(&machine, *frame, row, 0);
                    uint32_t offset = 0;
                    bool found = core::find_bytes(_view(*_leaf(&machine, *frame, row, 1)), _view(*_leaf(&machine, *frame, row, 2)), &offset);
                    ir::type_t optional = _access_type(&machine, *frame, row, 0);
                    to[_field_leaf(program, optional, ir::OPTIONAL_PAYLOAD)] = found ? offset : 0;
                    to[_field_leaf(program, optional, ir::OPTIONAL_PRESENCE)] = found ? 1 : 0;
                    break;
                }
                case ir::form_t::trim:
                    ran = _trim(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::strings_call:
                    ran = _strings_call(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::array_measure:
                case ir::form_t::array_load:
                case ir::form_t::array_store:
                case ir::form_t::array_push:
                case ir::form_t::array_pop:
                case ir::form_t::array_slice:
                case ir::form_t::array_record_load:
                case ir::form_t::array_record_store:
                case ir::form_t::array_record_push:
                case ir::form_t::array_record_pop:
                case ir::form_t::array_split:
                    ran = _array_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::fixed_load:
                case ir::form_t::fixed_store:
                case ir::form_t::fixed_record_load:
                case ir::form_t::fixed_record_store:
                case ir::form_t::fixed_fill:
                case ir::form_t::fixed_record_fill:
                    _fixed_operation(&machine, frame, row, outcome);
                    break;
                case ir::form_t::fixed_slice:
                    ran = _fixed_slice(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::element_reference:
                    ran = _element_reference(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::array_call:
                    ran = _array_call(&machine, frame, row, outcome, limits.step_budget) ? ran : ran_t::refused;
                    break;
                case ir::form_t::map_call:
                    ran = _map_call(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::span_call:
                    ran = _span_operation(&machine, frame, row, outcome) ? ran : ran_t::refused;
                    break;
                case ir::form_t::vector_call:
                    _vector_operation(&machine, frame, row, outcome);
                    break;
                case ir::form_t::map_measure:
                    machine.values.data[frame->base + row.first_result] = _map_length(*_leaf(&machine, *frame, row, 0));
                    break;
                case ir::form_t::measure:
                    machine.values.data[frame->base + row.first_result] = _length(*_leaf(&machine, *frame, row, 0));
                    break;
                case ir::form_t::byte:
                {
                    uint64_t leaf = *_leaf(&machine, *frame, row, 0);
                    int64_t offset = static_cast<int32_t>(_read(&machine, *frame, operands[0]));
                    if (offset < 0 || offset >= _length(leaf))
                    {
                        _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = _bytes(leaf)[offset];
                    break;
                }
                case ir::form_t::decode:
                {
                    // The code point at a character's first byte, or the next one's offset.
                    uint64_t leaf = *_leaf(&machine, *frame, row, 0);
                    int64_t offset = static_cast<int32_t>(_read(&machine, *frame, operands[0]));
                    if (offset < 0 || offset >= _length(leaf))
                    {
                        _trapped(outcome, ir::trap_t::index_out_of_bounds, row.range, frame->function);
                        break;
                    }
                    uint32_t code_point = 0;
                    uint32_t taken = core::decode_utf8(reinterpret_cast<const char *>(_bytes(leaf)) + offset, _length(leaf) - static_cast<uint32_t>(offset), &code_point);
                    if (taken == 0)
                    {
                        _trapped(outcome, ir::trap_t::string_boundary, row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = row.opcode == ir::opcode_t::string_decode ? code_point : static_cast<uint32_t>(offset) + taken;
                    break;
                }
                case ir::form_t::overflow:
                case ir::form_t::fits:
                {
                    // Whether its operation traps, as core's evaluator says (005/04 R7): an overflow's is true, a fit's
                    // false, then.
                    uint64_t bits[2] = {_read(&machine, *frame, operands[0]), row.operand_count > 1 ? _read(&machine, *frame, operands[1]) : 0};
                    ir::type_t first = _type(&machine, *frame, operands[0]);
                    core::scalar_kind_t kind = info.form == ir::form_t::fits ? ir::scalar_kind(ir::type_t{row.immediate}) : ir::scalar_kind(first);
                    uint64_t result = 0;
                    bool trapped = core::evaluate(ir::tested_operation(row.opcode), kind, ir::scalar_kind(first), {.data = bits, .count = row.operand_count}, &result) != core::scalar_trap_t::none;
                    machine.values.data[frame->base + row.first_result] = trapped == (info.form == ir::form_t::overflow) ? 1 : 0;
                    break;
                }
                default:
                {
                    uint64_t result = 0;
                    core::scalar_trap_t trap = _evaluate(&machine, *frame, row, &result);
                    if (trap != core::scalar_trap_t::none)
                    {
                        _trapped(outcome, ir::trap_of(trap), row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = result;
                    break;
                }
                }
            }
            // A trap in an inlined call's row is reported in the function that the row came from (008/03 T3).
            if (outcome->trap != ir::trap_t::none && machine.frames.count > 0 && last_inlined != 0)
            {
                outcome->function = ir::reported_in(program, machine.frames.data[machine.frames.count - 1].function, last_inlined, &outcome->range);
            }
            // A trap inside a function with no source is reported at the innermost frame below it that has a place:
            // its caller's call (006/01 R24), as the evaluator and the VM report it, read before the frames go.
            for (uint32_t top = machine.frames.count; outcome->trap != ir::trap_t::none && top > 1 && machine.frames.data[top - 1].function == outcome->function && program->functions.data[outcome->function].no_source; top--)
            {
                const _frame_t &caller = machine.frames.data[top - 2];
                outcome->range = program->functions.data[caller.function].instructions.data[machine.frames.data[top - 1].call].range;
                outcome->function = caller.function;
            }
            // What a trap or a refusal left: every frame's own strings, then the host's places', then the program's.
            while (machine.frames.count > 0)
            {
                _release_frame(&machine, machine.frames.data[--machine.frames.count]);
            }
            for (uint32_t index = 0, place = 0; index < entry.signature.parameter_count + entry.signature.result_count && place < places.count; index++)
            {
                if (ir::is_structure(signature_types[index]) && index < entry.signature.parameter_count + entry.signature.result_count - entry.signature.write_back_count)
                {
                    _release_all(&machine, signature_types[index], _place_of(&machine, places.data[place++]));
                }
            }
            for (uint32_t index = 0; index < machine.array_pool.count; index++)
            {
                if (machine.array_pool.data[index] != 0)
                {
                    core::free(allocator, _array(machine.array_pool.data[index]), static_cast<size_t>(_array_bytes(_array(machine.array_pool.data[index]))), alignof(_array_t));
                }
            }
            core::destroy(&machine.array_pool);
            for (uint32_t index = 0; index < machine.map_pool.count; index++)
            {
                core::free(allocator, _map(machine.map_pool.data[index]), static_cast<size_t>(_map_bytes(_map(machine.map_pool.data[index]))), alignof(_map_t));
            }
            core::destroy(&machine.map_pool);
            for (uint32_t index = 0; index < machine.pool.count; index++)
            {
                if (machine.pool.data[index] != 0)
                {
                    core::free(allocator, _string(machine.pool.data[index]), sizeof(_string_t) + _string(machine.pool.data[index])->capacity, alignof(_string_t));
                }
            }
            core::destroy(&machine.pool);
            core::destroy(&machine.string_first);
            core::destroy(&machine.string_count);
            core::destroy(&machine.string_leaves);
            core::destroy(&machine.frames);
            core::destroy(&machine.values);
            core::destroy(&machine.moved);
            core::destroy(&machine.bindings);
            core::destroy(&machine.leaves);
            core::destroy(&places);
            PYCO_SCRIPT_ASSERT(core::live_count(&capped_run) == 0, "the run's machine given back whole");
            ran = ran == ran_t::refused && core::past_limit(&capped_run) > 0 ? ran_t::capped : ran;
            ran = ran == ran_t::refused && machine.unpaid_spent ? ran_t::unpaid : ran; // AQ201
            core::destroy(&capped_run);
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
            core::destroy(&outcome->text);
            core::destroy(&outcome->elements);
            core::destroy(&outcome->message);
        }

        static bool _differs(core::string_builder_t *difference, const char *what, uint64_t first, uint64_t second)
        {
            return core::append(difference, core::text(what)) && core::append(difference, core::text(" ")) && core::append_unsigned(difference, first) && core::append(difference, core::text(" and ")) &&
                   core::append_unsigned(difference, second);
        }

        bool same(const outcome_t *first, const outcome_t *second, core::string_builder_t *difference)
        {
            if (first->trap != second->trap)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("one ")) && core::append(difference, first->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(first->trap)) &&
                                   core::append(difference, core::text(", the other ")) && core::append(difference, second->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(second->trap)));
                return false;
            }
            if (first->trap != ir::trap_t::none && (first->function != second->function || first->range.start._value != second->range.start._value || first->range.end._value != second->range.end._value))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the trap is in function ")) && core::append_unsigned(difference, first->function) && core::append(difference, core::text(" at location ")) &&
                                   core::append_unsigned(difference, first->range.start._value) && core::append(difference, core::text(", and in function ")) && core::append_unsigned(difference, second->function) &&
                                   core::append(difference, core::text(" at location ")) && core::append_unsigned(difference, second->range.start._value));
                return false;
            }
            if (first->has_message != second->has_message || !core::equal(core::view(&first->message), core::view(&second->message)))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the traps' messages differ: \"")) && core::append(difference, core::view(&first->message)) && core::append(difference, core::text("\" and \"")) &&
                                   core::append(difference, core::view(&second->message)) && core::append(difference, core::text("\"")));
                return false;
            }
            if (first->results.count != second->results.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result counts are", first->results.count, second->results.count));
                return false;
            }
            // A struct result is its leaves in `results`, so the declared results' types are compared apart, each
            // index within its own array (005/03: a struct result's leaves outnumber the types).
            if (first->types.count != second->types.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result types' counts are", first->types.count, second->types.count));
                return false;
            }
            for (uint32_t index = 0; index < first->types.count; index++)
            {
                if (!ir::same(first->types.data[index], second->types.data[index]))
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's types are", first->types.data[index]._value, second->types.data[index]._value));
                    return false;
                }
            }
            for (uint32_t index = 0; index < first->results.count; index++)
            {
                if (first->results.data[index] != second->results.data[index])
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's bits are", first->results.data[index], second->results.data[index]));
                    return false;
                }
            }
            // The strings' bytes, each at its place, which the bits above held alike.
            if (first->text.count != second->text.count || (first->text.count > 0 && memcmp(first->text.data, second->text.data, first->text.count) != 0))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("a string result's bytes differ")));
                return false;
            }
            // The arrays' elements, each at its place, which the bits above held alike (005/06).
            if (first->elements.count != second->elements.count || (first->elements.count > 0 && memcmp(first->elements.data, second->elements.data, sizeof(uint64_t) * first->elements.count) != 0))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("an array result's elements differ")));
                return false;
            }
            if (first->steps != second->steps)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the steps are", first->steps, second->steps));
                return false;
            }
            if (first->deepest != second->deepest)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the deepest levels are", first->deepest, second->deepest));
                return false;
            }
            return true;
        }
    } // namespace interpreter
} // namespace pyco_script
