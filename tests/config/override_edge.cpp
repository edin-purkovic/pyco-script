// config/override_edge.cpp - pyco-script-config-override-edge: the library linked with its VM built against another
// host's configuration (config/override/pyco_script_config.h: a smaller first register stack and frames' memory chunk),
// and a constant's run held to the same memory limit's edge under it as under the library's own (plans/006-abstraction
// 04 R6, AQ476): the largest `reserve` that compiles, and the one past it, E9903, alone and after a run 1,000 calls
// deep. The count is the program's, never the host's. Exit 0 and its line when every edge holds.

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <string.h>

int main()
{
    using namespace pyco_script;
    static const char DEEP[] = "deep :: function(depth int) int {\n    held := [64]int{}\n    held[0] = depth\n    if depth == 0 {\n        return held[0]\n    }\n    return deep(depth - 1) + held[0]\n}\n\nD :: deep(1000)\n\n";
    struct edge_t
    {
        unsigned count;
        bool deep;
        bool step;
        bool compiles;
    };
    // The ints of 2^26 bytes less the array's 32 (AQ664), alone and after a deep run; past the first chunk of frames'
    // memory, those of 66,032 bytes less (one more chunk, 65,536, and the frame records' growth from 16 to 512, 496).
    const edge_t EDGES[] = {{16777208, false, false, true}, {16777209, false, false, false}, {16777208, true, false, true}, {16777209, true, false, false}, {16760700, false, true, true}, {16760701, false, true, false}};
    bool held = true;
    for (const edge_t &edge : EDGES)
    {
        static char text[2048];
        if (edge.step)
        {
            snprintf(text, sizeof text, "deep :: function(depth int) int {\n    held := [64]int{}\n    held[0] = depth\n    if depth == 0 {\n        made := []int{}\n        made.reserve(%u)\n        return made.length()\n    }\n    return deep(depth - 1) + held[0]\n}\n\nN :: deep(300)\n\nmain :: function() int {\n    return N\n}\n", edge.count);
        }
        else
        {
            snprintf(text, sizeof text, "%sbig :: function() int {\n    made := []int{}\n    made.reserve(%u)\n    return made.length()\n}\n\nN :: big()\n\nmain :: function() int {\n    return N%s\n}\n", edge.deep ? DEEP : "", edge.count,
                     edge.deep ? " + D" : "");
        }
        compiler_t *compiler = create_compiler();
        program_t *program = nullptr;
        compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, {.required_entry = {.data = "main", .length = 4}}, &program);
        bool past = compiled == compiled_t::failed && diagnostic_count(compiler) == 1 && diagnostic(compiler, 0).code.length == 5 && memcmp(diagnostic(compiler, 0).code.data, "E9903", 5) == 0;
        bool same = edge.compiles ? compiled == compiled_t::compiled : past;
        if (!same)
        {
            printf("pyco-script-config-override-edge: reserve(%u)%s ends %u, not %s\n", edge.count, edge.deep ? " after a deep run" : edge.step ? " past the first chunk" : "", static_cast<unsigned>(compiled), edge.compiles ? "compiled" : "E9903");
            held = false;
        }
        destroy(program);
        destroy(compiler);
    }
    if (held)
    {
        printf("pyco-script-config-override-edge: the memory limit's edge under a second host's configuration: held\n");
    }
    return held ? 0 : 1;
}
