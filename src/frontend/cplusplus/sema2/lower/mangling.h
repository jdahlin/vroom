/*
 * mangling.h: [abi:mangling] the symbols of sema2's entities, one method per
 * production of the grammar, written with the shared Itanium writer
 * (frontend/itanium/writer.h).
 */
#pragma once

#include "../context/context.h"
#include "common/buffer.h"
#include "frontend/itanium/writer.h"

namespace cplusplus::sema2
{

class Mangler
{
  public:
    Mangler(const Context &context, common::Buffer *out)
        : context(context), out(out), writer(out)
    {
    }
    /* the entity's symbol: its <mangled-name>, or the identifier where the
       ABI exempts it */
    void symbol(Declaration entity);

  private:
    /* [abi:mangling-structure] */
    bool is_exempt(Declaration entity) const;
    void mangled_name(Declaration entity);
    void encoding(Declaration entity);
    /* [abi:mangle.name] */
    void name(Declaration entity);
    void unscoped_name(Declaration entity);
    void nested_name(Declaration entity);
    void prefix(Declaration enclosing);
    void unqualified_name(Declaration entity);
    void source_name(Name identifier);
    /* [abi:mangle.function-type] */
    void bare_function_type(Function function);
    /* [abi:mangling-compression]: the region is ::std's, written St */
    bool is_std(Scope region) const;
    bool is_std(Declaration entity) const;

    const Context &context;
    common::Buffer *out;
    itanium::Writer writer;
};

} // namespace cplusplus::sema2
