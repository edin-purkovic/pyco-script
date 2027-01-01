# benchmarks/gdscript/kernels.gd - by hand only, never in ctest: seventeen of the benchmarks in typed GDScript, each the
# same algorithm at the same size as benchmarks/<name>/<name>.pyco, to set beside `pyco-script-benchmark-tests
# --benchmark`'s table. Their structs are packed arrays, one a field, the quickest way GDScript has. One warm-up, then
# three timed runs, the least printed in milliseconds after the result. `check` runs the sizes that ctest runs, and says
# whether each result is the one checked in. nbody's and turrets' differ in their last bits, since they reckon
# beside their vectors in 64 bits, as GDScript's float does; `check` prints the sum of where things stand beside.
# sum_index_array is sum_index over an Array[int], which GDScript has beside its packed one. From the repository's root:
#
#     <Godot's binary> --headless --script benchmarks/gdscript/kernels.gd [-- check | kernel ...]
extends SceneTree


func fib(n: int) -> int:
	if n < 2:
		return n
	return fib(n - 1) + fib(n - 2)


func loops(n: int) -> int:
	var total: int = 0
	for i: int in n:
		for j: int in n:
			total += (i * j + i) % 7
	return total


func primes(limit: int) -> int:
	var count: int = 0
	for candidate: int in range(2, limit):
		var prime: bool = true
		var divisor: int = 2
		while divisor * divisor <= candidate:
			if candidate % divisor == 0:
				prime = false
				break
			divisor += 1
		if prime:
			count += 1
	return count


func collatz(limit: int) -> int:
	var best: int = 0
	var best_length: int = 0
	for start: int in range(1, limit):
		var value: int = start
		var length: int = 1
		while value != 1:
			if value % 2 == 0:
				value = value / 2
			else:
				value = 3 * value + 1
			length += 1
		if length > best_length:
			best_length = length
			best = start
	return best


func hash_bytes(count: int) -> int:
	var h: int = 2166136261
	for index: int in count:
		h = ((h ^ (index & 255)) * 16777619) & 0xFFFFFFFF
	return h


func mandelbrot(size: int) -> int:
	var inside: int = 0
	for y: int in size:
		for x: int in size:
			var cr: float = float(x) * 3.0 / float(size) - 2.0
			var ci: float = float(y) * 2.0 / float(size) - 1.0
			var zr: float = 0.0
			var zi: float = 0.0
			var iteration: int = 0
			while iteration < 100 and zr * zr + zi * zi <= 4.0:
				var next: float = zr * zr - zi * zi + cr
				zi = 2.0 * zr * zi + ci
				zr = next
				iteration += 1
			if iteration == 100:
				inside += 1
	return inside


func slots_0(x: int) -> int:
	if x < 0:
		var total: int = 0
		return total
	return 0


func calls_0(n: int) -> int:
	var total: int = 0
	for index: int in n:
		total += slots_0(index)
	return total + n


func sum_index_packed(n: int) -> int:
	var values: PackedInt32Array = PackedInt32Array()
	for index: int in 1000:
		values.push_back(index % 3)
	var total: int = 0
	for _round: int in n:
		for index: int in values.size():
			total += values[index]
	return total


func sum_index_array(n: int) -> int:
	var values: Array[int] = []
	for index: int in 1000:
		values.push_back(index % 3)
	var total: int = 0
	for _round: int in n:
		for index: int in values.size():
			total += values[index]
	return total


func sum_for_packed(n: int) -> int:
	var values: PackedInt32Array = PackedInt32Array()
	for index: int in 1000:
		values.push_back(index % 3)
	var total: int = 0
	for _round: int in n:
		for value: int in values:
			total += value
	return total


func pushed(n: int) -> int:
	var total: int = 0
	for round: int in n:
		var values: PackedInt32Array = PackedInt32Array()
		for index: int in 1000:
			values.push_back(index)
		total += values.size() + values[round % 1000]
	return total


func sieve(n: int) -> int:
	var composite: PackedByteArray = PackedByteArray()
	for _index: int in n:
		composite.push_back(0)
	var count: int = 0
	for candidate: int in range(2, n):
		if composite[candidate] == 0:
			count += 1
			var multiple: int = candidate + candidate
			while multiple < n:
				composite[multiple] = 1
				multiple += candidate
	return count


# A float32's bits, as bit_cast[uint32] gives them: a Vector3's and a Vector4's components are float32 in this build.
var _bits: PackedByteArray = PackedByteArray([0, 0, 0, 0])


func bits_of(value: float) -> int:
	_bits.encode_float(0, value)
	return _bits.decode_u32(0)


func mix(h: int, value: float) -> int:
	return ((h ^ bits_of(value)) * 16777619) & 0xFFFFFFFF


