/*
 * library-test.cpp: the parts of the library (src/vroom/) that are written:
 * planning, the defaults of code generation, diagnostics that own their text;
 * and that a stub gives Unimplemented with a message, never a silent success.
 * Exit status 0: all hold.  The test vroom-library.
 */
#include <stdio.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "vroom/executor.h"
#include "vroom/session.h"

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
            .text = {},
            .language = language,
            .outputs = {.main = object}};
}

/* a command that needs nothing of the system */
void alone(vroom::Invocation &invocation)
{
    invocation.toolchain.standard_includes = false;
    invocation.toolchain.startup_files = false;
    invocation.toolchain.default_libraries = false;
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
    vroom::Plan plan;
    vroom::Diagnostics diagnostics;
    check(vroom::plan_make(invocation, toolchain, plan, diagnostics) ==
              vroom::Status::Ok,
          "a command with sources and objects has a plan");
    check(plan.compiles.size() == 2 && plan.link.has_value(),
          "two compiles and a link");
    if (plan.compiles.size() != 2 || !plan.link || plan.link->inputs.size() != 4) {
        check(false, "four link inputs");
        return;
    }
    check(plan.compiles[0].action == vroom::Action::Object,
          "a link's compile makes an object");
    check(std::holds_alternative<vroom::CxxOptions>(
              plan.compiles[1].source.language),
          "each source keeps its language");
    const auto &inputs = plan.link->inputs;
    check(inputs[0].text == "first" && inputs[2].text == "between.o",
          "given link inputs stay in place");
    check(inputs[1].kind == vroom::LinkInputKind::Compiled &&
              inputs[1].compile == 0 &&
              inputs[3].kind == vroom::LinkInputKind::Compiled &&
              inputs[3].compile == 1,
          "a source's object stands where the source stood");
}

void plan_refuses()
{
    const vroom::Toolchain toolchain;
    {
        const vroom::Invocation nothing;
        vroom::Plan plan;
        vroom::Diagnostics diagnostics;
        check(vroom::plan_make(nothing, toolchain, plan, diagnostics) ==
                      vroom::Status::Failed &&
                  diagnostics.has_error(),
              "no input is an error");
    }
    vroom::Invocation invocation;
    invocation.action = vroom::Action::Object;
    invocation.inputs.push_back(source("a.c", "same.o", vroom::COptions{}));
    invocation.inputs.push_back(source("b.c", "same.o", vroom::COptions{}));
    vroom::Plan plan;
    vroom::Diagnostics diagnostics;
    check(vroom::plan_make(invocation, toolchain, plan, diagnostics) ==
                  vroom::Status::Failed &&
              diagnostics.has_error(),
          "two sources with one output are an error");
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
    check(options.relocation == vroom::Relocation::Static &&
              !options.unwind_tables,
          "Windows: neither");

    request.level = vroom::OptimizationLevel::O2;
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
    check(session.run(invocation, {.context = &reported,
                                   .compiled = count_compiled}) ==
                  vroom::Status::Unimplemented &&
              reported == 1,
          "a compile reaches the reporter, unimplemented");

    const vroom::LinkResult link = session.link({}, {});
    check(link.status == vroom::Status::Unimplemented &&
              link.diagnostics.has_error(),
          "a link is unimplemented");
    for (const command::Dialect dialect :
         {command::Dialect::Clang, command::Dialect::Msvc}) {
        const command::ParsedCommand parsed = command::parse(dialect, {});
        check(parsed.status == vroom::Status::Unimplemented &&
                  parsed.diagnostics.has_error() && !parsed.invocation,
              "a parser is unimplemented");
    }
    for (const vroom::Isolation isolation :
         {vroom::Isolation::SameProcess, vroom::Isolation::WorkerProcesses}) {
        vroom::Executor executor({.isolation = isolation, .session = {}});
        vroom::Diagnostics diagnostics;
        check(executor.submit({}, nullptr, nullptr, diagnostics) ==
                      vroom::Status::Unimplemented &&
                  !executor.wait_one(),
              "an executor queues nothing yet");
    }
}

} // namespace

int main()
{
    plan_keeps_input_order();
    plan_refuses();
    codegen_defaults();
    diagnostics_own_their_text();
    stubs_say_so();
    return failures != 0;
}
