#!/bin/bash
# benchmarks/other/run.sh - by hand only, never in ctest (plans/003 11 R10): three of the benchmarks (fib 35, loops
# 5000, mandelbrot 500) on the runtimes macOS ships, nothing installed and nothing linked into Pyco Script:
# JavaScriptCore's shell with its JIT off and on, the system's python3 and its ruby. Each result is held to the
# benchmarks' own (the C++ reference's at these sizes); the times are each runtime's least of three, in milliseconds, to
# set beside `pyco-script-benchmark-tests --benchmark`'s, with the load printed. Usage: bash benchmarks/other/run.sh
set -u
here="$(cd "$(dirname "$0")" && pwd)"
jsc=/System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/jsc
expected="fib(35) 9227465
loops(5000) 64279281
mandelbrot(500) 64540"
echo "benchmarks/other: $(sysctl -n machdep.cpu.brand_string 2>/dev/null), load $(sysctl -n vm.loadavg 2>/dev/null)"
status=0
run() {
    name="$1"; shift
    output=$("$@" 2>&1)
    while read -r kernel result milliseconds; do
        want=$(echo "$expected" | awk -v k="$kernel" '$1 == k {print $2}')
        if [ "$result" = "$want" ]; then mark="the same result"; else mark="FAIL: Pyco Script's is $want"; status=1; fi
        echo "  $name: $kernel $result, $milliseconds ms, $mark"
    done <<< "$output"
}
run "JavaScriptCore, its interpreter" "$jsc" --useJIT=false "$here/kernels.js"
run "JavaScriptCore, its JIT" "$jsc" "$here/kernels.js"
run "python3 $(/usr/bin/python3 -c 'import sys; print(sys.version.split()[0])')" /usr/bin/python3 -I "$here/kernels.py"
run "ruby $(/usr/bin/ruby -e 'print RUBY_VERSION')" /usr/bin/ruby "$here/kernels.rb"
echo "benchmarks/other: load at the end $(sysctl -n vm.loadavg 2>/dev/null)"
exit $status
