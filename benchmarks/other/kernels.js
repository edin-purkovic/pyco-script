// benchmarks/other/kernels.js - three of the benchmarks (fib, loops, mandelbrot) in JavaScript, for JavaScriptCore's
// shell as macOS ships it (run.sh, by hand only, plans/003 11 R10). Each kernel is the Pyco Script program's algorithm;
// each is run three times and the least time printed with the result: "kernel(size) result milliseconds".

function fib(n) {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

function loops(n) {
    let total = 0;
    for (let i = 0; i < n; i++) {
        for (let j = 0; j < n; j++) {
            total += (i * j + i) % 7;
        }
    }
    return total;
}

function mandelbrot(size) {
    let inside = 0;
    for (let y = 0; y < size; y++) {
        for (let x = 0; x < size; x++) {
            const cr = x * 3.0 / size - 2.0;
            const ci = y * 2.0 / size - 1.0;
            let zr = 0.0, zi = 0.0, iteration = 0;
            while (iteration < 100 && zr * zr + zi * zi <= 4.0) {
                const next = zr * zr - zi * zi + cr;
                zi = 2.0 * zr * zi + ci;
                zr = next;
                iteration++;
            }
            if (iteration === 100) {
                inside++;
            }
        }
    }
    return inside;
}

function now() {
    return typeof preciseTime === "function" ? preciseTime() * 1000 : Date.now();
}

function best(name, kernel, size) {
    let least = Infinity, result = 0;
    for (let run = 0; run < 3; run++) {
        const started = now();
        result = kernel(size);
        least = Math.min(least, now() - started);
    }
    print(name + "(" + size + ") " + result + " " + least.toFixed(2));
}

best("fib", fib, 35);
best("loops", loops, 5000);
best("mandelbrot", mandelbrot, 500);
