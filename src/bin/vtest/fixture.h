/*
 * Fixtures (SEP-3 S2): a value a test needs, made once and handed to the judge as a typed reference.
 *
 *   struct Scratch { const char *directory; };
 *   const char *scratch_up(FixtureFrame &, Scratch &s) { s.directory = make_directory(); return s.directory ? nullptr : "no scratch"; }
 *   void scratch_down(Scratch &s) { remove_directory(s.directory); }
 *
 *   struct Image { const char *path; };
 *   const char *image_up(FixtureFrame &f, Image &i) { i.path = build(f.get(scratch).directory); return nullptr; }
 *
 *   void collect(Collector &c)
 *   {
 *       auto scratch = c.fixtures().add<Scratch, scratch_up, scratch_down>("scratch", FixtureCase);
 *       auto image = c.fixtures().add<Image, image_up>("image", FixtureSuite, {scratch});   // dependencies come first
 *       c.test("link").uses(image);
 *   }
 *   ... in the judge:  instance.get(image).path
 *
 * A fixture is declared after the ones it needs, so the order of its slots is the order of setup and nothing is looked
 * up by name while a case runs: a reference is a slot index, setup and teardown are direct calls through the template
 * (no function pointer is cast).  FixtureSuite: set up once, before the first selected case that needs it, by the
 * process that runs the suite (forked workers inherit the value); a setup that runs the compiler does it in a
 * process of its own (suite-interrupt.cpp), because workers forked from a process that has compiled crash, torn down after the last case; FixtureCase: set up
 * before each case that needs it and torn down after it, last first.  A setup returns null or the reason it failed: the
 * cases that need it are ERROR with "fixture NAME: reason" and the reason is printed once.  The value is a default-constructed
 * T with no destructor; resources are the setup's and the teardown's.
 */
#ifndef VCC_BIN_VTEST_FIXTURE_H
#define VCC_BIN_VTEST_FIXTURE_H

#include "suite.h"
#include <initializer_list>
#include <stdlib.h>
#include <type_traits>

namespace vtest_suite
{

inline constexpr unsigned FixtureSuite = 0;
inline constexpr unsigned FixtureCase = 1;

struct FixtureAny {
    int slot = -1;
};

template <class T> struct FixtureRef {
    int slot = -1;
    operator FixtureAny() const
    {
        return FixtureAny{.slot = slot};
    }
};

class FixtureFrame;

/* the declarations: slots in setup order */
class FixtureSet
{
  public:
    template <class T, auto Setup, auto Teardown = nullptr>
    FixtureRef<T> add(const char *name, unsigned scope,
                      std::initializer_list<FixtureAny> needs = {})
    {
        static_assert(std::is_default_constructible_v<T> &&
                          std::is_trivially_destructible_v<T>,
                      "a fixture's value is default constructed in its slot "
                      "and has no destructor to run");
        Slot &s = slots_.emplace_back();
        s.name = name;
        s.scope = scope;
        s.size = sizeof(T);
        s.setup = &setup_thunk<T, Setup>;
        if constexpr (!std::is_null_pointer_v<decltype(Teardown)>)
            s.teardown = &teardown_thunk<T, Teardown>;
        for (FixtureAny n : needs) {
            if (n.slot < 0 || n.slot >= std::ssize(slots_) - 1)
                declaration_error(name, "needs a fixture declared before it");
            if (scope == FixtureSuite && slots_[n.slot].scope == FixtureCase)
                declaration_error(name,
                                  "is suite scope but needs a case fixture");
            s.needs.push_back(n.slot);
        }
        return FixtureRef<T>{.slot = static_cast<int>(slots_.size()) - 1};
    }

    int count() const
    {
        return static_cast<int>(slots_.size());
    }

  private:
    friend class FixtureFrame;
    friend class FixtureRun;
    struct Slot {
        const char *name = nullptr;
        unsigned scope = FixtureSuite;
        size_t size = 0;
        common::vector<int> needs;
        const char *(*setup)(FixtureFrame &, void *) = nullptr;
        void (*teardown)(void *) = nullptr;
    };
    template <class T, auto Setup>
    static const char *setup_thunk(FixtureFrame &frame, void *value)
    {
        T *slot = static_cast<T *>(
            value); /* (calloc'ed storage of a trivially destructible T) */
        *slot = T();
        return Setup(frame, *slot);
    }
    template <class T, auto Teardown> static void teardown_thunk(void *value)
    {
        Teardown(*static_cast<T *>(value));
    }
    [[noreturn]] static void declaration_error(const char *name,
                                               const char *what);
    common::vector<Slot> slots_;
};

/* the values of one case: indexed by slot */
class FixtureFrame
{
  public:
    template <class T> T &get(FixtureRef<T> ref) const
    {
        if (ref.slot < 0 || ref.slot >= count_ || !values_[ref.slot])
            not_available(ref.slot);
        return *static_cast<T *>(values_[ref.slot]);
    }

  private:
    friend class FixtureRun;
    [[noreturn]] void not_available(int slot) const;
    void **values_ = nullptr;
    int count_ = 0;
    const FixtureSet *set_ = nullptr;
};

/* the run's state: suite-scope values, and the making of a case's frame */
class FixtureRun
{
  public:
    explicit FixtureRun(const FixtureSet &set);
    /* before the cases: set up the suite-scope fixtures `needed` (a flag per slot) says some selected case uses */
    void suite_up(const bool *needed);
    void suite_down();
    /* a case's frame: its case-scope fixtures set up; null with `why` when a fixture it needs failed */
    bool case_up(const bool *needed, FixtureFrame *frame, char **why);
    void case_down(const bool *needed, FixtureFrame *frame);
    /* `needed` widened to everything the fixtures in it need */
    void closure(bool *needed) const;
    int count() const
    {
        return static_cast<int>(set_.slots_.size());
    }

  private:
    const FixtureSet &set_;
    void **suite_values_ = nullptr;
    char **failures_ = nullptr; /* a suite-scope setup that failed: why */
};

} // namespace vtest_suite

#endif
