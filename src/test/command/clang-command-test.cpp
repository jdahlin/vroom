/*
 * clang-command-test.cpp: clang's command line (src/command/clang.cpp): what
 * each kind of option does to the invocation, what depends on several words,
 * and what is refused, in clang's words; and GNU ld's, alone and behind -Wl,.
 * Expectations are clang 23's.
 * Exit status 0: all hold.  The test clang-command.
 */
#include <initializer_list>
#include <stdio.h>
#include <string_view>

#include "command/clang.h"
#include "command/gnu-linker.h"
#include "common/vector.h"

namespace
{

int failures = 0;

void check(bool holds, const char *what)
{
    if (holds)
        return;
    fprintf(stderr, "clang-command-test: failed: %s\n", what);
    failures++;
}

using Words = std::initializer_list<std::string_view>;
constexpr command::EnvironmentVariable no_environment = {};

command::ParsedCommand
parse(Words words, std::string_view program = "clang",
      const command::EnvironmentVariable &variable = no_environment)
{
    common::Owned<common::vector<std::string_view>> line;
    line.push_back(program);
    for (const std::string_view word : words)
        line.push_back(word);
    return command::clang::parse({.words = line,
                                  .environment = {&variable, &variable + 1},
                                  .directory = "/work",
                                  .default_target = "x86_64-linux-gnu",
                                  .resource_directory = "/vroom",
                                  .now = 7});
}

/* the one message is an error that says `message` */
void refuses(Words words, std::string_view message)
{
    const command::ParsedCommand parsed = parse(words);
    const auto &all = parsed.diagnostics.all();
    if (parsed.status == vroom::Status::Failed && !parsed.invocation &&
        all.size() == 1 && all[0].message == message)
        return;
    fprintf(stderr, "clang-command-test: failed: not refused with: %.*s\n",
            static_cast<int>(message.size()), message.data());
    for (const vroom::Diagnostic &one : all)
        fprintf(stderr, "  said: %.*s\n", static_cast<int>(one.message.size()),
                one.message.data());
    failures++;
}

const vroom::SourceInput *source(const command::ParsedCommand &parsed,
                                 uint32_t index)
{
    static const vroom::SourceInput none;
    if (parsed.invocation && index < parsed.invocation->inputs.size())
        if (const auto *found = std::get_if<vroom::SourceInput>(
                &parsed.invocation->inputs[index]))
            return found;
    check(false, "a source is where it should be");
    return &none;
}

void codegen()
{
    const command::ParsedCommand parsed =
        parse({"-c", "-O2", "-O3", "-fwrapv", "-fno-pic", "-fvisibility=hidden",
               "-fomit-frame-pointer", "-fno-unwind-tables", "-g", "a.c"});
    check(parsed.invocation.has_value(), "options of code generation");
    if (!parsed.invocation)
        return;
    const vroom::CodegenRequest &request = parsed.invocation->codegen;
    check(request.level == vroom::OptimizationLevel::O3, "the last -O holds");
    check(request.signed_overflow == vroom::SignedOverflow::Wraps, "-fwrapv");
    check(request.relocation == vroom::Relocation::Static, "-fno-pic");
    check(request.visibility == vroom::Visibility::Hidden, "-fvisibility=");
    check(request.frame_pointer == false, "-fomit-frame-pointer");
    check(request.unwind_tables == false, "-fno-unwind-tables");
    check(request.debug == vroom::DebugInfo::Full, "-g");

    const command::ParsedCommand silent = parse({"-c", "a.c"});
    check(silent.invocation && !silent.invocation->codegen.relocation &&
              !silent.invocation->codegen.signed_overflow,
          "what is not said stays unsaid");
}

void languages()
{
    const command::ParsedCommand parsed =
        parse({"-c", "a.c", "b.cc", "-x", "c++", "c.c", "-x", "none", "d.S",
               "-fno-exceptions", "-fno-rtti"});
    check(std::holds_alternative<vroom::COptions>(source(parsed, 0)->language),
          ".c is C");
    const auto *cxx =
        std::get_if<vroom::CxxOptions>(&source(parsed, 1)->language);
    check(cxx && !cxx->exceptions && !cxx->rtti,
          "an option behind a source is for it too");
    check(
        std::holds_alternative<vroom::CxxOptions>(source(parsed, 2)->language),
        "-x holds for what is behind it");
    check(std::holds_alternative<vroom::AssemblerOptions>(
              source(parsed, 3)->language) &&
              !source(parsed, 3)->is_preprocessed,
          "-x none: by suffix again");

    const command::ParsedCommand plus = parse({"-c", "a.c"}, "/bin/clang++");
    check(std::holds_alternative<vroom::CxxOptions>(source(plus, 0)->language),
          "clang++ takes .c as C++");
    const command::ParsedCommand standard =
        parse({"-c", "-std=gnu++17", "a.cc"});
    cxx = std::get_if<vroom::CxxOptions>(&source(standard, 0)->language);
    check(cxx && cxx->standard == vroom::CxxStandard::Cxx17 &&
              cxx->gnu_extensions,
          "-std=gnu++17");
}

const vroom::CxxOptions &cxx_of(const command::ParsedCommand &parsed)
{
    static const vroom::CxxOptions none;
    const auto *cxx =
        std::get_if<vroom::CxxOptions>(&source(parsed, 0)->language);
    check(cxx, "the source is C++");
    return cxx ? *cxx : none;
}

void language_options()
{
    const command::ParsedCommand parsed = parse(
        {"-c", "a.cc", "-funsigned-char", "-fshort-wchar", "-trigraphs",
         "-fms-compatibility", "-fno-operator-names", "-fno-aligned-new",
         "-ftemplate-depth-5", "-fstrict-flex-arrays", "-fignore-exceptions"});
    const vroom::CxxOptions &cxx = cxx_of(parsed);
    check(cxx.family.signed_char == false && cxx.family.short_wchar == true &&
              cxx.family.trigraphs == true &&
              cxx.family.microsoft_compatibility == true &&
              !cxx.family.microsoft_extensions && !cxx.operator_names &&
              cxx.aligned_new == false && cxx.template_depth == 5 &&
              cxx.family.flexible_array_strictness == 3 &&
              cxx.handlers_ignored,
          "the options of C and C++");
    refuses({"-fstrict-flex-arrays=4", "-c", "a.c"},
            "invalid value '4' in '-fstrict-flex-arrays=4'");
    const command::ParsedCommand ansi = parse({"-c", "a.c", "-ansi"});
    const auto *c = std::get_if<vroom::COptions>(&source(ansi, 0)->language);
    check(c && c->standard == vroom::CStandard::C89 && !c->gnu_extensions,
          "-ansi");

    const vroom::Target arm = {.architecture = vroom::Architecture::A64};
    const vroom::Target windows = {.system = vroom::System::Windows,
                                   .abi = vroom::Abi::Microsoft};
    const auto on_arm = vroom::language_options_resolve(
        vroom::CxxOptions{}, vroom::CodegenRequest{}, arm);
    const auto on_windows = vroom::language_options_resolve(
        vroom::CxxOptions{}, vroom::CodegenRequest{}, windows);
    const auto *one = std::get_if<vroom::CxxOptions>(&on_arm);
    const auto *two = std::get_if<vroom::CxxOptions>(&on_windows);
    check(one && one->family.signed_char == false &&
              one->family.microsoft_extensions == false &&
              one->char8_type == true,
          "Linux on A64: char is unsigned");
    check(two && two->family.short_wchar == true &&
              two->family.microsoft_extensions == true &&
              two->family.declspec == true,
          "Windows: a short wchar_t, Microsoft's extensions");
}

void rust()
{
    const command::ParsedCommand parsed = parse(
        {"-c", "a.rs", "--edition=2018", "--crate-type", "lib",
         "-Cpanic=abort", "-Coverflow-checks", "-Zub-checks=no", "--cfg",
         "a=\"b\"", "--extern", "x=x.rs", "--extern-edition=x=2015", "--deny",
         "unused", "--cap-lints=warn"});
    const auto *rust =
        std::get_if<vroom::RustOptions>(&source(parsed, 0)->language);
    check(rust && rust->edition == vroom::RustEdition::Rust2018 &&
              rust->crate == vroom::RustCrate::Library && rust->panic_aborts &&
              rust->overflow_checks == true && rust->unsafe_checks == false &&
              !rust->debug_assertions && rust->conditions.size() == 1 &&
              rust->externals.size() == 2 && rust->externals[1].crate == "x" &&
              rust->externals[1].value == "2015" && rust->lints.size() == 2 &&
              rust->lints[1].level == vroom::RustLintLevel::Highest,
          "rustc's options");
    refuses({"-c", "a.rs", "--extern", "x"}, "invalid value 'x' in '--extern'");
    refuses({"-c", "a.rs", "--edition=2020"},
            "invalid value '2020' in '--edition=2020'");
}

void preprocessing()
{
    const command::ParsedCommand parsed =
        parse({"-E", "-dM", "-H", "a.c", "--embed-dir=d", "-Xclang",
               "-include-pch", "-Xclang", "h.pch", "-fno-validate-pch",
               "-fmacro-prefix-map=/work/=./", "-nobuiltininc",
               "-Wp,-DX=1,-UY"});
    check(parsed.invocation.has_value(), "the preprocessor's options");
    if (!parsed.invocation)
        return;
    const vroom::PreprocessorOptions &options = parsed.invocation->preprocessor;
    check(options.macro_listing == vroom::MacroListing::Only &&
              options.includes_listed && options.embed_directories.size() == 1,
          "-dM, -H and --embed-dir");
    check(options.precompiled.path == "h.pch" && !options.precompiled.validated,
          "-Xclang W is W");
    check(options.shown_prefixes.size() == 1 &&
              options.shown_prefixes[0].from == "/work/" &&
              options.shown_prefixes[0].to == "./",
          "-fmacro-prefix-map");
    check(!parsed.invocation->toolchain.compiler_includes, "-nobuiltininc");
    check(options.actions.size() == 2 && options.actions[0].text == "X=1",
          "-Wp,A,B is A and B");

    const command::ParsedCommand kernel =
        parse({"-c", "a.c", "-Wp,-MMD,d/.a.d", "-MQ", "a $x"});
    const vroom::OutputOptions &outputs = source(kernel, 0)->outputs;
    check(outputs.depfile == "d/.a.d" && !outputs.depfile_system_headers &&
              outputs.depfile_targets.size() == 1 &&
              outputs.depfile_targets[0] == "a\\ $$x",
          "-Wp,-MMD,FILE and -MQ");

    const command::ParsedCommand header = parse({"a.h", "-MD"});
    check(source(header, 0)->is_header &&
              source(header, 0)->outputs.main == "a.h.pch" &&
              source(header, 0)->outputs.depfile == "a.d",
          "a header by itself is precompiled");
    check(source(parse({"-x", "c++-header", "a.h", "-o", "y"}), 0)
                  ->outputs.main == "y",
          "... to -o's name");
    refuses({"a.h", "a.c", "-o", "x"},
            "cannot specify -o when generating multiple output files");
    refuses({"-CC", "-E", "a.c"}, "the compiler does not support '-CC'");
    refuses({"-Wa,--foo", "-c", "a.s"},
            "unsupported argument '--foo' to option '-Wa,'");
}

void outputs()
{
    check(source(parse({"-c", "d/a.c"}), 0)->outputs.main == "a.o",
          "-c: the source's name, here");
    check(source(parse({"-c", "-S", "a.c"}), 0)->outputs.main == "a.s",
          "-S stops before -c");
    check(source(parse({"-E", "a.c"}), 0)->outputs.main.empty(),
          "-E: no file");

    const command::ParsedCommand named =
        parse({"-MMD", "-c", "a.c", "-o", "o/a.o"});
    const vroom::OutputOptions &one = source(named, 0)->outputs;
    check(one.main == "o/a.o" && one.depfile == "o/a.d" &&
              !one.depfile_system_headers && one.depfile_targets.size() == 1 &&
              one.depfile_targets[0] == "o/a.o",
          "-MMD: beside the output, for the output");
    const command::ParsedCommand given =
        parse({"-MD", "-MF", "x.d", "-MTt", "-c", "a.c"});
    const vroom::OutputOptions &two = source(given, 0)->outputs;
    check(two.depfile == "x.d" && two.depfile_targets.size() == 1 &&
              two.depfile_targets[0] == "t",
          "-MF and -MT");
    const command::ParsedCommand unused = parse({"-MT", "t", "-c", "a.c"});
    check(unused.status == vroom::Status::Ok &&
              unused.diagnostics.all().size() == 1,
          "-MT alone is a warning");
}

void link_order()
{
    using Kind = vroom::LinkInputKind;
    const command::ParsedCommand parsed =
        parse({"a.o", "-Wl,--start-group,-lx", "b.c", "-Wl,--end-group",
               "-Wl,--no-as-needed", "-ly", "-Wl,-soname,s", "-Wl,-rpath",
               "-Wl,/r", "-Xlinker", "--gc-sections", "-shared", "-o", "l.so"});
    check(parsed.invocation.has_value(), "a link");
    if (!parsed.invocation)
        return;
    const vroom::Invocation &invocation = *parsed.invocation;
    constexpr std::array expected = {Kind::File,     Kind::GroupBegin,
                                     Kind::Library,  Kind::Compiled,
                                     Kind::GroupEnd, Kind::AsNeededOff,
                                     Kind::Library};
    check(invocation.inputs.size() == expected.size(), "seven inputs");
    for (uint32_t i = 0; i < invocation.inputs.size() && i < expected.size();
         i++) {
        const auto *input =
            std::get_if<vroom::LinkInput>(&invocation.inputs[i]);
        check((input ? input->kind : Kind::Compiled) == expected[i],
              "link inputs keep their order");
    }
    const auto *elf =
        std::get_if<vroom::ElfLinkOptions>(&invocation.link.format);
    check(elf && elf->soname == "s", "a linker's value in the same -Wl");
    check(invocation.link.run_directories.size() == 1 &&
              invocation.link.run_directories[0] == "/r",
          "a linker's value in the next -Wl");
    check(invocation.link.collect_garbage, "-Xlinker");
    check(invocation.link.kind == vroom::LinkOutput::SharedLibrary &&
              invocation.link.output == "l.so",
          "-shared -o");
}

/* the same words mean the same to ld itself and behind -Wl, */
void linker_alone()
{
    constexpr std::array<std::string_view, 9> words = {
        "ld", "-shared", "--soname=s", "a.o", "-(", "-lx", "-)", "-rpath", "/r"};
    const command::ParsedCommand direct = command::parse(
        command::Dialect::GnuLinker,
        {.words = {words.data(), words.data() + words.size()},
         .directory = "/work",
         .default_target = "x86_64-linux-gnu"});
    const command::ParsedCommand passed =
        parse({"-shared", "-Wl,--soname=s", "a.o", "-Wl,-(", "-lx", "-Wl,-)",
               "-Wl,-rpath,/r"});
    check(direct.invocation && passed.invocation, "a link, twice");
    if (!direct.invocation || !passed.invocation)
        return;
    const vroom::Invocation &one = *direct.invocation;
    const vroom::Invocation &other = *passed.invocation;
    check(one.link.kind == vroom::LinkOutput::SharedLibrary &&
              other.link.kind == one.link.kind &&
              one.link.run_directories.size() == 1 &&
              other.link.run_directories.size() == 1,
          "ld and -Wl, agree on the link");
    check(one.inputs.size() == 4 && other.inputs.size() == 4,
          "ld and -Wl, agree on how many inputs");
    for (uint32_t i = 0; i < one.inputs.size() && i < other.inputs.size(); i++) {
        const auto *a = std::get_if<vroom::LinkInput>(&one.inputs[i]);
        const auto *b = std::get_if<vroom::LinkInput>(&other.inputs[i]);
        check(a && b && a->kind == b->kind && a->text == b->text,
              "ld and -Wl, agree on each input");
    }
    check(!one.toolchain.startup_files && !one.toolchain.default_libraries &&
              other.toolchain.startup_files,
          "clang adds startup files, ld does not");

    /* ld makes an executable where clang makes a PIE */
    constexpr std::array<std::string_view, 4> plain = {"ld", "a.o", "-m",
                                                       "aarch64linux"};
    const command::ParsedCommand arm = command::parse(
        command::Dialect::GnuLinker,
        {.words = {plain.data(), plain.data() + plain.size()},
         .default_target = "x86_64-linux-gnu"});
    check(arm.invocation &&
              arm.invocation->link.kind == vroom::LinkOutput::Executable &&
              arm.invocation->toolchain.target.architecture ==
                  vroom::Architecture::A64,
          "ld's own default, and -m");
    const command::ParsedCommand static_link =
        parse({"-static", "a.o", "-s", "-T", "x.ld", "-Lone", "-L", "two"});
    check(static_link.invocation &&
              static_link.invocation->link.kind ==
                  vroom::LinkOutput::StaticExecutable &&
              static_link.invocation->link.strip &&
              static_link.invocation->link.library_directories.size() == 2 &&
              static_link.invocation->link.library_directories[1] == "two",
          "what clang shares with ld is passed on");
}

void warnings()
{
    using vroom::WarningState;
    const command::ParsedCommand parsed =
        parse({"-c", "-Wall", "-Wno-unused", "-Werror", "-Werror=format",
               "-Wno-error=shadow", "-W", "a.c"});
    check(parsed.invocation &&
              parsed.invocation->diagnostics.warnings.size() == 6,
          "six choices of warnings");
    if (!parsed.invocation)
        return;
    const auto &all = parsed.invocation->diagnostics.warnings;
    check(all[0].group == "all" && all[0].state == WarningState::On, "-Wall");
    check(all[1].group == "unused" && all[1].state == WarningState::Off,
          "-Wno-unused");
    check(all[2].group.empty() && all[2].state == WarningState::Error,
          "-Werror");
    check(all[3].group == "format" && all[3].state == WarningState::Error,
          "-Werror=format");
    check(all[4].group == "shadow" && all[4].state == WarningState::NotError,
          "-Wno-error=shadow");
    check(all[5].group == "extra", "-W is -Wextra");
}

void surroundings()
{
    const command::EnvironmentVariable epoch = {.name = "SOURCE_DATE_EPOCH",
                                                .value = "42"};
    const command::ParsedCommand dated = parse({"-c", "a.c"}, "clang", epoch);
    check(dated.invocation && dated.invocation->time == 42 &&
              dated.invocation->directory == "/work" &&
              dated.invocation->toolchain.resource_directory == "/vroom",
          "SOURCE_DATE_EPOCH, the directory, vroom's headers");
    const command::ParsedCommand clock = parse({"-c", "a.c"});
    check(clock.invocation && clock.invocation->time == 7, "the clock");
    const command::EnvironmentVariable path = {.name = "CPATH",
                                               .value = "x::y"};
    const command::ParsedCommand searched =
        parse({"-Ifirst", "-c", "a.c"}, "clang", path);
    check(searched.invocation &&
              searched.invocation->preprocessor.directories.size() == 4 &&
              searched.invocation->preprocessor.directories[0].path ==
                  "first" &&
              searched.invocation->preprocessor.directories[2].path == ".",
          "CPATH is behind -I");

    const command::ParsedCommand windows =
        parse({"--target=x86_64-pc-windows-msvc", "a.c"});
    check(windows.invocation &&
              windows.invocation->toolchain.target.abi ==
                  vroom::Abi::Microsoft &&
              std::holds_alternative<vroom::PeLinkOptions>(
                  windows.invocation->link.format),
          "a Windows target");
}

void refusals()
{
    refuses({"-fbogus", "-c", "a.c"}, "unknown argument: '-fbogus'");
    refuses({"-fno-freestanding", "-c", "a.c"},
            "unknown argument: '-fno-freestanding'");
    refuses({"-fno-pic=2", "-c", "a.c"}, "unknown argument: '-fno-pic=2'");
    refuses({"-c", "a.c", "-o"},
            "argument to '-o' is missing (expected 1 value)");
    refuses({"-c", "a.c", "b.c", "-o", "x.o"},
            "cannot specify -o when generating multiple output files");
    refuses({"-std=", "-c", "a.c"},
            "argument to '-std=' is missing (expected 1 value)");
    refuses({"-fvisibility", "-c", "a.c"},
            "argument to '-fvisibility' is missing (expected 1 value)");
    refuses({"-fvisibilityhidden", "-c", "a.c"},
            "unknown argument: '-fvisibilityhidden'");
    refuses({"--nostdinc", "-c", "a.c"}, "unknown argument: '--nostdinc'");
    refuses({"-Wl,--bogus", "a.o"}, "unknown argument: '--bogus'");
    refuses({"a.o", "-shared", "-Wl,-rpath"},
            "argument to '-rpath' is missing (expected 1 value)");
    refuses({"-std=foo", "-c", "a.c"}, "invalid value 'foo' in '-std=foo'");
    refuses({"-std=c++20", "-c", "a.c"},
            "invalid argument '-std=c++20' not allowed with 'C'");
    refuses({"-x", "foo", "-c", "a.c"}, "language not recognized: 'foo'");
    refuses({"-ferror-limit=x", "-c", "a.c"},
            "invalid value 'x' in '-ferror-limit=x'");
    refuses({"--target=arm64-apple-macos14", "-Wl,-soname,x", "a.o"},
            "unsupported linker option for this target: it is for ELF files");
    refuses({}, "no input files");
}

void questions()
{
    const command::ParsedCommand version = parse({"--version"});
    check(version.status == vroom::Status::Ok && !version.invocation &&
              version.question == command::Question::Version,
          "--version needs no input");
    for (const std::string_view word :
         {"-print-resource-dir", "--print-resource-dir"})
        check(parse({word}).question == command::Question::ResourceDirectory,
              "one dash or two, by one row");
    check(parse({"-stdlib=", "-c", "a.c"}).status == vroom::Status::Ok,
          "clang takes an empty -stdlib=");
    check(parse({"-march=", "-c", "a.c"}).status == vroom::Status::Ok,
          "clang takes an empty -march=");
    const command::ParsedCommand jobs = parse({"-###", "-c", "a.c"});
    check(jobs.print_jobs && !jobs.run_jobs && jobs.invocation, "-###");

    common::Buffer help = {};
    command::clang::help_print(help);
    const std::string_view text = {help.p, help.n};
    check(text.find("-fvisibility=KIND") != text.npos &&
              text.find(": default, hidden, internal, protected") != text.npos,
          "--help lists a value's names from their table");
    common::buffer_release(&help);
}

} // namespace

int main()
{
    codegen();
    languages();
    language_options();
    rust();
    preprocessing();
    outputs();
    link_order();
    linker_alone();
    warnings();
    surroundings();
    refusals();
    questions();
    return failures != 0;
}
