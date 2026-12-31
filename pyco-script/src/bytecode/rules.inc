// bytecode/rules.inc - the bytecode verifier's rules (plans/003 08 R1, R6, R11-R17, R24, R25), one X-macro list giving
// rule_t, each rule's name and the text a rejection names it by. `verify` reports the first rule a block breaks in the
// order it checks them (AQ13), so one block gives one rejection: the block's own rules; the struct records, the strings
// and the struct constants; the text forms, form by form, and the formats; each function's record, record by record,
// then what lies past the last record; the tables; the names; then function by function, its decoding,
// falls_off, the operand rules instruction by instruction in code order, frame_exact, table_use's unnamed tables,
// unreachable, no_step, the type rules instruction by instruction in code order, each instruction's reads' unset rule
// before its type rules, and its debug rules, each over all its entries. The list is in one
// function's order; every rule of a function is checked before the next's.
//
// PYCO_SCRIPT_RULE(name, "description"): the description says what a rejected program does.

// ---- the block ------------------------------------------------------------------------------------------------------
PYCO_SCRIPT_RULE(block_size, "the block is shorter than its header, or not aligned to 16")
PYCO_SCRIPT_RULE(magic, "the block does not begin with the format's magic")
PYCO_SCRIPT_RULE(version, "the block is of another version of the format")
PYCO_SCRIPT_RULE(flags, "the header has a flag the format does not define")
PYCO_SCRIPT_RULE(section_size, "a section is not a whole number of its elements, or holds another number of records than the header's functions")
PYCO_SCRIPT_RULE(layout, "a section, or the block's end, is not where the layout of the sections' sizes puts it")
PYCO_SCRIPT_RULE(padding, "a byte between the sections, or after the last, is not zero")

// ---- the records, in containment order, and the struct constants (plans/005-data 01 R6, R12, R17; 03 R9, C6) -------
PYCO_SCRIPT_RULE(record_extent, "a record's fields are not where the previous record's ended, or the fields hold more than the records'")
PYCO_SCRIPT_RULE(record_kind, "a record is of no kind, or one other than a fixed array's, a function value's or a struct's has a fourth word")
PYCO_SCRIPT_RULE(record_signature, "a function value's record names no signature of the block (plans/006-abstraction 01 R1, R3)")
PYCO_SCRIPT_RULE(record_member, "an interface's record has no member or more than 256, or a member names no signature of the block, or one past the 65,536 a member call names (plans/006-abstraction 02 R3, R15)")
PYCO_SCRIPT_RULE(method_table, "a method table names no interface's record of the block, or a type no interface value may hold (a view, an interface, an address), or its functions are not where the previous table's ended, one a member, or the functions hold more than the tables' (plans/006-abstraction 02 R3)")
PYCO_SCRIPT_RULE(method_table_function, "a method table's function is none of the block's, or is not its member's: the held value's address first by `&`, or `&mutable` for a `mutable` member, its slot a parameter's at place 0 of the held record, or of a struct record of the held scalar alone; then the member's signature, its address slots one place on; and no captures (plans/006-abstraction 02 R3, R5)")
PYCO_SCRIPT_RULE(record_field, "a record's field is of no scalar type and no earlier record, an array's element of no scalar type and no record or on a cycle of array records alone, an enum's case is of a scalar type, a string's record has a field, an array's or a span's record has not one, or a record's field, element, key, value or payload is a span's or a function value's, or a string's or a function value's record has a field")
PYCO_SCRIPT_RULE(record_case, "an enum's record has no case or more than 65,535, a case's payload is an enum's, an optional's, a string's or an array's record, or a payload is listed by another case or another enum too, or has a declared layout")
PYCO_SCRIPT_RULE(record_size, "a record's size reaches 2^31 bytes")
PYCO_SCRIPT_RULE(record_depth, "a record nests more than 64 deep")
PYCO_SCRIPT_RULE(record_layout, "a struct's declared layout is not where the previous one ended, or the layouts hold more than the structs', its size is 0 or no multiple of its alignment, its alignment is no power of two, past 16 or less than a field's, or a field stands before the end of the one before it, past the size, or where its own alignment does not allow (plans/007-boundary 01 H5, H6, H11)")
// The strings (plans/005-data 05 R1, R10), before the arrays and the struct constants that name them.
PYCO_SCRIPT_RULE(string_pool, "a string is not at the next multiple of 8 after the previous with zeros between, its count is not the program's, its capacity is not its length, its bytes pass the section or reach 2^31, or are not valid UTF-8, or the section holds more than the strings'")
// The program's arrays (plans/005-data 06 R1), after the strings their elements name and before the struct constants
// that name them.
PYCO_SCRIPT_RULE(array_pool, "an array's element is of no scalar type and no record, its length passes 2^31 - 1, its size is not its length times its element's size, it is not at the next multiple of 8 after the previous with zeros between, its bytes pass the section, an element is not canonical for its type or names a string the program does not have, an array not before it of its field's element type or a map not made before it (005/07 R22), or the section does not end at the last array's end rounded up to 8 with zeros between")
PYCO_SCRIPT_RULE(map_pool, "a map's record is no map's, its length passes 2^31 - 1, its size is not its keys' size rounded up to 8 and its values', it is not at the next multiple of 8 after the previous with zeros between and after its keys, its bytes pass the section, the arrays made before it fall from the previous map's or pass the arrays, a key or a value is not canonical for its type or names a string the program does not have, an array or a map not made before it, two of its keys are equal, or the section does not end at the last map's end rounded up to 8 with zeros between")
PYCO_SCRIPT_RULE(memory_constant, "a struct constant names no record or a span's or a function value's, is not its record's size, is not at the next multiple of its record's alignment, 8 at least, after the previous with zeros between, holds a field not canonical for its type, a string's word that names no string of the program's, an array's word that names no array of the program's of its element type, an enum's tag of no case or a byte no field of its case's payload covers that is not zero, or a byte no field covers that is not zero, or the bytes hold more than the constants'")

