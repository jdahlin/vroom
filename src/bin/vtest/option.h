/*
 * Registered options (SEP-3 "Per-case options"): a suite or the runner declares a namespaced key before
 * collection, with its type, bounds and default; `--set KEY=VALUE` gives it a value.  An unknown key and a value
 * out of range are refused before anything runs, and `vtest --help` lists the keys.
 *
 *   static OptionSpec tail = {.key = "report.tail-lines", .about = "...", .minimum = 1, .maximum = 200,
 *                             .initial = "12"};
 *   static OptionRegistration tail_registration(&tail);
 *   ... option_int("report.tail-lines") ...
 */
#ifndef VTEST_OPTION_H
#define VTEST_OPTION_H

namespace vtest_suite
{

struct OptionSpec {
    const char *key = nullptr;
    const char *about = nullptr;
    long long minimum = 0; /* integers; a bool is 0 or 1 */
    long long maximum = 0;
    const char *choices =
        nullptr; /* a choice option: the words, separated by spaces (then no bounds) */
    bool is_text = false; /* any value */
    const char *initial = "";
    const char *value = nullptr; /* what --set gave */
    OptionSpec *next = nullptr;
};

struct OptionRegistration {
    explicit OptionRegistration(OptionSpec *spec);
};

const OptionSpec *option_first();
/* validate and keep KEY=VALUE: null when it is accepted, else the reason */
const char *option_set(const char *assignment);
long long option_int(const char *key);
const char *option_text(const char *key);
/* every `--set KEY=VALUE` of an argument vector, validated and kept; false with the reason printed */
bool options_apply(int argc, char **argv);

} // namespace vtest_suite

#endif
