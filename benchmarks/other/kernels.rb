# benchmarks/other/kernels.rb - three of the benchmarks (fib, loops, mandelbrot) in Ruby, for the ruby macOS ships
# (run.sh, by hand only, plans/003 11 R10). Each kernel is the Pyco Script program's algorithm, run three times, the
# least time printed with the result: "kernel(size) result milliseconds".

def fib(n)
  n < 2 ? n : fib(n - 1) + fib(n - 2)
end

def loops(n)
  total = 0
  n.times { |i| n.times { |j| total += (i * j + i) % 7 } }
  total
end

def mandelbrot(size)
  inside = 0
  size.times do |y|
    size.times do |x|
      cr = x * 3.0 / size - 2.0
      ci = y * 2.0 / size - 1.0
      zr = zi = 0.0
      iteration = 0
      while iteration < 100 && zr * zr + zi * zi <= 4.0
        zr, zi = zr * zr - zi * zi + cr, 2.0 * zr * zi + ci
        iteration += 1
      end
      inside += 1 if iteration == 100
    end
  end
  inside
end

def best(name, size)
  least = Float::INFINITY
  result = 0
  3.times do
    started = Process.clock_gettime(Process::CLOCK_MONOTONIC)
    result = yield(size)
    least = [least, (Process.clock_gettime(Process::CLOCK_MONOTONIC) - started) * 1000].min
  end
  puts format("%s(%d) %d %.2f", name, size, result, least)
end

best("fib", 35) { |n| fib(n) }
best("loops", 5000) { |n| loops(n) }
best("mandelbrot", 500) { |n| mandelbrot(n) }