// ---- the text forms, in containment order, and the formats (plans/005-data 05 R25, R27) ----------------------------
PYCO_SCRIPT_RULE(text_form_kind, "a text form is of no kind")
PYCO_SCRIPT_RULE(text_form_name, "a text form's name, or a child's, is not where the previous one ended in the names, is not valid UTF-8, is empty where its kind has one or not where it has none, or the names hold more than the forms'")
PYCO_SCRIPT_RULE(text_form_operand, "a text form's operand is not of its kind: a scalar's a scalar type, an enumeration's an integer type, a handle's uint64, a string's, a struct's, a payload's, an enum's, an optional's or an array's form a record of its kind, a result's an enum's record of two cases, a distinct type's an earlier form that is no payload's")
PYCO_SCRIPT_RULE(text_form_children, "a text form's children are not where the previous form's ended, or the children hold more than the forms', or they are not one for each of its record's fields or cases, one for an optional or an array, two for a result, none for a scalar, a string or a distinct type, and at most 65,535 cases for an enumeration")
PYCO_SCRIPT_RULE(text_form_child, "a child's form is not an earlier one of its field's type (an array form's element or a map form's value any form of its type), a case's not a payload form of its case's payload record, an optional's not of its payload's one field's type, or a payload form stands as a field's; an enumeration's case has a form or a value not canonical for its tag's type, or another kind's child has a value")
PYCO_SCRIPT_RULE(text_format, "a format names no text form or a payload's, has a flag or a letter the format does not define, or a precision without its flag, or a part its form does not suit: padding or a width but for an integer's or a float's scalar form, a precision or `e` but for a float's, `x` or `b` but for an integer's")
PYCO_SCRIPT_RULE(host_type, "a type of the host's is no form after the one before it, or is no enum's without payloads, no handle's and no struct's of a declared layout; or a handle's form, a struct's of a declared layout, or an enum's that such a struct holds is not among them; or a declared layout's record is named by none of them, or by two; or the compile-time program names a type of a host's")
PYCO_SCRIPT_RULE(host_constant, "a constant of the host's has a name that is not where the previous one ended, is empty, is not valid UTF-8 or is not after the one before it, or the names hold more than theirs; or its type is no form a constant may have; or its value is not one of its type: bits not canonical for a scalar, no case of an enum, no string of the program's, or no struct constant of its record")
PYCO_SCRIPT_RULE(host_function, "a function of the host's has its names not where the one before it ended, or not valid UTF-8, or no name of its own, or both a module and a type or neither; or is not after the one before it; or its type is no handle's form and no struct's of the host's, or not its first parameter's; or it names no signature of the block, or no effect, or one of `pure` and `reads` beside a parameter it writes, or is an event beside a type, a trap, a result or a parameter that is no value by itself (plans/007-boundary 02 B1, T2, 05 E1)")
PYCO_SCRIPT_RULE(host_function_form, "a host's function's forms are not where the one before's ended, one for each parameter and declared result of its signature and of that type, its struct results' addresses its last parameters, and none a function that takes a function; or a form reaches an enum the block does not list as the host's; or the forms hold more than the functions' (N1)")
PYCO_SCRIPT_RULE(function_form, "a function's type's form has no child for each parameter and declared result of its record's signature, each of its type, or one says it is passed otherwise (04-3)")
PYCO_SCRIPT_RULE(host_trap, "a trap of the host's has its names not where the one before it ended, or not valid UTF-8, or a module or a name missing, or is not after the one before it; or the names hold more than theirs; or a function's traps are not where the one before's ended, each one of the block's after the one before it, or hold more than the functions'")

