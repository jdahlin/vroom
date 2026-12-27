/*
 * restore.h: a piece of analysis state set for a while (doc/PLAN-sema2.md,
 * "Scoped state"): the value it had is saved when a Restore is made and
 * put back when it ends, on every path out of the C++ scope, early
 * returns of a failed rule among them.  The scope classes of context.h
 * are made of these.
 */
#pragma once

#include <cstdint>

namespace cplusplus::sema2
{

template <class T> class Restore
{
  public:
    /* `place` keeps its value now and gets it back at the end */
    explicit Restore(T &place) : place(place), saved(place)
    {
    }
    /* ... and is `value` until then */
    Restore(T &place, T value) : place(place), saved(place)
    {
        place = value;
    }
    ~Restore()
    {
        place = saved;
    }
    /* what it had, before the end; the end puts it back again */
    void end()
    {
        place = saved;
    }
    Restore(const Restore &) = delete;
    Restore &operator=(const Restore &) = delete;

  private:
    T &place;
    T saved;
};

/* a depth, one more while it lives */
class Deeper
{
  public:
    explicit Deeper(uint32_t &depth) : depth(depth, depth + 1)
    {
    }

  private:
    Restore<uint32_t> depth;
};

} // namespace cplusplus::sema2
