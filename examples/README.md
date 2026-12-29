# Examples

Programs that embed Pyco Script, written to be read. Each is one file of C++ over
[`pyco-script/pyco_script.h`](../pyco-script/pyco_script.h) and the library, with its scripts beside it, and each is
built and run by the tests, so what it prints is what its `expected.txt` holds.

## `wanderers/`

200 wanderers on a plain, moved by a script. [`wanderers.cpp`](wanderers/wanderers.cpp) is read from the top down:

| Read | For |
|---|---|
| 2. what the world offers its scripts | Functions, a handle with properties, an event and annotations, by C++'s own types; the entries a script must have |
| 3. compiling | A program from a file, and the compiler's report of one that is wrong |
| 4. what a script declares | Listing a struct's fields, their types, defaults, comments and annotations, as an editor would |
| 5. a script and its states, and a turn | State the script declares and the host keeps; one function over many elements; a budget; going on after a trap |
| 6. the bell | A call from the host to whichever functions carry an annotation. An event goes the other way, from a script to its host |
| 7. a new version of the script | Reloading: each state taken from the old program to the new one |

With the tests built, it is `build/<preset>/bin/pyco-script-example-wanderers`. By itself, from the repository's root, once
`cmake --preset release && cmake --build --preset release` has made the library:

```sh
c++ -std=c++20 -I. -Ipyco-script/config examples/wanderers/wanderers.cpp build/release/lib/libpyco_script.a -o wanderers
./wanderers examples/wanderers
```

To try it, change a line of [`wanderer.pyco`](wanderers/wanderer.pyco) and run it again; nothing needs to be built. Make
`stride` begin at `3.0`, and the arrivals change. Write `at = 3`, and read what the compiler says of a mistake.
