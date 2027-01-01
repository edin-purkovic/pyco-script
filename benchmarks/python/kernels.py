# benchmarks/python/kernels.py - by hand only, never in ctest: seventeen of the benchmarks in Python, each the same
# algorithm at the same size as benchmarks/<name>/<name>.pyco, to set beside `pyco-script-benchmark-tests
# --benchmark`'s table. Plain Python with no package: a struct is an object with slots, and vectors and matrices are
# worked on by their components, which are locals. One warm-up, then three timed runs, the least printed in milliseconds
# after the result. `check` runs the sizes that ctest runs, and says whether each result is the one
# checked in. Python's float has 64 bits where the kernels' has 32, so nbody's, flock's and turrets' results differ in
# their last bits; `check` holds the sum of where things stand there. From the repository's root:
#
#     python3 benchmarks/python/kernels.py [check | kernel ...]
import math
import struct
import sys
import time

MASK = 0xFFFFFFFF
where = 0.0


def fib(n):
    if n < 2:
        return n
    return fib(n - 1) + fib(n - 2)


def loops(n):
    total = 0
    for i in range(n):
        for j in range(n):
            total += (i * j + i) % 7
    return total


def primes(limit):
    count = 0
    for candidate in range(2, limit):
        prime = True
        divisor = 2
        while divisor * divisor <= candidate:
            if candidate % divisor == 0:
                prime = False
                break
            divisor += 1
        if prime:
            count += 1
    return count


def collatz(limit):
    best = 0
    best_length = 0
    for start in range(1, limit):
        value = start
        length = 1
        while value != 1:
            if value % 2 == 0:
                value = value // 2
            else:
                value = 3 * value + 1
            length += 1
        if length > best_length:
            best_length = length
            best = start
    return best


def hash_bytes(count):
    h = 2166136261
    for index in range(count):
        h = ((h ^ (index & 255)) * 16777619) & 0xFFFFFFFF
    return h


def mandelbrot(size):
    inside = 0
    for y in range(size):
        for x in range(size):
            cr = x * 3.0 / size - 2.0
            ci = y * 2.0 / size - 1.0
            zr = 0.0
            zi = 0.0
            iteration = 0
            while iteration < 100 and zr * zr + zi * zi <= 4.0:
                following = zr * zr - zi * zi + cr
                zi = 2.0 * zr * zi + ci
                zr = following
                iteration += 1
            if iteration == 100:
                inside += 1
    return inside


def slots_0(x):
    if x < 0:
        total = 0
        return total
    return 0


def calls_0(n):
    total = 0
    for index in range(n):
        total += slots_0(index)
    return total + n


def sum_index(n):
    values = [index % 3 for index in range(1000)]
    total = 0
    for _ in range(n):
        for index in range(len(values)):
            total += values[index]
    return total


def sum_for(n):
    values = [index % 3 for index in range(1000)]
    total = 0
    for _ in range(n):
        for value in values:
            total += value
    return total


def pushed(n):
    total = 0
    for turn in range(n):
        values = []
        for index in range(1000):
            values.append(index)
        total += len(values) + values[turn % 1000]
    return total


def sieve(n):
    composite = bytearray()
    for _ in range(n):
        composite.append(0)
    count = 0
    for candidate in range(2, n):
        if not composite[candidate]:
            count += 1
            multiple = candidate + candidate
            while multiple < n:
                composite[multiple] = 1
                multiple += candidate
    return count


# FNV-1a over the bits that each value has as a float32.
def hash_of(h, *values):
    for value in values:
        h = ((h ^ struct.unpack("<I", struct.pack("<f", value))[0]) * 16777619) & MASK
    return h


def hash_places(bodies):
    global where
    h = 2166136261
    where = 0.0
    for one in bodies:
        where += one.x + one.y * 2.0 + one.z * 3.0
        h = hash_of(h, one.x, one.y, one.z)
    return h


class Particle:
    __slots__ = ("x", "y", "z", "vx", "vy", "vz")

    def __init__(self, index):
        self.x = index * 0.5
        self.y = float(index % 7)
        self.z = index * -0.25
        self.vx = (index % 13) * 0.125 - 0.75
        self.vy = 1.0
        self.vz = (index % 5) * 0.0625


def particles(steps):
    items = [Particle(index) for index in range(10000)]
    dt = 0.015625
    for _ in range(steps):
        for one in items:
            one.x += one.vx * dt
            one.y += one.vy * dt
            one.z += one.vz * dt
    return hash_places(items)


