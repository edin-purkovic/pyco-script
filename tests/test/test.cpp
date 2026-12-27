// test/test.cpp - the test runner (test/test.h): checking a suite's case table, reading the command line, running the
// selected cases and reporting them. Every line it writes goes through the run's output, so tests/runner/ can run the
// runner on tables of its own and read back what it said.

#include "test.h"

#include <pyco-script/src/core/atomic.h>
#include <pyco-script/src/internal.h>
#if PYCO_SCRIPT_COVERAGE
#include <pyco-script/src/vm/vm.h>
#if PYCO_SCRIPT_COVERAGE
#include <pyco-script/src/vm/vm_compile_time.h>
#endif
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// The watchdog's thread, lock and condition (CASE_SECONDS), the cases' threads (test.h, AQ38), the OS's entropy for a
// fresh seed (AQ48), and the process's peak memory (AQ91). The Windows branch is unbuilt here, in
// docs/claude/verification.md's by-hand list.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <psapi.h>
#else
#include <pthread.h>
#include <sys/random.h>
#include <sys/resource.h>
#endif
// A thread's processor clock (test.h).
#if defined(__APPLE__)
#include <libproc.h>
#include <mach/mach.h>
#include <unistd.h>
#endif
// A directory's files (test.h, list_files): FindFirstFileA is in <windows.h>.
#if !defined(_WIN32)
#include <dirent.h>
#endif

#if PYCO_SCRIPT_ADDRESS_SANITIZED
extern "C" int __asan_address_is_poisoned(const volatile void *address); // as the sanitizer's interface header has it
#endif

namespace pyco_script
{
    namespace test
    {
        constexpr uint32_t _LINE_SIZE = 1024;

        static void _write_standard_output(const char *line)
        {
            fputs(line, stdout);
            fputc('\n', stdout);
            fflush(stdout); // a case that crashes after a failure must not take the failure's line with it
        }

        static void _write(const output_t &output, const char *line)
        {
            if (output.write)
            {
                output.write(output.user_data, line);
            }
            else
            {
                _write_standard_output(line);
            }
        }

        // A fresh seed from the OS's entropy, so processes started at once each draw their own (AQ48: a seed of the
        // clock's second was shared by all four of a long fuzz's processes started together). False when the OS gave
        // none, which the run reports rather than fall back on the clock.
        static bool _fresh_seed(uint64_t *seed)
        {
#if defined(_WIN32)
            return BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(seed), sizeof(*seed), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
            return getentropy(seed, sizeof(*seed)) == 0;
#endif
        }

        // ---- the per-case time limit ------------------------------------------------------------------------------

        // A thread beside the run that waits until the running case has passed its limit. A case past it can't be
        // stopped inside its own process, so the watchdog writes the case's FAIL line and ends the process with exit
        // code 1 at once, never through abort(), which writes a crash report outside a debugger.
        //
        // The limit is of the processor's time, which is what a case takes on a machine of its own: a hang uses it up
        // as fast as it can, and a loaded machine, which gives a case a processor a third of the time, ends no case
        // that would have passed alone. A case that waits for what never comes uses none, so the wall clock bounds it
        // too, at _WAITING times the limit.
        constexpr uint64_t _WAITING = 4;

        struct _watchdog_t
        {
            const output_t *output;
            const char *program;
            uint32_t seconds;
            const char *case_name; // the case running, 0 between cases
            uint64_t worked_from;  // process_nanoseconds() when it began
            uint64_t waited_from;  // and wall_nanoseconds(), which a machine asleep does not count
            bool quit;
#if defined(_WIN32)
            CRITICAL_SECTION lock;
            CONDITION_VARIABLE changed;
            HANDLE thread;
#else
            pthread_mutex_t lock;
            pthread_cond_t changed;
            pthread_t thread;
#endif
        };

        // Wall-clock milliseconds, on the clock the watchdog's waits are timed by.
        static uint64_t _milliseconds()
        {
#if defined(_WIN32)
            return GetTickCount64();
#else
            struct timespec now = {};
            clock_gettime(CLOCK_REALTIME, &now);
            return static_cast<uint64_t>(now.tv_sec) * 1000 + static_cast<uint64_t>(now.tv_nsec) / 1000000;
#endif
        }

        // The run's lines, and standard output's too when the run writes elsewhere: the process ends here, so a run
        // nested in a case, whose output the case captures, must not end it silently (AQ54).
        static void _write_ending(const output_t &output, const char *line)
        {
            _write(output, line);
            if (output.write)
            {
                _write_standard_output(line);
            }
        }

        [[noreturn]] static void _past_limit(_watchdog_t *watchdog)
        {
            char line[_LINE_SIZE];
            double worked = static_cast<double>(process_nanoseconds() - watchdog->worked_from) * 1e-9;
            double waited = static_cast<double>(wall_nanoseconds() - watchdog->waited_from) * 1e-9;
            snprintf(line, sizeof(line), "FAIL %s: past its %u s limit, after %.1f s of the processor and %.1f s of the clock", watchdog->case_name, watchdog->seconds, worked, waited);
            _write_ending(*watchdog->output, line);
            snprintf(line, sizeof(line), "%s: case %s passed its time limit, so the run ends (--case-seconds=N)", watchdog->program, watchdog->case_name);
            _write_ending(*watchdog->output, line);
            fflush(stdout);
            _Exit(1);
        }

        // The milliseconds the running case has before it can have passed its limit, 0 once it has. By then a case the
        // machine gave less has worked less, so the watchdog looks again: each look leaves it less to wait, and a case
        // on a machine of its own is looked at once.
        static uint64_t _left(const _watchdog_t &watchdog)
        {
            uint64_t limit = static_cast<uint64_t>(watchdog.seconds) * 1000;
            uint64_t worked = (process_nanoseconds() - watchdog.worked_from) / 1000000;
            uint64_t waited = (wall_nanoseconds() - watchdog.waited_from) / 1000000;
            if (worked >= limit || waited >= limit * _WAITING)
            {
                return 0;
            }
            uint64_t work = limit - worked;
            uint64_t wait = limit * _WAITING - waited;
            return work < wait ? work : wait;
        }

#if defined(_WIN32)
        static DWORD WINAPI _watch(void *argument)
        {
            _watchdog_t *watchdog = static_cast<_watchdog_t *>(argument);
            EnterCriticalSection(&watchdog->lock);
            while (!watchdog->quit)
            {
                if (!watchdog->case_name)
                {
                    SleepConditionVariableCS(&watchdog->changed, &watchdog->lock, INFINITE);
                    continue;
                }
                uint64_t left = _left(*watchdog);
                if (left == 0)
                {
                    _past_limit(watchdog);
                }
                SleepConditionVariableCS(&watchdog->changed, &watchdog->lock, static_cast<DWORD>(left < INFINITE ? left : INFINITE - 1));
            }
            LeaveCriticalSection(&watchdog->lock);
            return 0;
        }
#else
        static void *_watch(void *argument)
        {
            _watchdog_t *watchdog = static_cast<_watchdog_t *>(argument);
            pthread_mutex_lock(&watchdog->lock);
            while (!watchdog->quit)
            {
                if (!watchdog->case_name)
                {
                    pthread_cond_wait(&watchdog->changed, &watchdog->lock);
                    continue;
                }
                uint64_t left = _left(*watchdog);
                if (left == 0)
                {
                    _past_limit(watchdog);
                }
                // Woken by the case's end, a spurious wake or the wait's end, the loop looks again in every case.
                uint64_t end = _milliseconds() + left;
                struct timespec until = {.tv_sec = static_cast<time_t>(end / 1000), .tv_nsec = static_cast<long>(end % 1000) * 1000000};
                pthread_cond_timedwait(&watchdog->changed, &watchdog->lock, &until);
            }
            pthread_mutex_unlock(&watchdog->lock);
            return nullptr;
        }
#endif

