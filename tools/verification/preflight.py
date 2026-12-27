#!/usr/bin/env python3
# preflight.py <source tree> [rows:<rows file>] [entries]: the checks that need no compile, run on the source tree
# itself before a run copies or builds from it (pyco-62's guard, after table102c's void base builds): the tree's own
# column check, its file list the build's own (cmake/pyco_script_column_files.cmake, read by the check when no FILES is
# given); and, given a rows file, every row's edit and each of its `also` edits applying exactly once to the tree; and
# every file the tests and the benchmarks open, each listed with where its path comes from (OPEN_SITES, below). Given
# `entries`, which the cut tool gives (snapshot.sh, AQ596), every ctest entry that reads the sources and needs no
# program too, so no cut is made that ctest would refuse without a build. Prints PREFLIGHT PASSED, or PREFLIGHT FAILED
# and each failure by its file and line, its row or its entry, and exits 0 or 1. A run refuses to start on 1.
import ast
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

source = os.path.abspath(sys.argv[1])
rows_file = next((argument[5:] for argument in sys.argv[2:] if argument.startswith("rows:")), None)
failures = []

check = subprocess.run(["cmake", f"-DROOT={source}", "-P", os.path.join(source, "cmake", "pyco_script_column_check.cmake")], capture_output=True, text=True)
if check.returncode != 0:
    lines = [line.strip() for line in (check.stdout + check.stderr).split("\n") if line.strip()]
    failures.append("the column check: " + " | ".join(line for line in lines if not line.startswith("CMake Error") and "(message)" not in line))

if rows_file:
    # The rows files as the harness reads them: `row(...)` records each edit, a later row of the same key replacing an
    # earlier one only when it says it rewrites it, and RETIRED keys leave theirs out.
    rows = {}
    retired = {}

    # AQ40's renames, as the harness reads them (reversions_003_11_1.py's RENAMED).
    renamed = {f"pyco-script/src/{module}/{name}.cpp": f"pyco-script/src/{module}/{module}_{name}.cpp" for module, name in (("api", "calls"), ("semantic", "calls"), ("ir", "dump"), ("semantic", "dump"), ("syntax", "dump"), ("bytecode", "program"), ("semantic", "program"), ("bytecode", "verifier"), ("ir", "verifier"))}

    def row(name, path, old, new, flagged=False, suite_name="semantic", preset="debug", rewritten=False, ctest=None, also=()):
        key = name.split(" ")[0]
        path = renamed.get(path, path)
        also = [(renamed.get(edit[0], edit[0]),) + tuple(edit[1:]) for edit in also]
        if key in rows and not rewritten:
            failures.append(f"row {key}: defined twice without `rewritten`")
        rows[key] = (name, [(path, old)] + [(edit[0], edit[1]) for edit in also])

    def renamed_open(path, *arguments, **options):
        return open(renamed.get(path, path), *arguments, **options)

    environment = {"os": os, "row": row, "RETIRED": retired, "ROWS_FILE": os.path.abspath(rows_file), "__name__": "rows", "open": renamed_open}
    # Some rows read the tree while they are defined, as the harness runs them, from its root.
    rows_file = os.path.abspath(rows_file)
    os.chdir(source)
    exec(open(rows_file, encoding="utf-8").read(), environment)
    texts = {}
    checked = 0
    for key, (name, edits) in rows.items():
        if key in retired:
            continue
        for path, old in edits:
            if path not in texts:
                full = os.path.join(source, path)
                texts[path] = open(full, encoding="utf-8").read() if os.path.exists(full) else None
            text = texts[path]
            count = text.count(old) if text is not None else -1
            if count != 1:
                failures.append(f"row {name}: its edit of {path} matches {count} times" if count >= 0 else f"row {name}: {path} does not exist")
            checked += 1
    print(f"preflight: {len(rows) - len([key for key in rows if key in retired])} rows, {checked} edits checked against the tree")

