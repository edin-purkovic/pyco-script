// generator/places.inc - the places family's tables (plans/006-abstraction 05): a place or a value, by the step, the
// write or the operand taken of it; places.cpp writes a row of each as one function. A row is text, with these marks:
// `$n` the function's name, `$N` its constants', `$T` the type, `$a(x)` and `$A` its first value made from `x` and from
// `s`, `$B` its second, `$some(x)` an optional of `x`, `$Z` its value after the use, `$W` the int the use gives, and
// `$U(place)`, alone on its line, the use's lines with `@` the place, each at that line's indent. `$O` is an int 0, the
// other part of the expression a use takes its place in: evaluating it writes beside a path, through a field of the
// same holder where it has one (`$touch(x)` writes `x`, an int, and leaves it as it was), or writes the variable a
// value was read from. `s` is an int from 0 to 7 the run gives, so nothing of it is folded.

// What a use is of its place, for the census.
#ifdef PYCO_SCRIPT_USE_KIND
PYCO_SCRIPT_USE_KIND(operand)
PYCO_SCRIPT_USE_KIND(compared)
PYCO_SCRIPT_USE_KIND(text)
PYCO_SCRIPT_USE_KIND(argument)
PYCO_SCRIPT_USE_KIND(reference_argument)
PYCO_SCRIPT_USE_KIND(converted)
PYCO_SCRIPT_USE_KIND(matched)
PYCO_SCRIPT_USE_KIND(tested)
PYCO_SCRIPT_USE_KIND(listed)
PYCO_SCRIPT_USE_KIND(assigned)
PYCO_SCRIPT_USE_KIND(compound)
PYCO_SCRIPT_USE_KIND(incremented)
PYCO_SCRIPT_USE_KIND(mutable_argument)
PYCO_SCRIPT_USE_KIND(swapped)
PYCO_SCRIPT_USE_KIND(sliced)
PYCO_SCRIPT_USE_KIND(method)
PYCO_SCRIPT_USE_KIND(looped)
PYCO_SCRIPT_USE_KIND(indexed)
PYCO_SCRIPT_USE_KIND(span_argument)
PYCO_SCRIPT_USE_KIND(element_assigned)
PYCO_SCRIPT_USE_KIND(element_compound)
PYCO_SCRIPT_USE_KIND(container_write)
PYCO_SCRIPT_USE_KIND(element_argument)
PYCO_SCRIPT_USE_KIND(span_write)
PYCO_SCRIPT_USE_KIND(loop_write)
PYCO_SCRIPT_USE_KIND(bound_write)
PYCO_SCRIPT_USE_KIND(field)
PYCO_SCRIPT_USE_KIND(own_method)
PYCO_SCRIPT_USE_KIND(interface)
PYCO_SCRIPT_USE_KIND(field_assigned)
PYCO_SCRIPT_USE_KIND(field_compound)
PYCO_SCRIPT_USE_KIND(own_mutable_method)
PYCO_SCRIPT_USE_KIND(field_argument)
PYCO_SCRIPT_USE_KIND(step)
PYCO_SCRIPT_USE_KIND(method_step)
PYCO_SCRIPT_USE_KIND(else_value)
PYCO_SCRIPT_USE_KIND(of_must)
PYCO_SCRIPT_USE_KIND(bound)
PYCO_SCRIPT_USE_KIND(step_write)
PYCO_SCRIPT_USE_KIND(swizzled)
PYCO_SCRIPT_USE_KIND(swizzle_assigned)
PYCO_SCRIPT_USE_KIND(beside_a_write)
PYCO_SCRIPT_USE_KIND(written_beside_a_write)
PYCO_SCRIPT_USE_KIND(compound_of_its_own_write)
PYCO_SCRIPT_USE_KIND(read_before_its_own_write)
PYCO_SCRIPT_USE_KIND(step_argument)
#endif

// A type: its name here, its text, its declarations, and its two values.
#ifdef PYCO_SCRIPT_HELD
PYCO_SCRIPT_HELD(number, "int", "", "s + 3", "40")
PYCO_SCRIPT_HELD(string, "string", "", R"("ab{s}")", R"("zz")")
PYCO_SCRIPT_HELD(array, "[]int", "", "[s, 2, 3]", "[9]")
PYCO_SCRIPT_HELD(fixed, "[3]int", "", "[s, 2, 3]", "[4, 5, 6]")
PYCO_SCRIPT_HELD(map, "[string: int]", "", R"(["a": s, "b": 2])", R"(["z": 9])")
PYCO_SCRIPT_HELD(point, "$n_point", "$n_point :: struct { x int, y int = 2 }\n\n", "$n_point{ .x = s + 1 }", "$n_point{ .x = 8, .y = 9 }")
PYCO_SCRIPT_HELD(strings, "[]string", "", R"(["ab{s}", "c"])", "[]string{}")
PYCO_SCRIPT_HELD(points, "[]$n_point", "$n_point :: struct { x int, y int = 2 }\n\n", "[$n_point{ .x = s }, $n_point{ .x = 5, .y = 6 }]", "[$n_point{ .x = 7 }]")
PYCO_SCRIPT_HELD(byte, "uint8", "", "uint8(s)", "uint8(90)")
PYCO_SCRIPT_HELD(real, "float64", "", "float64(s) + 1.5", "90.5")
PYCO_SCRIPT_HELD(grid, "ivec2", "", "ivec2(s, 2)", "ivec2(8, 9)")
PYCO_SCRIPT_HELD(turn, "quat", "", "quat(float(s), 2.0, 3.0, 4.0)", "quat{}")
PYCO_SCRIPT_HELD(matrix, "mat3", "", "mat3(vec3(float(s), 0.0, 1.0), vec3(2.0, 2.0, 2.0), vec3(3.0, 3.0, 3.0))", "mat3{}")
PYCO_SCRIPT_HELD(maybe_point, "?$n_point", "$n_point :: struct { x int, y int = 2 }\n\n", "$n_point{ .x = s + 1 }", "none")
PYCO_SCRIPT_HELD(maybe_array, "?[]int", "", "[s, 2, 3]", "none")
PYCO_SCRIPT_HELD(maybe_map, "?[string: int]", "", R"(["a": s, "b": 2])", "none")
PYCO_SCRIPT_HELD(choice, "$n_choice", "$n_choice :: enum { empty, some(n int, text string) }\n\n", R"($n_choice.some(s, "ab"))", "$n_choice.empty")
PYCO_SCRIPT_HELD(vector, "vec3", "", "vec3(float(s), 2.0, 3.0)", "vec3(7.0, 8.0, 9.0)")
PYCO_SCRIPT_HELD(maybe_vector, "?vec3", "", "vec3(float(s), 2.0, 3.0)", "none")
PYCO_SCRIPT_HELD(named, "$n_name", "$n_name :: distinct string\n\n", R"($n_name("ab{s}"))", R"($n_name("zz"))")
PYCO_SCRIPT_HELD(maybe_named, "?$n_name", "$n_name :: distinct string\n\n", R"($n_name("ab{s}"))", "none")
PYCO_SCRIPT_HELD(maybe_probe, "?$n_probe", "$n_under :: ?int\n\n$n_reading :: distinct ?int\n\n$n_read :: function(value ?int) $n_reading {\n    return $n_reading(value)\n}\n\n$n_probe :: struct { level $n_reading, at vec3 = vec3(1.0, 2.0, 3.0) }\n\n", "$n_probe{ .level = $n_read(s) }", "none")
#endif

// A place or a value: its name, what it holds (`made`, a value no variable holds; `kept`, a variable or a part of one a
// use may refer to; `writable`, one it may write; `stepped`, what a `?.` step gives, a value of an optional type alone,
// whose own step goes on from it where it stands), and its function, `$n`, which gives 0 when the use gave what it
// should and left everything as it should.
#ifdef PYCO_SCRIPT_PLACE
PYCO_SCRIPT_PLACE(local, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := $A
    got := 0
    $U(held)
    return if got == $W && held == $Z then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field, writable, "$touch(held.spare)", R"($n_box :: struct { spare int, value $T, last int }

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .spare = s, .value = $A, .last = 5 }
    got := 0
    $U(held.value)
    return if got == $W && held == $n_box{ .spare = s, .value = $Z, .last = 5 } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_field, writable, "$touch(held.second.spare)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { first $n_box, second $n_box }

