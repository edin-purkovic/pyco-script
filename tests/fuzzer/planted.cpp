// tests/fuzzer/planted.cpp - the self-tests' planted targets (plans/003 10 R22), the one file of the tests built with
// the coverage instrumentation on the `fuzz` preset (tests/CMakeLists.txt), since feedback reads the counters of
// instrumented code alone and the library holds no such target.
// - `planted_magic` fails only when the input begins with the four bytes "Pyco Script", each tested on its own, and
//   then holds a 32-bit magic value. Feedback keeps each byte won, so the four are reached one at a time; the magic, at
//   2^-32 a draw, is reached only through the compare's operands. A volatile write between the tests keeps the compiler
//   from merging the four byte tests into one compare of 32 bits, which the operands alone would solve.
// - `planted_crash` traps when the input holds "PYCO!" anywhere, as an assert would, for the mapped file's case.
// - `planted_hang` never returns when the input holds "HANG!" anywhere, for the hang bound's case (R19).
// - `planted_keyword` fails when the input holds KEYWORD anywhere, a target behind a keyword (plans/003 10 Q21): it
//   compares through libc's memcmp, by a pointer the compiler can't see through, so the compare is neither traced nor
//   a loop whose counts feedback could climb, and only the dictionary writes the word in.

#include "planted.h"

#include <string.h>

namespace pyco_script
{
    namespace planted
    {
        namespace
        {
            // A mark per byte of "Pyco Script" won, only stored: a compare here would be traced too, and its operands
            // would crowd the magic's out of the compare ring, which the cases measure.
            volatile uint8_t _reached[5] = {};
            volatile uint64_t _spun = 0;
            int (*volatile _memcmp)(const void *, const void *, size_t) = memcmp;
        } // namespace

        bool planted_magic(void *user_data, const uint8_t *data, size_t size)
        {
            static_cast<void>(user_data);
            if (size < 8 || data[0] != 'P')
            {
                return true;
            }
            _reached[1] = 1;
            if (data[1] != 'y')
            {
                return true;
            }
            _reached[2] = 1;
            if (data[2] != 'c')
            {
                return true;
            }
            _reached[3] = 1;
            if (data[3] != 'o')
            {
                return true;
            }
            _reached[4] = 1;
            uint32_t magic = 0;
            memcpy(&magic, data + 4, 4);
            return magic != MAGIC;
        }

        bool planted_crash(void *user_data, const uint8_t *data, size_t size)
        {
            static_cast<void>(user_data);
            for (size_t at = 0; at + 5 <= size; at++)
            {
                if (memcmp(data + at, "PYCO!", 5) == 0)
                {
                    __builtin_trap();
                }
            }
            return true;
        }

        bool planted_hang(void *user_data, const uint8_t *data, size_t size)
        {
            static_cast<void>(user_data);
            for (size_t at = 0; at + 5 <= size; at++)
            {
                if (memcmp(data + at, "HANG!", 5) == 0)
                {
                    // A volatile write a turn, so the loop is the program's behaviour and stays.
                    for (;;)
                    {
                        _spun = _spun + 1;
                    }
                }
            }
            return true;
        }

        bool planted_keyword(void *user_data, const uint8_t *data, size_t size)
        {
            static_cast<void>(user_data);
            size_t length = strlen(KEYWORD);
            for (size_t at = 0; at + length <= size; at++)
            {
                if (_memcmp(data + at, KEYWORD, length) == 0)
                {
                    return false;
                }
            }
            return true;
        }

        uint32_t planted_depth()
        {
            uint32_t depth = 0;
            for (uint32_t at = 1; at < 5; at++)
            {
                depth = _reached[at] != 0 ? at : depth;
            }
            return depth;
        }

        void planted_reset()
        {
            for (uint32_t at = 0; at < 5; at++)
            {
                _reached[at] = 0;
            }
        }
    } // namespace planted
} // namespace pyco_script
