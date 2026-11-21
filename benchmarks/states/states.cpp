// benchmarks/states/states.cpp - states' C++ references (runner/benchmarks.h): the enum a tag and its payload's int32,
// as the VM lays out an enum of int32 payloads; the result of a step a struct of whether it succeeded, its distance and
// its failure's cell, which the caller passes up as `try` does; the optional target a bool beside its value; the method
// and the two functions noinline, so each call stays a call as Pyco Script makes it. The array of entities grows by
// doubling from 4, as the VM's (06 R5). Its integer operations can't trap but the round's total of the distances
// moved, which the checked reference adds by `add_checked`: a position stays under 97 + 4 (a goal is at most 69, a
// blocked cell's next 98), and the other counters are bounded by the rounds, as the total is not.

#include "runner/benchmarks.h"

#include <stdlib.h>

namespace benchmarks
{
    enum class _tag_t : int32_t
    {
        idle,
        moving,
        waiting,
        done,
    };

    struct _phase_t
    {
        _tag_t tag;
        int32_t payload; // a moving one's speed, a waiting one's ticks
    };

    struct _entity_t
    {
        int32_t id;
        int32_t position;
        _phase_t phase;
    };

    struct _stepped_t
    {
        bool ok;
        int32_t value;   // the distance moved
        int32_t blocked; // the failure's cell
    };

    static BENCHMARK_NOINLINE bool _target_of(int32_t id, int32_t *target)
    {
        if (id % 3 == 0)
        {
            *target = id % 50 + 20;
            return true;
        }
        return false;
    }

    static BENCHMARK_NOINLINE _stepped_t _step(_entity_t *self, int32_t goal)
    {
        switch (self->phase.tag)
        {
        case _tag_t::idle:
            self->phase = {.tag = _tag_t::moving, .payload = self->id % 4 + 1};
            return {.ok = true, .value = 0, .blocked = 0};
        case _tag_t::moving:
        {
            int32_t speed = self->phase.payload;
            self->position += speed;
            if (self->position % 97 == 0)
            {
                return {.ok = false, .value = 0, .blocked = self->position};
            }
            if (self->position >= goal)
            {
                self->phase = {.tag = _tag_t::waiting, .payload = self->id % 3 + 1};
            }
            return {.ok = true, .value = speed, .blocked = 0};
        }
        case _tag_t::waiting:
        {
            int32_t ticks = self->phase.payload;
            self->phase = ticks > 1 ? _phase_t{.tag = _tag_t::waiting, .payload = ticks - 1} : _phase_t{.tag = _tag_t::done, .payload = 0};
            return {.ok = true, .value = 0, .blocked = 0};
        }
        case _tag_t::done:
            self->phase = {.tag = _tag_t::idle, .payload = 0};
            self->position = 0;
            return {.ok = true, .value = 0, .blocked = 0};
        }
        return {.ok = true, .value = 0, .blocked = 0};
    }

    static BENCHMARK_NOINLINE _stepped_t _advance(_entity_t *item)
    {
        int32_t goal = 60;
        int32_t target = 0;
        if (_target_of(item->id, &target))
        {
            goal = target;
        }
        _stepped_t moved = _step(item, goal);
        if (!moved.ok)
        {
            return moved;
        }
        return {.ok = true, .value = moved.value * 2, .blocked = 0};
    }

    static uint32_t _tag_of(_phase_t phase)
    {
        switch (phase.tag)
        {
        case _tag_t::idle:
            return 0;
        case _tag_t::moving:
            return static_cast<uint32_t>(1 + phase.payload * 4);
        case _tag_t::waiting:
            return static_cast<uint32_t>(2 + phase.payload * 4);
        case _tag_t::done:
            return 3;
        }
        return 0;
    }

    static constexpr int32_t _ENTITIES = 1000;

    static BENCHMARK_NOINLINE bool _states(int32_t rounds, bool checked, uint32_t *result)
    {
        _entity_t *items = nullptr;
        int32_t capacity = 0;
        for (int32_t id = 0; id < _ENTITIES; id++)
        {
            if (id == capacity)
            {
                capacity = capacity < 4 ? 4 : capacity * 2;
                auto *grown = static_cast<_entity_t *>(realloc(items, sizeof(_entity_t) * static_cast<uint32_t>(capacity)));
                if (grown == nullptr)
                {
                    free(items);
                    return false;
                }
                items = grown;
            }
            items[id] = {.id = id, .position = id % 90, .phase = {.tag = _tag_t::idle, .payload = 0}};
        }
        int32_t moved = 0;
        int32_t blocked = 0;
        for (int32_t round = 0; round < rounds; round++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < _ENTITIES; index++)
            {
                _stepped_t stepped = _advance(&items[index]);
                if (stepped.ok)
                {
                    if (checked && !add_checked(moved, stepped.value, &moved))
                    {
                        free(items);
                        return false;
                    }
                    moved += checked ? 0 : stepped.value;
                }
                else
                {
                    blocked += 1;
                    items[index].position = stepped.blocked + 1;
                }
            }
        }
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < _ENTITIES; index++)
        {
            h = (h ^ static_cast<uint32_t>(items[index].position)) * 16777619u;
            h = (h ^ _tag_of(items[index].phase)) * 16777619u;
        }
        h = (h ^ static_cast<uint32_t>(moved)) * 16777619u;
        free(items);
        *result = (h ^ static_cast<uint32_t>(blocked)) * 16777619u;
        return true;
    }

    uint64_t states(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _states(arguments[0], false, &value) ? value : UINT64_MAX;
    }

    bool states_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _states(arguments[0], true, &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