// ---- each function's record, its ranges in order, each where the previous function's ended (R12) -------------------
PYCO_SCRIPT_RULE(record_name, "a function's name is empty, or not where the previous function's ended in the names, or the names hold more than the functions'")
PYCO_SCRIPT_RULE(record_types, "a function's types are not where the previous function's ended in the types, or past the types' end")
PYCO_SCRIPT_RULE(record_type, "a function's parameter or result is of no type, or a result is an address")
PYCO_SCRIPT_RULE(record_counts, "a function has more than 255 parameters or results, or more write-backs than results or than parameters")
PYCO_SCRIPT_RULE(record_modes, "a function's modes are not where the previous function's ended in the modes, or past the modes' end")
PYCO_SCRIPT_RULE(record_mode, "a function's parameter has no mode")
PYCO_SCRIPT_RULE(record_write_backs, "a function's write-backs are not one for each of its `&mutable` parameters of a scalar type")
PYCO_SCRIPT_RULE(record_frame, "a function's frame passes 256 registers, or holds fewer than its parameters or its results")
PYCO_SCRIPT_RULE(record_code, "a function's code is empty, or not where the previous function's ended in the code, or the code holds more than the functions'")
PYCO_SCRIPT_RULE(record_constants, "a function's constants are not where the previous function's ended in the pools, or the pools hold more than the functions'")
PYCO_SCRIPT_RULE(record_tables, "a function's jump tables are not where the previous function's ended in the directory, or the directory holds more than the functions'")
PYCO_SCRIPT_RULE(record_debug, "a function's debug entries are not where the previous function's ended, or the entries hold more than the functions', or its name's range starts past its end, or it has debug info the block does not")
PYCO_SCRIPT_RULE(record_slots, "a function's slots are not where the previous function's ended, or the slots hold more than the functions'")
PYCO_SCRIPT_RULE(record_slot, "a slot has no kind or names no record, a result's slot is a span's or a function value's, a captures slot is not the last, placed 0, a struct's, of a last parameter that is an address read by `&`, a memory slot follows another kind, is not aligned to its record, or starts before the previous one's end, or the struct parameters' slots, numbered from 0 in order, and then the results', so numbered, are not one for each address parameter")
PYCO_SCRIPT_RULE(record_memory, "a function's memory reaches 2^31 bytes, or is not where its last memory slot ends")
PYCO_SCRIPT_RULE(record_inlined, "a function's inlined calls or their runs are not where the function's before it end, or the last's don't end the section")
PYCO_SCRIPT_RULE(record_counted, "a function's counted slots are not a run of its memory slots each of a record that holds a string or an array, or a memory slot outside the run holds one, or an empty run is not at 0")