# Every place the tests, the benchmarks and the library open, list, stat or run a file, or read the environment, each
# with where its path comes from; the library has none, and one there fails (the second
# amendment of 2026-11-03, AQ72's ruling 2): the reversion carry hashes a suite's run-time inputs as every source-tree
# path a `-D` of its build names, which holds only while every open takes its path from such a macro, a scratch macro
# into the build directory (written, not read, so left out), a command-line argument (recorded with the row's
# arguments), or a caller listed here. A new open, or one whose line changed, fails until it is listed with its origin.
OPEN = re.compile(r"\bfopen\(|\bopen_input\(|(?<![_a-z])open\(|ifstream|\bread_corpus\(|\blist_files\(|\bmmap\(|\bopendir\(|\bread_file\(|\bread_directory\(|\bwrite_corpus\(|\bfreopen\(|\bread_mapped\("
                  r"|\bgetenv\(|(?<![_a-zA-Z0-9.>])stat\(|\blstat\(|(?<![_a-zA-Z0-9.>])access\(|\brealpath\(|\bpopen\(|(?<![_a-zA-Z0-9.>:])system\(|\breaddir\(")
OPEN_SITES = {
    # The readers themselves, and their declarations: each caller below gives the path.
    ("tests/test/test.cpp", "bool list_files(const allocator_t *allocator, const char *directory, const char *extension, file_names_t *names)"): "a reader: its callers' path",
    ("tests/test/test.cpp", "DIR *opened = opendir(directory);"): "a reader: list_files's caller's directory",
    ("tests/test/test.cpp", "for (struct dirent *entry = read ? readdir(opened) : nullptr; entry != nullptr && read; entry = readdir(opened))"): "a reader: list_files's caller's directory",
    ("tests/test/test.cpp", 'const char *path = getenv("PYCO_SCRIPT_CODE_COUNTS");'): "the environment: PYCO_SCRIPT_CODE_COUNTS, which the carry's fixed environment never sets",
    ("tests/test/test.cpp", "FILE *open_input(const char *path, const char *mode)"): "a reader: its callers' path, recorded (AQ95)",
    ("tests/test/test.cpp", "return fopen(path, mode);"): "a reader: open_input's caller's path, recorded",
    ("tests/test/test.cpp", 'FILE *emptied = fopen(line, "w");'): "a writer: the run's inputs record, beside its binary in the build directory (AQ95)",
    ("tests/test/test.cpp", '_inputs = emptied && fclose(emptied) == 0 ? fopen(line, "a") : nullptr;'): "a writer: the run's inputs record, as above",
    ("tests/test/test.cpp", '_inputs = fopen(parents, "a");'): "a writer: the parent run's inputs record, from PYCO_SCRIPT_INPUTS (AQ98)",
    ("tests/test/test.cpp", 'const char *parents = recording ? getenv("PYCO_SCRIPT_INPUTS") : nullptr;'): "the environment: PYCO_SCRIPT_INPUTS, which a run sets for its children alone; the carry's fixed environment never sets it (AQ98)",
    ("tests/test/test.h", "FILE *open_input(const char *path, const char *mode);"): "a declaration",
    ("tests/fuzzer/reduction.cpp", 'FILE *output = popen(command, "r");'): "an argument: the reduction's replay command and candidate path",
    ("tests/test/test.h", "[[nodiscard]] bool list_files(const allocator_t *allocator, const char *directory, const char *extension, file_names_t *names);"): "a declaration",
    ("tests/fuzzer/engine.cpp", "bool read_mapped(const char *path, core::array_t<uint8_t> *input)"): "a reader: its callers' path",
    ("tests/fuzzer/engine.cpp", 'FILE *file = fopen(path, "rb");'): "a reader: read_mapped's or read_corpus's caller's path",
    ("tests/fuzzer/engine.cpp", "bool write_corpus(const char *path, core::view_t<const seed_t> entries)"): "a writer: its callers' path",
    ("tests/fuzzer/engine.cpp", 'FILE *file = fopen(path, "wb");'): "a writer: write_corpus's caller's path",
    ("tests/fuzzer/engine.cpp", "bool read_corpus(const char *path, core::array_t<uint8_t> *bytes, core::array_t<uint32_t> *sizes)"): "a reader: its callers' path",
    ("tests/fuzzer/fuzzer.h", "bool read_mapped(const char *path, core::array_t<uint8_t> *input);"): "a declaration",
    ("tests/fuzzer/fuzzer.h", "[[nodiscard]] bool write_corpus(const char *path, core::view_t<const seed_t> entries);"): "a declaration",
    ("tests/fuzzer/fuzzer.h", "[[nodiscard]] bool read_corpus(const char *path, core::array_t<uint8_t> *bytes, core::array_t<uint32_t> *sizes);"): "a declaration",
    ("tests/spec/reader.cpp", "bool read_file(const char *path, core::array_t<char> *bytes)"): "a reader: its callers' path",
    ("tests/spec/reader.cpp", 'FILE *file = test::open_input(path, "rb");'): "a reader: read_file's caller's path, recorded",
    ("tests/spec/reader.cpp", "kept = read_file(path, &bytes) && keep(&scratch, {.data = bytes.data, .length = bytes.count}, &source.text) && core::push(&sources, source);"): "read_directory's directory: PYCO_SCRIPT_DOCS_DIRECTORY (run_tests.cpp's read_docs)",
    ("tests/spec/spec.h", "bool read_file(const char *path, core::array_t<char> *bytes);"): "a declaration",
    ("tests/spec/reader.cpp", "bool read_directory(specification_t *specification, const char *directory, core::string_view_t names)"): "a reader: its callers' directory",
    ("tests/spec/spec.h", "bool read_directory(specification_t *specification, const char *directory, core::string_view_t names);"): "a declaration",
    # The fuzzer engine's own files: the mapped input and the corpus, both from its options (arguments), written.
    ("tests/fuzzer/engine.cpp", "mapped->descriptor = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);"): "an argument: the mapped input's path, written",
    ("tests/fuzzer/engine.cpp", "void *memory = mmap(nullptr, mapped->size, PROT_READ | PROT_WRITE, MAP_SHARED, mapped->descriptor, 0);"): "the mapped input above",
    ("tests/fuzzer/engine.cpp", "made = made && write_corpus(options.corpus_path, {views.data, views.count});"): "an argument: the corpus's path, written",
    ("tests/fuzzer/engine.cpp", "*read = read_corpus(path, &bytes, &sizes);"): "an argument: replay's path, --fuzz-replay",
    ("tests/fuzzer/engine.cpp", "bool kept = state.slowest_kept && length > 0 && static_cast<size_t>(length) < sizeof(path) && write_corpus(path, {&slowest, 1});"): "an argument: the corpus's path, `.slowest` appended, written (AQ177)",
    ("tests/fuzzer/reduction.cpp", "if (!write_corpus(reduction->candidate_path, {&candidate, 1}))"): "an argument: the reduction's candidate path, written",
    ("tests/fuzzer/run_tests.cpp", "bool read = fuzzer::read_mapped(path, &input);"): "an argument: the ctest entry's mapped input",
    ("tests/fuzzer/run_tests.cpp", "if (!_debugger || !fuzzer::read_mapped(path, &input))"): "an argument: the ctest entry's mapped input",
    ("tests/fuzzer/run_tests.cpp", "bool written = fuzzer::write_corpus(path, {&entry, 1});"): "an argument: the planted input's path, written",
    # The fuzzer suite's corpus file and the runner's listing: in the build directory, written then read back.
    ("tests/fuzzer/self_tests.cpp", "PYCO_SCRIPT_REQUIRE(context, fuzzer::write_corpus(path, {entries, 3}));"): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/fuzzer/self_tests.cpp", "PYCO_SCRIPT_CHECK(context, fuzzer::read_corpus(path, &bytes, &sizes));"): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/fuzzer/self_tests.cpp", 'FILE *file = fopen(path, "rb");'): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/fuzzer/self_tests.cpp", 'file = fopen(path, "wb");'): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/fuzzer/self_tests.cpp", "PYCO_SCRIPT_CHECK(context, !fuzzer::read_corpus(path, &bytes, &sizes));"): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/fuzzer/self_tests.cpp", "PYCO_SCRIPT_CHECK(context, fuzzer::read_corpus(slowest_path, &bytes, &sizes));"): "scratch: PYCO_SCRIPT_FUZZER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'FILE *opened = fopen(path, "wb");'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'FILE *opened = fopen(path, "rb");'): "the environment: the run's inputs record, beside its binary in the build directory, from PYCO_SCRIPT_INPUTS (AQ98)",
    ("tests/runner/run_tests.cpp", 'const char *record = getenv("PYCO_SCRIPT_INPUTS");'): "the environment: PYCO_SCRIPT_INPUTS, which the runner's own run sets (AQ98)",
    ("tests/runner/run_tests.cpp", 'return popen(command, "r");'): "the environment: the runner's own binary, from PYCO_SCRIPT_INPUTS, run as a child (AQ98), or a shell's words that open no file (AQ550)",
    ("tests/runner/run_tests.cpp", 'PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_empty", ".parent", &names));'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, directory, ".block", &names));'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, directory, ".pyco", &names));'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_empty", ".block", &names));'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    ("tests/runner/run_tests.cpp", 'PYCO_SCRIPT_CHECK(context, !test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_missing", ".block", &names));'): "scratch: PYCO_SCRIPT_RUNNER_SCRATCH",
    # The run-time inputs, each from a macro the build defines, which the carry hashes.
    ("tests/spec/run_tests.cpp", "return spec::read_directory(specification, PYCO_SCRIPT_DOCS_DIRECTORY, core::text(PYCO_SCRIPT_DOCS_FILES));"): "input: PYCO_SCRIPT_DOCS_DIRECTORY",
    ("tests/spec/run_tests.cpp", 'bool read = spec::read_file(PYCO_SCRIPT_SPEC_MANIFEST, &bytes) && spec::read_manifest(manifest, specification, core::text("tests/spec/unsupported.txt"), {.data = bytes.data, .length = bytes.count});'): "input: PYCO_SCRIPT_SPEC_MANIFEST",
    ("tests/spec/library_tests.cpp", 'FILE *opened = test::open_input(path, "rb");'): "input: PYCO_SCRIPT_GENERATOR_CORPUS_DIRECTORY's and PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY's files (library_tests.cpp's list_files)",
    ("tests/spec/library_tests.cpp", 'PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, directories[directory], ".pyco", &names));'): "input: PYCO_SCRIPT_GENERATOR_CORPUS_DIRECTORY and PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY (`directories`, 11 R17)",
    ("tests/spec/coverage_runs.cpp", "bool listed = test::list_files(context->allocator, directory, extension, &names);"): "input: PYCO_SCRIPT_BLOCK_CORPUS_DIRECTORY and PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY (its two callers)",
    ("tests/spec/coverage_runs.cpp", 'FILE *opened = test::open_input(path, "rb");'): "input: the files of _replay_directory's directory, as above, a_block_that_lost_its_verdict_fails's block of PYCO_SCRIPT_BLOCK_CORPUS_DIRECTORY, and a_held_program_off_its_trap_fails's two programs of PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY (_source_corpus_file)",
    ("tests/generator/generator_tests.cpp", 'PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, PYCO_SCRIPT_CORPUS_DIRECTORY, ".pyco", &names));'): "input: PYCO_SCRIPT_CORPUS_DIRECTORY",
    ("tests/generator/generator_tests.cpp", 'FILE *opened = test::open_input(path, "rb");'): "input: PYCO_SCRIPT_CORPUS_DIRECTORY's files",
    ("benchmarks/runner/run_benchmarks.cpp", 'FILE *file = test::open_input(path, "rb");'): "input: PYCO_SCRIPT_BENCHMARK_DIRECTORY's programs",
    ("tests/api/compile_tests.cpp", 'FILE *file = test::open_input(kernel.path, "rb");'): "input: PYCO_SCRIPT_BENCHMARK_DIRECTORY's programs, baked's and charged's",
    ("benchmarks/runner/run_benchmarks.cpp", 'FILE *file = fopen(path, "rb");'): "an argument: --against's file",
    # The long runs' corpora and the coverage tool's counts: arguments and the environment, never a table's suite run.
    ("tests/spec/coverage_runs.cpp", "if (!fuzzer::read_corpus(path, bytes, sizes))"): "an argument: the merge's corpora",
    ("tests/spec/coverage_runs.cpp", "bool read = fuzzer::read_corpus(_long_run.replay, &bytes, &sizes) && _views(bytes, sizes, &views);"): "an argument: the replayed corpus",
    ("tests/spec/coverage_runs.cpp", "made = fuzzer::write_corpus(_long_run.corpus, {chosen.data, chosen.count});"): "an argument: the merged corpus, written",
    ("tests/spec/coverage_runs.cpp", "bool read = _long_run.debugger && fuzzer::read_mapped(_long_run.reduce, &input);"): "an argument: the input to reduce",
    ("tests/spec/coverage_runs.cpp", "made = made && fuzzer::write_corpus(written, {&kept, 1});"): "an argument: the reduced input, written",
    ("tests/test/test.cpp", 'FILE *file = path ? fopen(path, "w") : nullptr;'): "the environment: PYCO_SCRIPT_CODE_COUNTS, the coverage preset's counts, written",
    ("tests/coverage/codes.cpp", 'FILE *file = fopen(path, "r");'): "arguments: the coverage run's count files, the lists of --unreached=<file> and --compile-time-unreached=<file> (006/04 R25), and --programs=<file>, the generator's per-program counts",
    ("tests/generator/generator_tests.cpp", 'FILE *file = made ? fopen(path, "wb") : nullptr;'): "a writer: a failure's corpus entry into --corpus-out=<directory> (R11), and the case's own into TMPDIR, removed after",
    ("tests/generator/generator_tests.cpp", 'const char *scratch = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";'): "the environment: TMPDIR, where a_failure_is_written_as_a_corpus_entry writes its entry",
    ("tests/generator/generator_tests.cpp", 'FILE *entry = written ? test::open_input(path, "rb") : nullptr;'): "the case's own corpus entry, written into a directory of its own under TMPDIR just before and removed with it after",
    # 005/11: the bytecode fuzz's corpus directory (R7), the generator's chapter (R7) and its per-program counts (R4),
    # and the coverage tool's two files (R4): arguments no table's row passes, and the coverage preset's environment.
    ("tests/spec/bytecode_fuzz.cpp", 'if (!test::list_files(context->allocator, directory, ".md", &names))'): "an argument: --corpus=<directory>'s chapters, which no table's row passes",
    ("tests/spec/bytecode_fuzz.cpp", 'FILE *opened = test::open_input(path, "rb");'): "an argument: a chapter of --corpus=<directory>, recorded",
    ("tests/generator/generator_tests.cpp", 'const char *path = getenv("PYCO_SCRIPT_CODE_COUNTS");'): "the environment: PYCO_SCRIPT_CODE_COUNTS, which the carry's fixed environment never sets",
    ("tests/generator/generator_tests.cpp", 'FILE *file = fopen(named, "w");'): "a writer: the per-program counts beside PYCO_SCRIPT_CODE_COUNTS's file, the coverage preset's",
    ("tests/generator/generator_tests.cpp", 'FILE *file = fopen(chapter_path, "wb");'): "an argument: --chapter=<path>, written",
    ("tests/coverage/codes.cpp", 'FILE *file = fopen(path, "w");'): "a writer: the self-test's planted files in TMPDIR, removed after",
    ("tests/coverage/codes.cpp", 'const char *directory = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";'): "the environment: TMPDIR, where the self-test plants its files",
}
# A site whose line is written alike more than once in its file, by how many times.
OPEN_REPEATS = {
    ("tests/coverage/codes.cpp", 'FILE *file = fopen(path, "r");'): 3,
    ("tests/fuzzer/engine.cpp", 'FILE *file = fopen(path, "rb");'): 2,
    ("tests/fuzzer/self_tests.cpp", "PYCO_SCRIPT_REQUIRE(context, fuzzer::write_corpus(path, {entries, 3}));"): 2,
    ("tests/spec/coverage_runs.cpp", 'FILE *opened = test::open_input(path, "rb");'): 3,
}
found = {}
for top in ("tests", "benchmarks", "pyco-script"):
    for directory, _, names in os.walk(os.path.join(source, top)):
        for name in sorted(names):
            if not name.endswith((".cpp", ".h", ".inc")):
                continue
            path = os.path.join(directory, name)
            relative = os.path.relpath(path, source)
            for number, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
                text = line.strip()
                if text.startswith("//") or not OPEN.search(text):
                    continue
                found[(relative, text)] = found.get((relative, text), 0) + 1
                if (relative, text) not in OPEN_SITES:
                    failures.append(f"{relative}:{number}: a file opened from a path the carry's inputs do not account for: {text[:120]}")
