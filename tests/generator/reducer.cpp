// generator/reducer.cpp - a failing program reduced to the smallest that still fails (plans/003 10 R4): its recorded
// ranges deleted or replaced, the largest first, while the caller's check says the failure holds.

#include "generator.h"

#include <time.h>

namespace pyco_script
{
    namespace generator
    {
        // Of processor time, which a machine under load stretches far less than the wall's: a reduction bounded by the
        // wall stopped unfinished beside other runs (006-04-3b's fuzz preset).
        static uint64_t _milliseconds()
        {
            return static_cast<uint64_t>(clock()) * 1000 / CLOCKS_PER_SEC;
        }

        bool copy(const program_t *program, program_t *copied)
        {
            const allocator_t *allocator = program->allocator;
            *copied = *program;
            copied->bytes = {.allocator = allocator};
            copied->files = {.allocator = allocator};
            copied->ranges = {.allocator = allocator};
            copied->pressure = {.allocator = allocator};
            copied->twins = {.allocator = allocator};
            copied->twin_bytes = {.allocator = allocator};
            copied->generic_pairs = {.allocator = allocator};
            copied->module = {.allocator = allocator};
            bool kept = core::resize(&copied->bytes, program->bytes.count) && core::resize(&copied->files, program->files.count) && core::resize(&copied->ranges, program->ranges.count) && core::resize(&copied->pressure, program->pressure.count) && core::resize(&copied->twins, program->twins.count) &&
                        core::resize(&copied->twin_bytes, program->twin_bytes.count) && core::resize(&copied->generic_pairs, program->generic_pairs.count) && core::resize(&copied->module, program->module.count);
            for (uint32_t at = 0; kept && at < program->module.count; at++)
            {
                copied->module.data[at] = program->module.data[at];
            }
            for (uint32_t at = 0; kept && at < program->bytes.count; at++)
            {
                copied->bytes.data[at] = program->bytes.data[at];
            }
            for (uint32_t at = 0; kept && at < program->files.count; at++)
            {
                copied->files.data[at] = program->files.data[at];
            }
            for (uint32_t at = 0; kept && at < program->ranges.count; at++)
            {
                copied->ranges.data[at] = program->ranges.data[at];
            }
            for (uint32_t at = 0; kept && at < program->pressure.count; at++)
            {
                copied->pressure.data[at] = program->pressure.data[at];
            }
            for (uint32_t at = 0; kept && at < program->twins.count; at++)
            {
                copied->twins.data[at] = program->twins.data[at];
            }
            for (uint32_t at = 0; kept && at < program->twin_bytes.count; at++)
            {
                copied->twin_bytes.data[at] = program->twin_bytes.data[at];
            }
            for (uint32_t at = 0; kept && at < program->generic_pairs.count; at++)
            {
                copied->generic_pairs.data[at] = program->generic_pairs.data[at];
            }
            if (!kept)
            {
                destroy(copied);
            }
            return kept;
        }

        // A literal of `type`, the zero of its kind, which an expression's range is replaced with.
        static const char *_zero(ir::type_t type)
        {
            static const char *const ZEROS[] = {"", "false", "int8(0)", "int16(0)", "int(0)", "int64(0)", "uint8(0)", "uint16(0)", "uint32(0)", "uint64(0)", "float(0)", "float64(0)"};
            return type._value < PYCO_SCRIPT_COUNT_OF(ZEROS) ? ZEROS[type._value] : "";
        }