        static bool _start_watchdog(_watchdog_t *watchdog)
        {
#if defined(_WIN32)
            InitializeCriticalSection(&watchdog->lock);
            InitializeConditionVariable(&watchdog->changed);
            watchdog->thread = CreateThread(nullptr, 0, _watch, watchdog, 0, nullptr);
            if (!watchdog->thread)
            {
                DeleteCriticalSection(&watchdog->lock);
                return false;
            }
            return true;
#else
            if (pthread_mutex_init(&watchdog->lock, nullptr) != 0)
            {
                return false;
            }
            if (pthread_cond_init(&watchdog->changed, nullptr) != 0 || pthread_create(&watchdog->thread, nullptr, _watch, watchdog) != 0)
            {
                pthread_cond_destroy(&watchdog->changed);
                pthread_mutex_destroy(&watchdog->lock);
                return false;
            }
            return true;
#endif
        }

        // The case now running, its limit counted from now; or 0 once it has ended. `quit` ends the thread.
        static void _tell_watchdog(_watchdog_t *watchdog, const char *case_name, bool quit)
        {
#if defined(_WIN32)
            EnterCriticalSection(&watchdog->lock);
#else
            pthread_mutex_lock(&watchdog->lock);
#endif
            watchdog->case_name = case_name;
            watchdog->worked_from = process_nanoseconds();
            watchdog->waited_from = wall_nanoseconds();
            watchdog->quit = quit;
#if defined(_WIN32)
            WakeConditionVariable(&watchdog->changed);
            LeaveCriticalSection(&watchdog->lock);
#else
            pthread_cond_signal(&watchdog->changed);
            pthread_mutex_unlock(&watchdog->lock);
#endif
        }

        static void _stop_watchdog(_watchdog_t *watchdog)
        {
            _tell_watchdog(watchdog, nullptr, true);
#if defined(_WIN32)
            WaitForSingleObject(watchdog->thread, INFINITE);
            CloseHandle(watchdog->thread);
            DeleteCriticalSection(&watchdog->lock);
#else
            pthread_join(watchdog->thread, nullptr);
            pthread_cond_destroy(&watchdog->changed);
            pthread_mutex_destroy(&watchdog->lock);
#endif
        }

        // ---- the cases' threads (AQ38) -----------------------------------------------------------------------------

        constexpr unsigned char _PAINT = 0xA5;     // a painted stack's bytes, until a run writes over them
        constexpr size_t _STACK_ALIGNMENT = 16384; // a page on every platform the suites run on, or a multiple of one

#if defined(_WIN32)
        static DWORD WINAPI _thread_main(void *argument)
        {
            thread_t *thread = static_cast<thread_t *>(argument);
            thread->_function(thread->_argument);
            return 0;
        }

        struct _painted_t
        {
            thread_t thread;
            size_t used;
        };

        // Win32 gives a thread no stack of the caller's, so the thread paints its own: from below its frame down, a
        // byte at a time, so each page is first touched from above, where the guard page commits it, and the
        // reservation's last 64 KiB, the guard's and the overflow's, are left alone.
        static DWORD WINAPI _painted_main(void *argument)
        {
            _painted_t *painted = static_cast<_painted_t *>(argument);
            ULONG_PTR low = 0;
            ULONG_PTR high = 0;
            GetCurrentThreadStackLimits(&low, &high);
            volatile unsigned char *top = reinterpret_cast<volatile unsigned char *>(&low) - 1024;
            volatile unsigned char *bottom = reinterpret_cast<volatile unsigned char *>(low) + 65536;
            for (volatile unsigned char *at = top; at >= bottom; at--)
            {
                *at = _PAINT;
            }
            painted->thread._function(painted->thread._argument);
            volatile unsigned char *lowest = bottom;
            while (lowest < top && *lowest == _PAINT)
            {
                lowest++;
            }
            painted->used = static_cast<size_t>(top - lowest);
            return 0;
        }
#else
        static void *_thread_main(void *argument)
        {
            thread_t *thread = static_cast<thread_t *>(argument);
            thread->_function(thread->_argument);
            return nullptr;
        }
#endif

        bool start_thread(thread_t *thread, thread_function_t function, void *argument)
        {
            *thread = {._function = function, ._argument = argument, ._handle = 0};
#if defined(_WIN32)
            HANDLE handle = CreateThread(nullptr, 0, _thread_main, thread, 0, nullptr);
            thread->_handle = reinterpret_cast<uintptr_t>(handle);
            return handle != nullptr;
#else
            static_assert(sizeof(pthread_t) <= sizeof(uintptr_t), "a pthread_t held in the handle");
            pthread_t handle;
            if (pthread_create(&handle, nullptr, _thread_main, thread) != 0)
            {
                return false;
            }
            memcpy(&thread->_handle, &handle, sizeof(handle));
            return true;
#endif
        }

        void join_thread(thread_t *thread)
        {
#if defined(_WIN32)
            HANDLE handle = reinterpret_cast<HANDLE>(thread->_handle);
            WaitForSingleObject(handle, INFINITE);
            CloseHandle(handle);
#else
            pthread_t handle;
            memcpy(&handle, &thread->_handle, sizeof(handle));
            pthread_join(handle, nullptr);
#endif
            *thread = {};
        }

