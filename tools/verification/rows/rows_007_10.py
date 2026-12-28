# M5's stage 03's first part's rows (plans/007-boundary 03-1): an entry inside an entry.

VM = "pyco-script/src/vm/vm.cpp"

row("NST1 an entry begun past the depth entries nest to (_run_entry)", VM,
    "(own->depth > VM_NESTED_ENTRIES || context->frame_count >= context->recursion_limit)", "(context->frame_count >= context->recursion_limit)", suite_name="api")
row("NST2 an entry begun past the depth its frames share (_run_entry)", VM,
    "(own->depth > VM_NESTED_ENTRIES || context->frame_count >= context->recursion_limit)", "(own->depth > VM_NESTED_ENTRIES)", suite_name="api")
row("NST4 an entry inside another given the context's allocator (_run_entry)", VM,
    "own->outer != nullptr ? own->run_allocator : context->allocator;", "context->allocator;", suite_name="api")
row("NST5 an interrupt that ended an entry kept for the next (run)", VM,
    "                context->interrupt_met = false;\n                _set_interrupt(context, 0);\n", "                context->interrupt_met = false;\n                _set_interrupt(context, 1);\n", suite_name="api")
row("NST6 what an entry inside left to be read left for the outer's host (call_host)", VM,
    "            if (callee.nests) [[unlikely]]\n", "            if (callee.nests && call.breach != breach_t::none) [[unlikely]]\n", suite_name="api")
row("NST7 an entry's frames left standing where it ended inside another (run)", VM,
    "                context->frame_count = entry.first_frame;\n                context->program = entry.program;\n", "                context->program = entry.program;\n", suite_name="api")
row("NST8 an entry started by a function that may not (may_enter)", VM,
    "(context->host_call != nullptr && context->host_call->callee->nests)", "context->host_call != nullptr", suite_name="api")
