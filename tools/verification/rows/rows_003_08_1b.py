# 003-08-1b's rows: 003-07-2's carried (rows_003_07_2.py), then 08-1b's own: AQ10's, a pass dropping a function's
# identity or a body array left out of `_empty_body`.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_07_2.py"), encoding="utf-8").read(), globals())

PAS = "pyco-script/src/ir/passes.cpp"
IRC = "pyco-script/src/ir/ir.cpp"
EMPTIED = "            _empty_body(&rebuild.made, allocator);\n"

# AQ10: what a pass keeps of a function. `callable` and the module path dropped are caught by the host case at its
# optimized level and by each level's names held alike, codegen's programs and the spec's examples both.
row("NM5 a pass dropping callable, in codegen", PAS, EMPTIED, EMPTIED + "            rebuild.made.callable = false;\n", suite_name="codegen")
row("NM5s a pass dropping callable, the spec", PAS, EMPTIED, EMPTIED + "            rebuild.made.callable = false;\n", suite_name="spec")
row("NM6 a pass dropping the module path, in codegen", PAS, EMPTIED, EMPTIED + "            rebuild.made.module_path_length = 0;\n", suite_name="codegen")
row("NM6s a pass dropping the module path, the spec", PAS, EMPTIED, EMPTIED + "            rebuild.made.module_path_length = 0;\n", suite_name="spec")
# A body array left out of the one list: the made function shares the old one's regions, which `_destroy_body` then
# frees under it, for the tracking allocator to see.
row("NM7 a body array left out of _empty_body", IRC, "            function->regions = {.allocator = allocator};\n", "", suite_name="ir")
