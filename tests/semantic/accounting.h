#pragma once
// tests/semantic/accounting.h - whether what a model holds in error is accounted for (V3; 05, on 003-05-1's AK2), held
// by the semantic suite on every program it lists and by the spec suite on every example and every mutated one.

#include <pyco-script/src/semantic/semantic.h>

// A compilation that ended `compiled`, so with no error reported, holds the error type nowhere, as no node's type, no
// declared symbol's and no part of a type its table interned, and has no erroneous symbol. Any other compilation is
// accounted for, by its errors or by what `unsupported` left unchecked, unless a constant's run broke on a fault of
// ours, which no error beside it accounts for (AQ577). A model the checker could not finish is not judged.
bool errors_accounted_for(const pyco_script::semantic::model_t *model);
