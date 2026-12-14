#include <array>
#include <assert.h>
#include <stdlib.h>
#include "codegen/rec/slots.cpp"
namespace codegen
{
/* the file alone: the job's failure path is not linked */
} // namespace codegen
namespace common { void out_of_memory() { abort(); } }
namespace codegen
{
namespace
{
struct TestAccess {
    uint32_t id;
    int64_t off;
    uint32_t size;
};
uint32_t seed = 0x11223344;
unsigned next() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
bool intersects(TestAccess a, TestAccess b) { return a.off < b.off+b.size && b.off < a.off+a.size; }
void check(RecordSlotCells *s, TestAccess *a, unsigned n, unsigned escaped)
{
    for (unsigned single=0;single<2;single++) {
    assert(record_slot_begin(s, 9));
    for (unsigned k=0;k<n;k++) {
        if (single) record_slot_collect(s,a[k].id,a[k].off,a[k].size);
        else record_slot_access(s,a[k].id,a[k].off,a[k].size);
    }
    for (unsigned id=1;id<9;id++) if (escaped & (1u<<id)) record_slot_escape(s,id);
    if (!single) for (unsigned k=0;k<n;k++) record_slot_detail(s,a[k].id,a[k].off,a[k].size);
    assert(record_slot_finish(s));
    for (unsigned k=0;k<n;k++) {
        if (!a[k].id) continue;
        bool bad=false;
        for (unsigned j=0;j<n;j++) {
            bool different=a[j].off!=a[k].off || a[j].size!=a[k].size;
            if ((!a[j].id || (a[j].id==a[k].id && different)) && intersects(a[k],a[j])) bad=true;
        }
        unsigned cell=record_slot_find(s,a[k].id,a[k].off,a[k].size);
        assert(cell && cell<s->count);
        assert(!!(s->flags[cell]&RecordSlotBad)==bad);
        assert(!!(s->flags[cell]&RecordSlotEscaped)==!!(escaped&(1u<<a[k].id)));
        for (unsigned j=0;j<k;j++) if (a[j].id && a[j].id!=a[k].id)
            assert(cell!=record_slot_find(s,a[j].id,a[j].off,a[j].size));
    }
    }
}
} // namespace
int test_main()
{
    RecordSlotCells s={.allocations=nullptr};
    /* Offset reuse is not allocation identity. Adjacent cells do not overlap.
     * Width changes and containment invalidate all intersecting exact cells.
     * An observable (ID 0) TestAccess poisons even a cell with no surviving load.
     */
    /* Both tiny-sort and general-sort sides must preserve classifications,
     * especially duplicates and poison boundaries around the cutoff. */
    for (unsigned n=15;n<=17;n++) {
        std::array<TestAccess, 20> edges = {};
        for (unsigned k=0;k<n;k++)
            edges[k]=TestAccess{.id=1,.off=static_cast<int64_t>(n-k)*8,.size=4};
        edges[n]=TestAccess{.id=0,.off=8,.size=1};
        check(&s,edges.data(),n+1,0);
    }
    std::array<TestAccess, 14> written = {{ {.id=1,.off=-16,.size=8},{.id=1,.off=-16,.size=8},{.id=2,.off=-16,.size=8},{.id=3,.off=0,.size=8},{.id=3,.off=8,.size=8},
                        {.id=4,.off=0,.size=8},{.id=4,.off=2,.size=2},{.id=4,.off=7,.size=2},{.id=5,.off=32,.size=8},{.id=0,.off=39,.size=1},
                        {.id=6,.off=64,.size=8},{.id=0,.off=72,.size=1},{.id=7,.off=80,.size=8},{.id=8,.off=88,.size=8} }};
    check(&s,written.data(),written.size(),(1u<<7)|(1u<<8));
    /* Exact duplicate poison ranges may coalesce; same-offset wider ranges
     * must still poison cells beyond the earlier narrow range. */
    std::array<TestAccess, 8> poison = {{ {.id=1,.off=4,.size=4},{.id=2,.off=8,.size=4},{.id=0,.off=0,.size=1},{.id=0,.off=0,.size=1},
                           {.id=0,.off=0,.size=8},{.id=0,.off=0,.size=8},{.id=0,.off=8,.size=1},{.id=0,.off=8,.size=1} }};
    check(&s,poison.data(),poison.size(),0);
    assert(s.write_count == 3);
    check(&s,written.data(),written.size(),(1u<<7)|(1u<<8));
    assert(record_slot_find(&s,3,16,8)==0);
    assert(record_slot_find(&s,2,-16,4)==0);
    assert(record_slot_find(&s,99,0,8)==0);
    /* Randomized, bounded oracle also exercises capacity reuse and changes
     * between one-range and multi-range allocations over repeated functions.
     */
    for (unsigned trial=0;trial<400;trial++) {
        std::array<TestAccess, 48> a = {};
        a[0]=TestAccess{.id=1,.off=0,.size=8};
        for (unsigned k=1;k<48;k++)
            a[k]=TestAccess{.id=next()%9,.off=static_cast<int64_t>(next()%96)-48,.size=1u<<(next()%4)};
        /* Include duplicate poison runs in the randomized interval oracle. */
        if (!(trial % 3)) {
            a[1]=TestAccess{.id=0,.off=static_cast<int64_t>(next()%96)-48,.size=1u<<(next()%4)};
            a[2]=a[3]=a[1];
        }
        check(&s,a.data(),48,next()&0x1fe);
    }
    assert(record_slot_begin(&s,2));
    assert(!record_slot_finish(&s));
    record_slot_access(&s,0,0,8);
    assert(!record_slot_finish(&s));
    assert(record_slot_begin(&s,2));
    record_slot_access(&s,1,INT64_MAX,8);
    assert(!record_slot_finish(&s));
    assert(record_slot_begin(&s,2));
    record_slot_access(&s,2,0,8);
    assert(!record_slot_finish(&s));
    assert(record_slot_begin(&s,2));
    record_slot_access(&s,1,0,8);
    record_slot_access(&s,1,8,8);
    record_slot_detail(&s,1,INT64_MAX,8);
    assert(!record_slot_finish(&s));
    assert(!record_slot_begin(&s,0));
    assert(!record_slot_begin(&s,0x10001));
    assert(record_slot_begin(&s,2));
    record_slot_collect(&s,2,0,8); /* invalid ID must not index a[2] */
    assert(!s.valid && !record_slot_finish(&s));
    assert(record_slot_begin(&s,2));
    record_slot_collect(&s,1,INT64_MAX,8);
    assert(!s.valid);
    assert(record_slot_begin(&s,2));
    record_slot_collect(&s,1,0,0);
    assert(!s.valid);
    assert(record_slot_begin(&s,2));
    record_slot_collect(&s,0,INT64_MAX,1);
    assert(!s.valid);
    assert(record_slot_begin(&s,2));
    record_slot_collect(&s,1,-8,8);
    record_slot_collect(&s,1,-8,8); /* duplicates before the transition */
    record_slot_collect(&s,1,0,8);
    record_slot_collect(&s,1,-8,8); /* first range repeated after transition */
    assert(record_slot_finish(&s));
    assert(record_slot_find(&s,1,-8,8) && record_slot_find(&s,1,0,8));
    free(s.allocations); free(s.cells); free(s.writes); free(s.write_ends); free(s.flags);
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
