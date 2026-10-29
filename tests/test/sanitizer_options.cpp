// test/sanitizer_options.cpp - the sanitizers' default options for every suite built with them (the sanitize preset),
// which their runtime asks the program for at startup. On macOS a finding otherwise ends in abort(), which writes a
// crash report into the user's Library; with abort_on_error=0 it exits with status 1, which fails its suite just the
// same. ASAN_OPTIONS and UBSAN_OPTIONS still override these. abort_on_error is a flag the two runtimes share, so in
// the combined runtime the sanitize preset links either function would set it for both; each is given, so that a build
// with only one of the two sanitizers is covered as well.
//
// tests/CMakeLists.txt adds this file to each suite's own sources, not to pyco-script-test: Apple's linker does not let
// a definition from an archive member replace the runtime's weak default, so there it would be silently ignored. The
// pyco-script-sanitizer-options-* ctest entries read the values back.

extern "C" const char *__asan_default_options();
extern "C" const char *__ubsan_default_options();

extern "C" const char *__asan_default_options()
{
    return "abort_on_error=0";
}

extern "C" const char *__ubsan_default_options()
{
    return "abort_on_error=0";
}