// ---- the signatures, each one's runs where the previous one's ended, past the functions' (006/01 R3) -----------
PYCO_SCRIPT_RULE(signature_types, "a signature's types are not where the previous one's ended past the functions', one is of no type or a result an address, or the types hold more than the functions' and the signatures'")
PYCO_SCRIPT_RULE(signature_counts, "a signature has more than 255 parameters or results, or more write-backs than results or than parameters")
PYCO_SCRIPT_RULE(signature_modes, "a signature's modes are not where the previous one's ended past the functions', one is no mode, its write-backs are not its `&mutable` parameters of a scalar type, or the modes hold more than the functions' and the signatures'")
PYCO_SCRIPT_RULE(signature_slots, "a signature's slots are not where the previous one's ended, one for each address parameter, each a parameter's or a result's of a record of the block numbered in its kind's order, the parameters' first, a result's no span's or function value's, a parameter's function value naming an earlier signature, or the slots hold more than the signatures'")

// ---- the tables, the names and the debug info's paths ---------------------------------------------------------------
PYCO_SCRIPT_RULE(table_extent, "a jump table is not where the previous one ended, or passes the tables, or the last does not end them")
PYCO_SCRIPT_RULE(root_path, "the root module's path is not valid UTF-8")
PYCO_SCRIPT_RULE(module_row, "a module the program declares has no path, or its declarations do not begin where the one's before it end, the first's at 0 (05-3)")
PYCO_SCRIPT_RULE(declaration_row, "a declaration has no name, a kind or a flag of no meaning, members not after the one's before it, a type not of its kind or whose members are not its own, an origin that is no generic before it, or a function or a value it does not have (05-3)")
PYCO_SCRIPT_RULE(member_row, "a declaration's member has a kind or a mode of no meaning there, no name, a type past the forms, or members not after the one's before it (05-3)")
PYCO_SCRIPT_RULE(documentation_row, "a comment is of no declaration and no member, or not of one past the one's before it, or has no text (05-3)")
PYCO_SCRIPT_RULE(annotation_row, "an annotation has no name, or is of no declaration and no member, or of one before the one's before it, or its values are not the next element of the one array of structs that holds its name's (05-3)")
PYCO_SCRIPT_RULE(declared_text, "a text of what the program declares is empty, not valid UTF-8, there twice, named before the one before it, or named by nothing (05-3)")
PYCO_SCRIPT_RULE(declaration_place, "a declaration's place is in none of the debug info's files, has a line or a column of 0, or starts past its end, or there is not one a declaration with debug info, or one without (05-3)")
PYCO_SCRIPT_RULE(type_default, "a field's default is not after the one before it by its struct's form and its place, is no struct's field's, or is no value of its type (03-3)")
PYCO_SCRIPT_RULE(entry_form, "a callable function's forms are not where the one before's ended, one for each parameter and declared result of its signature and of that type, its struct results' addresses its last parameters, or it takes captures; or the forms hold more than the functions' (03-2)")
PYCO_SCRIPT_RULE(name_index, "the name index names no function, or its names are not strictly increasing")
PYCO_SCRIPT_RULE(debug_paths, "the debug info's paths are not each where the previous one ended in their section, or one is empty, or they do not end the section, or a block without debug info has some")

