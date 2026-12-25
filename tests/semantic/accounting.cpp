// tests/semantic/accounting.cpp - V3's check (accounting.h).

#include "accounting.h"

using namespace pyco_script;

bool errors_accounted_for(const semantic::model_t *model)
{
    // The checker's own finding of the same fault (AQ271), or a run's fault beside whatever was reported (AQ577):
    // never accounted for.
    if (model->status == semantic::status_t::faulted || model->run_faulted)
    {
        return false;
    }
    if (model->status != semantic::status_t::compiled)
    {
        return true;
    }
    bool clean = true;
    for (uint32_t file = 0; file < model->files.count && clean; file++)
    {
        const core::array_t<semantic::type_t> &types = model->files.data[file].types;
        for (uint32_t node = 0; node < types.count && clean; node++)
        {
            clean = !semantic::same(types.data[node], semantic::TYPE_ERROR);
        }
    }
    for (uint32_t symbol = model->first_declared; symbol < model->symbols.count && clean; symbol++)
    {
        const semantic::symbol_row_t &row = model->symbols.data[symbol];
        clean = !(row.flags & semantic::SYMBOL_ERRONEOUS) && !semantic::same(row.type, semantic::TYPE_ERROR);
    }
    // A signature's parameters and result, and a `results` type's types, are each a part; a part that is a
    // `results` type is a row of its own, so one pass over the rows reaches every part.
    const semantic::type_table_t *table = &model->types;
    for (uint32_t row = semantic::BUILT_IN_TYPE_COUNT; row < table->rows.count && clean; row++)
    {
        semantic::type_t type = {row};
        semantic::type_kind_t kind = semantic::kind_of(table, type);
        if (kind == semantic::type_kind_t::signature)
        {
            clean = !semantic::same(semantic::result_type(table, type), semantic::TYPE_ERROR);
            for (uint32_t index = 0; index < semantic::parameter_count(table, type) && clean; index++)
            {
                clean = !semantic::same(semantic::parameter_type(table, type, index), semantic::TYPE_ERROR);
            }
        }
        else if (kind == semantic::type_kind_t::results)
        {
            for (uint32_t index = 0; index < semantic::result_count(table, type) && clean; index++)
            {
                clean = !semantic::same(semantic::result_at(table, type, index), semantic::TYPE_ERROR);
            }
        }
    }
    return clean;
}