        size_t stack_used(thread_function_t function, void *argument, size_t size)
        {
            size = (size + _STACK_ALIGNMENT - 1) / _STACK_ALIGNMENT * _STACK_ALIGNMENT;
#if defined(_WIN32)
            _painted_t painted = {.thread = {._function = function, ._argument = argument, ._handle = 0}, .used = 0};
            HANDLE handle = CreateThread(nullptr, size, _painted_main, &painted, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
            if (!handle)
            {
                return 0;
            }
            WaitForSingleObject(handle, INFINITE);
            CloseHandle(handle);
            return painted.used;
#else
            unsigned char *stack = static_cast<unsigned char *>(aligned_alloc(_STACK_ALIGNMENT, size));
            if (!stack)
            {
                return 0;
            }
            memset(stack, _PAINT, size);
            pthread_attr_t attributes;
            pthread_attr_init(&attributes);
            pthread_attr_setstack(&attributes, stack, size);
            thread_t thread = {._function = function, ._argument = argument, ._handle = 0};
            pthread_t handle;
            size_t used = 0;
            if (pthread_create(&handle, &attributes, _thread_main, &thread) == 0)
            {
                pthread_join(handle, nullptr);
                size_t untouched = 0;
                while (untouched < size && stack[untouched] == _PAINT)
                {
                    untouched++;
                }
                used = size - untouched;
            }
            pthread_attr_destroy(&attributes);
            free(stack);
            return used;
#endif
        }

        void sleep_microseconds(uint32_t microseconds)
        {
#if defined(_WIN32)
            Sleep((microseconds + 999) / 1000);
#else
            struct timespec wait = {.tv_sec = static_cast<time_t>(microseconds / 1000000), .tv_nsec = static_cast<long>(microseconds % 1000000) * 1000};
            while (nanosleep(&wait, &wait) != 0 && errno == EINTR)
            {
            }
#endif
        }

        bool read_line(FILE *child, char *line, uint32_t size)
        {
            size_t length = 0;
            line[0] = '\0';
            while (length + 1 < size)
            {
                errno = 0;
                if (fgets(line + length, static_cast<int>(size - length), child))
                {
                    length += strlen(line + length);
                    if (length > 0 && line[length - 1] == '\n')
                    {
                        return true;
                    }
                }
                if (!ferror(child) || errno != EINTR)
                {
                    break; // the output's end, or an error that waiting again would only repeat
                }
                clearerr(child);
            }
            return length > 0;
        }

        uint64_t wall_nanoseconds()
        {
#if defined(_WIN32)
            LARGE_INTEGER count = {};
            LARGE_INTEGER frequency = {};
            QueryPerformanceCounter(&count);
            QueryPerformanceFrequency(&frequency);
            uint64_t ticks = static_cast<uint64_t>(count.QuadPart);
            uint64_t second = static_cast<uint64_t>(frequency.QuadPart);
            return ticks / second * 1000000000 + ticks % second * 1000000000 / second;
#else
            struct timespec now = {};
#if defined(__APPLE__)
            clock_gettime(CLOCK_UPTIME_RAW, &now);
#else
            clock_gettime(CLOCK_MONOTONIC, &now);
#endif
            return static_cast<uint64_t>(now.tv_sec) * 1000000000 + static_cast<uint64_t>(now.tv_nsec);
#endif
        }

        void prefer_performance_cores()
        {
#if defined(__APPLE__)
            PYCO_SCRIPT_UNUSED(pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0));
#endif
        }

        uint64_t process_nanoseconds()
        {
            // The most any thread has been given. On macOS the clock loses some of a thread's time for a moment when
            // the thread ends, up to 79 us in a probe, so a reading may be less than the one before it, and their
            // difference, which the watchdog takes for a case's work, wraps past any limit.
            static uint64_t given = 0;
#if defined(_WIN32)
            // FILETIME counts 100 ns intervals.
            FILETIME created = {};
            FILETIME exited = {};
            FILETIME kernel = {};
            FILETIME user = {};
            GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
            uint64_t kernel_ticks = static_cast<uint64_t>(kernel.dwHighDateTime) << 32 | kernel.dwLowDateTime;
            uint64_t user_ticks = static_cast<uint64_t>(user.dwHighDateTime) << 32 | user.dwLowDateTime;
            uint64_t reading = (kernel_ticks + user_ticks) * 100;
#else
            struct timespec now = {};
            clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
            uint64_t reading = static_cast<uint64_t>(now.tv_sec) * 1000000000 + static_cast<uint64_t>(now.tv_nsec);
#endif
            return core::raise_relaxed(&given, reading);
        }

        thread_clock_t this_thread_clock()
        {
#if defined(_WIN32)
            HANDLE handle = nullptr;
            DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &handle, THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0);
            return {._handle = reinterpret_cast<uintptr_t>(handle)};
#elif defined(__APPLE__)
            return {._handle = static_cast<uintptr_t>(mach_thread_self())};
#else
            clockid_t clock = {};
            pthread_getcpuclockid(pthread_self(), &clock);
            return {._handle = static_cast<uintptr_t>(clock)};
#endif
        }

        size_t open_bytes(const void *memory, size_t size, size_t expected)
        {
#if PYCO_SCRIPT_ADDRESS_SANITIZED
            PYCO_SCRIPT_UNUSED(expected); // the answer of a build without the sanitizer
            const uint8_t *bytes = static_cast<const uint8_t *>(memory);
            size_t open = 0;
            while (open < size && __asan_address_is_poisoned(bytes + open) == 0)
            {
                open++;
            }
            return open;
#else
            PYCO_SCRIPT_UNUSED(memory); // nothing is poisoned here
            PYCO_SCRIPT_UNUSED(size);
            return expected;
#endif
        }

        bool closed(const void *memory, size_t size)
        {
            const uint8_t *bytes = static_cast<const uint8_t *>(memory);
            bool stops = true;
            for (size_t index = 0; index < size && stops; index++)
            {
                stops = open_bytes(bytes + index, 1, 0) == 0;
            }
            return stops;
        }