// ---- each function's code -------------------------------------------------------------------------------------------
PYCO_SCRIPT_RULE(decode, "the words at an instruction's place are no instruction, or one cut short by the code's end")
PYCO_SCRIPT_RULE(falls_off, "the last instruction can go on past its function's end")
PYCO_SCRIPT_RULE(frame_register, "an instruction names a register at or past its function's frame")
PYCO_SCRIPT_RULE(load_type, "a load names no type")
PYCO_SCRIPT_RULE(constant_index, "a load names a constant past its function's pool")
PYCO_SCRIPT_RULE(immediate, "an immediate is not canonical for the type it is extended as")
PYCO_SCRIPT_RULE(constant_bits, "a pool constant is not canonical for the type its load gives it")
PYCO_SCRIPT_RULE(target, "a branch or a jump goes outside its function's code, or into an instruction's second word")
PYCO_SCRIPT_RULE(table_index, "a switch names a jump table past its function's")
// Checked at a switch, before its table's entries are listed, so no pass walks one table twice (AQ14), and once the
// function's operands have been, for a table no switch names.
PYCO_SCRIPT_RULE(table_use, "a jump table is named by a second switch, or by none")
PYCO_SCRIPT_RULE(table_target, "a jump table's entry or default goes outside its function's code, or into an instruction's second word")
PYCO_SCRIPT_RULE(callee, "a call names no function")
PYCO_SCRIPT_RULE(host_callee, "a call of the host's names none of its functions")
PYCO_SCRIPT_RULE(call_counts, "a call passes or takes another number of values than its callee's signature")
PYCO_SCRIPT_RULE(call_signature, "a call through a function value names no signature of the block, or passes or takes another number of values than it (plans/006-abstraction 01 R1)")
PYCO_SCRIPT_RULE(make_function, "a function value's make names no function")
PYCO_SCRIPT_RULE(make_table, "an interface value's make names no method table of the block (plans/006-abstraction 02 R2)")
PYCO_SCRIPT_RULE(return_count, "a return gives another number of values than its function's results, or names a register other than r0 for none")
PYCO_SCRIPT_RULE(trap_code, "a trap instruction raises a trap its row does not hold")
PYCO_SCRIPT_RULE(memory_access, "a load or a store of the frame's memory is not at a field of its type in a memory slot, or a load reads into an enum other than its tag as a uint32, or a store writes into one")
PYCO_SCRIPT_RULE(address_slot, "an address_of is not at a memory slot's first byte")
PYCO_SCRIPT_RULE(release_slot, "a release is not at the first byte of one of its function's counted slots, or its record is not that slot's (plans/007-boundary 07-8)")
PYCO_SCRIPT_RULE(record_index, "a copy, a zeroing or a comparison names no record or a function value's, a comparison one that is or holds an interface value, a copy or a zeroing a span's, a span's make no array's, fixed array's or span's, a struct constant's copy no constant, or a case's make or unpack no payload record an enum lists")
PYCO_SCRIPT_RULE(constant_place, "a program constant read in place is one with no place: a field of it is held apart, by a reference (plans/006-abstraction 05 R16)")
PYCO_SCRIPT_RULE(string_condition, "a string comparison names no condition")
PYCO_SCRIPT_RULE(built_in, "a string_call names no built-in, a text write names no format, or a bit its built-in does not read is not zero")
PYCO_SCRIPT_RULE(frame_exact, "a function's frame is not the larger of its parameters, its results and one past the highest register its code names")
PYCO_SCRIPT_RULE(unreachable, "an instruction is reached by no path from its function's first")
PYCO_SCRIPT_RULE(round_step, "a round goes back to an instruction that is no step (plans/008-speed 01 L8)")
PYCO_SCRIPT_RULE(round_loaded, "a round that takes an array's next element goes back to a step with no such row of that array by its counter after it (plans/008-speed 04 E)")
PYCO_SCRIPT_RULE(round_counted, "a round that spends inlined calls' steps goes back to a step with no call_inlined after it, or some way to it has not passed there (plans/008-speed 04 U3)")
PYCO_SCRIPT_RULE(no_step, "a cycle of instructions passes no step and no call")

