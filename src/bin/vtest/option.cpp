#include "option.h"
#include "suite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{
OptionSpec *first_spec = nullptr;
OptionSpec *last_spec = nullptr;

OptionSpec *find(const char *key, size_t length)
{
    OptionSpec *found = nullptr;
    for (OptionSpec *s = first_spec; s; s = s->next)
        if (strlen(s->key) == length && !strncmp(s->key, key, length))
            found = s;
    return found;
}

bool word_in(const char *list, const char *word)
{
    bool found = false;
    size_t length = strlen(word);
    for (const char *p = list; *p;) {
        size_t n = strcspn(p, " ");
        if (n == length && !strncmp(p, word, n))
            found = true;
        p += n;
        while (*p == ' ')
            p++;
    }
    return found;
}

/* the reason a value is refused, or null */
const char *refusal(const OptionSpec &spec, const char *value)
{
    if (spec.choices) {
        if (!word_in(spec.choices, value))
            return text_format("%s takes one of: %s (not '%s')", spec.key,
                               spec.choices, value);
        return nullptr;
    }
    if (spec.is_text)
        return nullptr;
    char *end = nullptr;
    long long number = strtoll(value, &end, 10);
    if (end == value || *end)
        return text_format("%s takes an integer (not '%s')", spec.key, value);
    if (number < spec.minimum || number > spec.maximum)
        return text_format("%s takes %lld to %lld (not %lld)", spec.key,
                           spec.minimum, spec.maximum, number);
    return nullptr;
}
} // namespace

OptionRegistration::OptionRegistration(OptionSpec *spec)
{
    if (last_spec)
        last_spec->next = spec;
    else
        first_spec = spec;
    last_spec = spec;
}

const OptionSpec *option_first()
{
    return first_spec;
}

const char *option_set(const char *assignment)
{
    const char *equals = strchr(assignment, '=');
    if (!equals)
        return text_format("--set takes KEY=VALUE (not '%s')", assignment);
    OptionSpec *spec =
        find(assignment, static_cast<size_t>(equals - assignment));
    if (!spec)
        return text_format("no option '%.*s' (vtest --help lists them)",
                           static_cast<int>(equals - assignment), assignment);
    if (const char *why = refusal(*spec, equals + 1))
        return why;
    spec->value = text_dup(equals + 1);
    return nullptr;
}

const char *option_text(const char *key)
{
    OptionSpec *spec = find(key, strlen(key));
    if (!spec)
        return "";
    if (spec->value)
        return spec->value;
    return spec->initial;
}

long long option_int(const char *key)
{
    return atoll(option_text(key));
}

bool options_apply(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--set"))
            continue;
        if (const char *why = option_set(argv[i + 1])) {
            fprintf(stderr, "vtest: %s\n", why);
            return false;
        }
        i++;
    }
    return true;
}

namespace
{
OptionSpec tail_lines = {
    .key = "report.tail-lines",
    .about = "lines of a failed suite's log the session report shows",
    .minimum = 1,
    .maximum = 200,
    .initial = "12"};
OptionRegistration tail_lines_registration(&tail_lines);
OptionSpec timeout_scale = {
    .key = "case.timeout-scale",
    .about = "a test's own time limit (vcc-timeout) is multiplied by it, for "
             "a slow build of vcc",
    .minimum = 1,
    .maximum = 1000,
    .initial = "1"};
OptionRegistration timeout_scale_registration(&timeout_scale);
OptionSpec regions_checked = {
    .key = "regions.check",
    .about = "1: check the memory one compile hands to the next, and fill "
             "what it may not read with 0xa5",
    .maximum = 1,
    .initial = "0"};
OptionRegistration regions_checked_registration(&regions_checked);
} // namespace

} // namespace vtest_suite
