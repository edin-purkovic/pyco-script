// benchmarks/javascript/kernels.js - by hand only, never in ctest: seventeen of the benchmarks in JavaScript, each the
// same algorithm at the same size as benchmarks/<name>/<name>.pyco, to set beside `pyco-script-benchmark-tests
// --benchmark`'s table. For JavaScriptCore's shell, which macOS ships, with its JIT off or on. Plain JavaScript: a
// struct is an object, and vectors and matrices are worked on by their components, which are locals. One warm-up, then
// three timed runs, the least printed in milliseconds after the result. `check` runs the sizes that ctest runs, and
// says whether each result is the one checked in. JavaScript's numbers have 64 bits where the kernels' float has 32, so
// nbody's, flock's and turrets' results differ in their last bits; `check` holds the sum of where things stand there.
// From the repository's root, with `jsc` in
// /System/Library/Frameworks/JavaScriptCore.framework/Versions/Current/Helpers/:
//
//     jsc --useJIT=false benchmarks/javascript/kernels.js [-- check | kernel ...]
"use strict";

const bits_float = new Float32Array(1);
const bits_word = new Uint32Array(bits_float.buffer);
let where = 0.0;

function fib(n) {
    if (n < 2) {
        return n;
    }
    return fib(n - 1) + fib(n - 2);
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

function primes(limit) {
    let count = 0;
    for (let candidate = 2; candidate < limit; candidate++) {
        let prime = true;
        let divisor = 2;
        while (divisor * divisor <= candidate) {
            if (candidate % divisor === 0) {
                prime = false;
                break;
            }
            divisor++;
        }
        if (prime) {
            count++;
        }
    }
    return count;
}

function collatz(limit) {
    let best = 0;
    let best_length = 0;
    for (let start = 1; start < limit; start++) {
        let value = start;
        let length = 1;
        while (value !== 1) {
            if (value % 2 === 0) {
                value = value / 2;
            } else {
                value = 3 * value + 1;
            }
            length++;
        }
        if (length > best_length) {
            best_length = length;
            best = start;
        }
    }
    return best;
}

function hash(count) {
    let h = 2166136261 | 0;
    for (let index = 0; index < count; index++) {
        h = Math.imul(h ^ (index & 255), 16777619);
    }
    return h >>> 0;
}

function mandelbrot(size) {
    let inside = 0;
    for (let y = 0; y < size; y++) {
        for (let x = 0; x < size; x++) {
            const cr = x * 3.0 / size - 2.0;
            const ci = y * 2.0 / size - 1.0;
            let zr = 0.0;
            let zi = 0.0;
            let iteration = 0;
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

function slots_0(x) {
    if (x < 0) {
        let total = 0;
        return total;
    }
    return 0;
}

function calls_0(n) {
    let total = 0;
    for (let index = 0; index < n; index++) {
        total += slots_0(index);
    }
    return total + n;
}

function numbers(count) {
    const made = [];
    for (let index = 0; index < count; index++) {
        made.push(index % 3);
    }
    return made;
}

function sum_index(n) {
    const values = numbers(1000);
    let total = 0;
    for (let round = 0; round < n; round++) {
        for (let index = 0; index < values.length; index++) {
            total += values[index];
        }
    }
    return total;
}

function sum_for(n) {
    const values = numbers(1000);
    let total = 0;
    for (let round = 0; round < n; round++) {
        for (const value of values) {
            total += value;
        }
    }
    return total;
}

function pushed(n) {
    let total = 0;
    for (let round = 0; round < n; round++) {
        const values = [];
        for (let index = 0; index < 1000; index++) {
            values.push(index);
        }
        total += values.length + values[round % 1000];
    }
    return total;
}

function sieve(n) {
    const composite = [];
    for (let index = 0; index < n; index++) {
        composite.push(false);
    }
    let count = 0;
    for (let candidate = 2; candidate < n; candidate++) {
        if (!composite[candidate]) {
            count++;
            let multiple = candidate + candidate;
            while (multiple < n) {
                composite[multiple] = true;
                multiple += candidate;
            }
        }
    }
    return count;
}

// FNV-1a over the bits that a value has as a float32.
function mix(h, value) {
    bits_float[0] = value;
    return Math.imul(h ^ bits_word[0], 16777619);
}

function hash_places(bodies) {
    let h = 2166136261 | 0;
    where = 0.0;
    for (const one of bodies) {
        where += one.x + one.y * 2.0 + one.z * 3.0;
        h = mix(mix(mix(h, one.x), one.y), one.z);
    }
    return h >>> 0;
}

function particles(steps) {
    const items = [];
    for (let index = 0; index < 10000; index++) {
        items.push({
            x: index * 0.5, y: index % 7, z: index * -0.25,
            vx: (index % 13) * 0.125 - 0.75, vy: 1.0, vz: (index % 5) * 0.0625,
        });
    }
    const dt = 0.015625;
    for (let step = 0; step < steps; step++) {
        for (let index = 0; index < items.length; index++) {
            const one = items[index];
            one.x += one.vx * dt;
            one.y += one.vy * dt;
            one.z += one.vz * dt;
        }
    }
    return hash_places(items);
}

function transforms(rounds) {
    const points = [];
    for (let index = 0; index < 1000; index++) {
        points.push({ x: (index % 17) * 0.25, y: (index % 5) - 2.0, z: index * 0.0625, w: 1.0 });
    }
    const ax = 0.5, ay = 0.25, az = 0.0, aw = 0.0, bx = -0.25, by = 0.5, bz = 0.125, bw = 0.0;
    const cx = 0.0, cy = -0.125, cz = 0.75, cw = 0.0, dx = 1.5, dy = -2.0, dz = 0.5, dw = 1.0;
    let sx = 0.0, sy = 0.0, sz = 0.0, sw = 0.0, lx = 0.0, ly = 0.0, lz = 0.0, lw = 0.0;
    for (let round = 0; round < rounds; round++) {
        for (let index = 0; index < points.length; index++) {
            const point = points[index];
            const x = point.x, y = point.y, z = point.z, w = point.w;
            lx = ax * x + bx * y + cx * z + dx * w;
            ly = ay * x + by * y + cy * z + dy * w;
            lz = az * x + bz * y + cz * z + dz * w;
            lw = aw * x + bw * y + cw * z + dw * w;
            sx += lx;
            sy += ly;
            sz += lz;
            sw += lw;
        }
    }
    const h = mix(mix(mix(mix(2166136261 | 0, sx), sy), sz), sw);
    return mix(mix(mix(mix(h, lx), ly), lz), lw) >>> 0;
}

function compositions(rounds) {
    const frames = [];
    for (let index = 0; index < 100; index++) {
        const f = (index % 9) * 0.125;
        frames.push([f, 0.5, 0.0, 0.0, -0.5, f, 0.25, 0.0, 0.0, -0.25, 1.0, 0.0, f * 2.0, 1.0, -1.0, 1.0]);
    }
    const px = 0.5, py = 0.5, pz = 0.0, pw = 0.0, qx = -0.5, qy = 0.5, qz = 0.0, qw = 0.0;
    const rx = 0.0, ry = 0.0, rz = 1.0, rw = 0.0, ux = 0.25, uy = -0.25, uz = 0.5, uw = 1.0;
    let fx = 0.0, fy = 0.0, fz = 0.0, fw = 0.0, gx = 0.0, gy = 0.0, gz = 0.0, gw = 0.0;
    for (let round = 0; round < rounds; round++) {
        for (let index = 0; index < frames.length; index++) {
            const m = frames[index];
            const ax = m[0], ay = m[1], az = m[2], aw = m[3], bx = m[4], by = m[5], bz = m[6], bw = m[7];
            const cx = m[8], cy = m[9], cz = m[10], cw = m[11], dx = m[12], dy = m[13], dz = m[14], dw = m[15];
            fx += (ax * px + bx * py + cx * pz + dx * pw) + (ax * qx + bx * qy + cx * qz + dx * qw);
            fy += (ay * px + by * py + cy * pz + dy * pw) + (ay * qx + by * qy + cy * qz + dy * qw);
            fz += (az * px + bz * py + cz * pz + dz * pw) + (az * qx + bz * qy + cz * qz + dz * qw);
            fw += (aw * px + bw * py + cw * pz + dw * pw) + (aw * qx + bw * qy + cw * qz + dw * qw);
            gx += (ax * rx + bx * ry + cx * rz + dx * rw) + (ax * ux + bx * uy + cx * uz + dx * uw);
            gy += (ay * rx + by * ry + cy * rz + dy * rw) + (ay * ux + by * uy + cy * uz + dy * uw);
            gz += (az * rx + bz * ry + cz * rz + dz * rw) + (az * ux + bz * uy + cz * uz + dz * uw);
            gw += (aw * rx + bw * ry + cw * rz + dw * rw) + (aw * ux + bw * uy + cw * uz + dw * uw);
        }
    }
    const h = mix(mix(mix(mix(2166136261 | 0, fx), fy), fz), fw);
    return mix(mix(mix(mix(h, gx), gy), gz), gw) >>> 0;
}

function nbody(steps) {
    const bodies = [];
    for (let index = 0; index < 64; index++) {
        bodies.push({
            x: (index % 8) * 1.5, y: Math.floor(index / 8) * 1.25, z: (index % 5) * 0.5,
            vx: (index % 3) * 0.0625, vy: (index % 7) * -0.03125, vz: 0.0, mass: 1.0 + (index % 4) * 0.25,
        });
    }
    const sqrt = Math.sqrt;
    const dt = 0.0078125;
    for (let step = 0; step < steps; step++) {
        for (let i = 0; i < bodies.length; i++) {
            const one = bodies[i];
            for (let j = i + 1; j < bodies.length; j++) {
                const other = bodies[j];
                const dx = one.x - other.x;
                const dy = one.y - other.y;
                const dz = one.z - other.z;
                const squared = dx * dx + dy * dy + dz * dz + 0.015625;
                const magnitude = dt / (squared * sqrt(squared));
                const back = other.mass * magnitude;
                one.vx -= dx * back;
                one.vy -= dy * back;
                one.vz -= dz * back;
                const forth = one.mass * magnitude;
                other.vx += dx * forth;
                other.vy += dy * forth;
                other.vz += dz * forth;
            }
        }
        for (let index = 0; index < bodies.length; index++) {
            const one = bodies[index];
            one.x += one.vx * dt;
            one.y += one.vy * dt;
            one.z += one.vz * dt;
        }
    }
    return hash_places(bodies);
}

function flock(n) {
    const sqrt = Math.sqrt;
    const birds = [];
    let drawn = 2463534242;
    for (let index = 0; index < 48; index++) {
        drawn = Math.imul(drawn ^ (drawn >>> 15), 2654435769) >>> 0;
        const x = (drawn & 1023) * 0.03125 - 16.0;
        const y = ((drawn >>> 10) & 1023) * 0.03125 - 16.0;
        const z = (drawn >>> 22) * 0.03125 - 16.0;
        const length = sqrt(z * z + 1.0 + x * x);
        birds.push({ x: x, y: y, z: z, gx: z / length, gy: 1.0 / length, gz: -x / length });
    }
    const count = birds.length;
    let h = 2166136261 | 0;
    for (let step = 0; step < n; step++) {
        for (let index = 0; index < count; index++) {
            const me = birds[index];
            const x = me.x, y = me.y, z = me.z;
            let gx = me.gx, gy = me.gy, gz = me.gz;
            let apart_x = 0.0, apart_y = 0.0, apart_z = 0.0;
            let along_x = gx, along_y = gy, along_z = gz;
            for (let near = 1; near < 9; near++) {
                const other = birds[(index + near) % count];
                const dx = x - other.x;
                const dy = y - other.y;
                const dz = z - other.z;
                const far = sqrt(dx * dx + dy * dy + dz * dz);
                if (far > 0.0 && far < 6.0) {
                    const squared = far * far;
                    apart_x += dx / squared;
                    apart_y += dy / squared;
                    apart_z += dz / squared;
                }
                const ox = other.gx, oy = other.gy, oz = other.gz;
                if (gx * ox + gy * oy + gz * oz > 0.25) {
                    along_x += ox * 0.125;
                    along_y += oy * 0.125;
                    along_z += oz * 0.125;
                }
            }
            const back = sqrt(x * x + y * y + z * z) > 20.0 ? -0.03125 : 0.0;
            gx = along_x + apart_x * 0.5 + x * back;
            gy = along_y + apart_y * 0.5 + y * back;
            gz = along_z + apart_z * 0.5 + z * back;
            const length = sqrt(gx * gx + gy * gy + gz * gz);
            gx /= length;
            gy /= length;
            gz /= length;
            me.gx = gx;
            me.gy = gy;
            me.gz = gz;
            me.x = x + gx * 0.25;
            me.y = y + gy * 0.25;
            me.z = z + gz * 0.25;
        }
        const seen = birds[step % count];
        h = mix(mix(mix(h, seen.x), seen.y), seen.z);
    }
    hash_places(birds);
    return h >>> 0;
}

function turrets(n) {
    const placed = [];
    for (let i = 0; i < 64; i++) {
        placed.push({ x: (i % 8) * 4.0 - 14.0, y: Math.floor(i / 8) * 4.0 - 14.0, angle: 0.0 });
    }
    const sin = Math.sin, cos = Math.cos, atan2 = Math.atan2, pi = Math.PI, tau = Math.PI * 2.0;
    let h = 2166136261 | 0;
    for (let step = 0; step < n; step++) {
        const turned = (step & 1023) * 0.0125;
        const target_x = cos(turned) * 20.0;
        const target_y = sin(turned) * 20.0;
        let ends = 0.0;
        for (let index = 0; index < placed.length; index++) {
            const one = placed[index];
            const x = one.x, y = one.y;
            let angle = one.angle;
            let turn = atan2(target_y - y, target_x - x) - angle;
            if (turn > pi) {
                turn -= tau;
            } else if (turn < -pi) {
                turn += tau;
            }
            angle += turn < -0.0625 ? -0.0625 : turn > 0.0625 ? 0.0625 : turn;
            one.angle = angle;
            ends += x + cos(angle) * 1.5 - (y + sin(angle) * 1.5);
        }
        where = ends;
        h = mix(h, ends);
    }
    return h >>> 0;
}

// A kernel, its full size, the size that ctest runs, which warms it up, that one's result, and for the three that
// differ in their last bits the sum of where things stand.
const KERNELS = [
    [fib, 35, 20, 6765, null],
    [loops, 5000, 100, 25581, null],
    [primes, 400000, 2000, 303, null],
    [collatz, 200000, 2000, 1161, null],
    [hash, 20000000, 10000, 268611349, null],
    [mandelbrot, 500, 40, 423, null],
    [calls_0, 24000000, 1000, 1000, null],
    [sum_index, 120000, 20, 19980, null],
    [sum_for, 120000, 20, 19980, null],
    [pushed, 32000, 20, 20190, null],
    [sieve, 9000000, 2000, 303, null],
    [particles, 3100, 4, 941628277, null],
    [transforms, 11000, 4, 2157707845, null],
    [compositions, 35000, 4, 129708389, null],
    [nbody, 3500, 4, 3489524275, 1084.7611],
    [flock, 17500, 40, 4099831516, -294.9350],
    [turrets, 18500, 100, 4201222197, -53.7867],
];

const wanted = typeof arguments === "undefined" ? [] : arguments; // the shell gives none where it was given none
for (const [kernel, size, small, result, place] of KERNELS) {
    if (wanted.length === 1 && wanted[0] === "check") {
        const made = kernel(small);
        const near = place !== null && Math.abs(where - place) < 0.001;
        const differs = near ? `its last bits differ, ${where.toFixed(4)} for ${place}` : "WRONG";
        print(`${kernel.name}(${small}) ${made} ${made === result ? "the same" : differs}`);
    } else if (wanted.length === 0 || wanted.includes(kernel.name)) {
        kernel(small);
        let least = Infinity;
        let made = 0;
        for (let run = 0; run < 3; run++) {
            const started = preciseTime();
            made = kernel(size);
            least = Math.min(least, preciseTime() - started);
        }
        print(`${kernel.name}(${size}) ${made} ${(least * 1000.0).toFixed(2)}`);
    }
}