        uint64_t thread_nanoseconds(thread_clock_t clock)
        {
#if defined(_WIN32)
            // FILETIME counts 100 ns intervals.
            FILETIME created = {};
            FILETIME exited = {};
            FILETIME kernel = {};
            FILETIME user = {};
            GetThreadTimes(reinterpret_cast<HANDLE>(clock._handle), &created, &exited, &kernel, &user);
            uint64_t kernel_ticks = static_cast<uint64_t>(kernel.dwHighDateTime) << 32 | kernel.dwLowDateTime;
            uint64_t user_ticks = static_cast<uint64_t>(user.dwHighDateTime) << 32 | user.dwLowDateTime;
            return (kernel_ticks + user_ticks) * 100;
#elif defined(__APPLE__)
            thread_basic_info_data_t info = {};
            mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
            if (thread_info(static_cast<mach_port_t>(clock._handle), THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&info), &count) != KERN_SUCCESS)
            {
                return 0;
            }
            uint64_t seconds = static_cast<uint64_t>(info.user_time.seconds) + static_cast<uint64_t>(info.system_time.seconds);
            uint64_t microseconds = static_cast<uint64_t>(info.user_time.microseconds) + static_cast<uint64_t>(info.system_time.microseconds);
            return seconds * 1000000000 + microseconds * 1000;
#else
            struct timespec now = {};
            clock_gettime(static_cast<clockid_t>(clock._handle), &now);
            return static_cast<uint64_t>(now.tv_sec) * 1000000000 + static_cast<uint64_t>(now.tv_nsec);
#endif
        }

        void release_thread_clock(thread_clock_t clock)
        {
#if defined(_WIN32)
            CloseHandle(reinterpret_cast<HANDLE>(clock._handle));
#elif defined(__APPLE__)
            mach_port_deallocate(mach_task_self(), static_cast<mach_port_t>(clock._handle));
#else
            static_cast<void>(clock);
#endif
        }

        namespace
        {
            bool _wanted(const char *name, const char *extension)
            {
                size_t length = strlen(name);
                size_t tail = strlen(extension);
                return name[0] != '.' && length > tail && strcmp(name + length - tail, extension) == 0;
            }

            // `name` and its terminator onto `bytes`.
            bool _append_name(core::array_t<char> *bytes, const char *name)
            {
                bool kept = true;
                for (const char *at = name; kept; at++)
                {
                    kept = core::push(bytes, *at);
                    if (*at == '\0')
                    {
                        break;
                    }
                }
                return kept;
            }

            bool _keep_name(core::array_t<char> *found, core::array_t<uint32_t> *starts, const char *name)
            {
                return core::push(starts, found->count) && _append_name(found, name);
            }

            bool _name_before(const uint32_t &first, const uint32_t &second, void *user_data)
            {
                const char *found = static_cast<const char *>(user_data);
                return strcmp(found + first, found + second) < 0;
            }
        } // namespace

        // ---- the run's inputs (AQ95) --------------------------------------------------------------------------------

        // The record of the outermost run (the runner's cases run tables of their own inside it, which add to it), open
        // from its start until its summary: each line `file\t<path>` or `listing\t<directory>\t<extension>`, flushed as
        // it is written, then `complete`. A run that ends before its summary leaves no `complete`, so its record keys
        // nothing. The process that made it names it in PYCO_SCRIPT_INPUTS, so a child that runs the binary again (a
        // reduction's replays) adds its reads to it, never truncating it, and only the maker writes `complete` (AQ98).
        static FILE *_inputs = nullptr;
        static bool _inputs_begun = false; // by the process's first run, the outermost
        static bool _inputs_made = false;  // by this process, which alone ends it

        static bool _name_record(const char *path)
        {
#if defined(_WIN32)
            return _putenv_s("PYCO_SCRIPT_INPUTS", path) == 0;
#else
            return setenv("PYCO_SCRIPT_INPUTS", path, 1) == 0;
#endif
        }

        static void _record_input(const char *kind, const char *path, const char *extension)
        {
            if (!_inputs)
            {
                return;
            }
            // A line in one write, so a child's lines never cut into its parent's; one too long for it is a line the
            // carry cannot read, so the record keys nothing.
            char entry[4096];
            int length = extension ? snprintf(entry, sizeof(entry), "%s\t%s\t%s\n", kind, path, extension) : snprintf(entry, sizeof(entry), "%s\t%s\n", kind, path);
            fputs(length > 0 && static_cast<size_t>(length) < sizeof(entry) ? entry : "unrecorded\n", _inputs);
            fflush(_inputs);
        }

        FILE *open_input(const char *path, const char *mode)
        {
            _record_input("file", path, nullptr);
            return fopen(path, mode);
        }

        bool list_files(const allocator_t *allocator, const char *directory, const char *extension, file_names_t *names)
        {
            _record_input("listing", directory, extension);
            *names = {.allocator = allocator, .bytes = nullptr, .size = 0, .capacity = 0, .count = 0};
            core::array_t<char> found = {.allocator = allocator};
            core::array_t<uint32_t> starts = {.allocator = allocator};
#if defined(_WIN32)
            char pattern[1024];
            snprintf(pattern, sizeof(pattern), "%s\\*", directory);
            WIN32_FIND_DATAA entry = {};
            HANDLE search = FindFirstFileA(pattern, &entry);
            bool read = search != INVALID_HANDLE_VALUE;
            for (bool more = read; more && read; more = FindNextFileA(search, &entry) != 0)
            {
                if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && _wanted(entry.cFileName, extension))
                {
                    read = _keep_name(&found, &starts, entry.cFileName);
                }
            }
            if (search != INVALID_HANDLE_VALUE)
            {
                FindClose(search);
            }
#else
            DIR *opened = opendir(directory);
            bool read = opened != nullptr;
            for (struct dirent *entry = read ? readdir(opened) : nullptr; entry != nullptr && read; entry = readdir(opened))
            {
                if (entry->d_type != DT_DIR && _wanted(entry->d_name, extension))
                {
                    read = _keep_name(&found, &starts, entry->d_name);
                }
            }
            if (opened != nullptr)
            {
                closedir(opened);
            }
#endif
            // The names in byte order, copied out in it, so the listing never depends on the order the system gives.
            core::array_t<char> sorted = {.allocator = allocator};
            read = read && core::stable_sort(core::view_t<uint32_t>{starts.data, starts.count}, _name_before, found.data, allocator) && core::reserve(&sorted, found.count);
            for (uint32_t index = 0; index < starts.count && read; index++)
            {
                read = _append_name(&sorted, found.data + starts.data[index]);
            }
            uint32_t count = starts.count;
            core::destroy(&found);
            core::destroy(&starts);
            if (!read)
            {
                core::destroy(&sorted);
                return false;
            }
            *names = {.allocator = allocator, .bytes = sorted.data, .size = sorted.count, .capacity = sorted.capacity, .count = count};
            return true;
        }

        void destroy(file_names_t *names)
        {
            core::array_t<char> bytes = {.allocator = names->allocator, .data = names->bytes, .count = names->size, .capacity = names->capacity};
            core::destroy(&bytes);
            *names = {.allocator = names->allocator, .bytes = nullptr, .size = 0, .capacity = 0, .count = 0};
        }

