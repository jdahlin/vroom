#include "fixture.h"
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

void FixtureSet::declaration_error(const char *name, const char *what)
{
    fprintf(stderr, "vtest: fixture %s: %s\n", name, what);
    exit(2);
}

void FixtureFrame::not_available(int slot) const
{
    const char *name = "?";
    if (set_ && slot >= 0 && slot < set_->count())
        name = set_->slots_[slot].name;
    fprintf(stderr,
            "vtest: fixture %s is not available to this case (the test does "
            "not use it)\n",
            name);
    exit(2);
}

FixtureRun::FixtureRun(const FixtureSet &set) : set_(set)
{
    size_t n = static_cast<size_t>(set.count()) + 1;
    suite_values_ = static_cast<void **>(calloc(n, sizeof(void *)));
    failures_ = static_cast<char **>(calloc(n, sizeof(char *)));
}

void FixtureRun::closure(bool *needed) const
{
    /* a fixture needs only earlier ones: one pass from the last slot to the first */
    for (int i = static_cast<int>(set_.slots_.size()) - 1; i >= 0; i--)
        if (needed[i])
            for (int n : set_.slots_[i].needs)
                needed[n] = true;
}

void FixtureRun::suite_up(const bool *needed)
{
    FixtureFrame frame;
    frame.values_ = suite_values_;
    frame.count_ = static_cast<int>(set_.slots_.size());
    frame.set_ = &set_;
    for (int i = 0; i < std::ssize(set_.slots_); i++) {
        const FixtureSet::Slot &s = set_.slots_[i];
        if (!needed[i] || s.scope != FixtureSuite)
            continue;
        for (int n : s.needs)
            if (failures_[n])
                failures_[i] = text_format("it needs %s, which failed",
                                           set_.slots_[n].name);
        if (!failures_[i]) {
            void *value = calloc(1, s.size);
            suite_values_[i] = value;
            if (const char *why = s.setup(frame, value)) {
                suite_values_[i] = nullptr;
                free(value);
                failures_[i] = text_dup(why);
            }
        }
        if (failures_[i])
            fprintf(stderr, "vtest: fixture %s failed: %s\n", s.name,
                    failures_[i]);
    }
}

void FixtureRun::suite_down()
{
    for (int i = static_cast<int>(set_.slots_.size()) - 1; i >= 0; i--) {
        const FixtureSet::Slot &s = set_.slots_[i];
        if (!suite_values_[i])
            continue;
        if (s.teardown)
            s.teardown(suite_values_[i]);
        free(suite_values_[i]);
        suite_values_[i] = nullptr;
    }
}

bool FixtureRun::case_up(const bool *needed, FixtureFrame *frame, char **why)
{
    int n = static_cast<int>(set_.slots_.size());
    frame->values_ = static_cast<void **>(
        calloc(static_cast<size_t>(n) + 1, sizeof(void *)));
    frame->count_ = n;
    frame->set_ = &set_;
    for (int i = 0; i < n; i++)
        if (needed[i] && set_.slots_[i].scope == FixtureSuite) {
            if (failures_[i]) {
                *why = text_format("fixture %s: %s", set_.slots_[i].name,
                                   failures_[i]);
                return false;
            }
            frame->values_[i] = suite_values_[i];
        }
    for (int i = 0; i < n; i++) {
        const FixtureSet::Slot &s = set_.slots_[i];
        if (!needed[i] || s.scope != FixtureCase)
            continue;
        void *value = calloc(1, s.size);
        frame->values_[i] = value;
        if (const char *reason = s.setup(*frame, value)) {
            *why = text_format("fixture %s: %s", s.name, reason);
            frame->values_[i] = nullptr;
            free(value);
            case_down(needed, frame);
            return false;
        }
    }
    return true;
}

void FixtureRun::case_down(const bool *needed, FixtureFrame *frame)
{
    for (int i = static_cast<int>(set_.slots_.size()) - 1; i >= 0; i--) {
        const FixtureSet::Slot &s = set_.slots_[i];
        if (!needed[i] || s.scope != FixtureCase || !frame->values_[i])
            continue;
        if (s.teardown)
            s.teardown(frame->values_[i]);
        free(frame->values_[i]);
        frame->values_[i] = nullptr;
    }
    free(frame->values_);
    frame->values_ = nullptr;
}

} // namespace vtest_suite