def transforms(rounds):
    points = [((index % 17) * 0.25, (index % 5) - 2.0, index * 0.0625, 1.0) for index in range(1000)]
    (ax, ay, az, aw), (bx, by, bz, bw), (cx, cy, cz, cw), (dx, dy, dz, dw) = (
        (0.5, 0.25, 0.0, 0.0), (-0.25, 0.5, 0.125, 0.0), (0.0, -0.125, 0.75, 0.0), (1.5, -2.0, 0.5, 1.0))
    sx = sy = sz = sw = 0.0
    lx = ly = lz = lw = 0.0
    for _ in range(rounds):
        for x, y, z, w in points:
            lx = ax * x + bx * y + cx * z + dx * w
            ly = ay * x + by * y + cy * z + dy * w
            lz = az * x + bz * y + cz * z + dz * w
            lw = aw * x + bw * y + cw * z + dw * w
            sx += lx
            sy += ly
            sz += lz
            sw += lw
    return hash_of(hash_of(2166136261, sx, sy, sz, sw), lx, ly, lz, lw)


def compositions(rounds):
    frames = []
    for index in range(100):
        f = (index % 9) * 0.125
        frames.append((f, 0.5, 0.0, 0.0, -0.5, f, 0.25, 0.0, 0.0, -0.25, 1.0, 0.0, f * 2.0, 1.0, -1.0, 1.0))
    (px, py, pz, pw), (qx, qy, qz, qw), (rx, ry, rz, rw), (ux, uy, uz, uw) = (
        (0.5, 0.5, 0.0, 0.0), (-0.5, 0.5, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0), (0.25, -0.25, 0.5, 1.0))
    fx = fy = fz = fw = 0.0
    gx = gy = gz = gw = 0.0
    for _ in range(rounds):
        for ax, ay, az, aw, bx, by, bz, bw, cx, cy, cz, cw, dx, dy, dz, dw in frames:
            fx += (ax * px + bx * py + cx * pz + dx * pw) + (ax * qx + bx * qy + cx * qz + dx * qw)
            fy += (ay * px + by * py + cy * pz + dy * pw) + (ay * qx + by * qy + cy * qz + dy * qw)
            fz += (az * px + bz * py + cz * pz + dz * pw) + (az * qx + bz * qy + cz * qz + dz * qw)
            fw += (aw * px + bw * py + cw * pz + dw * pw) + (aw * qx + bw * qy + cw * qz + dw * qw)
            gx += (ax * rx + bx * ry + cx * rz + dx * rw) + (ax * ux + bx * uy + cx * uz + dx * uw)
            gy += (ay * rx + by * ry + cy * rz + dy * rw) + (ay * ux + by * uy + cy * uz + dy * uw)
            gz += (az * rx + bz * ry + cz * rz + dz * rw) + (az * ux + bz * uy + cz * uz + dz * uw)
            gw += (aw * rx + bw * ry + cw * rz + dw * rw) + (aw * ux + bw * uy + cw * uz + dw * uw)
    return hash_of(hash_of(2166136261, fx, fy, fz, fw), gx, gy, gz, gw)