$n :: function(seed int) int {
    s := seed & 7
    held := $n_room{ .first = $n_box{ .value = $B }, .second = $n_box{ .spare = s, .value = $A } }
    got := 0
    $U(held.second.value)
    return if got == $W && held == $n_room{ .first = $n_box{ .value = $B }, .second = $n_box{ .spare = s, .value = $Z } } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [$B, $A]
    shared := held
    got := 0
    $U(held[1])
    return if got == $W && held == [$B, $Z] && shared == [$B, $A] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_a_fixed_array, writable, "$touch(got)", R"($n_two :: function(first $T, second $T) [2]$T {
    return [first, second]
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_two($B, $A)
    at := (s & 0) + 1
    got := 0
    $U(held[at])
    return if got == $W && held == $n_two($B, $Z) then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_an_element, writable, "$touch(held[0].spare)", R"($n_box :: struct { spare int, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_box{ .spare = 1, .value = $A }, $n_box{ .value = $B }]
    shared := held
    got := 0
    $U(held[0].value)
    return if got == $W && held == [$n_box{ .spare = 1, .value = $Z }, $n_box{ .value = $B }] && shared[0].value == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_a_field, writable, "$touch(held.spare)", R"($n_box :: struct { spare int, values []$T }

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .spare = s, .values = [$A] }
    shared := held.values
    got := 0
    $U(held.values[0])
    return if got == $W && held == $n_box{ .spare = s, .values = [$Z] } && shared == [$A] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_an_element, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [[$B], [$B, $A]]
    shared := held
    got := 0
    $U(held[1][1])
    return if got == $W && held == [[$B], [$B, $Z]] && shared == [[$B], [$B, $A]] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(mutable_parameter, writable, "$touch(got)", R"($n_use :: function(&mutable at $T, s int) int {
    got := 0
    $U(at)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := $A
    got := $n_use(&mutable held, s)
    return if got == $W && held == $Z then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_mutable_parameter, writable, "$touch(at.spare)", R"($n_box :: struct { spare int, value $T }

$n_use :: function(&mutable at $n_box, s int) int {
    got := at.spare
    $U(at.value)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_box{ .value = $A }]
    got := $n_use(&mutable held[0], s)
    return if got == $W && held[0].value == $Z then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(reference_parameter, kept, "$touch(got)", R"($n_use :: function(&at $T, s int) int {
    got := 0
    $U(at)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := $A
    got := $n_use(held, s)
    return if got == $W && held == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_reference_parameter, kept, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_use :: function(&at $n_box, s int) int {
    got := at.spare
    $U(at.value)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    return if $n_use($n_box{ .value = $A }, s) == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(value_parameter, kept, "$touch(got)", R"($n_use :: function(at $T, s int) int {
    got := 0
    $U(at)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    return if $n_use($A, s) == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(this_field, writable, "$touch(this.spare)", R"($n_box :: struct { spare int, value $T }

$n_box.use :: mutable function(s int) int {
    got := this.spare
    $U(this.value)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .value = $A }
    got := held.use(s)
    return if got == $W && held.value == $Z then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(read_this_field, kept, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_box.use :: function(s int) int {
    got := this.spare
    $U(this.value)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    return if $n_box{ .value = $A }.use(s) == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(mutable_loop_element, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [$A, $A]
    shared := held
    got := 0
    for index, &mutable at in held {
        if index == 1 {
            $U(at)
        }
    }
    return if got == $W && held == [$A, $Z] && shared == [$A, $A] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(reference_loop_element, kept, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [$A]
    got := 0
    for &at in held {
        $U(at)
    }
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(loop_element, kept, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [$A]
    got := 0
    for at in held {
        $U(at)
    }
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(map_loop_value, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [string: $T]{}
    held["k"] = $A
    shared := held
    got := 0
    for _, &mutable at in held {
        $U(at)
    }
    return if got == $W && held == ["k": $Z] && shared == ["k": $A] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(bound_map_value, writable, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [int: $T]{}
    held[s] = $A
    got := 0
    if &mutable at := held[s] {
        $U(at)
    }
    return if got == $W && held == [s: $Z] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(span_element, writable, "$touch(got)", R"($n_use :: function(&mutable at span[$T], s int) int {
    got := 0
    $U(at[1])
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := [$B, $A]
    got := $n_use(&mutable held, s)
    return if got == $W && held == [$B, $Z] then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_reference_loop, writable, "$touch(seen)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots []$n_spot, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [$n_spot{ .x = s, .list = [1] }, $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for index, &one in held[0].spots {
        if index == 0 {
            $U(held[0].value)
        }
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 5 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_fixed_loop, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots [2]$n_spot, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [$n_spot{ .x = s, .list = [1] }, $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for index, &one in held[0].spots {
        if index == 0 {
            $U(held[0].value)
        }
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 5 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_number_loop, writable, "$touch(got)", R"($n_unit :: struct { numbers []int, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .numbers = [s, 2, 4], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for index, &one in held[0].numbers {
        if index == 0 {
            $U(held[0].value)
        }
        seen += one
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 6 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_map_loop, writable, "$touch(seen)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots [int: $n_spot], value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [1: $n_spot{ .x = s, .list = [1] }, 2: $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for key, &one in held[0].spots {
        if key == 1 {
            $U(held[0].value)
        }
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 5 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_bound_value, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots [int: $n_spot], value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [s: $n_spot{ .x = s, .list = [1] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    if &one := held[0].spots[s] {
        $U(held[0].value)
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 1 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_deep_loop, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_room :: struct { spots []$n_spot, value $T }

$n_unit :: struct { rooms []$n_room, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .rooms = [$n_room{ .spots = [$n_spot{ .x = s, .list = [1] }, $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for index, &one in held[0].rooms[0].spots {
        if index == 0 {
            $U(held[0].rooms[0].value)
            held[0].value = $Z
        }
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && held[0].rooms[0].value == $Z && shared[0].rooms[0].value == $A && seen == s + 5 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_mutable_loop, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots []$n_spot, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [$n_spot{ .x = s, .list = [1] }, $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    for index, &mutable one in held[0].spots {
        one.list.push(3)
        if index == 0 {
            $U(held[0].value)
        }
        one.x += 1
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 9 && held[0].spots[1] == $n_spot{ .x = 3, .list = [1, 2, 3] } && shared[0].spots[1].x == 2 then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_mutable_bound_value, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots [int: $n_spot], value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [s: $n_spot{ .x = s, .list = [1] }], .value = $A }]
    shared := held
    got := 0
    seen := 0
    if &mutable one := held[0].spots[s] {
        one.list.push(3)
        $U(held[0].value)
        one.x += 1
        seen += one.x + one.list.length()
    }
    return if got == $W && held[0].value == $Z && shared[0].value == $A && seen == s + 3 && (shared[0].spots[s] ?? $n_spot{ .x = 99, .list = []int{} }) == $n_spot{ .x = s, .list = [1] } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(beside_a_loop_in_a_span, writable, "$touch(got)", R"($n_spot :: struct { x int, list []int }

$n_unit :: struct { spots []$n_spot, value $T }

$n_use :: function(&mutable at span[$n_unit], s int) int {
    got := 0
    seen := 0
    for index, &one in at[0].spots {
        if index == 0 {
            $U(at[0].value)
        }
        seen += one.x + one.list.length()
    }
    return if seen == s + 5 then got else 0 - 1
}

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_unit{ .spots = [$n_spot{ .x = s, .list = [1] }, $n_spot{ .x = 2, .list = [1, 2] }], .value = $A }]
    shared := held
    got := $n_use(&mutable held, s)
    return if got == $W && held[0].value == $Z && shared[0].value == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(bound_value, kept, "$touch(got)", R"($n_find :: function(s int) ?$T {
    if s > 7 {
        return none
    }
    return $A
}

$n :: function(seed int) int {
    s := seed & 7
    got := 0
    if at := $n_find(s) {
        $U(at)
    }
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(payload, kept, "$touch(got)", R"($n_held :: enum { nothing, value(spare int, value $T) }

$n :: function(seed int) int {
    s := seed & 7
    held := $n_held.value(s, $A)
    got := 0
    if held is .value(_, at) {
        $U(at)
    }
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(captured, kept, "$touch(got)", R"($n_run :: function(read function(int) int, s int) int {
    return read(s)
}

$n :: function(seed int) int {
    s := seed & 7
    held := $A
    result := $n_run(function(s_inside int) int {
        got := s_inside - s
        $U(held)
        return got
    }, s)
    return if result == $W && held == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(constant, kept, "$touch(got)", R"($N_HELD :: $a(4)

$n :: function(seed int) int {
    s := 4
    got := seed & 0
    $U($N_HELD)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_constant, kept, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$N_HELD :: [$n_box{ .spare = 1, .value = $a(4) }]

$n :: function(seed int) int {
    s := 4
    got := seed & 0
    $U($N_HELD[got].value)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_a_constant, kept, "$touch(got)", R"($n_two :: function(first $T, second $T) [2]$T {
    return [first, second]
}

$N_HELD :: $n_two($a(5), $a(4))

$n :: function(seed int) int {
    s := 4
    at := (seed & 0) + 1
    got := 0
    $U($N_HELD[at])
    return if got == $W && $N_HELD[at] == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_large_constants_element, kept, "$touch(got)", R"($n_box :: struct { spare int, pad [300]int, value $T }

$n_two :: function(first $T, second $T) [2]$n_box {
    return [$n_box{ .spare = 1, .value = first }, $n_box{ .spare = 2, .value = second }]
}

$N_HELD :: $n_two($a(5), $a(4))

$n :: function(seed int) int {
    s := 4
    at := (seed & 0) + 1
    got := 0
    $U($N_HELD[at].value)
    return if got == $W && $N_HELD[at] == $n_box{ .spare = 2, .value = $A } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_a_constants_field, kept, "$touch(got)", R"($n_box :: struct { spare int, values [2]$T, last int }

$n_made :: function(first $T, second $T) $n_box {
    return $n_box{ .spare = 1, .values = [first, second], .last = 5 }
}

$N_HELD :: $n_made($a(5), $a(4))

$n :: function(seed int) int {
    s := 4
    at := (seed & 0) + 1
    got := 0
    $U($N_HELD.values[at])
    return if got == $W && $N_HELD == $n_made($a(5), $A) then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(loop_element_of_a_constant, kept, "$touch(got)", R"($n_one :: function(first $T) [1]$T {
    return [first]
}

$N_HELD :: $n_one($a(4))

$n :: function(seed int) int {
    s := (seed & 0) + 4
    got := 0
    for at in $N_HELD {
        $U(at)
    }
    return if got == $W && $N_HELD[0] == $A then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(step_of_a_constant, stepped, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { spare int, box ?$n_box }

$n_two :: function(first $T) [2]$n_room {
    return [$n_room{ .box = none }, $n_room{ .box = $n_box{ .spare = 3, .value = first } }]
}

$N_HELD :: $n_two($a(4))

$n :: function(seed int) int {
    s := 4
    at := (seed & 0) + 1
    got := 0
    $U($N_HELD[at].box?.value)
    return if got == $W && $N_HELD[at].box == $n_box{ .spare = 3, .value = $A } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(call, made, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U($A)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(field_of_a_call, made, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_made :: function(s int) $n_box {
    return $n_box{ .spare = s, .value = $A }
}

$n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U($n_made(s).value)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(chosen, made, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U((if s < 8 then $A else $B))
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(of_must, made, "$touch(got)", R"($n_find :: function(s int) ?$T {
    if s > 7 {
        return none
    }
    return $A
}

$n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U(must($n_find(s)))
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(of_else, made, "$touch(got)", R"($n_find :: function(s int) ?$T {
    if s > 7 {
        return none
    }
    return $A
}

$n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U(($n_find(s) ?? $B))
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(of_a_step, made, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { first $n_box, last int }

$n_find :: function(s int) ?$n_room {
    return if s < 8 then $n_room{ .first = $n_box{ .value = $A } } else none
}

$n :: function(seed int) int {
    s := seed & 7
    got := 0
    $U(must($n_find(s)?.first).value)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(step_of_a_field, stepped, "$touch(held.spare)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { spare int, box ?$n_box }

$n :: function(seed int) int {
    s := seed & 7
    held := $n_room{ .spare = 5, .box = $n_box{ .spare = s, .value = $A } }
    got := 0
    $U(held.box?.value)
    return if got == $W && held == $n_room{ .spare = 5, .box = $n_box{ .spare = s, .value = $A } } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(step_of_an_element, stepped, "$touch(held[0].spare)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { spare int, box ?$n_box }

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_room{ .box = none }, $n_room{ .box = $n_box{ .spare = s, .value = $A } }]
    got := 0
    $U(held[1].box?.value)
    return if got == $W && held[1].box == $n_box{ .spare = s, .value = $A } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(step_of_a_map, stepped, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n :: function(seed int) int {
    s := seed & 7
    held := ["k": $n_box{ .spare = s, .value = $A }]
    got := 0
    $U(held["k"]?.value)
    return if got == $W && held["k"] == $n_box{ .spare = s, .value = $A } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(step_of_a_step, stepped, "$touch(got)", R"($n_box :: struct { spare int, value $T }

$n_room :: struct { spare int, box ?$n_box }

$n :: function(seed int) int {
    s := seed & 7
    held := ["k": $n_room{ .box = $n_box{ .spare = s, .value = $A } }]
    got := 0
    $U(held["k"]?.box?.value)
    return if got == $W && held["k"]?.box == $n_box{ .spare = s, .value = $A } then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(of_a_map, made, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [string: $T]{}
    held["k"] = $A
    got := 0
    $U(must(held["k"]))
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(of_a_method, made, "$touch(got)", R"($n :: function(seed int) int {
    s := seed & 7
    held := [$B, $A]
    got := 0
    $U(must(held.last()))
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(in_parentheses, made, "$n_change(&mutable held)", R"($n_change :: function(&mutable v $T) int {
    v = $B
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := $A
    got := 0
    $U((held))
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(root_in_parentheses, made, "$n_change(&mutable held)", R"($n_box :: struct { spare int, value $T }

$n_change :: function(&mutable v $n_box) int {
    v.value = $B
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .value = $A }
    got := 0
    $U((held).value)
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_in_parentheses, made, "$n_change(&mutable held)", R"($n_change :: function(&mutable v []$T) int {
    v.push($B)
    v[1] = $B
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := [$B, $A]
    got := 0
    $U((held[1]))
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(element_of_parentheses, made, "$n_change(&mutable held)", R"($n_box :: struct { spare int, value $T }

$n_change :: function(&mutable v []$n_box) int {
    v.push($n_box{ .value = $B })
    v[0].value = $B
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := [$n_box{ .value = $A }]
    got := 0
    $U((held)[0].value)
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(converted_from, made, "$n_change(&mutable held)", R"($n_plain :: $T

$n_other :: distinct $n_plain

$n_change :: function(&mutable v $n_other) int {
    v = $n_other($B)
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_other($A)
    got := 0
    $U($n_plain(held))
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(must_of_a_field, made, "$n_change(&mutable held)", R"($n_box :: struct { spare int, value ?$T }

$n_change :: function(&mutable v $n_box) int {
    v.value = $B
    return 0
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .value = $A }
    got := 0
    $U(must(held.value))
    got += $n_change(&mutable held)
    return if got == $W then 0 else 1
}
)")
PYCO_SCRIPT_PLACE(try_of_a_field, made, "$n_change(&mutable at)", R"($n_box :: struct { spare int, value ?$T }

$n_change :: function(&mutable v $n_box) int {
    v.value = $B
    return 0
}

$n_use :: function(&mutable at $n_box, s int) ?int {
    got := at.spare
    $U((try at.value))
    got += $n_change(&mutable at)
    return got
}

$n :: function(seed int) int {
    s := seed & 7
    held := $n_box{ .value = $A }
    got := $n_use(&mutable held, s) ?? 99
    return if got == $W then 0 else 1
}
)")
#endif

// A use: its type, its kind, what it needs its place to be, its declarations, its lines, the int it gives and the value
// it leaves, "" for the one it found.
#ifdef PYCO_SCRIPT_USE
PYCO_SCRIPT_USE(number, operand, made, "", "got += @ * 2 + 1", "s * 2 + 7", "")
PYCO_SCRIPT_USE(number, compared, made, "", "got += if @ == s + 3 then 1 else 2", "1", "")
PYCO_SCRIPT_USE(number, text, made, "", R"(got += if "<{@}>" == "<{s + 3}>" then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(number, argument, made, "$n_take :: function(v int) int {\n    return v + 1\n}\n\n", "got += $n_take(@)", "s + 4", "")
PYCO_SCRIPT_USE(number, reference_argument, made, "$n_take :: function(&v int) int {\n    return v + 1\n}\n\n", "got += $n_take(@)", "s + 4", "")
PYCO_SCRIPT_USE(number, converted, made, "", "got += int(float64(@) * 2.0)", "s * 2 + 6", "")
PYCO_SCRIPT_USE(number, matched, made, "", "got += match @ {\n    3 ..= 10 => 5\n    _ => 6\n}", "5", "")
PYCO_SCRIPT_USE(number, tested, made, "", "got += if @ is 3 | 4 | 5 then 1 else 2", "if s < 3 then 1 else 2", "")
PYCO_SCRIPT_USE(number, listed, made, "", "got += [1, @, 2][1]", "s + 3", "")
PYCO_SCRIPT_USE(number, assigned, writable, "", "@ = s + 20", "0", "s + 20")
PYCO_SCRIPT_USE(number, compound, writable, "", "@ += 5", "0", "s + 8")
PYCO_SCRIPT_USE(number, incremented, writable, "", "@++", "0", "s + 4")
PYCO_SCRIPT_USE(number, mutable_argument, writable, "$n_put :: function(&mutable v int) {\n    v = v * 2\n}\n\n", "$n_put(&mutable @)", "0", "s * 2 + 6")
PYCO_SCRIPT_USE(number, swapped, writable, "", "other := 40\n@, other = other, @\ngot += other", "s + 3", "40")

PYCO_SCRIPT_USE(string, operand, made, "", R"(got += (@ + "c").length())", "4", "")
PYCO_SCRIPT_USE(string, compared, made, "", R"(got += if @ == "ab{s}" then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(string, compared, made, "", R"(got += if @ < "b" then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(string, text, made, "", R"(got += "<{@}>".length())", "5", "")
PYCO_SCRIPT_USE(string, argument, made, "$n_take :: function(v string) int {\n    return v.length()\n}\n\n", "got += $n_take(@)", "3", "")
PYCO_SCRIPT_USE(string, reference_argument, made, "$n_take :: function(&v string) int {\n    return v.length()\n}\n\n", "got += $n_take(@)", "3", "")
PYCO_SCRIPT_USE(string, matched, made, "", "got += match @ {\n    \"zz\" => 1\n    _ => 2\n}", "2", "")
PYCO_SCRIPT_USE(string, tested, made, "", R"(got += if @ is "zz" then 1 else 2)", "2", "")
PYCO_SCRIPT_USE(string, sliced, made, "", "got += @[1 ..< 3].length()", "2", "")
PYCO_SCRIPT_USE(string, method, made, "", R"(got += @.find("b") ?? 9)", "1", "")
PYCO_SCRIPT_USE(string, looped, made, "", "for offset, _ in @ {\n    got += offset\n}", "3", "")
PYCO_SCRIPT_USE(string, listed, made, "", R"(got += ["q", @].last()?.length() ?? 9)", "3", "")
PYCO_SCRIPT_USE(string, assigned, writable, "", R"(@ = "q{s}")", "0", R"("q{s}")")
PYCO_SCRIPT_USE(string, compound, writable, "", R"(@ += "c")", "0", R"("ab{s}c")")
PYCO_SCRIPT_USE(string, mutable_argument, writable, "$n_put :: function(&mutable v string) {\n    v += \"d\"\n}\n\n", "$n_put(&mutable @)", "0", R"("ab{s}d")")
PYCO_SCRIPT_USE(string, swapped, writable, "", "other := \"other\"\n@, other = other, @\ngot += other.length()", "3", R"("other")")

PYCO_SCRIPT_USE(array, indexed, made, "", "got += @[0] + @[2]", "s + 3", "")
PYCO_SCRIPT_USE(array, compared, made, "", "got += if @ == [s, 2, 3] then 1 else 2", "1", "")
PYCO_SCRIPT_USE(array, text, made, "", R"(got += if "{@}" == "[{s}, 2, 3]" then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(array, argument, made, "$n_take :: function(v []int) int {\n    return v[0] + v.length()\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(array, reference_argument, made, "$n_take :: function(&v []int) int {\n    return v[0] + v.length()\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(array, span_argument, made, "$n_take :: function(&v span[int]) int {\n    return v[0] + v.length()\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(array, sliced, made, "", "got += @[1 ..< 3].length()", "2", "")
PYCO_SCRIPT_USE(array, method, made, "", "got += @.reversed()[0] + @.length()", "6", "")
PYCO_SCRIPT_USE(array, method, made, "", "got += @.sum() + @.length()", "s + 8", "")
PYCO_SCRIPT_USE(array, looped, made, "", "for v in @ {\n    got += v\n}", "s + 5", "")
PYCO_SCRIPT_USE(array, looped, kept, "", "for &v in @ {\n    got += v\n}", "s + 5", "")
PYCO_SCRIPT_USE(array, listed, made, "", "got += [[7], @][1][0]", "s", "")
PYCO_SCRIPT_USE(array, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(array, element_assigned, writable, "", "@[1] = 7", "0", "[s, 7, 3]")
PYCO_SCRIPT_USE(array, element_compound, writable, "", "@[1] += 7", "0", "[s, 9, 3]")
PYCO_SCRIPT_USE(array, container_write, writable, "", "@.push(4)", "0", "[s, 2, 3, 4]")
PYCO_SCRIPT_USE(array, container_write, writable, "", "got += @.pop()", "3", "[s, 2]")
PYCO_SCRIPT_USE(array, container_write, writable, "", "@.insert(0, 8)", "0", "[8, s, 2, 3]")
PYCO_SCRIPT_USE(array, container_write, writable, "", "@.fill(@[2])", "0", "[3, 3, 3]")
PYCO_SCRIPT_USE(array, mutable_argument, writable, "$n_put :: function(&mutable v []int) {\n    v.push(v.length())\n}\n\n", "$n_put(&mutable @)", "0", "[s, 2, 3, 3]")
PYCO_SCRIPT_USE(array, element_argument, writable, "$n_put :: function(&mutable v int) {\n    v = v * 2\n}\n\n", "$n_put(&mutable @[2])", "0", "[s, 2, 6]")
PYCO_SCRIPT_USE(array, span_write, writable, "$n_put :: function(&mutable v span[int]) {\n    v[1] = 9\n}\n\n", "$n_put(&mutable @)", "0", "[s, 9, 3]")
PYCO_SCRIPT_USE(array, loop_write, writable, "", "for &mutable v in @ {\n    v += 1\n}", "0", "[s + 1, 3, 4]")
PYCO_SCRIPT_USE(array, swapped, writable, "", "other := [5]\n@, other = other, @\ngot += other.length()", "3", "[5]")

PYCO_SCRIPT_USE(fixed, indexed, made, "", "got += @[0] + @[2]", "s + 3", "")
PYCO_SCRIPT_USE(fixed, compared, made, "", "got += if @ == $A then 1 else 2", "1", "")
PYCO_SCRIPT_USE(fixed, text, made, "", R"(got += if "{@}" == "[{s}, 2, 3]" then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(fixed, argument, made, "$n_take :: function(v [3]int) int {\n    return v[0] + v[2]\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(fixed, reference_argument, made, "$n_take :: function(&v [3]int) int {\n    return v[0] + v[2]\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(fixed, span_argument, made, "$n_take :: function(&v span[int]) int {\n    return v[0] + v.length()\n}\n\n", "got += $n_take(@)", "s + 3", "")
PYCO_SCRIPT_USE(fixed, sliced, made, "", "got += @[1 ..< 3].length()", "2", "")
PYCO_SCRIPT_USE(fixed, method, made, "", "got += @.reversed()[0] + @.length()", "6", "")
PYCO_SCRIPT_USE(fixed, method, made, "", "got += @.sum() + @.length()", "s + 8", "")
PYCO_SCRIPT_USE(fixed, looped, made, "", "for v in @ {\n    got += v\n}", "s + 5", "")
PYCO_SCRIPT_USE(fixed, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(fixed, element_assigned, writable, "$n_three :: function(a int, b int, c int) [3]int {\n    return [a, b, c]\n}\n\n", "@[1] = 7", "0", "$n_three(s, 7, 3)")
PYCO_SCRIPT_USE(fixed, element_compound, writable, "$n_three :: function(a int, b int, c int) [3]int {\n    return [a, b, c]\n}\n\n", "@[1] += 7", "0", "$n_three(s, 9, 3)")
PYCO_SCRIPT_USE(fixed, element_argument, writable, "$n_put :: function(&mutable v int) {\n    v = v * 2\n}\n\n$n_three :: function(a int, b int, c int) [3]int {\n    return [a, b, c]\n}\n\n", "$n_put(&mutable @[2])", "0", "$n_three(s, 2, 6)")
PYCO_SCRIPT_USE(fixed, span_write, writable, "$n_put :: function(&mutable v span[int]) {\n    v[1] = 9\n}\n\n$n_three :: function(a int, b int, c int) [3]int {\n    return [a, b, c]\n}\n\n", "$n_put(&mutable @)", "0", "$n_three(s, 9, 3)")

PYCO_SCRIPT_USE(map, indexed, made, "", R"(got += @["a"] ?? 9)", "s", "")
PYCO_SCRIPT_USE(map, compared, made, "", R"(got += if @ == ["a": s, "b": 2] then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(map, argument, made, "$n_take :: function(v [string: int]) int {\n    return v.length()\n}\n\n", "got += $n_take(@)", "2", "")
PYCO_SCRIPT_USE(map, reference_argument, made, "$n_take :: function(&v [string: int]) int {\n    return v[\"b\"] ?? 9\n}\n\n", "got += $n_take(@)", "2", "")
PYCO_SCRIPT_USE(map, method, made, "", R"(got += if @.contains("b") then @.length() else 9)", "2", "")
PYCO_SCRIPT_USE(map, looped, made, "", "for k, v in @ {\n    got += v + k.length()\n}", "s + 4", "")
PYCO_SCRIPT_USE(map, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(map, element_assigned, writable, "", R"(@["c"] = 5)", "0", R"(["a": s, "b": 2, "c": 5])")
PYCO_SCRIPT_USE(map, container_write, writable, "", R"(got += @.remove("b") ?? 9)", "2", R"(["a": s])")
PYCO_SCRIPT_USE(map, bound_write, writable, "", "if &mutable v := @[\"a\"] {\n    v += 1\n}", "0", R"(["a": s + 1, "b": 2])")
PYCO_SCRIPT_USE(map, loop_write, writable, "", "for _, &mutable v in @ {\n    v += 1\n}", "0", R"(["a": s + 1, "b": 3])")
PYCO_SCRIPT_USE(map, mutable_argument, writable, "$n_put :: function(&mutable v [string: int]) {\n    v[\"d\"] = 4\n}\n\n", "$n_put(&mutable @)", "0", R"(["a": s, "b": 2, "d": 4])")

PYCO_SCRIPT_USE(point, field, made, "", "got += @.x * 10 + @.y", "s * 10 + 12", "")
PYCO_SCRIPT_USE(point, compared, made, "", "got += if @ == $n_point{ .x = s + 1 } then 1 else 2", "1", "")
PYCO_SCRIPT_USE(point, argument, made, "$n_take :: function(v $n_point) int {\n    return v.x * 10 + v.y\n}\n\n", "got += $n_take(@)", "s * 10 + 12", "")
PYCO_SCRIPT_USE(point, reference_argument, made, "$n_take :: function(&v $n_point) int {\n    return v.x * 10 + v.y\n}\n\n", "got += $n_take(@)", "s * 10 + 12", "")
PYCO_SCRIPT_USE(point, own_method, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @.sum(4)", "s + 7", "")
PYCO_SCRIPT_USE(point, interface, made, "$n_summed :: interface { sum :: function() int }\n\n$n_point.sum :: function() int {\n    return this.x + this.y\n}\n\n$n_ask :: function(v $n_summed) int {\n    return v.sum()\n}\n\n", "got += $n_ask(@)", "s + 3", "")
PYCO_SCRIPT_USE(point, listed, made, "", "got += [@, @][1].x", "s + 1", "")
PYCO_SCRIPT_USE(point, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(point, field_assigned, writable, "", "@.x = 9", "0", "$n_point{ .x = 9 }")
PYCO_SCRIPT_USE(point, field_compound, writable, "", "@.y += 3", "0", "$n_point{ .x = s + 1, .y = 5 }")
PYCO_SCRIPT_USE(point, own_mutable_method, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @.grow(4)", "6", "$n_point{ .x = s + 1, .y = 6 }")
PYCO_SCRIPT_USE(point, mutable_argument, writable, "$n_put :: function(&mutable v $n_point) {\n    v.x = v.x + v.y\n}\n\n", "$n_put(&mutable @)", "0", "$n_point{ .x = s + 3 }")
PYCO_SCRIPT_USE(point, field_argument, writable, "$n_put :: function(&mutable v int) {\n    v = v * 2\n}\n\n", "$n_put(&mutable @.y)", "0", "$n_point{ .x = s + 1, .y = 4 }")
PYCO_SCRIPT_USE(point, swapped, writable, "", "other := $B\n@, other = other, @\ngot += other.x", "s + 1", "$B")

PYCO_SCRIPT_USE(strings, indexed, made, "", "got += @[0].length() * 10 + @[1].length()", "31", "")
PYCO_SCRIPT_USE(strings, text, made, "", R"(got += "{@}".length())", "12", "")
PYCO_SCRIPT_USE(strings, looped, made, "", "for v in @ {\n    got += v.length()\n}", "4", "")
PYCO_SCRIPT_USE(strings, looped, kept, "", "for &v in @ {\n    got += v.length()\n}", "4", "")
PYCO_SCRIPT_USE(strings, method, made, "", R"(got += @.last()?.length() ?? 99)", "1", "")
PYCO_SCRIPT_USE(strings, element_assigned, writable, "", R"(@[1] = "q{s}")", "0", R"(["ab{s}", "q{s}"])")
PYCO_SCRIPT_USE(strings, element_compound, writable, "", R"(@[0] += "d")", "0", R"(["ab{s}d", "c"])")
PYCO_SCRIPT_USE(strings, element_argument, writable, "$n_put :: function(&mutable v string) {\n    v += \"d\"\n}\n\n", "$n_put(&mutable @[1])", "0", R"(["ab{s}", "cd"])")
PYCO_SCRIPT_USE(strings, container_write, writable, "", R"(got += @.pop().length())", "1", R"(["ab{s}"])")
PYCO_SCRIPT_USE(strings, loop_write, writable, "", "for &mutable v in @ {\n    v += \"e\"\n}", "0", R"(["ab{s}e", "ce"])")

PYCO_SCRIPT_USE(points, indexed, made, "", "got += @[1].x * 10 + @[1].y", "56", "")
PYCO_SCRIPT_USE(points, looped, made, "", "for v in @ {\n    got += v.x + v.y\n}", "s + 13", "")
PYCO_SCRIPT_USE(points, looped, kept, "", "for &v in @ {\n    got += v.x + v.y\n}", "s + 13", "")
PYCO_SCRIPT_USE(points, own_method, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @[1].sum(4)", "15", "")
PYCO_SCRIPT_USE(points, step, made, "", "got += @.last()?.y ?? 99", "6", "")
PYCO_SCRIPT_USE(points, element_assigned, writable, "", "@[1] = $n_point{ .x = 1 }", "0", "[$n_point{ .x = s }, $n_point{ .x = 1 }]")
PYCO_SCRIPT_USE(points, field_assigned, writable, "", "@[0].y = 8", "0", "[$n_point{ .x = s, .y = 8 }, $n_point{ .x = 5, .y = 6 }]")
PYCO_SCRIPT_USE(points, field_compound, writable, "", "@[1].x += 8", "0", "[$n_point{ .x = s }, $n_point{ .x = 13, .y = 6 }]")
PYCO_SCRIPT_USE(points, field_argument, writable, "$n_put :: function(&mutable v int, w int) {\n    v = v * 2 + w\n}\n\n", "$n_put(&mutable @[1].y, @[0].y)", "0", "[$n_point{ .x = s }, $n_point{ .x = 5, .y = 14 }]")
PYCO_SCRIPT_USE(points, element_argument, writable, "$n_put :: function(&mutable v $n_point) {\n    v.x = v.x + v.y\n}\n\n", "$n_put(&mutable @[1])", "0", "[$n_point{ .x = s }, $n_point{ .x = 11, .y = 6 }]")
PYCO_SCRIPT_USE(points, own_mutable_method, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @[1].grow(4)", "10", "[$n_point{ .x = s }, $n_point{ .x = 5, .y = 10 }]")
PYCO_SCRIPT_USE(points, loop_write, writable, "", "for &mutable v in @ {\n    v.y += v.x\n}", "0", "[$n_point{ .x = s, .y = s + 2 }, $n_point{ .x = 5, .y = 11 }]")

PYCO_SCRIPT_USE(maybe_point, step, made, "", "got += @?.x ?? 99", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, method_step, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @?.sum(4) ?? 99", "s + 7", "")
PYCO_SCRIPT_USE(maybe_point, else_value, made, "", "got += (@ ?? $n_point{ .x = 99 }).x", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, of_must, made, "", "got += must(@).y", "2", "")
PYCO_SCRIPT_USE(maybe_point, bound, made, "", "if v := @ {\n    got += v.x\n}", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, compared, made, "", "got += if @ == none then 1 else 2", "2", "")
PYCO_SCRIPT_USE(maybe_point, argument, made, "$n_take :: function(v ?$n_point) int {\n    return v?.x ?? 99\n}\n\n", "got += $n_take(@)", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, reference_argument, made, "$n_take :: function(&v ?$n_point) int {\n    return v?.y ?? 99\n}\n\n", "got += $n_take(@)", "2", "")
PYCO_SCRIPT_USE(maybe_point, assigned, writable, "", "@ = $n_point{ .x = 70 }", "0", "$some($n_point{ .x = 70 })")
PYCO_SCRIPT_USE(maybe_point, assigned, writable, "", "@ = none", "0", "$B")
PYCO_SCRIPT_USE(maybe_point, step_write, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @?.grow(4) ?? 99", "6", "$some($n_point{ .x = s + 1, .y = 6 })")
PYCO_SCRIPT_USE(maybe_point, mutable_argument, writable, "$n_put :: function(&mutable v ?$n_point) {\n    v = none\n}\n\n", "$n_put(&mutable @)", "0", "$B")

PYCO_SCRIPT_USE(maybe_array, step, made, "", "got += @?.length() ?? 99", "3", "")
PYCO_SCRIPT_USE(maybe_array, step, made, "", "got += @?.last() ?? 99", "3", "")
PYCO_SCRIPT_USE(maybe_array, else_value, made, "", "got += (@ ?? [99])[0]", "s", "")
PYCO_SCRIPT_USE(maybe_array, bound, made, "", "if v := @ {\n    got += v[2]\n}", "3", "")
PYCO_SCRIPT_USE(maybe_array, of_must, made, "", "for v in must(@) {\n    got += v\n}", "s + 5", "")
PYCO_SCRIPT_USE(maybe_array, step_write, writable, "", "@?.push(4)", "0", "$some([s, 2, 3, 4])")
PYCO_SCRIPT_USE(maybe_array, step_write, writable, "", "got += @?.remove(1) ?? 99", "2", "$some([s, 3])")

PYCO_SCRIPT_USE(maybe_map, step, made, "", "got += @?.length() ?? 99", "2", "")
PYCO_SCRIPT_USE(maybe_map, else_value, made, "", R"(got += (@ ?? ["b": 99])["b"] ?? 98)", "2", "")
PYCO_SCRIPT_USE(maybe_map, step_write, writable, "", R"(got += @?.remove("b") ?? 99)", "2", R"($some(["a": s]))")

PYCO_SCRIPT_USE(choice, matched, made, "", "got += match @ {\n    .empty => 99\n    .some(n, text) => n + text.length()\n}", "s + 2", "")
PYCO_SCRIPT_USE(choice, tested, made, "", "if @ is .some(n, _) {\n    got += n + 1\n}", "s + 1", "")
PYCO_SCRIPT_USE(choice, compared, made, "", R"(got += if @ == $n_choice.some(s, "ab") then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(choice, argument, made, "$n_take :: function(v $n_choice) int {\n    return if v is .empty then 1 else 2\n}\n\n", "got += $n_take(@)", "2", "")
PYCO_SCRIPT_USE(choice, own_method, made, "$n_choice.count :: function() int {\n    return match this {\n        .empty => 0\n        .some(n, _) => n\n    }\n}\n\n", "got += @.count()", "s", "")
PYCO_SCRIPT_USE(choice, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(choice, own_mutable_method, writable, "$n_choice.clear :: mutable function() {\n    this = $n_choice.empty\n}\n\n", "@.clear()", "0", "$B")
PYCO_SCRIPT_USE(choice, mutable_argument, writable, "$n_put :: function(&mutable v $n_choice) {\n    v = $n_choice.some(3, \"\")\n}\n\n", "$n_put(&mutable @)", "0", R"($n_choice.some(3, ""))")

PYCO_SCRIPT_USE(vector, operand, made, "", "got += int((@ * 2.0 + vec3(1.0, 1.0, 1.0)).z)", "7", "")
PYCO_SCRIPT_USE(vector, compared, made, "", "got += if @ == vec3(float(s), 2.0, 3.0) then 1 else 2", "1", "")
PYCO_SCRIPT_USE(vector, field, made, "", "got += int(@.x + @.y)", "s + 2", "")
PYCO_SCRIPT_USE(vector, swizzled, made, "", "got += int(@.zy.x)", "3", "")
PYCO_SCRIPT_USE(vector, argument, made, "$n_take :: function(v vec3) int {\n    return int(v.y)\n}\n\n", "got += $n_take(@)", "2", "")
PYCO_SCRIPT_USE(vector, assigned, writable, "", "@ = $B", "0", "$B")
PYCO_SCRIPT_USE(vector, compound, writable, "", "@ *= 2.0", "0", "vec3(float(s) * 2.0, 4.0, 6.0)")
PYCO_SCRIPT_USE(vector, field_assigned, writable, "", "@.y = 5.0", "0", "vec3(float(s), 5.0, 3.0)")
PYCO_SCRIPT_USE(vector, swizzle_assigned, writable, "", "@.xz = vec2(4.0, 5.0)", "0", "vec3(4.0, 2.0, 5.0)")
PYCO_SCRIPT_USE(vector, mutable_argument, writable, "$n_put :: function(&mutable v vec3) {\n    v.x += 1.0\n}\n\n", "$n_put(&mutable @)", "0", "vec3(float(s) + 1.0, 2.0, 3.0)")
PYCO_SCRIPT_USE(maybe_vector, step, made, "", "got += int(@?.z ?? 99.0)", "3", "")
PYCO_SCRIPT_USE(maybe_vector, step, made, "", "got += int(@?.zy?.x ?? 99.0)", "3", "")
PYCO_SCRIPT_USE(maybe_vector, step_argument, made, "$n_take :: function(&v ?vec2, w int) int {\n    if known := v {\n        return int(known.x * 10.0 + known.y) + w\n    }\n    return 99\n}\n\n", "got += $n_take(@?.yz, 1)", "24", "")
PYCO_SCRIPT_USE(maybe_vector, assigned, writable, "", "@ = none", "0", "$B")
PYCO_SCRIPT_USE(named, method, made, "", R"(got += @.length() + (@.find("b") ?? 9))", "4", "")
PYCO_SCRIPT_USE(named, own_method, made, "$n_name.more :: function(n int) int {\n    return this.length() + n\n}\n\n", "got += @.more(4)", "7", "")
PYCO_SCRIPT_USE(named, compared, made, "", R"(got += if @ == $n_name("ab{s}") then 1 else 2)", "1", "")
PYCO_SCRIPT_USE(named, own_mutable_method, writable, "$n_name.grow :: mutable function(n int) int {\n    this = $n_name(string(this) + \"{n}\")\n    return this.length()\n}\n\n", "got += @.grow(4)", "4", R"($n_name("ab{s}4"))")
PYCO_SCRIPT_USE(maybe_named, step, made, "", "got += @?.length() ?? 99", "3", "")
PYCO_SCRIPT_USE(maybe_named, method_step, made, "$n_name.more :: function(n int) int {\n    return this.length() + n\n}\n\n", "got += @?.more(4) ?? 99", "7", "")
PYCO_SCRIPT_USE(maybe_named, step_write, writable, "$n_name.grow :: mutable function(n int) int {\n    this = $n_name(string(this) + \"{n}\")\n    return this.length()\n}\n\n", "got += @?.grow(4) ?? 99", "4", R"($some($n_name("ab{s}4")))")
PYCO_SCRIPT_USE(maybe_probe, step, made, "", "got += int(@?.at?.y ?? 99.0)", "2", "")
PYCO_SCRIPT_USE(maybe_probe, method_step, made, "$n_reading.known_or :: function(other int) int {\n    return $n_under(this) ?? other\n}\n\n", "got += @?.level?.known_or(50) ?? 99", "s", "")
PYCO_SCRIPT_USE(maybe_probe, step_argument, made, "$n_take :: function(&v ?$n_reading, w int) int {\n    if known := v {\n        return ($n_under(known) ?? 90) + w\n    }\n    return 99\n}\n\n", "got += $n_take(@?.level, 1)", "s + 1", "")

PYCO_SCRIPT_USE(number, beside_a_write, made, "$n_take :: function(&v int, w int) int {\n    return v + w\n}\n\n", "got += $n_take(@, $O)", "s + 3", "")
PYCO_SCRIPT_USE(number, beside_a_write, made, "", "got += @ * 2 + $O", "s * 2 + 6", "")
PYCO_SCRIPT_USE(number, written_beside_a_write, writable, "", "@ += 5 + $O", "0", "s + 8")
PYCO_SCRIPT_USE(number, written_beside_a_write, writable, "$n_put :: function(&mutable v int, w int) {\n    v = v * 2 + w\n}\n\n", "$n_put(&mutable @, $O)", "0", "s * 2 + 6")
PYCO_SCRIPT_USE(string, beside_a_write, made, "$n_take :: function(&v string, w int) int {\n    return v.length() + w\n}\n\n", "got += $n_take(@, $O)", "3", "")
PYCO_SCRIPT_USE(string, beside_a_write, made, "", "got += int(@.byte(1 + $O))", "98", "")
PYCO_SCRIPT_USE(string, beside_a_write, made, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += @.find($n_key($O)) ?? 9", "1", "")
PYCO_SCRIPT_USE(string, written_beside_a_write, writable, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "@ += $n_key($O)", "0", R"("ab{s}b")")
PYCO_SCRIPT_USE(string, written_beside_a_write, writable, "$n_put :: function(&mutable v string, w int) {\n    v += if w == 0 then \"d\" else \"\"\n}\n\n", "$n_put(&mutable @, $O)", "0", R"("ab{s}d")")
PYCO_SCRIPT_USE(array, beside_a_write, made, "$n_take :: function(&v []int, w int) int {\n    return v[0] + v.length() + w\n}\n\n", "got += $n_take(@, $O)", "s + 3", "")
PYCO_SCRIPT_USE(array, beside_a_write, made, "$n_take :: function(&v span[int], w int) int {\n    return v[0] + v.length() + w\n}\n\n", "got += $n_take(@, $O)", "s + 3", "")
PYCO_SCRIPT_USE(array, beside_a_write, made, "", "got += if @.contains(2 + $O) then 1 else 2", "1", "")
PYCO_SCRIPT_USE(array, beside_a_write, made, "", "got += @[1 + $O]", "2", "")
PYCO_SCRIPT_USE(array, beside_a_write, made, "", "got += @.sum() + $O", "s + 5", "")
PYCO_SCRIPT_USE(array, beside_a_write, made, "", "got += @[1 ..< 3 + $O].length()", "2", "")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "", "@.push(4 + $O)", "0", "[s, 2, 3, 4]")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "", "@.fill(4 + $O)", "0", "[4, 4, 4]")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "", "@[1] = 7 + $O", "0", "[s, 7, 3]")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "", "@[1 + $O] += 7", "0", "[s, 9, 3]")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "$n_put :: function(&mutable v []int, w int) {\n    v.push(w)\n}\n\n", "$n_put(&mutable @, 5 + $O)", "0", "[s, 2, 3, 5]")
PYCO_SCRIPT_USE(array, written_beside_a_write, writable, "$n_put :: function(&mutable v span[int], w int) {\n    v[1] = w\n}\n\n", "$n_put(&mutable @, 9 + $O)", "0", "[s, 9, 3]")
PYCO_SCRIPT_USE(fixed, beside_a_write, made, "$n_take :: function(&v [3]int, w int) int {\n    return v[0] + v[2] + w\n}\n\n", "got += $n_take(@, $O)", "s + 3", "")
PYCO_SCRIPT_USE(fixed, beside_a_write, made, "$n_take :: function(&v span[int], w int) int {\n    return v[0] + v.length() + w\n}\n\n", "got += $n_take(@, $O)", "s + 3", "")
PYCO_SCRIPT_USE(fixed, beside_a_write, made, "", "got += if @.contains(2 + $O) then 1 else 2", "1", "")
PYCO_SCRIPT_USE(fixed, beside_a_write, made, "", "got += @[2 + $O]", "3", "")
PYCO_SCRIPT_USE(map, beside_a_write, made, "$n_take :: function(&v [string: int], w int) int {\n    return v[\"b\"] ?? 9 + w\n}\n\n", "got += $n_take(@, $O)", "2", "")
PYCO_SCRIPT_USE(map, beside_a_write, made, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += @[$n_key($O)] ?? 9", "2", "")
PYCO_SCRIPT_USE(map, beside_a_write, made, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += if @.contains($n_key($O)) then 1 else 2", "1", "")
PYCO_SCRIPT_USE(map, written_beside_a_write, writable, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += @.remove($n_key($O)) ?? 9", "2", R"(["a": s])")
PYCO_SCRIPT_USE(map, written_beside_a_write, writable, "", R"(@["c"] = 5 + $O)", "0", R"(["a": s, "b": 2, "c": 5])")
PYCO_SCRIPT_USE(point, beside_a_write, made, "$n_take :: function(&v $n_point, w int) int {\n    return v.x * 10 + v.y + w\n}\n\n", "got += $n_take(@, $O)", "s * 10 + 12", "")
PYCO_SCRIPT_USE(point, beside_a_write, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @.sum(4 + $O)", "s + 7", "")
PYCO_SCRIPT_USE(point, beside_a_write, made, "$n_take :: function(&v int, w int) int {\n    return v + w\n}\n\n", "got += $n_take(@.x, $O)", "s + 1", "")
PYCO_SCRIPT_USE(point, written_beside_a_write, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @.grow(4 + $O)", "6", "$n_point{ .x = s + 1, .y = 6 }")
PYCO_SCRIPT_USE(point, written_beside_a_write, writable, "", "@.y += 3 + $O", "0", "$n_point{ .x = s + 1, .y = 5 }")
PYCO_SCRIPT_USE(strings, beside_a_write, made, "$n_take :: function(&v []string, w int) int {\n    return v[0].length() + w\n}\n\n", "got += $n_take(@, $O)", "3", "")
PYCO_SCRIPT_USE(strings, beside_a_write, made, "$n_take :: function(&v string, w int) int {\n    return v.length() + w\n}\n\n", "got += $n_take(@[0], $O)", "3", "")
PYCO_SCRIPT_USE(strings, written_beside_a_write, writable, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "@[1] += $n_key($O)", "0", R"(["ab{s}", "cb"])")
PYCO_SCRIPT_USE(points, beside_a_write, made, "$n_take :: function(&v []$n_point, w int) int {\n    return v[1].x + v[1].y + w\n}\n\n", "got += $n_take(@, $O)", "11", "")
PYCO_SCRIPT_USE(points, beside_a_write, made, "$n_take :: function(&v $n_point, w int) int {\n    return v.x + v.y + w\n}\n\n", "got += $n_take(@[1], $O)", "11", "")
PYCO_SCRIPT_USE(points, beside_a_write, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @[1].sum(4 + $O)", "15", "")
PYCO_SCRIPT_USE(points, written_beside_a_write, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @[1].grow(4 + $O)", "10", "[$n_point{ .x = s }, $n_point{ .x = 5, .y = 10 }]")
PYCO_SCRIPT_USE(points, written_beside_a_write, writable, "", "@[1].y = 8 + $O", "0", "[$n_point{ .x = s }, $n_point{ .x = 5, .y = 8 }]")
PYCO_SCRIPT_USE(maybe_point, beside_a_write, made, "$n_take :: function(&v ?$n_point, w int) int {\n    return (v?.x ?? 99) + w\n}\n\n", "got += $n_take(@, $O)", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, beside_a_write, made, "$n_point.sum :: function(more int) int {\n    return this.x + this.y + more\n}\n\n", "got += @?.sum(4 + $O) ?? 99", "s + 7", "")
PYCO_SCRIPT_USE(maybe_point, step_argument, made, "$n_take :: function(&v ?int, w int) int {\n    return (v ?? 99) + w\n}\n\n", "got += $n_take(@?.x, 0)", "s + 1", "")
PYCO_SCRIPT_USE(maybe_point, step_argument, made, "$n_take :: function(&v ?int, w int) int {\n    return (v ?? 99) + w\n}\n\n", "got += $n_take(@?.y, $O)", "2", "")
PYCO_SCRIPT_USE(maybe_point, written_beside_a_write, writable, "$n_point.grow :: mutable function(more int) int {\n    this.y += more\n    return this.y\n}\n\n", "got += @?.grow(4 + $O) ?? 99", "6", "$some($n_point{ .x = s + 1, .y = 6 })")
PYCO_SCRIPT_USE(maybe_array, beside_a_write, made, "$n_take :: function(&v ?[]int, w int) int {\n    return (v?.length() ?? 99) + w\n}\n\n", "got += $n_take(@, $O)", "3", "")
PYCO_SCRIPT_USE(maybe_array, beside_a_write, made, "", "got += if @?.contains(2 + $O) ?? false then 1 else 2", "1", "")
PYCO_SCRIPT_USE(maybe_array, written_beside_a_write, writable, "", "@?.push(4 + $O)", "0", "$some([s, 2, 3, 4])")
PYCO_SCRIPT_USE(maybe_map, beside_a_write, made, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += if @?.contains($n_key($O)) ?? false then 1 else 2", "1", "")
PYCO_SCRIPT_USE(maybe_map, written_beside_a_write, writable, "$n_key :: function(w int) string {\n    return if w == 0 then \"b\" else \"z\"\n}\n\n", "got += @?.remove($n_key($O)) ?? 99", "2", R"($some(["a": s]))")
PYCO_SCRIPT_USE(choice, beside_a_write, made, "$n_take :: function(&v $n_choice, w int) int {\n    return (if v is .empty then 1 else 2) + w\n}\n\n", "got += $n_take(@, $O)", "2", "")
PYCO_SCRIPT_USE(choice, beside_a_write, made, "$n_choice.count :: function(more int) int {\n    return match this {\n        .empty => 90\n        .some(n, _) => n + more\n    }\n}\n\n", "got += @.count(1 + $O)", "s + 1", "")
PYCO_SCRIPT_USE(vector, beside_a_write, made, "$n_take :: function(&v vec3, w int) int {\n    return int(v.y) + w\n}\n\n", "got += $n_take(@, $O)", "2", "")
PYCO_SCRIPT_USE(vector, beside_a_write, made, "$n_moved :: function(w int) vec3 {\n    return vec3(float(w), 1.0, 1.0)\n}\n\n", "got += int((@ + $n_moved($O)).z)", "4", "")
PYCO_SCRIPT_USE(vector, written_beside_a_write, writable, "", "@.y = 5.0 + float($O)", "0", "vec3(float(s), 5.0, 3.0)")
PYCO_SCRIPT_USE(maybe_vector, step_argument, made, "$n_take :: function(&v ?vec2, w int) int {\n    if known := v {\n        return int(known.x * 10.0 + known.y) + w\n    }\n    return 99\n}\n\n", "got += $n_take(@?.yz, $O)", "23", "")
PYCO_SCRIPT_USE(named, beside_a_write, made, "$n_name.more :: function(n int) int {\n    return this.length() + n\n}\n\n", "got += @.more(4 + $O)", "7", "")
PYCO_SCRIPT_USE(named, written_beside_a_write, writable, "$n_name.grow :: mutable function(n int) int {\n    this = $n_name(string(this) + \"{n}\")\n    return this.length()\n}\n\n", "got += @.grow(4 + $O)", "4", R"($n_name("ab{s}4"))")
PYCO_SCRIPT_USE(maybe_named, beside_a_write, made, "$n_name.more :: function(n int) int {\n    return this.length() + n\n}\n\n", "got += @?.more(4 + $O) ?? 99", "7", "")
PYCO_SCRIPT_USE(maybe_named, written_beside_a_write, writable, "$n_name.grow :: mutable function(n int) int {\n    this = $n_name(string(this) + \"{n}\")\n    return this.length()\n}\n\n", "got += @?.grow(4 + $O) ?? 99", "4", R"($some($n_name("ab{s}4")))")
PYCO_SCRIPT_USE(maybe_probe, beside_a_write, made, "$n_reading.known_or :: function(other int) int {\n    return $n_under(this) ?? other\n}\n\n", "got += @?.level?.known_or(50 + $O) ?? 99", "s", "")
PYCO_SCRIPT_USE(maybe_probe, step_argument, made, "$n_take :: function(&v ?$n_reading, w int) int {\n    if known := v {\n        return ($n_under(known) ?? 90) + w\n    }\n    return 99\n}\n\n", "got += $n_take(@?.level, $O)", "s", "")

PYCO_SCRIPT_USE(number, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "@ += $n_own(&mutable @)", "0", "s + 8")
PYCO_SCRIPT_USE(number, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 2\n}\n\n", "@ <<= $n_own(&mutable @)", "0", "((s + 3) << 2)")
PYCO_SCRIPT_USE(byte, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) uint8 {\n    v = $B\n    return uint8(8)\n}\n\n", "@ |= $n_own(&mutable @)", "0", "uint8(s + 8)")
PYCO_SCRIPT_USE(byte, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) uint8 {\n    v = $B\n    return uint8(3)\n}\n\n", "@ &= $n_own(&mutable @)", "0", "uint8(s & 3)")
PYCO_SCRIPT_USE(real, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) float64 {\n    v = $B\n    return 2.0\n}\n\n", "@ /= $n_own(&mutable @)", "0", "((float64(s) + 1.5) / 2.0)")
PYCO_SCRIPT_USE(string, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"c\"\n}\n\n", "@ += $n_own(&mutable @)", "0", R"("ab{s}c")")
PYCO_SCRIPT_USE(string, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"d\"\n}\n\n", R"(@ += "c" + $n_own(&mutable @) + "e")", "0", R"("ab{s}cde")")
PYCO_SCRIPT_USE(vector, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) vec3 {\n    v = $B\n    return vec3(1.0, 2.0, 3.0)\n}\n\n", "@ += $n_own(&mutable @)", "0", "vec3(float(s) + 1.0, 4.0, 6.0)")
PYCO_SCRIPT_USE(vector, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) float {\n    v = $B\n    return 3.0\n}\n\n", "@.y *= $n_own(&mutable @)", "0", "vec3(7.0, 6.0, 9.0)")
PYCO_SCRIPT_USE(vector, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) vec2 {\n    v = $B\n    return vec2(1.0, 2.0)\n}\n\n", "@.xz -= $n_own(&mutable @)", "0", "vec3(float(s) - 1.0, 8.0, 1.0)")
PYCO_SCRIPT_USE(grid, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) ivec2 {\n    v = $B\n    return ivec2(1, 2)\n}\n\n", "@ -= $n_own(&mutable @)", "0", "ivec2(s - 1, 0)")
PYCO_SCRIPT_USE(turn, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) quat {\n    v = $B\n    return quat(1.0, 1.0, 1.0, 1.0)\n}\n\n", "@ -= $n_own(&mutable @)", "0", "quat(float(s) - 1.0, 1.0, 2.0, 3.0)")
PYCO_SCRIPT_USE(matrix, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) mat3 {\n    v = $B\n    return mat3(vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0))\n}\n\n", "@ += $n_own(&mutable @)", "0", "mat3(vec3(float(s) + 1.0, 1.0, 2.0), vec3(3.0, 3.0, 3.0), vec3(4.0, 4.0, 4.0))")
PYCO_SCRIPT_USE(array, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v[2] = 90\n    v.push(4)\n    return 2\n}\n\n", "@[2] %= $n_own(&mutable @)", "0", "[s, 2, 1, 4]")
PYCO_SCRIPT_USE(fixed, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v[1] = 90\n    return 7\n}\n\n$n_three :: function(a int, b int, c int) [3]int {\n    return [a, b, c]\n}\n\n", "@[1] ^= $n_own(&mutable @)", "0", "$n_three(s, 5, 3)")
PYCO_SCRIPT_USE(strings, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v[0] = \"zz\"\n    v.push(\"p\")\n    return \"d\"\n}\n\n", "@[0] += $n_own(&mutable @)", "0", R"(["ab{s}d", "c", "p"])")
PYCO_SCRIPT_USE(point, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v.y = 90\n    return 3\n}\n\n", "@.y -= $n_own(&mutable @)", "0", "$n_point{ .x = s + 1, .y = -1 }")
PYCO_SCRIPT_USE(points, compound_of_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v[1].x = 90\n    v.push(v[0])\n    return 8\n}\n\n", "@[1].x *= $n_own(&mutable @)", "0", "[$n_point{ .x = s }, $n_point{ .x = 40, .y = 6 }, $n_point{ .x = s }]")

PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @ * 2 + $n_own(&mutable @)", "s * 2 + 11", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 30\n}\n\n", "got += if @ < $n_own(&mutable @) then 1 else 2", "1", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += [@, $n_own(&mutable @)][0]", "s + 3", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 20\n}\n\n", "got += min(@, $n_own(&mutable @))", "s + 3", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", R"(got += if "{@} {$n_own(&mutable @)}" == "{s + 3} 5" then 1 else 2)", "1", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v int) int {\n    v = $B\n    return 5\n}\n\n$n_take :: function(v int, w int) int {\n    return v * 2 + w\n}\n\n", "got += $n_take(@, $n_own(&mutable @))", "s * 2 + 11", "$B")
PYCO_SCRIPT_USE(number, read_before_its_own_write, writable, "$n_own :: function(&mutable v int) int {\n    v = $B\n    return 5\n}\n\n", "before, after := @, $n_own(&mutable @)\ngot += before * 2 + after", "s * 2 + 11", "$B")
PYCO_SCRIPT_USE(real, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) float64 {\n    v = $B\n    return 1.5\n}\n\n", "got += int((@ - $n_own(&mutable @)) * 2.0)", "s * 2", "$B")
PYCO_SCRIPT_USE(string, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"c\"\n}\n\n", R"(got += if @ + $n_own(&mutable @) == "ab{s}c" then 1 else 2)", "1", "$B")
PYCO_SCRIPT_USE(string, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"b\"\n}\n\n", "got += if @ < $n_own(&mutable @) then 1 else 2", "1", "$B")
PYCO_SCRIPT_USE(string, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"c\"\n}\n\n", R"(got += if "{@}{$n_own(&mutable @)}" == "ab{s}c" then 1 else 2)", "1", "$B")
PYCO_SCRIPT_USE(string, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) string {\n    v = $B\n    return \"c\"\n}\n\n", "got += [@, $n_own(&mutable @)][0].length()", "3", "$B")
PYCO_SCRIPT_USE(string, read_before_its_own_write, writable, "$n_own :: function(&mutable v string) string {\n    v = $B\n    return \"c\"\n}\n\n$n_take :: function(v string, w string) string {\n    return v + w\n}\n\n", R"(got += if $n_take(@, $n_own(&mutable @)) == "ab{s}c" then 1 else 2)", "1", "$B")
PYCO_SCRIPT_USE(array, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @[0] + $n_own(&mutable @)", "s + 5", "$B")
PYCO_SCRIPT_USE(array, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @.length() * 10 + $n_own(&mutable @)", "35", "$B")
PYCO_SCRIPT_USE(array, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) []int {\n    v = $B\n    return [9]\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(array, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) []int {\n    v = $B\n    return [9]\n}\n\n", "got += [@, $n_own(&mutable @)][0].length()", "3", "$B")
PYCO_SCRIPT_USE(array, read_before_its_own_write, writable, "$n_own :: function(&mutable v []int) int {\n    v = $B\n    return 5\n}\n\n$n_take :: function(v []int, w int) int {\n    return v.length() * 10 + w\n}\n\n", "got += $n_take(@, $n_own(&mutable @))", "35", "$B")
PYCO_SCRIPT_USE(fixed, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 7\n}\n\n", "got += @[1] * 10 + $n_own(&mutable @)", "27", "$B")
PYCO_SCRIPT_USE(fixed, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) [3]int {\n    v = $B\n    return [4, 5, 6]\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(map, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", R"(got += (@["b"] ?? 9) * 10 + $n_own(&mutable @))", "25", "$B")
PYCO_SCRIPT_USE(map, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) [string: int] {\n    v = $B\n    return [\"z\": 9]\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(strings, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @[0].length() * 10 + $n_own(&mutable @)", "35", "$B")
PYCO_SCRIPT_USE(point, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @.x * 10 + $n_own(&mutable @)", "s * 10 + 15", "$B")
PYCO_SCRIPT_USE(point, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) $n_point {\n    v = $B\n    return $n_point{ .x = 8, .y = 9 }\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(point, read_before_its_own_write, writable, "$n_own :: function(&mutable v $n_point) int {\n    v = $B\n    return 5\n}\n\n$n_take :: function(v $n_point, w int) int {\n    return v.x * 10 + v.y + w\n}\n\n", "got += $n_take(@, $n_own(&mutable @))", "s * 10 + 17", "$B")
PYCO_SCRIPT_USE(points, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += @[1].x * 10 + $n_own(&mutable @)", "55", "$B")
PYCO_SCRIPT_USE(maybe_point, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) int {\n    v = $B\n    return 5\n}\n\n", "got += (@?.x ?? 99) + $n_own(&mutable @)", "s + 6", "$B")
PYCO_SCRIPT_USE(maybe_array, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) ?[]int {\n    v = $B\n    return none\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(choice, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) $n_choice {\n    v = $B\n    return $n_choice.empty\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
PYCO_SCRIPT_USE(vector, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) vec3 {\n    v = $B\n    return vec3(1.0, 1.0, 1.0)\n}\n\n", "got += int((@ + $n_own(&mutable @)).y)", "3", "$B")
PYCO_SCRIPT_USE(vector, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) float {\n    v = $B\n    return 5.0\n}\n\n", "got += int(@.y * 10.0 + $n_own(&mutable @))", "25", "$B")
PYCO_SCRIPT_USE(grid, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) ivec2 {\n    v = $B\n    return ivec2(1, 1)\n}\n\n", "got += (@ - $n_own(&mutable @)).x", "s - 1", "$B")
PYCO_SCRIPT_USE(turn, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) quat {\n    v = $B\n    return quat(1.0, 1.0, 1.0, 1.0)\n}\n\n", "got += int((@ + $n_own(&mutable @)).w)", "5", "$B")
PYCO_SCRIPT_USE(matrix, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) mat3 {\n    v = $B\n    return mat3(vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0))\n}\n\n", "got += int((@ + $n_own(&mutable @)).c2.x)", "4", "$B")
PYCO_SCRIPT_USE(named, read_before_its_own_write, writable, "$n_own :: function(&mutable v $T) $n_name {\n    v = $B\n    return $n_name(\"zz\")\n}\n\n", "got += if @ == $n_own(&mutable @) then 1 else 2", "2", "$B")
#endif