for site in sorted(OPEN_SITES):
    if found.get(site, 0) != OPEN_REPEATS.get(site, 1):
        failures.append(f"the open site listed for {site[0]} is in the tree {found.get(site, 0)} times, not {OPEN_REPEATS.get(site, 1)}: {site[1][:120]}")
# AQ95: the carry keys a row on what its last run read, which holds only while every read of a run-time input is
# recorded: each input site is a recording call (open_input, list_files, or read_file or read_directory, which open
# through open_input), and the readers record.
RECORDING = ("open_input(", "list_files(", "read_file(", "read_directory(")
for (path, text), origin in sorted(OPEN_SITES.items()):
    if origin.startswith("input:") and not any(call in text for call in RECORDING):
        failures.append(f"{path}: an input opened without its record (AQ95): {text[:120]}")
for path, text in (("tests/test/test.cpp", '_record_input("file", path, nullptr);'), ("tests/test/test.cpp", '_record_input("listing", directory, extension);'),
                   ("tests/spec/reader.cpp", 'FILE *file = test::open_input(path, "rb");')):
    if not any(line.strip() == text for line in open(os.path.join(source, path), encoding="utf-8")):
        failures.append(f"{path}: the reader no longer records its input (AQ95): {text}")
library = sum(count for (path, _), count in found.items() if path.startswith("pyco-script/"))
print(f"preflight: {sum(found.values())} open sites, each with its path's origin; {library} in the library")