        // `program` with range `chosen` deleted, or replaced by its zero, into `candidate`; the other ranges moved with
        // the text, those inside it dropped. False when the allocator refused, or the range is its zero already.
        static bool _candidate(const program_t *program, uint32_t chosen, program_t *candidate, bool *refused)
        {
            const range_t range = program->ranges.data[chosen];
            core::string_view_t replacement = core::text(range.kind == range_kind_t::expression ? _zero(range.type) : "");
            const file_t &file = program->files.data[range.file];
            core::string_view_t replaced = {.data = program->bytes.data + file.text_first + range.first, .length = range.end - range.first};
            if (core::equal(replaced, replacement))
            {
                return false;
            }
            const allocator_t *allocator = program->allocator;
            *candidate = *program;
            candidate->bytes = {.allocator = allocator};
            candidate->files = {.allocator = allocator};
            candidate->ranges = {.allocator = allocator};
            candidate->pressure = {.allocator = allocator};
            // No twins: a twin's failure is never reduced (it is its own reduction), so a candidate's failure is the
            // program's, and its twins would only cost each judgment their side programs.
            candidate->twins = {.allocator = allocator};
            candidate->twin_bytes = {.allocator = allocator};
            candidate->generic_pairs = {.allocator = allocator};
            candidate->module = {.allocator = allocator};
            bool kept = core::resize(&candidate->module, program->module.count);
            for (uint32_t at = 0; kept && at < program->module.count; at++)
            {
                candidate->module.data[at] = program->module.data[at];
            }
            int64_t delta = static_cast<int64_t>(replacement.length) - static_cast<int64_t>(range.end - range.first);
            // Every file's path and text again, the chosen one's with the range replaced.
            for (uint32_t index = 0; index < program->files.count && kept; index++)
            {
                const file_t &from = program->files.data[index];
                file_t to = {.path_first = candidate->bytes.count, .path_length = from.path_length, .text_first = 0, .text_length = 0};
                for (uint32_t at = 0; at < from.path_length && kept; at++)
                {
                    kept = core::push(&candidate->bytes, program->bytes.data[from.path_first + at]);
                }
                to.text_first = candidate->bytes.count;
                for (uint32_t at = 0; at < from.text_length && kept; at++)
                {
                    if (index == range.file && at == range.first)
                    {
                        for (uint32_t written = 0; written < replacement.length && kept; written++)
                        {
                            kept = core::push(&candidate->bytes, replacement.data[written]);
                        }
                    }
                    if (index == range.file && at >= range.first && at < range.end)
                    {
                        continue;
                    }
                    kept = kept && core::push(&candidate->bytes, program->bytes.data[from.text_first + at]);
                }
                if (index == range.file && range.first == from.text_length)
                {
                    for (uint32_t written = 0; written < replacement.length && kept; written++)
                    {
                        kept = core::push(&candidate->bytes, replacement.data[written]);
                    }
                }
                to.text_length = candidate->bytes.count - to.text_first;
                kept = kept && core::push(&candidate->files, to);
            }
            for (uint32_t index = 0; index < program->ranges.count && kept; index++)
            {
                range_t moved = program->ranges.data[index];
                if (index == chosen || moved.file != range.file)
                {
                    kept = index == chosen || core::push(&candidate->ranges, moved);
                    continue;
                }
                bool inside = moved.first >= range.first && moved.end <= range.end;
                bool encloses = moved.first <= range.first && moved.end >= range.end;
                if (inside)
                {
                    continue;
                }
                if (encloses)
                {
                    moved.end = static_cast<uint32_t>(static_cast<int64_t>(moved.end) + delta);
                }
                else if (moved.first >= range.end)
                {
                    moved.first = static_cast<uint32_t>(static_cast<int64_t>(moved.first) + delta);
                    moved.end = static_cast<uint32_t>(static_cast<int64_t>(moved.end) + delta);
                }
                kept = core::push(&candidate->ranges, moved);
            }
            for (uint32_t at = 0; at < program->pressure.count && kept; at++)
            {
                kept = core::push(&candidate->pressure, program->pressure.data[at]);
            }
            // The pairs stay: one whose instance or twin the reduction removed is passed over by the oracle.
            for (uint32_t at = 0; at < program->generic_pairs.count && kept; at++)
            {
                kept = core::push(&candidate->generic_pairs, program->generic_pairs.data[at]);
            }
            if (!kept)
            {
                destroy(candidate);
                *refused = true;
            }
            return kept;
        }

        // Whether range `a` goes before `b` in a pass: the larger first, so a whole function goes before the statements
        // inside it, and of two alike the earlier written.
        static bool _before(const program_t *program, uint32_t a, uint32_t b)
        {
            uint32_t a_size = program->ranges.data[a].end - program->ranges.data[a].first;
            uint32_t b_size = program->ranges.data[b].end - program->ranges.data[b].first;
            return a_size != b_size ? a_size > b_size : a < b;
        }

        static void _sift(const program_t *program, core::array_t<uint32_t> *order, uint32_t root, uint32_t count)
        {
            while (2 * root + 1 < count)
            {
                uint32_t child = 2 * root + 1;
                // The heap keeps the range that goes last at its root, so the order comes out first to last.
                if (child + 1 < count && _before(program, order->data[child], order->data[child + 1]))
                {
                    child++;
                }
                if (!_before(program, order->data[root], order->data[child]))
                {
                    return;
                }
                uint32_t held = order->data[root];
                order->data[root] = order->data[child];
                order->data[child] = held;
                root = child;
            }
        }

        // The program's ranges in a pass's order, by a heap sort, since a pass orders them again after each change.
        static bool _order(const program_t *program, core::array_t<uint32_t> *order)
        {
            if (!core::resize(order, program->ranges.count))
            {
                return false;
            }
            for (uint32_t index = 0; index < order->count; index++)
            {
                order->data[index] = index;
            }
            for (uint32_t root = order->count / 2; root > 0; root--)
            {
                _sift(program, order, root - 1, order->count);
            }
            for (uint32_t count = order->count; count > 1; count--)
            {
                uint32_t held = order->data[0];
                order->data[0] = order->data[count - 1];
                order->data[count - 1] = held;
                _sift(program, order, 0, count - 1);
            }
            return true;
        }

        bool reduce(program_t *program, holds_function_t holds, void *user_data, uint32_t candidates_most, uint64_t milliseconds_most, reduced_t *reduced)
        {
            *reduced = {};
            uint64_t started = _milliseconds();
            core::array_t<uint32_t> order = {.allocator = program->allocator};
            bool refused = false;
            bool changed = true;
            while (changed && !refused)
            {
                changed = false;
                // One pass over the ranges, the largest first. A range taken away changes the others, so the order is
                // made again, and the pass goes on from the same place in it: about one candidate a range a pass. The
                // passes go on until one keeps nothing.
                refused = !_order(program, &order);
                uint32_t at = 0;
                while (at < order.count && !refused)
                {
                    if (reduced->candidates >= candidates_most || _milliseconds() - started >= milliseconds_most)
                    {
                        reduced->milliseconds = _milliseconds() - started;
                        core::destroy(&order);
                        return true;
                    }
                    program_t candidate = {};
                    if (!_candidate(program, order.data[at], &candidate, &refused))
                    {
                        at++;
                        continue;
                    }
                    reduced->candidates++;
                    if (holds(user_data, &candidate))
                    {
                        destroy(program);
                        *program = candidate;
                        reduced->kept++;
                        changed = true;
                        refused = !_order(program, &order);
                    }
                    else
                    {
                        destroy(&candidate);
                        at++;
                    }
                }
            }
            reduced->finished = !refused;
            reduced->milliseconds = _milliseconds() - started;
            core::destroy(&order);
            return !refused;
        }
    } // namespace generator
} // namespace pyco_script