#if PYCO_SCRIPT_COVERAGE
        // The coverage preset's (plans/003 10 R5): the VM's count of each row's dispatches in this process, and of each
        // `string_call` built-in's (005-data 10 R5), a line of each row's name and count, to the file
        // PYCO_SCRIPT_CODE_COUNTS names, which the coverage run gives each process its own of and sums
        // (tests/coverage/). The library itself writes no file (roadmap D8).
        static void _write_code_counts()
        {
            const char *path = getenv("PYCO_SCRIPT_CODE_COUNTS");
            FILE *file = path ? fopen(path, "w") : nullptr;
            if (!file)
            {
                return;
            }
            // The run's VM's, then the compile-time VM's with `compile_time.` before each name (plans/006-abstraction
            // 04 R25), each object's counts its own.
            const char *const prefixes[2] = {"", "compile_time."};
            for (uint32_t object = 0; object < 2; object++)
            {
                const char *prefix = prefixes[object];
                core::view_t<const uint64_t> counts = object == 0 ? vm::code_counts() : vm::compile_time::code_counts();
                for (uint32_t row = 0; row < counts.count; row++)
                {
                    core::string_view_t name = bytecode::opcode_info(static_cast<bytecode::opcode_t>(row)).name;
                    fprintf(file, "%s%.*s %llu\n", prefix, static_cast<int>(name.length), name.data, static_cast<unsigned long long>(counts.data[row]));
                }
                // Each `string_call` built-in's, as `string_call.<built-in>` (005-data 10 R5).
                core::view_t<const uint64_t> built_ins = object == 0 ? vm::built_in_counts() : vm::compile_time::built_in_counts();
                for (uint32_t code = 0; code < built_ins.count; code++)
                {
                    core::string_view_t name = bytecode::built_in_name(static_cast<bytecode::built_in_t>(code));
                    fprintf(file, "%sstring_call.%.*s %llu\n", prefix, static_cast<int>(name.length), name.data, static_cast<unsigned long long>(built_ins.data[code]));
                }
                // Each parser's by each `T` of its kind, as `string_call.parse_int.int8` (10-2, R10).
                core::view_t<const uint64_t> parses = object == 0 ? vm::parse_counts() : vm::compile_time::parse_counts();
                for (uint32_t at = 0; at < parses.count; at++)
                {
                    bool floats = at >= bytecode::TYPE_COUNT;
                    bytecode::type_t type = static_cast<bytecode::type_t>(at % bytecode::TYPE_COUNT);
                    if (floats ? bytecode::is_float(type) : bytecode::is_integer(type))
                    {
                        core::string_view_t name = bytecode::type_name(type);
                        fprintf(file, "%sstring_call.%s.%.*s %llu\n", prefix, floats ? "parse_float" : "parse_int", static_cast<int>(name.length), name.data, static_cast<unsigned long long>(parses.data[at]));
                    }
                }
            }
            fclose(file);
        }
#endif

        // The program's file name, without its directory: what begins each line of the report.
        static const char *_program_name(int32_t argument_count, const char *const *arguments)
        {
            if (argument_count < 1 || !arguments[0])
            {
                return "pyco-script-tests";
            }
            const char *name = arguments[0];
            for (const char *character = arguments[0]; *character; character++)
            {
                if (*character == '/' || *character == '\\')
                {
                    name = character + 1;
                }
            }
            return name;
        }

        // A case name is snake_case, as names in Pyco Script are: a lower-case letter or `_`, then lower-case letters,
        // digits and `_`.
        static bool _is_case_name(const char *name)
        {
            if (!name || !*name)
            {
                return false;
            }
            for (const char *character = name; *character; character++)
            {
                bool lower = *character >= 'a' && *character <= 'z';
                bool digit = *character >= '0' && *character <= '9';
                if (!lower && *character != '_' && (!digit || character == name))
                {
                    return false;
                }
            }
            return true;
        }

        // A filter is a case's exact name, or a prefix followed by `*`.
        static bool _matches(const char *filter, const char *name)
        {
            size_t length = strlen(filter);
            if (length > 0 && filter[length - 1] == '*')
            {
                return strncmp(filter, name, length - 1) == 0;
            }
            return strcmp(filter, name) == 0;
        }

        static bool _is_option(const char *argument)
        {
            return argument[0] == '-' && argument[1] == '-';
        }

        // `<prefix>N`, N in decimal from `minimum` to `maximum`. Returns false for anything else, the option's name
        // included, so a misspelt option is an unknown one.
        static bool _number_option(const char *argument, const char *prefix, uint64_t minimum, uint64_t maximum, uint64_t *number)
        {
            size_t prefix_length = strlen(prefix);
            if (strncmp(argument, prefix, prefix_length) != 0 || !argument[prefix_length])
            {
                return false;
            }
            uint64_t value = 0;
            for (const char *digit = argument + prefix_length; *digit; digit++)
            {
                if (*digit < '0' || *digit > '9' || value > (UINT64_MAX - 9) / 10)
                {
                    return false;
                }
                value = value * 10 + static_cast<uint64_t>(*digit - '0');
            }
            if (value < minimum || value > maximum)
            {
                return false;
            }
            *number = value;
            return true;
        }

        // One recorded misuse, as the text after "memory: ".
        static void _describe(char *text, size_t size, const core::tracking_error_t &error)
        {
            unsigned long long sequence = error.sequence;
            unsigned long long block_size = error.size;
            unsigned long long given = error.given;
            switch (error.kind)
            {
            case core::tracking_error_kind_t::none:
                snprintf(text, size, "no error");
                return;
            case core::tracking_error_kind_t::unknown_free:
                snprintf(text, size, "free of a pointer that is not allocated here (freed twice, or never allocated)");
                return;
            case core::tracking_error_kind_t::unknown_reallocate:
                snprintf(text, size, "reallocate of a pointer that is not allocated here (freed, or never allocated)");
                return;
            case core::tracking_error_kind_t::size_mismatch:
                snprintf(text, size, "allocation #%llu (%llu bytes) freed or reallocated with size %llu", sequence, block_size, given);
                return;
            case core::tracking_error_kind_t::alignment_mismatch:
                snprintf(text, size, "allocation #%llu (%llu bytes, alignment %llu) freed or reallocated with alignment %llu", sequence, block_size,
                         static_cast<unsigned long long>(error.alignment), given);
                return;
            case core::tracking_error_kind_t::guard_damaged:
                snprintf(text, size, "allocation #%llu (%llu bytes) written past its end", sequence, block_size);
                return;
            }
        }

        constexpr uint32_t _REPORTED_LEAKS = 8;

        // A case's memory, once it has returned: every recorded misuse, then every block still live, each a FAIL line.
        static void _report_memory(context_t *context, core::tracking_allocator_t *tracking)
        {
            char line[_LINE_SIZE];
            core::check(tracking);
            uint32_t error_count = core::error_count(tracking);
            for (uint32_t index = 0; index < error_count && index < core::TRACKING_KEPT_ERRORS; index++)
            {
                char description[_LINE_SIZE / 2];
                _describe(description, sizeof(description), core::error(tracking, index));
                snprintf(line, sizeof(line), "FAIL %s memory: %s", context->_case_name, description);
                _write(context->_output, line);
            }
            if (error_count > core::TRACKING_KEPT_ERRORS)
            {
                snprintf(line, sizeof(line), "FAIL %s memory: and %u more errors", context->_case_name, error_count - core::TRACKING_KEPT_ERRORS);
                _write(context->_output, line);
            }
            core::tracking_leak_t leaks[_REPORTED_LEAKS];
            uint32_t leak_count = core::leaks(tracking, leaks, _REPORTED_LEAKS);
            for (uint32_t index = 0; index < leak_count && index < _REPORTED_LEAKS; index++)
            {
                snprintf(line, sizeof(line), "FAIL %s leak: allocation #%llu, %llu bytes", context->_case_name, static_cast<unsigned long long>(leaks[index].sequence),
                         static_cast<unsigned long long>(leaks[index].size));
                _write(context->_output, line);
            }
            if (leak_count > _REPORTED_LEAKS)
            {
                snprintf(line, sizeof(line), "FAIL %s leak: and %u more", context->_case_name, leak_count - _REPORTED_LEAKS);
                _write(context->_output, line);
            }
            context->_failure_count += error_count + leak_count;
        }

        // Whether the command line selects a case: none marked `growth` under `--without-growth`, and of the rest every
        // case when it names none, otherwise the cases a filter matches.
        static bool _selected(const case_t &entry, bool without_growth, int32_t argument_count, const char *const *arguments)
        {
            if (without_growth && entry.growth)
            {
                return false;
            }
            const char *name = entry.name;
            bool any_filter = false;
            for (int32_t argument = 1; argument < argument_count; argument++)
            {
                if (_is_option(arguments[argument]))
                {
                    continue;
                }
                any_filter = true;
                if (_matches(arguments[argument], name))
                {
                    return true;
                }
            }
            return !any_filter;
        }

        // A table the runner refuses, and why, so the suite fails with a usage error rather than run half a table.
        static bool _check_table(const case_t *cases, uint32_t case_count, const output_t &output, const char *program)
        {
            char line[_LINE_SIZE];
            for (uint32_t case_index = 0; case_index < case_count; case_index++)
            {
                const case_t &entry = cases[case_index];
                if (!_is_case_name(entry.name) || !entry.run)
                {
                    snprintf(line, sizeof(line), "%s: case %u in the table needs a snake_case name and a function (it has \"%s\")", program, case_index, entry.name ? entry.name : "");
                    _write(output, line);
                    return false;
                }
                for (uint32_t earlier = 0; earlier < case_index; earlier++)
                {
                    if (strcmp(cases[earlier].name, entry.name) == 0)
                    {
                        snprintf(line, sizeof(line), "%s: the case name \"%s\" is in the table twice", program, entry.name);
                        _write(output, line);
                        return false;
                    }
                }
            }
            return true;
        }

        // The process's peak memory, in bytes, 0 when the OS does not say (AQ91): on macOS its footprint's
        // (phys_footprint), which counts what the system has compressed, as resident memory does not (AQ101); on Linux
        // getrusage's ru_maxrss, in kilobytes; on Windows the peak working set.
