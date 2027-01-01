/*
 * clang-developer.h: the options that are vroom's own and for its developers.
 *
 * Two tables, looked in when clang's have no such option: the -f ones and the
 * others.  --help-hidden shows them.  How to add a row is said in
 * clang-options.h.
 * Boundary: they write to vroom::InspectionOptions and to nothing a user's
 * option does.  Included by clang.cpp alone.
 */
#ifndef VCC_COMMAND_CLANG_DEVELOPER_H
#define VCC_COMMAND_CLANG_DEVELOPER_H

#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::CxxInspection;
using vroom::InspectionOptions;
using vroom::TokenInspection;
using vroom::VirInspection;

static void cxx_outputs(Reading &reading, const Argument &argument)
{
    if (argument.value == "help")
        reading.question = Question::CxxInspectionHelp;
    reading.cxx_inspection().outputs = argument.value;
}

static constexpr std::array compare_mergings = {
    ValueName{"select", vroom::CompareMerging::Select},
    ValueName{"all", vroom::CompareMerging::All},
    ValueName{"none", vroom::CompareMerging::None}};

static void probes(Reading &reading, const Argument &argument)
{
    if (!address_parse(argument.value, reading.vir().probes))
        reading.value_refuse(argument);
}

static void threads(Reading &reading, const Argument &argument)
{
    if (!number_parse(argument.value, reading.command.threads))
        reading.value_refuse(argument);
}

static void library_image(Reading &reading, const Argument &argument)
{
    reading.command.image_directory =
        reading.command.storage.text_copy(argument.value);
}

static void no_library_image(Reading &reading, const Argument & /*argument*/)
{
    reading.command.image_directory = "";
}

static void library_image_missed(Reading &reading,
                                 const Argument & /*argument*/)
{
    reading.command.is_image_missed = true;
}
static void library_image_told(Reading &reading, const Argument & /*argument*/)
{
    reading.command.is_image_told = true;
}

static void show_time(Reading &reading, const Argument & /*argument*/)
{
    reading.command.show_time = true;
}

/* these look at the source and make no code */
template <auto Field>
static void check_only(Reading &reading, const Argument & /*argument*/)
{
    reading.inspection().*Field = true;
    reading.action = std::min(reading.action, vroom::Action::Check);
}

/* ... and these stop before a front end has the tokens */
static void tokens_compare(Reading &reading, const Argument &argument)
{
    reading.tokens().compared = argument.value;
    reading.action = vroom::Action::Preprocess;
}
template <auto Field>
static void tokens_only(Reading &reading, const Argument & /*argument*/)
{
    reading.tokens().*Field = true;
    reading.action = vroom::Action::Preprocess;
}

