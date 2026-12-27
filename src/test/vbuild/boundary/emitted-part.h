#ifndef EMITTED_PART_H
#define EMITTED_PART_H
int emitted_count();
static int emitted_started = emitted_count();
int emitted_function()
{
    return emitted_count() + 1;
}
namespace emitting
{
int emitted_member = emitted_count();
}
#endif
