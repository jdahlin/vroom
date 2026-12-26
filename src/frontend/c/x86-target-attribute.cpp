/* vcc front end: target("...") attribute parsing for x86-64 */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* Preserve effective function features; parse arch before feature overrides. */
CC_PRIVATE void x86_target_attribute_parse(cc::Context *c, Attrs *a,
                                           uint32_t str, uint32_t loc)
{
    if (!str || !CC_X86_64(c))
        return;
    const char *text = c->strs[str - 1].s;
    X86Features features = c->o->x86_features_set ? c->o->x86_raw
                                                  : cc::x86_features_get(c, 0),
                disabled = c->o->x86_disabled;
    char *copy = strdup(text), *save = nullptr, *part = nullptr;
    bool valid = true;
    for (part = strtok_r(copy, ",", &save); part;
         part = strtok_r(nullptr, ",", &save)) {
        if (!strncmp(part, "arch=", 5) &&
            !x86_cpu_features(part + 5, &features)) {
            diag::Info d = {.what = "warning", .loc = loc};
            diag::warning_report(pp::diagnostics(c->p), "ignored-attributes",
                                 true, nullptr, &d,
                                 "unsupported '%s' in the 'target' attribute "
                                 "string; 'target' attribute ignored",
                                 part);
            valid = false;
        }
    }
    for (unsigned i = 0; i < X86_FEATURE_WORDS; i++)
        features.bits[i] =
            (features.bits[i] & ~c->o->x86_override_off.bits[i]) |
            c->o->x86_override_on.bits[i];
    free(copy);
    copy = strdup(text);
    save = nullptr;
    for (part = strtok_r(copy, ",", &save); part;
         part = strtok_r(nullptr, ",", &save)) {
        if (!strncmp(part, "arch=", 5) || !strcmp(part, "default"))
            continue;
        if (!strcmp(part, "general-regs-only")) {
            const auto bits = std::to_array<const unsigned>(
                {X86_FEATURE_X87, X86_FEATURE_MMX, X86_FEATURE_SSE});
            for (auto bit : bits) {
                x86_feature_apply(&features, bit, false);
                disabled.bits[bit / 64] |= UINT64_C(1) << (bit % 64);
            }
            continue;
        }
        bool enable = strncmp(part, "no-", 3) != 0;
        const char *name = nullptr;
        if (enable) {
            name = part;
        } else {
            name = part + 3;
        }
        if (!strcmp(name, "sse4")) {
            if (enable) {
                name = "sse4.2";
            } else {
                name = "sse4.1";
            }
        }
        int bit = x86_feature_find(name);
        if (bit < 0 ||
            !x86_feature_has(x86_attr_valid, static_cast<unsigned>(bit))) {
            diag::Info d = {.what = "warning", .loc = loc};
            diag::warning_report(pp::diagnostics(c->p), "ignored-attributes",
                                 true, nullptr, &d,
                                 "unsupported '%s' in the 'target' attribute "
                                 "string; 'target' attribute ignored",
                                 part);
            valid = false;
        } else {
            x86_feature_apply(&features, static_cast<unsigned>(bit), enable);
            if (!enable)
                disabled.bits[bit / 64] |= UINT64_C(1) << (bit % 64);
            else
                disabled.bits[bit / 64] &= ~(UINT64_C(1) << (bit % 64));
        }
    }
    free(copy);
    if (valid) {
        x86_features_finish(&features, disabled);
        a->x86_features = features;
        a->x86_target = 1;
    }
}

} // namespace cc
