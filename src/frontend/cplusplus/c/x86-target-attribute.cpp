/* vcc front end: target("...") attribute parsing for x86-64 */
module;

#include <string_view>
#include <array>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* Preserve effective function features; parse arch before feature overrides. */
void x86_target_attribute_parse(Context *c, Attrs *a, uint32_t str,
                                uint32_t loc)
{
    if (!str || !target_is_x86_64(c))
        return;
    /* the attribute's parts, each ended by a NUL in place of its comma */
    const std::string_view text = c->strs[str - 1].s;
    LocalArray<char, 256> parts;
    parts.resize(text.size() + 1);
    memcpy(parts.data(), text.data(), text.size());
    for (char &character : parts)
        if (character == ',')
            character = 0;
    X86Features features = c->o->x86_features_set ? c->o->x86_raw
                                                  : x86_features_get(c, 0),
                disabled = c->o->x86_disabled;
    bool valid = true;
    for (size_t at = 0; at < text.size(); at += strlen(&parts[at]) + 1) {
        const char *part = &parts[at];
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
    for (size_t at = 0; at < text.size(); at += strlen(&parts[at]) + 1) {
        const char *part = &parts[at];
        if (!*part || !strncmp(part, "arch=", 5) || !strcmp(part, "default"))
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
            x64::feature_mark(&disabled, static_cast<unsigned>(bit), !enable);
        }
    }
    if (valid) {
        x86_features_finish(&features, disabled);
        a->x86_features = features;
        a->x86_target = 1;
    }
}

} // namespace cc

} // extern "C++"
