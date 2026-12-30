/*
 * library-test.cpp: the parts of the library (src/vroom/) that are written:
 * planning, the defaults of code generation, diagnostics that own their text;
 * and that a stub gives Unimplemented with a message, never a silent success.
 * Exit status 0: all hold.  The test vroom-library.
 */
#include <array>
#include <stdio.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "port/process.h"
#include "vroom/executor.h"
#include "vroom/serialize.h"
#include "vroom/session.h"
#include "vroom/staged-link.h"

namespace
{

int failures = 0;

void check(bool holds, const char *what)
{
    if (holds)
        return;
    fprintf(stderr, "library-test: failed: %s\n", what);
    failures++;
}

vroom::SourceInput source(std::string_view path, std::string_view object,
                          const vroom::LanguageOptions &language)
{
    return {.path = path,
            .language = language,
            .outputs = {.main = object}};
}

/* a command that needs nothing of the system */
void alone(vroom::Invocation &invocation)
{
    invocation.runtime = {.startup_files = false,
                               .default_libraries = false};
}

/* v++ -lfirst a.c between.o b.cpp -o program -nostdlib */
void plan_keeps_input_order()
{
    vroom::Invocation invocation;
    alone(invocation);
    invocation.link.output = "program";
    invocation.inputs.push_back(vroom::LinkInput{
        .kind = vroom::LinkInputKind::Library, .text = "first"});
    invocation.inputs.push_back(source("a.c", "", vroom::COptions{}));
    invocation.inputs.push_back(vroom::LinkInput{
        .kind = vroom::LinkInputKind::File, .text = "between.o"});
    invocation.inputs.push_back(source("b.cpp", "", vroom::CxxOptions{}));

    const vroom::Toolchain toolchain;
    const vroom::Result<vroom::Plan> planned =
        vroom::plan_make(invocation, toolchain);
    const vroom::Plan &plan = planned.value;
    check(planned.status == vroom::Status::Ok,
          "a command with sources and objects has a plan");
    check(plan.compiles.size() == 2 && plan.link.has_value(),
          "two compiles and a link");
    if (plan.compiles.size() != 2 || !plan.link || plan.link->inputs.size() != 4) {
        check(false, "four link inputs");
        return;
    }
    check(plan.compiles[0].action == vroom::CompileAction::Object,
          "a link's compile makes an object");
    check(std::holds_alternative<vroom::CxxOptions>(
              plan.compiles[1].source.language),
          "each source keeps its language");
    const auto &inputs = plan.link->inputs;
    const auto *first = std::get_if<vroom::LinkInput>(&inputs[0]);
    const auto *between = std::get_if<vroom::LinkInput>(&inputs[2]);
    check(first && first->text == "first" && between &&
              between->text == "between.o",
          "given link inputs stay in place");
    const auto *a = std::get_if<vroom::CompiledInput>(&inputs[1]);
    const auto *b = std::get_if<vroom::CompiledInput>(&inputs[3]);
    check(a && a->compile == 0 && b && b->compile == 1,
          "a source's object stands where the source stood");
}

/* the command has no plan, and an error says why */
void refuses(const vroom::Invocation &invocation, const char *what)
{
    const vroom::Result<vroom::Plan> planned = vroom::plan_make(invocation, {});
    check(planned.status == vroom::Status::Failed &&
              planned.diagnostics.has_error() &&
              planned.value.compiles.empty() && !planned.value.link,
          what);
}

void plan_refuses()
{
    refuses({}, "no input is an error");

    vroom::Invocation two;
    two.action = vroom::Action::Object;
    two.inputs.push_back(source("a.c", "same.o", vroom::COptions{}));
    two.inputs.push_back(source("b.c", "same.o", vroom::COptions{}));
    refuses(two, "two sources with one output are an error");

    vroom::Invocation header;
    alone(header);
    header.link.output = "out";
    header.inputs.push_back(vroom::LinkInput{.text = "b.o"});
    header.inputs.push_back(vroom::SourceInput{.path = "a.h",
                                               .is_header = true,
                                               .language = vroom::COptions{},
                                               .outputs = {.main = "out"}});
    refuses(header, "a header and the link with one output are an error");

    vroom::Invocation tiny;
    tiny.action = vroom::Action::Object;
    tiny.inputs.push_back(source("a.c", "a.o", vroom::COptions{}));
    tiny.codegen.settings.code_model = vroom::CodeModel::Tiny;
    refuses(tiny, "x86-64 has no tiny code model, whoever asks");
    tiny.toolchain.target.architecture = vroom::Architecture::A64;
    check(vroom::plan_make(tiny, {}).status == vroom::Status::Ok,
          "A64 has one");
}

/* a prepared command is all that its jobs need: what made it is gone */
vroom::Result<vroom::PreparedCommand> prepare(vroom::Session &session)
{
    char name[] = "a.c", define[] = "N=1", directory[] = "/work";
    vroom::Invocation invocation;
    alone(invocation);
    vroom::Storage &storage = invocation.storage;
    const vroom::MacroAction macro = {.text = storage.text_copy(define)};
    invocation.directory = storage.text_copy(directory);
    invocation.preprocessor.actions =
        storage.array_copy<vroom::MacroAction>({&macro, &macro + 1});
    invocation.inputs.push_back(
        source(storage.text_copy(name), "", vroom::COptions{}));
    name[0] = define[0] = directory[1] = 'X';
    return session.prepare(std::move(invocation));
}

void prepared_commands_are_whole()
{
    vroom::Session session({});
    vroom::Result<vroom::PreparedCommand> first = prepare(session);
    check(first.status == vroom::Status::Ok &&
              first.value.plan.compiles.size() == 1,
          "a command is prepared");
    if (first.value.plan.compiles.empty())
        return;
    const vroom::CompileJob *job = &first.value.plan.compiles[0];
    const vroom::PreparedCommand moved = std::move(first.value);
    check(job == &moved.plan.compiles[0] && job->source.path == "a.c" &&
              job->place.directory == "/work" &&
              job->preprocessor.actions[0].text == "N=1",
          "its jobs stay valid when it is moved");
}

void toolchains_are_shared()
{
    vroom::Session session({});
    const vroom::Result<vroom::PreparedCommand> first = prepare(session);
    const vroom::Result<vroom::PreparedCommand> second = prepare(session);
    check(first.value.toolchain &&
              first.value.toolchain == second.value.toolchain,
          "commands that ask for one toolchain have one");
    vroom::Invocation other;
    alone(other);
    other.toolchain.sysroot = "/other";
    other.action = vroom::Action::Object;
    other.inputs.push_back(source("a.c", "a.o", vroom::COptions{}));
    const vroom::Result<vroom::PreparedCommand> third =
        session.prepare(std::move(other));
    check(third.value.toolchain &&
              third.value.toolchain != first.value.toolchain,
          "another sysroot is another toolchain");
    session.files_changed({});
    const vroom::Result<vroom::PreparedCommand> fourth = prepare(session);
    check(fourth.value.toolchain &&
              fourth.value.toolchain != first.value.toolchain &&
              first.value.toolchain->target.system == vroom::System::Linux,
          "after a change it is looked for again, and the old one stays");
}

/* a machine that has nothing */
void misses_what_is_used()
{
    vroom::Session session({.system = {.disk = false}});
    vroom::Invocation compile;
    compile.action = vroom::Action::Object;
    compile.inputs.push_back(source("a.c", "a.o", vroom::COptions{}));
    check(session.prepare(std::move(compile)).status == vroom::Status::Ok,
          "a compile does not miss what it does not include");
    vroom::Invocation link;
    link.inputs.push_back(vroom::LinkInput{.text = "a.o"});
    const vroom::Result<vroom::PreparedCommand> missing =
        session.prepare(std::move(link));
    check(missing.status == vroom::Status::Failed &&
              missing.diagnostics.has_error() &&
              missing.diagnostics.all()[0].message.contains(
                  "no GCC installation was found; looked in /usr/lib64/gcc"),
          "a link says what is missing, and where it was looked for");
}

void links_in_stages()
{
    vroom::Session session({});
    const vroom::PlannedLinkInput inputs[] = {
        vroom::CompiledInput{.compile = 0},
        vroom::LinkInput{.text = "x.o"},
        vroom::LinkInput{.kind = vroom::LinkInputKind::Library, .text = "m"},
        vroom::CompiledInput{.compile = 1}};
    vroom::LinkOptions options;
    options.output = "vroom-library-test.made"; /* (never made) */
    const vroom::LinkJob job = {.options = options,
                                .inputs = {inputs, inputs + 4}};
    vroom::Diagnostics diagnostics;
    vroom::StagedLink link(session, job);
    check(link.object_add(3, {.name = "b.o"}, diagnostics) ==
                  vroom::Status::Ok &&
              link.object_add(1, {.name = "x.o"}, diagnostics) ==
                  vroom::Status::Ok,
          "objects come in any order, also another command's");
    check(link.object_add(3, {}, diagnostics) == vroom::Status::Failed &&
              link.object_add(2, {}, diagnostics) == vroom::Status::Failed &&
              link.object_add(4, {}, diagnostics) == vroom::Status::Failed,
          "one twice, a library, and what is no input are refused");
    check(link.finish().status == vroom::Status::Failed,
          "a missing object is an error");
    check(link.object_add(0, {.name = "a.o"}, diagnostics) ==
              vroom::Status::Ok,
          "the last one can come later");
    const vroom::LinkResult whole = link.finish();
    check(whole.status == vroom::Status::Failed &&
              whole.diagnostics.has_error() &&
              whole.diagnostics.all()[0].id == "linker",
          "with all of them it reaches the linker (they are no objects)");
    vroom::StagedLink none(session, job);
    check(none.finish().status == vroom::Status::Failed,
          "without any object it does not");
}

void codegen_defaults()
{
    const vroom::Target linux_x64;
    const vroom::Target windows = {.system = vroom::System::Windows,
                                   .abi = vroom::Abi::Microsoft};
    vroom::CodegenRequest request;
    vroom::CodegenOptions options =
        vroom::codegen_options_resolve(request, linux_x64, vroom::COptions{});
    check(options.relocation ==
                  vroom::Relocation::PositionIndependentExecutable &&
              options.unwind_tables && options.frame_pointer,
          "Linux at O0: PIE, unwind tables, a frame pointer");
    options =
        vroom::codegen_options_resolve(request, windows, vroom::COptions{});
    check(options.relocation == vroom::Relocation::PositionIndependent &&
              options.unwind_tables && !options.frame_pointer &&
              options.signed_overflow == vroom::SignedOverflow::Wraps,
          "Windows: PIC, unwind tables, no frame pointer, overflow wraps");
    const vroom::Target mac = {.architecture = vroom::Architecture::A64,
                               .system = vroom::System::Darwin};
    options = vroom::codegen_options_resolve(
        {.relocation = vroom::Relocation::Static}, mac, vroom::COptions{});
    check(options.relocation == vroom::Relocation::PositionIndependent &&
              options.frame_pointer &&
              options.signed_overflow == vroom::SignedOverflow::Undefined,
          "macOS: PIC whatever was said, a frame pointer");
    const vroom::Target wasm = {.architecture = vroom::Architecture::Wasm32,
                                .system = vroom::System::Emscripten};
    options =
        vroom::codegen_options_resolve(request, wasm, vroom::CxxOptions{});
    check(options.relocation == vroom::Relocation::Static &&
              !options.unwind_tables && !options.frame_pointer,
          "WebAssembly: none of them");

    request.settings.level = vroom::OptimizationLevel::O2;
    request.relocation = vroom::Relocation::Static;
    request.unwind_tables = false;
    options =
        vroom::codegen_options_resolve(request, linux_x64, vroom::COptions{});
    check(options.relocation == vroom::Relocation::Static &&
              !options.unwind_tables && !options.frame_pointer,
          "what was said holds; O2 on x86-64 has no frame pointer");
    options =
        vroom::codegen_options_resolve(request, linux_x64, vroom::CxxOptions{});
    check(options.unwind_tables, "C++ exceptions need unwind tables");

    check(options.optimizations.has(vroom::Optimization::UnrollLoops) &&
              options.optimizations.has(vroom::Optimization::Inlining) &&
              options.math_errno && options.finite_loops,
          "O2: loops are unrolled");
    request.settings.level = vroom::OptimizationLevel::MinimumSize;
    request.optimizations_off.set(vroom::Optimization::InlineFunctions, true);
    request.settings.floating.reassociates = true;
    options =
        vroom::codegen_options_resolve(request, mac, vroom::CxxOptions{});
    check(!options.optimizations.has(vroom::Optimization::UnrollLoops) &&
              !options.optimizations.has(vroom::Optimization::Vectorize) &&
              !options.optimizations.has(vroom::Optimization::Inlining) &&
              options.optimizations.has(vroom::Optimization::SlpVectorize),
          "for size: neither unrolled nor vectorized; and what was said");
    check(!options.settings.floating.reassociates && !options.math_errno &&
              options.stack_protector == vroom::StackProtector::Basic,
          "signed zeros forbid another order; macOS's defaults");
}

void diagnostics_own_their_text()
{
    char message[] = "first";
    vroom::Diagnostics diagnostics;
    diagnostics.add({.severity = vroom::Severity::Warning,
                     .id = "id",
                     .message = message,
                     .location = {}});
    message[0] = 'X';
    const vroom::Diagnostics moved = std::move(diagnostics);
    check(moved.all().size() == 1 && moved.all()[0].message == "first",
          "a record's text is its own, also after a move");
    check(!moved.has_error(), "a warning is no error");
}

void diagnostics_keep_all()
{
    vroom::Diagnostics diagnostics;
    {
        char label[] = "label";
        char note_text[] = "note";
        const vroom::DiagnosticRange range = {.range = {}, .label = label};
        const vroom::Diagnostic note = {.severity = vroom::Severity::Note,
                                        .message = note_text};
        diagnostics.add({.message = "m",
                         .ranges = {&range, &range + 1},
                         .notes = {&note, &note + 1}});
        label[0] = note_text[0] = 'X';
    }
    const vroom::Diagnostic &kept = diagnostics.all()[0];
    check(kept.ranges.size() == 1 && kept.ranges[0].label == "label" &&
              kept.notes.size() == 1 && kept.notes[0].message == "note",
          "ranges and notes are the record's own");
}

/* a job as bytes, and back: all of it, or none */
void jobs_are_read_back()
{
    const std::array<std::string_view, 2> disabled = {"memcpy", ""};
    const std::array<vroom::WarningChoice, 1> warnings = {
        {{.group = "shadow", .state = vroom::WarningState::Error}}};
    vroom::CompileJob job;
    job.source.path = "a.cc";
    job.source.language = vroom::CxxOptions{.exceptions = false};
    job.codegen.settings.builtins_disabled = disabled;
    job.codegen.settings.frame_size_limit = 77;
    job.codegen.frame_pointer = false;
    job.diagnostics.warnings = warnings;
    common::Buffer bytes = {}, again = {};
    vroom::job_write(job, bytes);
    const std::string_view text(bytes.p, bytes.n);
    vroom::Storage storage;
    vroom::CompileJob read;
    check(vroom::job_read(text, storage, read), "a job is read back");
    vroom::job_write(read, again);
    check(text == std::string_view(again.p, again.n) &&
              read.codegen.settings.builtins_disabled.size() == 2 &&
              read.codegen.settings.frame_size_limit == 77 &&
              std::holds_alternative<vroom::CxxOptions>(read.source.language),
          "... and is the same");
    bool is_cut_read = false;
    for (size_t size = 0; size < text.size(); size++) {
        vroom::CompileJob cut;
        is_cut_read =
            vroom::job_read(text.substr(0, size), storage, cut) || is_cut_read;
    }
    check(!is_cut_read, "a job cut short is none");
    common::buffer_release(&bytes);
    common::buffer_release(&again);

    /* what lets code move between units: how it is made, not where */
    const uint64_t key = vroom::codegen_key(job);
    vroom::CompileJob other = job;
    other.source.path = "b.cc";
    other.place.directory = "/elsewhere";
    other.codegen.settings.debug.directory = "/elsewhere";
    check(vroom::codegen_key(other) == key, "a unit's place is not in the key");
    other.codegen.frame_pointer = true;
    check(vroom::codegen_key(other) != key, "its code generation is");
}

/* a field that changes the output changes the key; one that does not, not */
void keys()
{
    vroom::CompileJob job;
    job.source = source("a.cpp", "a.o", vroom::CxxOptions{});
    const uint64_t key = vroom::compile_job_key(job, "1");
    const uint64_t prefix = vroom::prefix_key(job, "1");
    check(vroom::compile_job_key(job, "2") != key, "the build is in the key");

    vroom::CompileJob other = job;
    other.source.outputs.main = "b.o";
    other.time = 1;
    check(vroom::compile_job_key(other, "1") == key,
          "the output's name is not in the key");
    other = job;
    other.source.path = "b.cpp";
    other.codegen.settings.debug.level = vroom::DebugInfo::Full;
    check(vroom::compile_job_key(other, "1") != key &&
              vroom::prefix_key(other, "1") == prefix,
          "another source with -g shares the prefix, not the result");
    other = job;
    other.place.directory = "/elsewhere";
    check(vroom::compile_job_key(other, "1") != key,
          "the directory is in the key");
    other = job;
    other.source.language = vroom::CxxOptions{.rtti = false};
    check(vroom::prefix_key(other, "1") != prefix,
          "the language's options are in the prefix's key");

    const vroom::MacroAction joined[] = {{.text = "ab"}, {.text = "c"}};
    const vroom::MacroAction split[] = {{.text = "a"}, {.text = "bc"}};
    other.preprocessor.actions = {joined, joined + 2};
    const uint64_t first = vroom::compile_job_key(other, "1");
    other.preprocessor.actions = {split, split + 2};
    check(vroom::compile_job_key(other, "1") != first,
          "where a string ends is in the key");
}

void files_given()
{
    const vroom::GivenFile given = {.path = "a.h", .content = "int a;"};
    vroom::Files files({.directory = "/", .given = {&given, &given + 1}, .disk = false});
    vroom::Diagnostics diagnostics;
    vroom::Status status = vroom::Status::Ok;
    const auto once = files.read("a.h", status, diagnostics);
    const auto again = files.read("a.h", status, diagnostics);
    check(once && *once == "int a;" && again && status == vroom::Status::Ok &&
              files.dependencies().read.size() == 1,
          "a given file is read, and remembered once");
}

void reads_the_disk()
{
    /* a file that is there on every system: this program */
    std::array<char, 4096> path{};
    port::process_executable(path.data(), path.size());
    const std::string_view program = path.data();
    vroom::Files files({.directory = "/"});
    vroom::Diagnostics diagnostics;
    vroom::Status status = vroom::Status::Ok;
    const auto content = files.read(program, status, diagnostics);
    check(content && content->size() > 1000 && files.exists(program),
          "a file is read from disk");
    check(!files.read("no/such/file", status, diagnostics) &&
              !files.exists("/no/such/file") && status == vroom::Status::Ok &&
              files.names("/no/such/directory").empty(),
          "one that is not there is no error");
    const auto names = files.names("/");
    bool sorted = !names.empty();
    for (uint32_t i = 1; i < names.size(); i++)
        sorted = sorted && names[i - 1] < names[i];
    check(sorted && files.exists(names[0]),
          "a directory's names are sorted, and relative to it");
    const vroom::Dependencies &seen = files.dependencies();
    check(seen.read.size() == 1 && seen.present.size() == 2 &&
              seen.absent.size() == 2 && seen.listed.size() == 2,
          "every question is remembered");

    const vroom::GivenFile given[] = {{.path = "/a/b/c.h"}, {.path = "/a/d"}};
    vroom::Files sealed({.given = {given, given + 2}, .disk = false});
    check(sealed.exists("/a/b") && sealed.names("/a").size() == 2 &&
              !sealed.exists("/a/b/c") && !sealed.exists(program),
          "given files have directories, and can be all there is");
}

void stops()
{
    vroom::Session session({});
    vroom::StopFlag stop;
    stop.request();
    check(session.compile({}, &stop).status == vroom::Status::Cancelled &&
              session.link({}, {}, &stop).status == vroom::Status::Cancelled &&
              session.archive({}, &stop).status == vroom::Status::Cancelled,
          "a job that is asked to stop is cancelled");
}

void count_compiled(void *context, const vroom::CompileJob & /*job*/,
                    const vroom::CompileResult &result)
{
    if (result.diagnostics.has_error())
        ++*static_cast<int *>(context);
}

void stubs_say_so()
{
    vroom::Session session({});
    vroom::Invocation invocation;
    alone(invocation);
    invocation.action = vroom::Action::Object;
    invocation.inputs.push_back(source("a.c", "a.o", vroom::COptions{}));
    int reported = 0;
    const vroom::Result<vroom::PreparedCommand> prepared =
        session.prepare(std::move(invocation));
    check(session.run(prepared.value, {.context = &reported,
                                       .compiled = count_compiled}) ==
                  vroom::Status::SystemFailed &&
              reported == 1,
          "a compile reaches the reporter, without its source");

    const vroom::LinkResult link = session.link({}, {});
    check(link.status == vroom::Status::Failed && link.diagnostics.has_error(),
          "a link of nothing is an error");
    const command::ParsedCommand parsed =
        command::parse(command::Dialect::Msvc, {});
    check(parsed.status == vroom::Status::Unimplemented &&
              parsed.diagnostics.has_error() && !parsed.invocation(),
          "cl's parser is unimplemented");
}

/* a command and its text go, and the toolchain that it found stays */
void toolchain_outlives_its_request()
{
    std::array<char, 10> places = {'/', 'g', 'i', 'v', 'e',
                                   'n', '-', 'o', 'n', 'e'};
    const std::string_view given(places.data(), places.size());
    vroom::Files files({.disk = false});
    const vroom::Result<vroom::Toolchain> msvc = vroom::toolchain_find(
        {.target = {.system = vroom::System::Windows,
                    .abi = vroom::Abi::Microsoft},
         .windows = {.visual_studios = {&given, &given + 1}}},
        files);
    const vroom::Result<vroom::Toolchain> gnu =
        vroom::toolchain_find({.gcc_directory = given}, files);
    places.fill('X');
    vroom::Storage storage;
    check(vroom::toolchain_missing(msvc.value,
                                   vroom::ToolchainPart::VisualStudio, storage)
              .contains("/given-one"),
          "a Visual Studio that was named");
    check(vroom::toolchain_missing(gnu.value,
                                   vroom::ToolchainPart::Gcc,
                                   storage)
              .contains("/given-one"),
          "a GCC that was named");
}

} // namespace

int main()
{
    plan_keeps_input_order();
    plan_refuses();
    prepared_commands_are_whole();
    toolchains_are_shared();
    toolchain_outlives_its_request();
    misses_what_is_used();
    links_in_stages();
    codegen_defaults();
    diagnostics_own_their_text();
    diagnostics_keep_all();
    jobs_are_read_back();
    keys();
    files_given();
    reads_the_disk();
    stops();
    stubs_say_so();
    return failures != 0;
}
