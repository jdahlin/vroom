/*
 * restore.h: a piece of analysis state set for a while (doc/PLAN-sema2.md,
 * "Scoped state"): the value it had is saved when a Restore is made and
 * put back when it ends, on every path out of the C++ scope, early
 * returns of a failed rule among them.  The scope classes of context.h
 * are made of these.
 */
#pragma once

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
    Restore(const Restore &) = delete;
    Restore &operator=(const Restore &) = delete;

  private:
    T &place;
    T saved;
};

} // namespace cplusplus::sema2