func particles(steps: int) -> int:
	var positions: PackedVector3Array = PackedVector3Array()
	var velocities: PackedVector3Array = PackedVector3Array()
	for index: int in 10000:
		positions.push_back(Vector3(float(index) * 0.5, float(index % 7), float(index) * -0.25))
		velocities.push_back(Vector3(float(index % 13) * 0.125 - 0.75, 1.0, float(index % 5) * 0.0625))
	var dt: float = 0.015625
	for _step: int in steps:
		for index: int in positions.size():
			positions[index] += velocities[index] * dt
	var h: int = 2166136261
	for index: int in positions.size():
		var position: Vector3 = positions[index]
		h = mix(h, position.x)
		h = mix(h, position.y)
		h = mix(h, position.z)
	return h


func hash_of(h: int, v: Vector4) -> int:
	return mix(mix(mix(mix(h, v.x), v.y), v.z), v.w)


func transforms(rounds: int) -> int:
	var points: PackedVector4Array = PackedVector4Array()
	for index: int in 1000:
		points.push_back(Vector4(float(index % 17) * 0.25, float(index % 5) - 2.0, float(index) * 0.0625, 1.0))
	var m: Projection = Projection(Vector4(0.5, 0.25, 0.0, 0.0), Vector4(-0.25, 0.5, 0.125, 0.0), Vector4(0.0, -0.125, 0.75, 0.0), Vector4(1.5, -2.0, 0.5, 1.0))
	var sum: Vector4 = Vector4(0.0, 0.0, 0.0, 0.0)
	var last: Vector4 = Vector4(0.0, 0.0, 0.0, 0.0)
	for _round: int in rounds:
		for index: int in points.size():
			last = m * points[index]
			sum += last
	return hash_of(hash_of(2166136261, sum), last)


func compositions(rounds: int) -> int:
	var frames: Array[Projection] = []
	for index: int in 100:
		var f: float = float(index % 9) * 0.125
		frames.push_back(Projection(Vector4(f, 0.5, 0.0, 0.0), Vector4(-0.5, f, 0.25, 0.0), Vector4(0.0, -0.25, 1.0, 0.0), Vector4(f * 2.0, 1.0, -1.0, 1.0)))
	var turn: Projection = Projection(Vector4(0.5, 0.5, 0.0, 0.0), Vector4(-0.5, 0.5, 0.0, 0.0), Vector4(0.0, 0.0, 1.0, 0.0), Vector4(0.25, -0.25, 0.5, 1.0))
	var first: Vector4 = Vector4(0.0, 0.0, 0.0, 0.0)
	var fourth: Vector4 = Vector4(0.0, 0.0, 0.0, 0.0)
	for _round: int in rounds:
		for index: int in frames.size():
			var product: Projection = frames[index] * turn
			first += product.x + product.y
			fourth += product.z + product.w
	return hash_of(hash_of(2166136261, first), fourth)


var _where: float = 0.0


func nbody(steps: int) -> int:
	var positions: PackedVector3Array = PackedVector3Array()
	var velocities: PackedVector3Array = PackedVector3Array()
	var masses: PackedFloat32Array = PackedFloat32Array()
	for index: int in 64:
		positions.push_back(Vector3(float(index % 8) * 1.5, float(index / 8) * 1.25, float(index % 5) * 0.5))
		velocities.push_back(Vector3(float(index % 3) * 0.0625, float(index % 7) * -0.03125, 0.0))
		masses.push_back(1.0 + float(index % 4) * 0.25)
	var dt: float = 0.0078125
	for _step: int in steps:
		for i: int in positions.size():
			for j: int in range(i + 1, positions.size()):
				var d: Vector3 = positions[i] - positions[j]
				var squared: float = d.dot(d) + 0.015625
				var distance: float = sqrt(squared)
				var magnitude: float = dt / (squared * distance)
				velocities[i] -= d * (masses[j] * magnitude)
				velocities[j] += d * (masses[i] * magnitude)
		for index: int in positions.size():
			positions[index] += velocities[index] * dt
	var h: int = 2166136261
	_where = 0.0
	for index: int in positions.size():
		var position: Vector3 = positions[index]
		_where += position.x + position.y * 2.0 + position.z * 3.0
		h = mix(h, position.x)
		h = mix(h, position.y)
		h = mix(h, position.z)
	return h


