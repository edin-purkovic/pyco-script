#pragma once
// tests/fuzzer/planted.h - the fuzzer's self-tests' planted targets (planted.cpp), each a fuzzer::target_t.

#include <stddef.h>
#include <stdint.h>

namespace pyco_script
{
    namespace planted
    {
        // The 32-bit value after "Pyco Script" that planted_magic fails on, little-endian in the input.
        constexpr uint32_t MAGIC = 0xC0DEF00Du;

        bool planted_magic(void *user_data, const uint8_t *data, size_t size);
        bool planted_crash(void *user_data, const uint8_t *data, size_t size);
        bool planted_hang(void *user_data, const uint8_t *data, size_t size);
        // Fails when the input holds KEYWORD, Pyco Script's longest keyword, anywhere.
        constexpr const char *KEYWORD = "interface";
        bool planted_keyword(void *user_data, const uint8_t *data, size_t size);
        // Never fails; an input's first byte, 0 to 63, takes a case of its own (AQ322).
        bool planted_spread(void *user_data, const uint8_t *data, size_t size);
        // The most bytes of "Pyco Script" (0 to 4) any input of planted_magic began with since the last planted_reset.
        uint32_t planted_depth();
        void planted_reset();
    } // namespace planted
} // namespace pyco_script
