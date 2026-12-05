#include "shared.h"

/* no other use of Ref<long>, Ref<short> or Ref<int> in this file */
int unnamed_parameter(Ref<long>, int after)
{
    return after;
}

int named_unused(Ref<short> r, int after)
{
    return after;
}

namespace {
struct Indexer : Consumer {
    int occurrence(const void *, unsigned roles, Ref<int>, unsigned location,
                   Info) override
    {
        return static_cast<int>(location + roles);
    }
};
} // namespace

Consumer &make_consumer()
{
    static Indexer indexer;
    return indexer;
}