#if defined(__APPLE__)
        static const char *const _PEAK_KIND = "peak footprint";
#else
        static const char *const _PEAK_KIND = "resident peak";
#endif

        static uint64_t _peak_memory()
        {
#if defined(_WIN32)
            PROCESS_MEMORY_COUNTERS counters = {};
            return K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) ? static_cast<uint64_t>(counters.PeakWorkingSetSize) : 0;
#elif defined(__APPLE__)
            struct rusage_info_v4 usage = {};
            return proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t *>(&usage)) == 0 ? usage.ri_lifetime_max_phys_footprint : 0;
#else
            struct rusage usage = {};
            return getrusage(RUSAGE_SELF, &usage) == 0 ? static_cast<uint64_t>(usage.ru_maxrss) * 1024 : 0;
#endif
        }

        int32_t run(const case_t *cases, uint32_t case_count, int32_t argument_count, const char *const *arguments, const run_description_t &description)
        {
            const output_t &output = description.output;
            const char *program = _program_name(argument_count, arguments);
            char line[_LINE_SIZE];
            // The outermost run opens the record, beside its binary, or its parent's when it is a child; a run inside
            // it adds to that one. Every writer appends, so a parent's lines and its children's never overwrite each
            // other.
            bool recording = !_inputs_begun && argument_count >= 1 && arguments[0];
            _inputs_begun = true;
            const char *parents = recording ? getenv("PYCO_SCRIPT_INPUTS") : nullptr;
            if (parents && parents[0])
            {
                _inputs = fopen(parents, "a");
            }
            else if (recording)
            {
                snprintf(line, sizeof(line), "%s.inputs", arguments[0]);
                FILE *emptied = fopen(line, "w");
                _inputs = emptied && fclose(emptied) == 0 ? fopen(line, "a") : nullptr;
                // Named for the children first: unnamed, a child would make its own, so this one is never ended.
                _inputs_made = _inputs && _name_record(line);
            }
            if (_inputs && recording)
            {
                setvbuf(_inputs, nullptr, _IOFBF, 8192);
            }

            if (!_check_table(cases, case_count, output, program))
            {
                return 2;
            }

            bool list = false;
            bool without_growth = false;
            for (int32_t argument = 1; argument < argument_count; argument++)
            {
                without_growth = without_growth || strcmp(arguments[argument], "--without-growth") == 0;
            }
            uint64_t break_at = 0;
            uint64_t seed = 0;
            bool seeded = false;
            uint64_t iterations = 0;
            uint64_t input = NO_INPUT;
            uint64_t case_seconds = CASE_SECONDS;
            uint64_t case_bytes = CASE_BYTES;
            bool case_times = false;
            for (int32_t argument = 1; argument < argument_count; argument++)
            {
                const char *text = arguments[argument];
                if (_is_option(text))
                {
                    if (strcmp(text, "--list") == 0)
                    {
                        list = true;
                        continue;
                    }
                    if (strcmp(text, "--without-growth") == 0)
                    {
                        continue;
                    }
                    if (strcmp(text, "--case-times") == 0)
                    {
                        case_times = true;
                        continue;
                    }
                    if (_number_option(text, "--break-at=", 1, UINT64_MAX, &break_at) || _number_option(text, "--iterations=", 1, UINT32_MAX, &iterations) || _number_option(text, "--input=", 0, NO_INPUT - 1, &input) ||
                        _number_option(text, "--case-seconds=", 0, UINT32_MAX, &case_seconds) || _number_option(text, "--case-bytes=", 0, SIZE_MAX, &case_bytes))
                    {
                        continue;
                    }
                    if (_number_option(text, "--seed=", 0, UINT64_MAX, &seed))
                    {
                        seeded = true;
                        continue;
                    }
                    snprintf(line, sizeof(line), "%s: unknown option %s (the options are --list, --without-growth, --break-at=N, --seed=N, --iterations=N, --input=K, --case-seconds=N, --case-times, case names, and prefixes ending in *)", program, text);
                    _write(output, line);
                    return 2;
                }
                // A filter that matches only cases `--without-growth` leaves out matches none.
                bool matched = false;
                for (uint32_t case_index = 0; case_index < case_count && !matched; case_index++)
                {
                    matched = _matches(text, cases[case_index].name) && !(without_growth && cases[case_index].growth);
                }
                if (!matched)
                {
                    snprintf(line, sizeof(line), "%s: no case matches \"%s\"", program, text);
                    _write(output, line);
                    return 2;
                }
            }

            if (list)
            {
                for (uint32_t case_index = 0; case_index < case_count; case_index++)
                {
                    if (_selected(cases[case_index], without_growth, argument_count, arguments))
                    {
                        _write(output, cases[case_index].name);
                    }
                }
                return 0;
            }

            if (!seeded && !_fresh_seed(&seed))
            {
                snprintf(line, sizeof(line), "%s: no fresh seed could be drawn from the system; give one with --seed=N", program);
                _write(output, line);
                return 2;
            }
            _watchdog_t watchdog = {.output = &output, .program = program, .seconds = static_cast<uint32_t>(case_seconds), .case_name = nullptr, .worked_from = 0, .waited_from = 0, .quit = false};
            if (case_seconds > 0 && !_start_watchdog(&watchdog))
            {
                snprintf(line, sizeof(line), "%s: the watchdog of --case-seconds could not be started", program);
                _write(output, line);
                return 2;
            }
            uint32_t cases_run = 0;
            uint32_t checks = 0;
            uint32_t cases_failed = 0;
            const char *slowest_name = nullptr;
            uint64_t slowest_worked = 0; // the processor's nanoseconds, which its limit counts
            for (uint32_t case_index = 0; case_index < case_count; case_index++)
            {
                const case_t &entry = cases[case_index];
                if (!_selected(entry, without_growth, argument_count, arguments))
                {
                    continue;
                }
                if (case_seconds > 0)
                {
                    _tell_watchdog(&watchdog, entry.name, false);
                }
                uint64_t started = _milliseconds();
                uint64_t worked = process_nanoseconds();
                core::tracking_allocator_t tracking = {.break_at = break_at, .limit_bytes = static_cast<size_t>(case_bytes)};
                const allocator_t *tracked = core::allocator_of(&tracking);
                context_t context = {.allocator = tracked, ._case_name = entry.name, ._output = output, ._seed = seed, ._iterations = static_cast<uint32_t>(iterations), ._input = static_cast<uint32_t>(input), ._program = program};
                entry.run(&context);
                _report_memory(&context, &tracking);
                if (core::past_limit(&tracking) > 0)
                {
                    snprintf(line, sizeof(line), "FAIL %s: past its %llu bytes (--case-bytes=N), %llu allocations refused", entry.name, static_cast<unsigned long long>(case_bytes),
                             static_cast<unsigned long long>(core::past_limit(&tracking)));
                    _write(output, line);
                    context._failure_count++;
                }
                size_t case_peak = core::peak_bytes(&tracking);
                core::destroy(&tracking);
                if (case_seconds > 0)
                {
                    _tell_watchdog(&watchdog, nullptr, false);
                }
                if (case_times)
                {
                    uint64_t taken = _milliseconds() - started;
                    worked = process_nanoseconds() - worked;
                    if (slowest_name == nullptr || worked > slowest_worked)
                    {
                        slowest_name = entry.name;
                        slowest_worked = worked;
                    }
                    snprintf(line, sizeof(line), "%s: case %s took %llu.%03llu s, its peak %llu bytes, %.3f s of the processor", program, entry.name, static_cast<unsigned long long>(taken / 1000), static_cast<unsigned long long>(taken % 1000),
                             static_cast<unsigned long long>(case_peak), static_cast<double>(worked) * 1e-9);
                    _write(output, line);
                }
                cases_run++;
                checks += context._check_count;
                if (context._failure_count > 0)
                {
                    cases_failed++;
                    if (context._seed_used)
                    {
                        unsigned long long shown = seed;
                        snprintf(line, sizeof(line), "%s: case %s used seed %llu; --seed=%llu repeats it", program, entry.name, shown, shown);
                        _write(output, line);
                    }
                }
            }

            if (case_seconds > 0)
            {
                _stop_watchdog(&watchdog);
            }
            snprintf(line, sizeof(line), "%s: %u cases, %u checks, %u failed", program, cases_run, checks, cases_failed);
            _write(output, line);
            // A line of its own after the summary, whose form a dozen tools and the runner's own cases hold: the run's
            // peak memory, so a run that loads the machine has an owner in its log (AQ91: a swap's rise of 5 GB that
            // neither session could name).
            unsigned long long peak = _peak_memory();
            snprintf(line, sizeof(line), "%s: peak memory %llu MB (the process's %s)", program, (peak + (1u << 20) - 1) >> 20, _PEAK_KIND);
            _write(output, line);
            // The slowest case against the limit, under --case-times (AQ220): a case past half its limit is said as
            // NEARING ITS LIMIT, which presets.sh and verify.sh's checks repeat, so a half's checks show it before a
            // stage's presets find a case past the whole limit (docs/claude/verification.md, "The case limit by
            // preset").
            if (case_times && slowest_name != nullptr)
            {
                double slowest = static_cast<double>(slowest_worked) * 1e-9;
                unsigned long long limit = case_seconds;
                bool nearing = case_seconds > 0 && slowest_worked * 2 > case_seconds * 1000000000;
                if (case_seconds > 0)
                {
                    snprintf(line, sizeof(line), "%s: the slowest case %s worked %.3f s of its %llu s limit%s", program, slowest_name, slowest, limit,
                             nearing ? " (NEARING ITS LIMIT: past half of it)" : "");
                }
                else
                {
                    snprintf(line, sizeof(line), "%s: the slowest case %s worked %.3f s, no limit given", program, slowest_name, slowest);
                }
                _write(output, line);
            }
#if PYCO_SCRIPT_COVERAGE
            _write_code_counts();
#endif
            if (recording && _inputs)
            {
                if (_inputs_made)
                {
                    fputs("complete\n", _inputs);
                }
                fclose(_inputs);
                _inputs = nullptr;
            }
            return cases_failed > 0 ? 1 : 0;
        }

        uint64_t seed(context_t *context)
        {
            // The seed is said when a case first takes it, before its first input, so a crash, an assert or a
            // sanitizer's report later in the case leaves it said (AQ28); a failure says it again at the end.
            if (!context->_seed_used)
            {
                char line[512];
                unsigned long long shown = context->_seed;
                snprintf(line, sizeof(line), "%s: case %s uses seed %llu; --seed=%llu repeats it", context->_program, context->_case_name, shown, shown);
                _write(context->_output, line);
            }
            context->_seed_used = true;
            return context->_seed;
        }

        uint32_t iterations(const context_t *context, uint32_t default_count)
        {
            // Input K is the last one run, so its line repeats it whatever the count (AQ53); NO_INPUT - 1 is the
            // largest K, so K + 1 fits.
            if (context->_input != NO_INPUT)
            {
                return context->_input + 1;
            }
            return context->_iterations ? context->_iterations : default_count;
        }

        uint32_t input(const context_t *context)
        {
            return context->_input;
        }

        void fail_at(context_t *context, const char *file, int32_t line, const char *message)
        {
            _check(context, false, file, line, message);
        }

        // One size's times, each phase's the least of the runs so far, and after them the whole run's.
        static bool _measure_least(context_t *context, measure_function_t measure, void *user_data, uint32_t count, uint32_t phase_count, double *least, const char *name)
        {
            double seconds[GROWTH_PHASES] = {};
            clock_t started = clock();
            bool measured = measure(context, user_data, count, seconds);
            double whole = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
            if (!measured)
            {
                char line[_LINE_SIZE];
                snprintf(line, sizeof(line), "%s: %u items could not be measured", name, count);
                fail_at(context, __FILE__, __LINE__, line);
                return false;
            }
            for (uint32_t phase = 0; phase < phase_count; phase++)
            {
                least[phase] = seconds[phase] < least[phase] ? seconds[phase] : least[phase];
            }
            least[phase_count] = whole < least[phase_count] ? whole : least[phase_count];
            return true;
        }

        bool grows_linearly(context_t *context, const char *const *names, uint32_t phase_count, measure_function_t measure, void *user_data, uint32_t count)
        {
            if (phase_count == 0 || phase_count > GROWTH_PHASES)
            {
                fail_at(context, __FILE__, __LINE__, "a growth case times from 1 to GROWTH_PHASES phases");
                return false;
            }
            prefer_performance_cores();
            const uint32_t sizes[4] = {count / 512, count / 64, count / 8, count};
            const double floor = 0.002;
            char line[_LINE_SIZE];
            for (uint32_t step = 1; step < PYCO_SCRIPT_COUNT_OF(sizes); step++)
            {
                // Each size of the pair three times, interleaved, and each time the least: a measurement, not a retry.
                // A scan per item is about 64 times slower in every run, so its least still fails; a run load slowed
                // decides nothing.
                double smaller[GROWTH_PHASES + 1];
                double larger[GROWTH_PHASES + 1];
                for (uint32_t phase = 0; phase <= GROWTH_PHASES; phase++)
                {
                    smaller[phase] = 1e30;
                    larger[phase] = 1e30;
                }
                for (uint32_t run = 0; run < GROWTH_RUNS; run++)
                {
                    if (!_measure_least(context, measure, user_data, sizes[step - 1], phase_count, smaller, names[0]) || !_measure_least(context, measure, user_data, sizes[step], phase_count, larger, names[0]))
                    {
                        return false;
                    }
                }
                bool linear = true;
                for (uint32_t phase = 0; phase <= phase_count; phase++)
                {
                    const char *name = phase < phase_count ? names[phase] : "the whole run";
                    double ratio = larger[phase] / (smaller[phase] > floor ? smaller[phase] : floor);
                    if (step + 1 == PYCO_SCRIPT_COUNT_OF(sizes) || ratio >= 24.0)
                    {
                        snprintf(line, sizeof(line), "%s: %s grew %.1f times for 8 times the items (%.3f s)", context->_program, name, ratio, larger[phase]);
                        _write(context->_output, line);
                    }
                    if (ratio >= 24.0)
                    {
                        // A catch at the last size has no larger one to fail at, so one near the bound says its
                        // case is too small.
                        const char *last = step + 1 == PYCO_SCRIPT_COUNT_OF(sizes) ? ", the last size," : "";
                        snprintf(line, sizeof(line), "%s: %u items%s took %.3f s, and %u took %.3f s: %.1f times, not linear", name, sizes[step], last, larger[phase], sizes[step - 1], smaller[phase],
                                 ratio);
                        fail_at(context, __FILE__, __LINE__, line);
                        linear = false;
                    }
                }
                if (!linear)
                {
                    return false;
                }
            }
            return true;
        }

        uint64_t next(random_t *random)
        {
            random->state += 0x9E3779B97F4A7C15ull;
            uint64_t value = random->state;
            value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
            value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
            return value ^ (value >> 31);
        }

        uint32_t below(random_t *random, uint32_t bound)
        {
            return static_cast<uint32_t>(((next(random) >> 32) * bound) >> 32);
        }

        bool _check(context_t *context, bool passed, const char *file, int32_t line, const char *expression)
        {
            context->_check_count++;
            if (passed)
            {
                return true;
            }
            context->_failure_count++;
            char text[_LINE_SIZE];
            snprintf(text, sizeof(text), "FAIL %s %s:%d: %s", context->_case_name, file, static_cast<int>(line), expression);
            _write(context->_output, text);
            return false;
        }

        void _report_unequal(context_t *context, const char *file, int32_t line, const char *actual_text, const char *expected_text, const char *actual_value, const char *expected_value)
        {
            context->_check_count++;
            context->_failure_count++;
            char text[_LINE_SIZE];
            snprintf(text, sizeof(text), "FAIL %s %s:%d: %s == %s: %s is not %s", context->_case_name, file, static_cast<int>(line), actual_text, expected_text, actual_value, expected_value);
            _write(context->_output, text);
        }

        bool _equal(const char *actual, const char *expected)
        {
            if (!actual || !expected)
            {
                return actual == expected;
            }
            return strcmp(actual, expected) == 0;
        }

        bool _equal(char *actual, char *expected)
        {
            return _equal(static_cast<const char *>(actual), static_cast<const char *>(expected));
        }

        void _format(char *text, uint32_t size, bool value)
        {
            snprintf(text, size, "%s", value ? "true" : "false");
        }

        // Nine and seventeen significant digits are enough for any float32 and float64 to read back exactly.
        void _format(char *text, uint32_t size, float32_t value)
        {
            snprintf(text, size, "%.9g", static_cast<float64_t>(value));
        }

        void _format(char *text, uint32_t size, float64_t value)
        {
            snprintf(text, size, "%.17g", value);
        }

        // A string as the specification writes one in an expectation (docs/language/README.md): in double quotes, with
        // \\ \" \n \t \r escaped and any other control character as \xNN, so a report stays one line whatever the
        // string holds. A string too long for `text` is cut, and still closes its quote.
        void _format(char *text, uint32_t size, const char *value)
        {
            if (!value)
            {
                snprintf(text, size, "null");
                return;
            }
            if (size < 3)
            {
                text[0] = 0;
                return;
            }
            uint32_t length = 0;
            text[length++] = '"';
            // The longest piece written at once is a four-character \xNN, and the closing quote and terminator follow.
            for (const char *character = value; *character && length + 6 < size; character++)
            {
                unsigned char byte = static_cast<unsigned char>(*character);
                char escaped = 0;
                if (byte == '\\' || byte == '"')
                {
                    escaped = static_cast<char>(byte);
                }
                else if (byte == '\n')
                {
                    escaped = 'n';
                }
                else if (byte == '\t')
                {
                    escaped = 't';
                }
                else if (byte == '\r')
                {
                    escaped = 'r';
                }
                if (escaped)
                {
                    text[length++] = '\\';
                    text[length++] = escaped;
                }
                else if (byte < 0x20 || byte == 0x7F)
                {
                    snprintf(text + length, size - length, "\\x%02X", byte);
                    length += 4;
                }
                else
                {
                    text[length++] = *character;
                }
            }
            text[length++] = '"';
            text[length] = 0;
        }

        void _format(char *text, uint32_t size, char *value)
        {
            _format(text, size, static_cast<const char *>(value));
        }

        void _format_signed(char *text, uint32_t size, int64_t value)
        {
            snprintf(text, size, "%lld", static_cast<long long>(value)); // %lld is long long on every platform; int64_t is not
        }

        void _format_unsigned(char *text, uint32_t size, uint64_t value)
        {
            snprintf(text, size, "%llu", static_cast<unsigned long long>(value));
        }
    } // namespace test
} // namespace pyco_script
