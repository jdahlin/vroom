/* module-units.cpp: C++20's modules between compiles (module-units.h) */
#include "module-units.h"

#include <array>
#include <stdio.h>

#include "common/json.h"
#include "common/buffer.h"
#include "frontend/cplusplus/module-file.h"
#include "predefined-macros.h"

namespace vroom
{

static void bytes_give(common::Buffer &from, List<uint8_t> &to)
{
    const void *bytes = from.p;
    const auto *begin = static_cast<const uint8_t *>(bytes);
    to.append_range(common::VspanRange<const uint8_t>(begin, begin + from.n));
    common::buffer_release(&from);
}

/* ---- the module file ---- */

Status module_file_open(CompileJob &job, SourceText &source,
                        Diagnostics &diagnostics)
{
    const auto file = cplusplus::module_file_read({source.text, source.size});
    auto *cxx = std::get_if<CxxOptions>(&job.source.language);
    if (!file || !cxx)
        return refuse(diagnostics, Status::Failed, "module-file",
                      {"'", job.source.path, "' is no module file of vroom's"});
    source = {.text = file->text.data(), .size = file->text.size()};
    cxx->gnu_extensions = file->options.gnu;
    cxx->standard = CxxStandard::Cxx20;
    if (file->options.edition == 23)
        cxx->standard = CxxStandard::Cxx23;
    else if (file->options.edition == 26)
        cxx->standard = CxxStandard::Cxx26;
    job.source.is_preprocessed = true;
    return Status::Ok;
}

bool module_file_write(const CompileJob &job, std::string_view text,
                       List<uint8_t> &to)
{
    const auto &cxx = *std::get_if<CxxOptions>(&job.source.language);
    const PrecompiledHeader &header = job.preprocessor.precompiled;
    const bool precompiled = !header.path.empty() && !header.replaced;
    common::Buffer file = {};
    const bool is_module = cplusplus::module_file_make(
        {.edition = cxx_standard_number(cxx.standard),
         .gnu = cxx.gnu_extensions},
        text, precompiled, file);
    bytes_give(file, to);
    return is_module;
}

/* ---- the scan ---- */

namespace
{
struct ModuleNames {
    Storage storage;
    std::string_view own; /* with its partition */
    bool is_exported = false;
    List<std::string_view> required;

    void require(std::string_view name)
    {
        for (const std::string_view known : required)
            if (known == name)
                return;
        required.push_back(name);
    }
};
} // namespace

static void names_read(std::string_view text, ModuleNames &names)
{
    common::Buffer name = {};
    cplusplus::ModuleLine line{};
    while (cplusplus::module_line_next(text, line, name)) {
        const std::string_view named =
            names.storage.text_copy({name.p, name.n});
        if (line.kind == cplusplus::ModuleLineKind::Module) {
            names.own = named;
            names.is_exported = line.exported;
        } else if (named.starts_with(':')) {
            /* [module.import]/3: a partition of the unit's own module */
            std::string_view module = names.own;
            if (const size_t colon = module.find(':'); colon != module.npos)
                module.remove_suffix(module.size() - colon);
            names.require(names.storage.text_join({module, named}));
        } else {
            names.require(named);
        }
    }
    common::buffer_release(&name);
}

void module_dependencies_write(const CompileJob &job, std::string_view text,
                               List<uint8_t> &to)
{
    ModuleNames names;
    names_read(text, names);
    const bool provides = names.is_exported || names.own.contains(':');
    /* [module.unit]/8: an implementation unit imports its interface */
    if (!names.own.empty() && !provides)
        names.require(names.own);

    common::Buffer out = {};
    common::buffer_append(&out, "{\n  \"revision\": 0,\n  \"rules\": [\n    {\n"
                                "      \"primary-output\": ");
    common::json_string_append(out, job.source.outputs.main);
    if (provides) {
        common::buffer_append(&out, ",\n      \"provides\": [\n        {\n"
                                    "          \"is-interface\": ");
        common::buffer_append(&out, names.is_exported ? "true" : "false");
        common::buffer_append(&out, ",\n          \"logical-name\": ");
        common::json_string_append(out, names.own);
        common::buffer_append(&out, ",\n          \"source-path\": ");
        common::json_string_append(out, job.source.path);
        common::buffer_append(&out, "\n        }\n      ]");
    }
    std::string_view before = ",\n      \"requires\": [\n";
    for (const std::string_view name : names.required) {
        common::buffer_append(&out, before);
        common::buffer_append(&out, "        {\n          \"logical-name\": ");
        common::json_string_append(out, name);
        common::buffer_append(&out, "\n        }");
        before = ",\n";
    }
    if (!names.required.empty())
        common::buffer_append(&out, "\n      ]");
    common::buffer_append(&out, "\n    }\n  ],\n  \"version\": 1\n}\n");
    bytes_give(out, to);
}

} // namespace vroom
