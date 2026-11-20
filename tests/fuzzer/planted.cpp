// tests/fuzzer/planted.cpp - the self-tests' planted targets (plans/003 10 R22), the one file of the tests built with
// the coverage instrumentation on the `fuzz` preset (tests/CMakeLists.txt), since feedback reads the counters of
// instrumented code alone and the library holds no such target.
// - `planted_magic` fails only when the input begins with the four bytes "Pyco Script", each tested on its own, and
//   then holds a 32-bit magic value. Feedback keeps each byte won, so the four are reached one at a time; the magic, at
//   2^-32 a draw, is reached only through the compare's operands. A volatile write between the tests keeps the compiler
//   from merging the four byte tests into one compare of 32 bits, which the operands alone would solve.
// - `planted_crash` traps when the input holds "PYCO!" anywhere, as an assert would, for the mapped file's case.
// - `planted_hang` never returns when the input holds "HANG!" anywhere, for the hang bound's case (R19).
// - `planted_spread` never fails: an input's first byte, 0 to 63, takes a case of its own, so 64 inputs each add
//   coverage and a merge keeps every one of them (AQ322's case, the corpus's entries past a small cap).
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
            volatile uint8_t _spread[64] = {};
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

        bool planted_spread(void *user_data, const uint8_t *data, size_t size)
        {
            static_cast<void>(user_data);
            if (size == 0)
            {
                return true;
            }
            switch (data[0] & 63)
            {
            case 0:
                _spread[0] = 1;
                break;
            case 1:
                _spread[1] = 1;
                break;
            case 2:
                _spread[2] = 1;
                break;
            case 3:
                _spread[3] = 1;
                break;
            case 4:
                _spread[4] = 1;
                break;
            case 5:
                _spread[5] = 1;
                break;
            case 6:
                _spread[6] = 1;
                break;
            case 7:
                _spread[7] = 1;
                break;
            case 8:
                _spread[8] = 1;
                break;
            case 9:
                _spread[9] = 1;
                break;
            case 10:
                _spread[10] = 1;
                break;
            case 11:
                _spread[11] = 1;
                break;
            case 12:
                _spread[12] = 1;
                break;
            case 13:
                _spread[13] = 1;
                break;
            case 14:
                _spread[14] = 1;
                break;
            case 15:
                _spread[15] = 1;
                break;
            case 16:
                _spread[16] = 1;
                break;
            case 17:
                _spread[17] = 1;
                break;
            case 18:
                _spread[18] = 1;
                break;
            case 19:
                _spread[19] = 1;
                break;
            case 20:
                _spread[20] = 1;
                break;
            case 21:
                _spread[21] = 1;
                break;
            case 22:
                _spread[22] = 1;
                break;
            case 23:
                _spread[23] = 1;
                break;
            case 24:
                _spread[24] = 1;
                break;
            case 25:
                _spread[25] = 1;
                break;
            case 26:
                _spread[26] = 1;
                break;
            case 27:
                _spread[27] = 1;
                break;
            case 28:
                _spread[28] = 1;
                break;
            case 29:
                _spread[29] = 1;
                break;
            case 30:
                _spread[30] = 1;
                break;
            case 31:
                _spread[31] = 1;
                break;
            case 32:
                _spread[32] = 1;
                break;
            case 33:
                _spread[33] = 1;
                break;
            case 34:
                _spread[34] = 1;
                break;
            case 35:
                _spread[35] = 1;
                break;
            case 36:
                _spread[36] = 1;
                break;
            case 37:
                _spread[37] = 1;
                break;
            case 38:
                _spread[38] = 1;
                break;
            case 39:
                _spread[39] = 1;
                break;
            case 40:
                _spread[40] = 1;
                break;
            case 41:
                _spread[41] = 1;
                break;
            case 42:
                _spread[42] = 1;
                break;
            case 43:
                _spread[43] = 1;
                break;
            case 44:
                _spread[44] = 1;
                break;
            case 45:
                _spread[45] = 1;
                break;
            case 46:
                _spread[46] = 1;
                break;
            case 47:
                _spread[47] = 1;
                break;
            case 48:
                _spread[48] = 1;
                break;
            case 49:
                _spread[49] = 1;
                break;
            case 50:
                _spread[50] = 1;
                break;
            case 51:
                _spread[51] = 1;
                break;
            case 52:
                _spread[52] = 1;
                break;
            case 53:
                _spread[53] = 1;
                break;
            case 54:
                _spread[54] = 1;
                break;
            case 55:
                _spread[55] = 1;
                break;
            case 56:
                _spread[56] = 1;
                break;
            case 57:
                _spread[57] = 1;
                break;
            case 58:
                _spread[58] = 1;
                break;
            case 59:
                _spread[59] = 1;
                break;
            case 60:
                _spread[60] = 1;
                break;
            case 61:
                _spread[61] = 1;
                break;
            case 62:
                _spread[62] = 1;
                break;
            case 63:
                _spread[63] = 1;
                break;
            default:
                break;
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