// ---- each function's types as canonical sets, by the dataflow from its entry (R2, R17, R25) ------------------------
PYCO_SCRIPT_RULE(read_unset, "an instruction reads a register that some path to it does not write")
PYCO_SCRIPT_RULE(operand_type, "an instruction reads a register whose values are not all canonical for a type its opcode takes")
PYCO_SCRIPT_RULE(argument_type, "a call passes a register whose values are not all canonical for its callee's parameter's type")
PYCO_SCRIPT_RULE(call_value, "a call through a function value reads in d no reference to a whole function value's slot of its signature, a frame's or a parameter's (plans/006-abstraction 01 R1)")
PYCO_SCRIPT_RULE(call_member, "a member call's d refers to no interface slot, or the member it names is none of its interface's, has another signature, or is `mutable` where the row is not or the other way; or a `mutable` member's slot is not written (plans/006-abstraction 02 R6)")
PYCO_SCRIPT_RULE(return_type, "a return gives a register whose values are not all canonical for its function's result's type")
// The references and the slots' written bits (plans/005-data 01 R7, R17), each at its instruction in code order.
PYCO_SCRIPT_RULE(reference_read, "an instruction reads as a reference a register that holds no one reference on every path to it, or as a value a register that holds one")
PYCO_SCRIPT_RULE(reference_record, "a reference's slot is not of the record its instruction names, nor of a struct that begins with it where a vector's row, a copy, a zero, a struct constant's copy or a comparison reads it, its payload's or that payload's enum's as its row reads it, a string row's not a string's, or has no field of its type at its offset, a load's into an enum only its tag, a store's none, and none a string's word; a span's make or slice writes no span's memory slot whole of its source's element, a span row reads no span of its record, or a span's scalar element is read by another row than a load or a store at 0 of its type, or an array's or a fixed array's `contains` or `index_of` is of elements that are or hold an interface value")
PYCO_SCRIPT_RULE(make_signature, "a function value's make names a function not of its slot's signature, or one whose last parameter is not the captures it makes the value with, a captures slot of the record it is given, or that has one when it is made with none (plans/006-abstraction 01 R1, R5)")
PYCO_SCRIPT_RULE(reference_mutable, "an instruction writes through a reference that is read-only, a move's source among them")
PYCO_SCRIPT_RULE(slot_unwritten, "an instruction reads, compares, copies from or stores a field of a slot that some path to it does not write whole")
PYCO_SCRIPT_RULE(argument_reference, "a call passes as an address an argument that refers to a slot of another record than its parameter's, a read-only one for a `&mutable` parameter or a result, or an unwritten one but for a result")
PYCO_SCRIPT_RULE(result_unwritten, "a return leaves a struct result that some path to it does not write")
// A reference to a field path (R22, R22a): a target is a slot and a record, so slots and field targets share the
// states' 16 bits.
PYCO_SCRIPT_RULE(field_offset, "an address_field's offset begins no field of its reference's record that is a record, or one within an enum")
PYCO_SCRIPT_RULE(reference_targets, "a function's slots and the field targets its references reach are more than SLOTS_MAXIMUM")
PYCO_SCRIPT_RULE(field_result, "a call passes a reference to a field as a result's address, which would mark its whole slot written")
// An element's pins (plans/005-data 06 R4, R43): while a reference into an element's storage is live, the array's place
// and every place it lies in are pinned, a place exact to its bytes.
PYCO_SCRIPT_RULE(element_pinned, "an instruction writes, moves or passes by `&mutable` a place a live element reference pins, or copies, retains or passes by `&` one a live writable element reference pins")
PYCO_SCRIPT_RULE(element_writable, "a writable element reference is made into a place a live read element reference pins")
PYCO_SCRIPT_RULE(argument_overlap, "a call passes a writable reference argument whose place overlaps another of its reference arguments' places, as one place or as one inside the other")
PYCO_SCRIPT_RULE(record_source_meets_destination, "a record is pushed, stored or inserted into an array or a map from a place that holds its word, or a word of a storage it lies in, so its storage would hold itself (06 R25, 07 R12)")
// A caller's span slot (plans/005-data 07 R27, R28): made by a span's make or slice, consumed by the first call passing
// it or the first slice made from it, in one block, its source pinned between.
PYCO_SCRIPT_RULE(span_unmade, "a call or a slice reads a span's memory slot that no make or slice of its block has made since a call or a slice consumed it")
PYCO_SCRIPT_RULE(span_unconsumed, "a block ends with a span's memory slot made and not consumed, or holds more made spans than a call takes")
PYCO_SCRIPT_RULE(span_remade, "a make or a slice writes a span's memory slot that is made and not consumed")
PYCO_SCRIPT_RULE(span_touched, "a row other than a slice, a call and a move reads a span's memory slot, a make among them")
PYCO_SCRIPT_RULE(span_writable, "a call passes a span made read-only to a `&mutable` parameter, or a writable slice is made from one")
// A caller's function value (plans/006-abstraction 01 R1, R5): made by its make, consumed by the first call passing it
// or calling it, in one block, its captures pinned read-only between.
PYCO_SCRIPT_RULE(function_unmade, "a call passes or calls a function value's memory slot that no make of its block has made since a call consumed it")
PYCO_SCRIPT_RULE(function_unconsumed, "a block ends with a function value's memory slot made and not consumed, or holds more made values than a call takes")
PYCO_SCRIPT_RULE(function_remade, "a make writes a function value's memory slot that is made and not consumed")
PYCO_SCRIPT_RULE(vector_row, "a vector row's count, lanes, or a byte its row does not read is not as its row takes them (plans/005-data 08 R23)")
PYCO_SCRIPT_RULE(narrow_type, "a row of 8 and 16 bits names a type that is none of its own (plans/008-speed 01 L1)")
PYCO_SCRIPT_RULE(narrow_bits, "a row of 8 and 16 bits has a bit in its second word that none of its fields holds (plans/008-speed 01 L1)")
PYCO_SCRIPT_RULE(math_code, "a math row's function is none its routine has, a division's kind is no integer type, or an operand its function does not take is not register 0 (plans/005-data 09 R17)")