# AQ692: a name at a tool's top level holds one thing. reversions.py's list of the suites and what it had read of each
# were both SUITES, the later one a tuple, so every process of a table ended at its base, before its first row.
for name in sorted(name for name in os.listdir(os.path.join(source, "tools", "verification")) if name.endswith(".py")):
    bound = {}
    for node in ast.parse(open(os.path.join(source, "tools", "verification", name), encoding="utf-8").read()).body:
        targets = node.targets if isinstance(node, ast.Assign) else [node.target] if isinstance(node, ast.AnnAssign) else []
        made = [node.name] if isinstance(node, (ast.FunctionDef, ast.ClassDef)) else [each.id for target in targets for each in ast.walk(target) if isinstance(each, ast.Name) and isinstance(each.ctx, ast.Store)]
        for each in made:
            if each in bound:
                failures.append(f"tools/verification/{name}:{node.lineno}: `{each}` holds another thing from line {bound[each]}")
            bound[each] = node.lineno

# `entries`: each entry of tests/CMakeLists.txt whose command is Python over the source tree alone, read from there at
# each run, so an entry added is one more here. One that names a program or an object of the build (`$<...>`, or a
# variable other than the two below) is left out, and named.
ENTRY = re.compile(r'add_test\(NAME (\S+)\s+COMMAND "\$\{Python3_EXECUTABLE\}"((?:[^()"]|"[^"]*")*)\)')
if "entries" in sys.argv[2:]:
    listed = open(os.path.join(source, "tests", "CMakeLists.txt"), encoding="utf-8").read()
    entries = ENTRY.findall(listed)
    written = len(re.findall(r'add_test\(NAME \S+\s+COMMAND "\$\{Python3_EXECUTABLE\}"', listed))
    if not entries or len(entries) != written:
        failures.append(f"tests/CMakeLists.txt: {written} entries run Python, and {len(entries)} of them were read")
    with tempfile.TemporaryDirectory() as built:
        commands = {}
        for name, words in entries:
            words = [quoted or bare for quoted, bare in re.findall(r'"([^"]*)"|(\S+)', words)]
            commands[name] = [word.replace("${PROJECT_SOURCE_DIR}", source).replace("${CMAKE_CURRENT_BINARY_DIR}", built) for word in words]
        needing = [name for name, words in commands.items() if any("$<" in word or "${" in word for word in words)]
        alone = [name for name in commands if name not in needing]
        with concurrent.futures.ThreadPoolExecutor(4) as pool:
            ended = pool.map(lambda name: subprocess.run([sys.executable] + commands[name], capture_output=True, text=True, stdin=subprocess.DEVNULL), alone)
            for name, run in zip(alone, ended):
                if run.returncode != 0:
                    said = [line.strip() for line in (run.stdout + run.stderr).split("\n") if line.strip()]
                    failures.append(f"the entry {name}: exit {run.returncode}: " + " | ".join(said[-4:])[:600])
    print(f"preflight: {len(alone)} ctest entries that read the sources alone: " + ", ".join(alone) + f"; {len(needing)} need the build: " + ", ".join(needing))

if failures:
    print("PREFLIGHT FAILED")
    for failure in failures:
        print("  " + failure)
    sys.exit(1)
print("PREFLIGHT PASSED")