func flock(n: int) -> int:
	var places: PackedVector3Array = PackedVector3Array()
	var goings: PackedVector3Array = PackedVector3Array()
	var drawn: int = 2463534242
	for _index: int in 48:
		drawn = ((drawn ^ (drawn >> 15)) * 2654435769) & 0xFFFFFFFF
		var place: Vector3 = Vector3(float(drawn & 1023), float((drawn >> 10) & 1023), float(drawn >> 22)) * 0.03125 - Vector3(16.0, 16.0, 16.0)
		places.push_back(place)
		goings.push_back(Vector3(place.z, 1.0, -place.x).normalized())
	var h: int = 2166136261
	for step: int in n:
		for index: int in places.size():
			var at: Vector3 = places[index]
			var facing: Vector3 = goings[index]
			var apart: Vector3 = Vector3.ZERO
			var along: Vector3 = facing
			for near: int in range(1, 9):
				var other: int = (index + near) % places.size()
				var offset: Vector3 = at - places[other]
				var far: float = offset.length()
				if far > 0.0 and far < 6.0:
					apart = apart + offset / (far * far)
				if facing.dot(goings[other]) > 0.25:
					along = along + goings[other] * 0.125
			var back: Vector3 = at * -0.03125 if at.distance_to(Vector3.ZERO) > 20.0 else Vector3.ZERO
			var going: Vector3 = (along + apart * 0.5 + back).normalized()
			goings[index] = going
			places[index] = at + going * 0.25
		var seen: Vector3 = places[step % places.size()]
		h = mix(h, seen.x)
		h = mix(h, seen.y)
		h = mix(h, seen.z)
	_where = 0.0
	for place: Vector3 in places:
		_where += place.x + place.y * 2.0 + place.z * 3.0
	return h


func turrets(n: int) -> int:
	var xs: PackedFloat32Array = PackedFloat32Array()
	var ys: PackedFloat32Array = PackedFloat32Array()
	var angles: PackedFloat32Array = PackedFloat32Array()
	for i: int in 64:
		xs.push_back(float(i % 8) * 4.0 - 14.0)
		ys.push_back(float(i / 8) * 4.0 - 14.0)
		angles.push_back(0.0)
	var h: int = 2166136261
	for step: int in n:
		var turned: float = float(step & 1023) * 0.0125
		var target_x: float = cos(turned) * 20.0
		var target_y: float = sin(turned) * 20.0
		var ends: float = 0.0
		for index: int in xs.size():
			var x: float = xs[index]
			var y: float = ys[index]
			var angle: float = angles[index]
			var turn: float = atan2(target_y - y, target_x - x) - angle
			if turn > PI:
				turn -= TAU
			elif turn < -PI:
				turn += TAU
			angle += clampf(turn, -0.0625, 0.0625)
			angles[index] = angle
			ends += x + cos(angle) * 1.5 - (y + sin(angle) * 1.5)
		_where = ends
		h = mix(h, ends)
	return h


func best(name: String, kernel: Callable, size: int, warm: int) -> void:
	kernel.call(warm)
	var least: float = INF
	var result: int = 0
	for _run: int in 3:
		var started: int = Time.get_ticks_usec()
		result = kernel.call(size)
		least = minf(least, float(Time.get_ticks_usec() - started) / 1000.0)
	print("%s(%d) %d %.2f" % [name, size, result, least])


func _init() -> void:
	var wanted: PackedStringArray = OS.get_cmdline_user_args()
	# A kernel's name, its function, its full size, the size that ctest runs, which warms it up, and that one's result.
	var kernels: Array = [
		["fib", fib, 35, 20, 6765],
		["loops", loops, 5000, 100, 25581],
		["primes", primes, 400000, 2000, 303],
		["collatz", collatz, 200000, 2000, 1161],
		["hash", hash_bytes, 20000000, 10000, 268611349],
		["mandelbrot", mandelbrot, 500, 40, 423],
		["calls_0", calls_0, 24000000, 1000, 1000],
		["sum_index", sum_index_packed, 120000, 20, 19980],
		["sum_index_array", sum_index_array, 120000, 20, 19980],
		["sum_for", sum_for_packed, 120000, 20, 19980],
		["pushed", pushed, 32000, 20, 20190],
		["sieve", sieve, 9000000, 2000, 303],
		["particles", particles, 3100, 4, 941628277],
		["transforms", transforms, 11000, 4, 2157707845],
		["compositions", compositions, 35000, 4, 129708389],
		["nbody", nbody, 3500, 4, 3489524275],
		["flock", flock, 17500, 40, 4099831516],
		["turrets", turrets, 18500, 100, 4201222197],
	]
	print("gdscript: Godot %s, debug build %s, %d processors" % [Engine.get_version_info()["string"], str(OS.is_debug_build()), OS.get_processor_count()])
	for kernel: Array in kernels:
		if wanted.has("check"):
			_where = 0.0
			var result: int = kernel[1].call(kernel[3])
			print("%s(%d) %d %s %.6f" % [kernel[0], kernel[3], result, "the same" if result == kernel[4] else "OTHER BITS", _where])
		elif wanted.is_empty() or wanted.has(kernel[0]):
			best(kernel[0], kernel[1], kernel[2], kernel[3])
	quit()
