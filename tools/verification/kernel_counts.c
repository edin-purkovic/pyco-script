// tools/verification/kernel_counts.c: put into a release benchmark runner by DYLD_INSERT_LIBRARIES (kernel_counts.py),
// so that a kernel's line says what it did and not how long it took. The process's processor clock answers with the
// instructions it has retired, or with its cycles where PYCO_SCRIPT_COUNT is `cycles`, and each kernel's "processor N"
// is then millions of them a run: the least of its five measurements, each over its own number of runs. The machine's
// load reads as none, since the runner's wait for a quiet one serves its times, which aren't read. macOS alone.
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

static int _cycles = 0;

static int _gettime(clockid_t clock, struct timespec *out)
{
    if (clock != CLOCK_PROCESS_CPUTIME_ID)
    {
        return clock_gettime(clock, out);
    }
    struct rusage_info_v4 used = {0};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&used) != 0)
    {
        return -1;
    }
    unsigned long long counted = _cycles ? used.ri_cycles : used.ri_instructions;
    out->tv_sec = (time_t)(counted / 1000000000);
    out->tv_nsec = (long)(counted % 1000000000);
    return 0;
}

static int _load(double *load, int count)
{
    for (int at = 0; at < count; at++)
    {
        load[at] = 0;
    }
    return count;
}

__attribute__((constructor)) static void _begin(void)
{
    const char *asked = getenv("PYCO_SCRIPT_COUNT");
    _cycles = asked != NULL && strcmp(asked, "cycles") == 0;
    printf("kernel_counts: millions of %s a run\n", _cycles ? "cycles" : "instructions");
    fflush(stdout);
}

__attribute__((used, section("__DATA,__interpose"))) static struct
{
    const void *ours;
    const void *theirs;
} _interposed[] = {
    {(const void *)_gettime, (const void *)clock_gettime},
    {(const void *)_load, (const void *)getloadavg},
};
