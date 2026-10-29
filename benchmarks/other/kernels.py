# benchmarks/other/kernels.py - three of the benchmarks (fib, loops, mandelbrot) in Python, for the python3 macOS ships
# (run.sh, by hand only, plans/003 11 R10). Each kernel is the Pyco Script program's algorithm, run three times, the
# least time printed with the result: "kernel(size) result milliseconds".
import time


def fib(n):
    return n if n < 2 else fib(n - 1) + fib(n - 2)


def loops(n):
    total = 0
    for i in range(n):
        for j in range(n):
            total += (i * j + i) % 7
    return total


def mandelbrot(size):
    inside = 0
    for y in range(size):
        for x in range(size):
            cr = x * 3.0 / size - 2.0
            ci = y * 2.0 / size - 1.0
            zr = zi = 0.0
            iteration = 0
            while iteration < 100 and zr * zr + zi * zi <= 4.0:
                zr, zi = zr * zr - zi * zi + cr, 2.0 * zr * zi + ci
                iteration += 1
            if iteration == 100:
                inside += 1
    return inside


def best(name, kernel, size):
    least, result = float("inf"), 0
    for _ in range(3):
        started = time.perf_counter()
        result = kernel(size)
        least = min(least, (time.perf_counter() - started) * 1000)
    print(f"{name}({size}) {result} {least:.2f}")


best("fib", fib, 35)
best("loops", loops, 5000)
best("mandelbrot", mandelbrot, 500)
