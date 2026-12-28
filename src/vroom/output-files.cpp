/* output-files.cpp: writing a job's files (output-files.h). */
#include "output-files.h"

#include <array>
#include <atomic>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "common/vector.h"
#include "port/file.h"
#include "port/path.h"
#include "vroom/storage.h"

namespace vroom
{

/* where a file's bytes go until all of them are written */
struct Pending {
    const OutputFile *file = nullptr;
    const char *path = nullptr;
    const char *temporary = nullptr; /* null: written in place */
};

static Status refuse(const OutputFile &file, int error,
                     Diagnostics &diagnostics)
{
    Storage text;
    diagnostics.add({.severity = Severity::Error,
                     .id = "output-unwritable",
                     .message = text.text_join(
                         {"cannot write '", file.path,
                          "': ", std::string_view(strerror(error))})});
    return Status::SystemFailed;
}

/* false: errno says why */
static bool contents_write(const char *path, const OutputFile &file)
{
    const int handle = port::file_create(path, 0666);
    if (handle < 0)
        return false;
    const bool written = port::file_write_all(handle, file.contents.begin(),
                                              file.contents.size());
    const int error = errno;
    const bool closed = !port::file_close(handle);
    if (!written)
        errno = error;
    return written && closed;
}

static Pending pending_make(std::string_view directory, const OutputFile &file,
                            Storage &storage)
{
    static std::atomic<unsigned> sequence;
    Pending pending = {.file = &file};
    const std::string_view path = storage.text_copy(file.path);
    pending.path = path.data();
    if (!directory.empty() && !port::path_is_absolute(pending.path))
        pending.path = storage.text_join({directory, "/", path}).data();
    port::FileStat found{};
    if (!port::path_stat(pending.path, &found) &&
        !port::mode_is_regular(found.st_mode))
        return pending;
    std::array<char, 48> name{};
    snprintf(name.data(), name.size(), ".vroom%d.%u.tmp", port::process_id(),
             sequence.fetch_add(1));
    pending.temporary =
        storage.text_join({pending.path, std::string_view(name.data())}).data();
    return pending;
}

Status output_files_write(std::string_view directory,
                          common::VspanRange<const OutputFile> files,
                          Diagnostics &diagnostics)
{
    Storage storage;
    common::Owned<common::vector<Pending>> all;
    for (const OutputFile &file : files)
        all.push_back(pending_make(directory, file, storage));

    Status status = Status::Ok;
    for (const Pending &one : all)
        if (status == Status::Ok && one.temporary &&
            !contents_write(one.temporary, *one.file))
            status = refuse(*one.file, errno, diagnostics);
    for (const Pending &one : all)
        if (status == Status::Ok && !one.temporary &&
            !contents_write(one.path, *one.file))
            status = refuse(*one.file, errno, diagnostics);
    for (Pending &one : all) {
        if (!one.temporary)
            continue;
        if (status == Status::Ok && port::path_rename(one.temporary, one.path))
            status = refuse(*one.file, errno, diagnostics);
        else if (status == Status::Ok)
            one.temporary = nullptr;
    }
    if (status == Status::Ok)
        return status;
    for (const Pending &one : all)
        if (one.temporary)
            port::path_remove(one.temporary);
    return status;
}

} // namespace vroom