// ---- each function's debug entries, with the block's flag (R12) -----------------------------------------------------
PYCO_SCRIPT_RULE(debug_order, "a function's debug entries are not in strictly increasing order of their offsets")
PYCO_SCRIPT_RULE(debug_offset, "a debug entry is not at an instruction's first word")
PYCO_SCRIPT_RULE(debug_missing, "an instruction that can trap has no debug entry, or one that can end no run has one")
PYCO_SCRIPT_RULE(debug_range, "a debug entry's range starts past its end")
PYCO_SCRIPT_RULE(debug_file, "a function's name's or a debug entry's file is none of the debug info's paths")
PYCO_SCRIPT_RULE(debug_position, "a function's name's or a debug entry's position has a line or a column of 0, or starts past its end")
PYCO_SCRIPT_RULE(inlined_call, "an inlined call names no function, stands in no earlier one, is at another level than one past that one's, or is placed where its program's debug info doesn't place a call (plans/008-speed 03 T3)")
PYCO_SCRIPT_RULE(inlined_count, "a `call_inlined` counts no call, others than those after the ones counted before it, or says another level than their deepest, or a function's inlined call is counted by none (plans/008-speed 03 T19)")
PYCO_SCRIPT_RULE(inlined_run, "a run of a function's rows doesn't begin at an instruction past the run before it, or is of the same inlined call, or of none that the function has (plans/008-speed 03 T3)")
PYCO_SCRIPT_RULE(function_source, "a function marked as having no source has a placed name or debug entry, or is a host's to call, or a function's record holds a mark of no meaning (plans/006-abstraction 01 R24)")