class Body:
    __slots__ = ("x", "y", "z", "vx", "vy", "vz", "mass")

    def __init__(self, index):
        self.x = (index % 8) * 1.5
        self.y = (index // 8) * 1.25
        self.z = (index % 5) * 0.5
        self.vx = (index % 3) * 0.0625
        self.vy = (index % 7) * -0.03125
        self.vz = 0.0
        self.mass = 1.0 + (index % 4) * 0.25


def nbody(steps):
    bodies = [Body(index) for index in range(64)]
    sqrt = math.sqrt
    dt = 0.0078125
    for _ in range(steps):
        for i in range(len(bodies)):
            one = bodies[i]
            for j in range(i + 1, len(bodies)):
                other = bodies[j]
                dx = one.x - other.x
                dy = one.y - other.y
                dz = one.z - other.z
                squared = dx * dx + dy * dy + dz * dz + 0.015625
                magnitude = dt / (squared * sqrt(squared))
                pull = other.mass * magnitude
                one.vx -= dx * pull
                one.vy -= dy * pull
                one.vz -= dz * pull
                pull = one.mass * magnitude
                other.vx += dx * pull
                other.vy += dy * pull
                other.vz += dz * pull
        for one in bodies:
            one.x += one.vx * dt
            one.y += one.vy * dt
            one.z += one.vz * dt
    return hash_places(bodies)


class Bird:
    __slots__ = ("x", "y", "z", "gx", "gy", "gz")


def flock(n):
    count = 48
    sqrt = math.sqrt
    birds = []
    drawn = 2463534242
    for _ in range(count):
        drawn = ((drawn ^ (drawn >> 15)) * 2654435769) & MASK
        one = Bird()
        one.x = (drawn & 1023) * 0.03125 - 16.0
        one.y = ((drawn >> 10) & 1023) * 0.03125 - 16.0
        one.z = (drawn >> 22) * 0.03125 - 16.0
        length = sqrt(one.z * one.z + 1.0 + one.x * one.x)
        one.gx = one.z / length
        one.gy = 1.0 / length
        one.gz = -one.x / length
        birds.append(one)
    h = 2166136261
    for step in range(n):
        for index in range(count):
            me = birds[index]
            x, y, z = me.x, me.y, me.z
            gx, gy, gz = me.gx, me.gy, me.gz
            apart_x = apart_y = apart_z = 0.0
            along_x, along_y, along_z = gx, gy, gz
            for near in range(1, 9):
                other = birds[(index + near) % count]
                dx = x - other.x
                dy = y - other.y
                dz = z - other.z
                far = sqrt(dx * dx + dy * dy + dz * dz)
                if 0.0 < far < 6.0:
                    squared = far * far
                    apart_x += dx / squared
                    apart_y += dy / squared
                    apart_z += dz / squared
                ox, oy, oz = other.gx, other.gy, other.gz
                if gx * ox + gy * oy + gz * oz > 0.25:
                    along_x += ox * 0.125
                    along_y += oy * 0.125
                    along_z += oz * 0.125
            back = -0.03125 if sqrt(x * x + y * y + z * z) > 20.0 else 0.0
            gx = along_x + apart_x * 0.5 + x * back
            gy = along_y + apart_y * 0.5 + y * back
            gz = along_z + apart_z * 0.5 + z * back
            length = sqrt(gx * gx + gy * gy + gz * gz)
            gx /= length
            gy /= length
            gz /= length
            me.gx, me.gy, me.gz = gx, gy, gz
            me.x = x + gx * 0.25
            me.y = y + gy * 0.25
            me.z = z + gz * 0.25
        seen = birds[step % count]
        h = hash_of(h, seen.x, seen.y, seen.z)
    hash_places(birds)
    return h


class Turret:
    __slots__ = ("x", "y", "angle")

    def __init__(self, i):
        self.x = (i % 8) * 4.0 - 14.0
        self.y = (i // 8) * 4.0 - 14.0
        self.angle = 0.0


def turrets(n):
    global where
    placed = [Turret(i) for i in range(64)]
    sin, cos, atan2, pi, tau = math.sin, math.cos, math.atan2, math.pi, math.tau
    h = 2166136261
    for step in range(n):
        turned = (step & 1023) * 0.0125
        target_x = cos(turned) * 20.0
        target_y = sin(turned) * 20.0
        ends = 0.0
        for one in placed:
            x, y, angle = one.x, one.y, one.angle
            turn = atan2(target_y - y, target_x - x) - angle
            if turn > pi:
                turn -= tau
            elif turn < -pi:
                turn += tau
            angle += -0.0625 if turn < -0.0625 else 0.0625 if turn > 0.0625 else turn
            one.angle = angle
            ends += x + cos(angle) * 1.5 - (y + sin(angle) * 1.5)
        where = ends
        h = hash_of(h, ends)
    return h


# A kernel's name and function, its full size, the size that ctest runs, which warms it up, that one's result, and for
# the three that differ in their last bits the sum of where things stand.
KERNELS = [
    ("fib", fib, 35, 20, 6765, None),
    ("loops", loops, 5000, 100, 25581, None),
    ("primes", primes, 400000, 2000, 303, None),
    ("collatz", collatz, 200000, 2000, 1161, None),
    ("hash", hash_bytes, 20000000, 10000, 268611349, None),
    ("mandelbrot", mandelbrot, 500, 40, 423, None),
    ("calls_0", calls_0, 24000000, 1000, 1000, None),
    ("sum_index", sum_index, 120000, 20, 19980, None),
    ("sum_for", sum_for, 120000, 20, 19980, None),
    ("pushed", pushed, 32000, 20, 20190, None),
    ("sieve", sieve, 9000000, 2000, 303, None),
    ("particles", particles, 3100, 4, 941628277, None),
    ("transforms", transforms, 11000, 4, 2157707845, None),
    ("compositions", compositions, 35000, 4, 129708389, None),
    ("nbody", nbody, 3500, 4, 3489524275, 1084.7611),
    ("flock", flock, 17500, 40, 4099831516, -294.9350),
    ("turrets", turrets, 18500, 100, 4201222197, -53.7867),
]


def main():
    wanted = sys.argv[1:]
    print(f"python: {sys.implementation.name} {sys.version.split()[0]}, {sys.platform}")
    wrong = 0
    for name, kernel, size, small, result, place in KERNELS:
        if wanted == ["check"]:
            made = kernel(small)
            near = place is not None and abs(where - place) < 0.001
            wrong += made != result and not near
            differs = f"its last bits differ, {where:.4f} for {place}" if near else "WRONG"
            said = "the same" if made == result else differs
            print(f"{name}({small}) {made} {said}")
        elif not wanted or name in wanted:
            kernel(small)
            least = math.inf
            for _ in range(3):
                started = time.perf_counter()
                made = kernel(size)
                least = min(least, time.perf_counter() - started)
            print(f"{name}({size}) {made} {least * 1000.0:.2f}", flush=True)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
