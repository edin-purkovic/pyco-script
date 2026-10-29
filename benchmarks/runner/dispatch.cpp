// benchmarks/runner/dispatch.cpp - the VM's dispatch the runner's header names (run_benchmarks.cpp), compiled into each
// runner executable alone, since the runner's other objects are shared by the runner of each library (plans/003 11
// R6): computed goto, or the switch.

const char *benchmark_dispatch()
{
    return PYCO_SCRIPT_BENCHMARK_DISPATCH;
}
