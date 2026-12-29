# tools/verification/rows/rows_007_28.py - the generator's rows after 007/08-3: a drawn call that isn't noted, WRT1 again, which nothing caught, and a twin that didn't run read as one that returned.
row("PNH1 the pressure function's call of its helper not noted, so a constant may be given what reaches the host (AQ781)", 'tests/generator/generator.cpp',
    "_write_callee(state, called);", '_write_name(state, "f_", called.number);', suite_name='generator')
row("WRT2 no array written by its elements alone (_draw_writing), as WRT1", 'tests/generator/host_module.cpp',
    "const bool alone = (draw->by_elements >> parameter & 1) != 0;", "const bool alone = (draw->by_elements >> parameter & 1) != 0 && false;", suite_name='generator')
row("PLT1 a twin its pressure function kept from running read as one that returned (AQ782)", 'tests/generator/oracle.cpp',
    "&& !report->pressure_limited && report->trap != named", "&& report->trap != named", suite_name='generator')
