# 005-07-2c's rows: 07-2's carried (rows_005_07_2.py, its own chain before it), then AQ262's fix alone: a map's slot is a
# word no struct's field lies in, in each of the verifier's three walks that take a record's fields for places. Each row
# reverts one walk to stopping at an array alone.

exec(open(os.path.join(os.path.dirname(ROWS_FILE), "rows_005_07_2.py"), encoding="utf-8").read(), globals())

BVR = 'pyco-script/src/bytecode/bytecode_verifier.cpp'

# ---- AQ262: a map's word no field of its slot ------------------------------------------------------------------------
row("MW1 a scalar read or written at 0 of a map's slot as its value's field (AQ262)", BVR,
    '                if (_is_string(verifier, record) || _is_word_record(verifier, record))\n',
    '                if (_is_string(verifier, record) || _is_array(verifier, record))\n', suite_name='bytecode')
row("MW2 a field reference at 0 into a map's slot (AQ262)", BVR,
    '                if (_is_enumeration(verifier, record) || _is_word_record(verifier, record))\n',
    '                if (_is_enumeration(verifier, record) || _is_array(verifier, record))\n', suite_name='bytecode')
row("MW4 MW1's edit met by the bytecode fuzz's aimed map-word kinds (AQ262)", BVR,
    '                if (_is_string(verifier, record) || _is_word_record(verifier, record))\n',
    '                if (_is_string(verifier, record) || (true ? _is_array(verifier, record) : _is_word_record(verifier, record)))\n', suite_name='spec')
row("MW5 MW2's edit met by the bytecode fuzz's aimed map-word kinds (AQ262)", BVR,
    '                if (_is_enumeration(verifier, record) || _is_word_record(verifier, record))\n',
    '                if (_is_enumeration(verifier, record) || (true ? _is_array(verifier, record) : _is_word_record(verifier, record)))\n', suite_name='spec')
row("MW3 the pins' holding field found inside a map's word (AQ262)", BVR,
    '            if (_is_enumeration(verifier, holder) || _is_word_record(verifier, holder))\n',
    '            if (_is_enumeration(verifier, holder) || _is_array(verifier, holder))\n', suite_name='bytecode')

# ---- an older row whose line AQ262 changed, rewritten to the code as it stands, its edit as before --------------------
row('PB3 a field addressed within an enum', BVR, '                if (_is_enumeration(verifier, record) || _is_word_record(verifier, record))\n                {\n                    return UINT32_MAX;\n                }', '                if ((_is_enumeration(verifier, record) && record == UINT32_MAX) || _is_word_record(verifier, record))\n                {\n                    return UINT32_MAX;\n                }', suite_name='bytecode', rewritten=True)

# ---- retired at its own cut, as the auditor ruled (2026-11-18): MW3's line stays, its row can't be caught ----------------
RETIRED["MW3"] = ("unreachable while MW1's and MW2's fixes stand: the pins' walks reach `_holding_field` on a holder only for an "
                  "access narrower than the holder or inside it, and every such access at a map's slot is refused first by "
                  "`_field_at` or `_field_record`; the line keeps the three walks on one helper, and no row reverts the "
                  "array's exclusion there either")