static constexpr OptionTable developer_features(
    "-f",
    std::to_array<Option<Reading>>({
        /* the C++ front end */
        Row::equals("cxx-dump", cxx_outputs, "WHAT,...",
                    "Show what the C++ front end made (help: a list)"),
        Row::flag("cxx-phase4-diagnostics-only",
                  set<&R::cxx_inspection,
                      &CxxInspection::only_lexical_diagnostics, true>,
                  "Report nothing of the analysis"),
        Row::flag(
            "cxx-debug-fallbacks",
            set<&R::cxx_inspection, &CxxInspection::parser_fallbacks, true>,
            "Report declarations the parser left as tokens"),
        Row::flag("cxx-analysis-statistics",
                  set<&R::cxx_inspection, &CxxInspection::statistics, true>,
                  "Count the analysis's records"),
        Row::flag("cxx-analysis-notes",
                  set<&R::cxx_inspection, &CxxInspection::notes, true>),
        Row::equals(
            "cxx-speculation-limit",
            number<&R::cxx_inspection, &CxxInspection::speculation_limit>, "N",
            "Let the parser try N ways of a declaration"),

        /* VIR (doc/OPTIMIZATION.md) */
        Row::toggle("vir-verify", toggle<&R::vir, &VirInspection::verified>,
                    "Verify VIR after each pass"),
        Row::toggle("vir-reread", toggle<&R::vir, &VirInspection::reread>,
                    "Make code of the unit written as bytes and read back"),
        Row::toggle("vir-check",
                    toggle<&R::vir, &VirInspection::allocation_checked>,
                    "Check the register allocation"),
        Row::toggle("vir-dump", toggle<&R::vir, &VirInspection::dumped>,
                    "Show VIR before and after the passes"),
        Row::equals("vir-dump-after",
                    text<&R::vir, &VirInspection::dumped_after>,
                    "PASS[@FUNCTION]", "Show VIR after PASS"),
        Row::toggle("vir-dump-only",
                    toggle<&R::vir, &VirInspection::stops_after_dump>,
                    "... and stop there"),
        Row::toggle("vir-report",
                    toggle<&R::vir, &VirInspection::functions_reported>,
                    "A line for each function"),
        Row::toggle("vir-vectorize-report",
                    toggle<&R::vir, &VirInspection::loops_reported>,
                    "A line for each loop the vectorizer looked at"),
        Row::toggle("vir-stats", toggle<&R::vir, &VirInspection::statistics>),
        Row::equals("vir-passes", text<&R::vir, &VirInspection::passes>, "SPEC",
                    "Choose, time or check passes"),
        Row::equals("vir-bisect-limit",
                    number<&R::vir, &VirInspection::pass_limit>, "N",
                    "Passes change the first N things of a function"),
        Row::equals("vir-bisect-function",
                    text<&R::vir, &VirInspection::limited_function>, "NAME",
                    "... of NAME alone"),
        Row::toggle("vir-bisect-print",
                    toggle<&R::vir, &VirInspection::limited_things_listed>),
        one_of<&R::vir, &VirInspection::compares, compare_mergings>(
            "vir-ccmp", "WHICH", "Compares that become conditional ones"),
        Row::equals("vir-probe", probes, "MASK",
                    "A nop after the allocator's edits of these kinds"),
        Row::toggle("vir-map", toggle<&R::vir, &VirInspection::edits_mapped>,
                    "Mark each of the allocator's edits"),
        Row::equals("vir-map-function",
                    text<&R::vir, &VirInspection::mapped_function>, "NAME",
                    "... in NAME alone"),

        /* the compile as a whole */
        Row::equals("std-image", library_image, "DIR",
                    "Keep vroom's C++ library analysed in DIR"),
        Row::flag("no-std-image", no_library_image, "Read it from its headers"),
        Row::flag("std-image-told", library_image_told,
                  "Say why a compile has no image"),
        Row::flag("std-image-missed", library_image_missed,
                  "(given by v++ to itself: there is none for this compile)"),
        Row::flag("vcc-time", show_time, "Show what the command took"),
        Row::equals("vcc-threads", threads, "N", "Let a job use N threads"),
        Row::equals("vcc-fail-walk",
                    text<&R::inspection, &InspectionOptions::failing_function>,
                    "NAME", "Run out of memory in function NAME"),
    }));

static constexpr OptionTable developer_options(
    "-", std::to_array<Option<Reading>>({
             Row::separate("cmp", tokens_compare, "FILE",
                           "Compare the tokens with FILE's")
                 .two_dashes(),
             Row::flag("vcc-tokhash", tokens_only<&TokenInspection::hashed>,
                       "Show a hash of the tokens")
                 .two_dashes(),
             Row::flag("vcc-tokcount", tokens_only<&TokenInspection::counted>,
                       "Count the tokens")
                 .two_dashes(),
             Row::flag("lint", check_only<&InspectionOptions::style_checked>,
                       "Check the source's names and style")
                 .two_dashes(),
             Row::flag("vcc-layout-checks",
                       check_only<&InspectionOptions::layouts_listed>,
                       "Show checks of each record's layout")
                 .two_dashes(),
         }));

} // namespace command::clang
#endif
