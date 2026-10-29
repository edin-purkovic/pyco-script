# 004-01's rows: 003-10-3-3's carried (rows_003_10_3_3.py, its own chain before it), then the rename's own. The rename
# rewrote every row's names by its list (plans/004 R7); a row whose lines a fix of the rename changed is rewritten here.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_003_10_3_3.py"), encoding="utf-8").read(), globals())

# ---- 004-01's own ----
# SG1, rewritten for AQ57's fix: the prefix is compared by its literal's own length, and the module check after it is
# taken out as before, so a test's frame is taken as the library's.
row("SG1 a test's frame taken as the library's", FR,
    "                if (strncmp(function, _LIBRARY_PREFIX, sizeof(_LIBRARY_PREFIX) - 1) != 0)\n                {\n                    return false;\n                }\n",
    "                if (strncmp(function, _LIBRARY_PREFIX, sizeof(_LIBRARY_PREFIX) - 1) != 0)\n                {\n                    return false;\n                }\n                if (_reversion)\n                {\n                    return true;\n                }\n", flagged=True, suite_name="fuzzer", rewritten=True)
