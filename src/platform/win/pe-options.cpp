#include <array>
#include <algorithm>

/* pe-options.cpp: the PE linker's GNU ld command line (see the comment below). */

namespace ld
{
/*
 * The command line: GNU ld's options as lld's MinGW driver (lld/MinGW)
 * accepts them, with its defaults for x86-64 (-m i386pep).  Long options take
 * one or two dashes, values after '=' or as the next argument.  Inputs and
 * -l libraries keep their order; the library search is the driver's
 * (lib<name>.dll.a, <name>.dll.a, lib<name>.a, <name>.lib, ... per -L
 * directory, the .dll.a forms only under -Bdynamic).
 */

struct PeInputArg {
    const char *path;
    bool whole_archive;
    bool
        search; /* MSVC mode: a library name, looked up once /LIBPATH is known */
    bool
        default_library; /* /DEFAULTLIB: on the command line: /NODEFAULTLIB applies */
};

static common::vector<PeInputArg> pe_inputs;
static common::vector<const char *> pe_search_dirs;
static const char *pe_sysroot;
static bool pe_msvc; /* the command line is link.exe's */
static common::vector<const char *>
    pe_msvc_lib_env; /* LIB's directories, after /LIBPATH's */
static const char *
    pe_machine_name; /* -m of a machine not linked for: every input conflicts with it */
static uint16_t
    pe_machine; /* the image's: -m, /machine:, else the first object's; 0 until known */

static bool pe_arm64()
{
    return pe_machine == ImageFileMachineArm64;
}

static const char *pe_machine_text()
{
    if (pe_machine_name)
        return pe_machine_name;
    if (pe_arm64())
        return "arm64";
    return "x64";
}

/* matches -NAME / --NAME exactly */
static bool pe_flag(const char *a, const char *name)
{
    if (a[0] != '-')
        return false;
    if (a[1] == '-') {
        a += 2;
    } else {
        a += 1;
    }
    return !strcmp(a, name);
}

/* -NAME=V, --NAME=V, -NAME V, --NAME V: the value, or NULL */
static const char *pe_value(int argc, char **argv, int *i, const char *name)
{
    const char *a = argv[*i];
    if (a[0] != '-')
        return nullptr;
    if (a[1] == '-') {
        a += 2;
    } else {
        a += 1;
    }
    size_t n = strlen(name);
    if (strncmp(a, name, n))
        return nullptr;
    if (a[n] == '=')
        return a + n + 1;
    if (a[n])
        return nullptr;
    if (*i + 1 >= argc) {
        pe_error("-%s: missing argument", name);
        return "";
    }
    return argv[++*i];
}

/* single-letter options: -oX or -o X */
static const char *pe_short(int argc, char **argv, int *i, char c)
{
    const char *a = argv[*i];
    if (a[0] != '-' || a[1] != c)
        return nullptr;
    if (a[2])
        return a + 2;
    if (*i + 1 >= argc) {
        pe_error("-%c: missing argument", c);
        return "";
    }
    return argv[++*i];
}

static bool pe_parse_u64(const char *s, uint64_t *v)
{
    if (!*s)
        return false;
    char *end = nullptr;
    errno = 0;
    unsigned long long x = strtoull(s, &end, 0);
    if (errno || *end)
        return false;
    *v = x;
    return true;
}

/* "R[,C]" */
static void pe_parse_reserve_commit(const char *opt, const char *s,
                                    uint64_t *reserve, uint64_t *commit)
{
    const char *comma = strchr(s, ',');
    size_t selected = 0;
    if (comma) {
        selected = static_cast<size_t>(comma - s);
    } else {
        selected = strlen(s);
    }
    char *a = pe_strndup(s, selected);
    if (!pe_parse_u64(a, reserve))
        pe_error("%s: invalid number: %s", opt, a);
    if (comma && !pe_parse_u64(comma + 1, commit))
        pe_error("%s: invalid number: %s", opt, comma + 1);
}

/* "MAJOR[.MINOR]" */
static void pe_parse_version(const char *opt, const char *s, uint16_t *major,
                             uint16_t *minor)
{
    const char *dot = strchr(s, '.');
    size_t selected = 0;
    if (dot) {
        selected = static_cast<size_t>(dot - s);
    } else {
        selected = strlen(s);
    }
    char *a = pe_strndup(s, selected);
    uint64_t v = 0;
    if (!pe_parse_u64(a, &v) || v > 0xffff)
        pe_error("%s: invalid number: %s", opt, a);
    else
        *major = static_cast<uint16_t>(v);
    if (dot) {
        if (!pe_parse_u64(dot + 1, &v) || v > 0xffff)
            pe_error("%s: invalid number: %s", opt, dot + 1);
        else
            *minor = static_cast<uint16_t>(v);
    } else
        *minor = 0;
}

static bool pe_file_exists(const char *p)
{
    if (ld::input_given(pe_host, p))
        return true;
    port::FileStat st{};
    if (port::path_stat_at(pe_dirfd, p, &st) == 0 &&
        port::mode_is_regular(st.st_mode))
        return true;
    ld::input_seen(pe_host, p, nullptr, 0);
    return false;
}

/* the machine of the first input that is an object, else x64 */
static uint16_t pe_inputs_machine()
{
    for (const PeInputArg &input : pe_inputs) {
        if (!input.path)
            continue;
        int fd = port::file_open_read_at(pe_dirfd, input.path);
        if (fd < 0)
            continue;
        std::array<uint8_t, 2> bytes{};
        const bool is_read = port::file_read_bytes(fd, bytes.data(), 2) == 2;
        port::file_close(fd);
        const uint16_t machine = common::vbytes_load_u16(bytes.data());
        if (is_read && (machine == ImageFileMachineAmd64 ||
                        machine == ImageFileMachineArm64))
            return machine;
    }
    return ImageFileMachineAmd64;
}

static const char *pe_path_join(const char *dir, const char *name)
{
    size_t n = strlen(dir);
    if (n && dir[n - 1] == '/')
        return pe_format("%s%s", dir, name);
    return pe_format("%s/%s", dir, name);
}

/* lld/MinGW searchLibrary */
static const char *pe_library_search(const char *name, bool bstatic)
{
    if (name[0] == ':') {
        for (auto &pe_search_dir : pe_search_dirs) {
            const char *p = pe_path_join(pe_search_dir, name + 1);
            if (pe_file_exists(p))
                return p;
        }
        pe_error("unable to find library -l%s", name);
        return nullptr;
    }
    for (auto &pe_search_dir : pe_search_dirs) {
        const char *dir = pe_search_dir, *p = nullptr;
        if (!bstatic) {
            if (pe_file_exists(
                    p = pe_path_join(dir, pe_format("lib%s.dll.a", name))))
                return p;
            if (pe_file_exists(
                    p = pe_path_join(dir, pe_format("%s.dll.a", name))))
                return p;
        }
        if (pe_file_exists(p = pe_path_join(dir, pe_format("lib%s.a", name))))
            return p;
        if (pe_file_exists(p = pe_path_join(dir, pe_format("%s.lib", name))))
            return p;
        if (!bstatic) {
            if (pe_file_exists(
                    p = pe_path_join(dir, pe_format("lib%s.lib", name))))
                return p;
            if (pe_file_exists(
                    p = pe_path_join(dir, pe_format("%s.a", name)))) {
                pe_warn("found library file %s for -l%s, which doesn't follow "
                        "the naming convention",
                        p, name);
                return p;
            }
        }
    }
    pe_error("unable to find library -l%s", name);
    return nullptr;
}

static void pe_input_add(const char *path, bool whole, bool search = false,
                         bool default_library = false)
{
    PeInputArg a = {.path = path,
                    .whole_archive = whole,
                    .search = search,
                    .default_library = default_library};
    pe_inputs.push_back(a);
}

static void pe_export_add(const ld::PeExport *e)
{
    cfg.exports.push_back(*e);
}

/* "NAME[,data]" or "NAME=OTHER[,data]" as in a .def file or -export: (lld parseExport) */
static void pe_export_parse(const char *spec, bool from_directive)
{
    ld::PeExport e = {.name = nullptr};
    e.from_directive = from_directive;
    const char *comma = strchr(spec, ',');
    size_t selected = 0;
    if (comma) {
        selected = static_cast<size_t>(comma - spec);
    } else {
        selected = strlen(spec);
    }
    char *name = pe_strndup(spec, selected);
    char *eq = strchr(name, '=');
    if (eq) {
        *eq = 0;
        e.name = name;
        e.symbol_name = eq + 1;
    } else
        e.name = e.symbol_name = name;
    while (comma) {
        const char *next = strchr(comma + 1, ',');
        size_t selected_2 = 0;
        if (next) {
            selected_2 = static_cast<size_t>(next - comma - 1);
        } else {
            selected_2 = strlen(comma + 1);
        }
        char *tok = pe_strndup(comma + 1, selected_2);
        for (char *c = tok; *c; c++)
            *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
        if (!strcmp(tok, "data"))
            e.data = true;
        else if (!strcmp(tok, "constant"))
            e.constant = true;
        else if (!strcmp(tok, "private"))
            e.private_ = true;
        else if (!strcmp(tok, "noname"))
            e.no_name = true;
        else if (tok[0] == '@') {
            uint64_t v = 0;
            if (pe_parse_u64(tok + 1, &v) && v && v < 0x10000)
                e.ordinal = static_cast<uint16_t>(v);
            else
                pe_error("invalid /export: %s", spec);
        } else
            pe_error("invalid /export: %s", spec);
        comma = next;
    }
    pe_export_add(&e);
}

/* a module-definition file named as an input (lld's -def:): LIBRARY and EXPORTS */
static void pe_def_file_read(const char *path)
{
    int fd = port::file_open_read_at(pe_dirfd, path);
    port::FileStat st{};
    if (fd < 0 || port::file_stat(fd, &st) < 0) {
        pe_error("could not open '%s': %s", path, strerror(errno));
        if (fd >= 0)
            port::file_close(fd);
        return;
    }
    auto size = static_cast<size_t>(std::max<int64_t>(st.st_size, 0));
    char *text = static_cast<char *>(pe_memory.allocate_zeroed(size + 1));
    ptrdiff_t got = port::file_read_bytes(fd, text, size);
    port::file_close(fd);
    ld::input_note(pe_host, pe_dirfd, path);
    got = std::max<ptrdiff_t>(got, 0);
    text[got] = 0;
    bool in_exports = false;
    for (char *line = text; line && *line;) {
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = 0;
        char *semi = strchr(line, ';');
        if (semi)
            *semi = 0;
        /* tokens: words, '=', '@N' */
        std::array<const char *, 16> tok;
        int nt = 0;
        for (char *p = line; *p && nt < 16;) {
            while (*p == ' ' || *p == '\t' || *p == '\r')
                p++;
            if (!*p)
                break;
            if (*p == '=') {
                tok[static_cast<size_t>(nt++)] = "=";
                p++;
                continue;
            }
            char *b = p;
            if (*p == '"') {
                b = ++p;
                while (*p && *p != '"')
                    p++;
            } else
                while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '=')
                    p++;
            char c = *p;
            tok[static_cast<size_t>(nt++)] =
                pe_strndup(b, static_cast<size_t>(p - b));
            if (c == '"')
                p++;
        }
        if (nl) {
            line = nl + 1;
        } else {
            line = nullptr;
        }
        if (!nt)
            continue;
        if (!strcasecmp(tok[0], "EXPORTS")) {
            in_exports = true;
            continue;
        }
        if (!strcasecmp(tok[0], "LIBRARY") || !strcasecmp(tok[0], "NAME") ||
            !strcasecmp(tok[0], "HEAPSIZE") ||
            !strcasecmp(tok[0], "STACKSIZE") ||
            !strcasecmp(tok[0], "VERSION") || !strcasecmp(tok[0], "SECTIONS") ||
            !strcasecmp(tok[0], "DESCRIPTION")) {
            in_exports = false;
            continue;
        }
        if (!in_exports) {
            pe_error("%s: unknown directive: %s", path, tok[0]);
            continue;
        }
        ld::PeExport e = {.name = nullptr};
        e.name = e.symbol_name = tok[0];
        int k = 1;
        if (k + 1 < nt && !strcmp(tok[static_cast<size_t>(k)], "=")) {
            e.symbol_name = tok[static_cast<size_t>(k + 1)];
            k += 2;
        }
        for (; k < nt; k++) {
            if (tok[static_cast<size_t>(k)][0] == '@') {
                uint64_t v = 0;
                if (pe_parse_u64(tok[static_cast<size_t>(k)] + 1, &v) && v &&
                    v < 0x10000)
                    e.ordinal = static_cast<uint16_t>(v);
                else
                    pe_error("%s: invalid ordinal: %s", path,
                             tok[static_cast<size_t>(k)]);
            } else if (!strcasecmp(tok[static_cast<size_t>(k)], "NONAME"))
                e.no_name = true;
            else if (!strcasecmp(tok[static_cast<size_t>(k)], "DATA"))
                e.data = true;
            else if (!strcasecmp(tok[static_cast<size_t>(k)], "CONSTANT"))
                e.constant = true;
            else if (!strcasecmp(tok[static_cast<size_t>(k)], "PRIVATE"))
                e.private_ = true;
            else
                pe_error("%s: invalid export attribute: %s", path,
                         tok[static_cast<size_t>(k)]);
        }
        if (strchr(e.symbol_name, '.') && e.symbol_name != e.name)
            e.forward_to = e.symbol_name; /* NAME = DLL.FUNC */
        pe_export_add(&e);
    }
}

static const char *pe_with_sysroot(const char *p)
{
    if (p[0] == '=' && pe_sysroot)
        return pe_format("%s%s", pe_sysroot, p + 1);
    return p;
}

/* options lld's MinGW driver accepts and ignores */
static constexpr auto pe_ignored_flags = std::to_array<const char *>({
    "start-group",
    "end-group",
    "(",
    ")",
    "no-undefined",
    "enable-auto-image-base",
    "disable-auto-image-base",
    "nxcompat",
    "no-keep-memory",
    "as-needed",
    "no-as-needed",
    "sort-common",
    "no-seh",
    "disable-no-seh",
    "no-copy-dt-needed-entries",
    "eh-frame-hdr",
    "enable-stdcall-fixup",
    "disable-stdcall-fixup",
    "no-relax",
    "relax",
    "warn-common",
    "no-warn-mismatch",
    "enable-long-section-names",
    "disable-long-section-names",
    "full-shutdown",
    "no-allow-shlib-undefined",
    "pic-executable",
    nullptr,
});
static constexpr auto pe_ignored_values = std::to_array<const char *>({
    "plugin",
    "plugin-opt",
    "threads",
    "error-limit",
    "O",
    "mllvm",
    "lto-O",
    "lto-CGO",
    "thinlto-cache-dir",
    "exclude-modules-for-implib",
    "sort-section",
    "hash-style",
    "dependent-load-flag",
    nullptr,
});

static bool pe_subsystem_parse(const char *s)
{
    const char *colon = strchr(s, ':');
    size_t selected = 0;
    if (colon) {
        selected = static_cast<size_t>(colon - s);
    } else {
        selected = strlen(s);
    }
    char *n = pe_strndup(s, selected);
    struct Row {
        const char *name;
        uint16_t v;
    };
    static const auto tab = std::to_array<Row>({
        {.name = "windows", .v = ImageSubsystemWindowsGui},
        {.name = "console", .v = ImageSubsystemWindowsCui},
        {.name = "native", .v = ImageSubsystemNative},
        {.name = "posix", .v = ImageSubsystemPosixCui},
        {.name = "wince", .v = ImageSubsystemWindowsCeGui},
        {.name = "efi_application", .v = ImageSubsystemEfiApplication},
        {.name = "efi_boot_service_driver",
         .v = ImageSubsystemEfiBootServiceDriver},
        {.name = "efi_rom", .v = ImageSubsystemEfiRom},
        {.name = "efi_runtime_driver", .v = ImageSubsystemEfiRuntimeDriver},
        {.name = "boot_application", .v = ImageSubsystemWindowsBootApplication},
        {.name = "xbox", .v = ImageSubsystemXbox},
    });
    for (char *c = n; *c; c++)
        *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
    for (auto i : tab)
        if (!strcmp(n, i.name)) {
            cfg.subsystem = i.v;
            if (colon) {
                pe_parse_version("--subsystem", colon + 1, &cfg.major_subsystem,
                                 &cfg.minor_subsystem);
                cfg.subsystem_version_set = true;
                cfg.major_os = cfg.major_subsystem;
                cfg.minor_os = cfg.minor_subsystem;
            }
            return true;
        }
    pe_error("unknown subsystem: %s", n);
    return false;
}

/* the options that set one bool of cfg */
struct BoolOption {
    const char *name;
    bool *field;
    bool value;
};
static const auto pe_bool_options = std::to_array<BoolOption>({
    {.name = "gc-sections", .field = &cfg.gc, .value = true},
    {.name = "no-gc-sections", .field = &cfg.gc, .value = false},
    {.name = "verbose", .field = &cfg.verbose, .value = true},
    {.name = "dynamicbase", .field = &cfg.dynamic_base, .value = true},
    {.name = "disable-dynamicbase", .field = &cfg.dynamic_base, .value = false},
    {.name = "no-dynamicbase", .field = &cfg.dynamic_base, .value = false},
    {.name = "high-entropy-va", .field = &cfg.high_entropy_va, .value = true},
    {.name = "disable-high-entropy-va",
     .field = &cfg.high_entropy_va,
     .value = false},
    {.name = "disable-nxcompat", .field = &cfg.nx_compat, .value = false},
    {.name = "tsaware", .field = &cfg.ts_aware, .value = true},
    {.name = "disable-tsaware", .field = &cfg.ts_aware, .value = false},
    {.name = "large-address-aware",
     .field = &cfg.large_address_aware,
     .value = true},
    {.name = "appcontainer", .field = &cfg.appcontainer, .value = true},
    {.name = "disable-appcontainer",
     .field = &cfg.appcontainer,
     .value = false},
    {.name = "disable-reloc-section",
     .field = &cfg.relocatable,
     .value = false},
    {.name = "enable-reloc-section", .field = &cfg.relocatable, .value = true},
    {.name = "insert-timestamp", .field = &cfg.insert_timestamp, .value = true},
    {.name = "no-insert-timestamp",
     .field = &cfg.insert_timestamp,
     .value = false},
    {.name = "enable-auto-import", .field = &cfg.auto_import, .value = true},
    {.name = "disable-auto-import", .field = &cfg.auto_import, .value = false},
    {.name = "enable-runtime-pseudo-reloc",
     .field = &cfg.pseudo_relocs,
     .value = true},
    {.name = "disable-runtime-pseudo-reloc",
     .field = &cfg.pseudo_relocs,
     .value = false},
    {.name = "exclude-all-symbols", .field = &cfg.exclude_all, .value = true},
    {.name = "allow-multiple-definition",
     .field = &cfg.allow_multiple,
     .value = true},
    {.name = "no-allow-multiple-definition",
     .field = &cfg.allow_multiple,
     .value = false},
    {.name = "kill-at", .field = &cfg.kill_at, .value = true},
    {.name = "demangle", .field = &cfg.demangle, .value = true},
    {.name = "no-demangle", .field = &cfg.demangle, .value = false},
    {.name = "fatal-warnings", .field = &cfg.fatal_warnings, .value = true},
    {.name = "no-fatal-warnings", .field = &cfg.fatal_warnings, .value = false},
});

static bool pe_bool_option(const char *a)
{
    for (const auto &pe_bool_option : pe_bool_options)
        if (pe_flag(a, pe_bool_option.name)) {
            *pe_bool_option.field = pe_bool_option.value;
            return true;
        }
    return false;
}

/* false: stop without linking (--version) */
static bool pe_msvc_option(int argc, char **argv, int *i);
static bool pe_msvc_style(int argc, char **argv);
static bool pe_msvc_is_path(const char *a);
static const char *pe_msvc_lookup(const char *name);
static const char *pe_msvc_exists(const char *p);
static void pe_msvc_env_read();
static void pe_msvc_runtime_add();
static void pe_defaultlib_exclude(const char *name);
static void pe_alternate_name_add(const char *from, const char *to);
static void pe_merge_add(const char *v);

/* the defaults, link.exe's or MinGW's */
static void pe_options_reset(bool is_microsoft)
{
    pe_msvc = is_microsoft;
    cfg.output = nullptr;
    cfg.subsystem = ImageSubsystemUnknown;
    cfg.major_subsystem = 6;
    cfg.major_os = 6;
    cfg.stack_reserve = 1 << 20;
    cfg.stack_commit = 4096;
    cfg.heap_reserve = 1 << 20;
    cfg.heap_commit = 4096;
    cfg.file_align = 512;
    cfg.section_align = 4096;
    cfg.dynamic_base = cfg.high_entropy_va = cfg.nx_compat = cfg.ts_aware =
        cfg.large_address_aware = true;
    cfg.relocatable = true;
    cfg.debug = 2;
    cfg.insert_timestamp = true;
    /* (link.exe has no MinGW auto-import) */
    cfg.auto_import = cfg.pseudo_relocs = !is_microsoft;
    cfg.demangle = true;
    cfg.allow_duplicate_weak = true;
    if (is_microsoft)
        pe_msvc_env_read();
}

static void pe_file_add(const char *path, bool whole)
{
    const size_t size = strlen(path);
    if (size > 4 && !strcasecmp(path + size - 4, ".def"))
        pe_def_file_read(path);
    else if (pe_msvc)
        pe_input_add(path, whole, true);
    else
        pe_input_add(pe_with_sysroot(path), whole);
}

static void pe_library_add(const char *name, bool is_static, bool whole)
{
    if (const char *path = pe_library_search(name, is_static))
        pe_input_add(path, whole);
}

static void pe_options_finish(std::optional<bool> build_id);

static bool pe_options_parse(int argc, char **argv)
{
    pe_options_reset(pe_msvc_style(argc, argv));
    std::optional<bool> build_id;
    bool bstatic = false, whole = false, have_m = false;
    const char *m = nullptr;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = nullptr;
        if (pe_msvc && pe_msvc_option(argc, argv, &i))
            continue;
        if ((a[0] != '-' && (!pe_msvc || a[0] != '/' || pe_msvc_is_path(a))) ||
            !a[1]) {
            pe_file_add(a, whole);
            continue;
        }
        /* static/dynamic library search */
        if (pe_flag(a, "Bstatic") || pe_flag(a, "static") || pe_flag(a, "dn") ||
            pe_flag(a, "non_shared")) {
            bstatic = true;
            continue;
        }
        if (pe_flag(a, "Bdynamic") || pe_flag(a, "dy") ||
            pe_flag(a, "call_shared")) {
            bstatic = false;
            continue;
        }
        if (pe_flag(a, "whole-archive")) {
            whole = true;
            continue;
        }
        if (pe_flag(a, "no-whole-archive")) {
            whole = false;
            continue;
        }
        if (pe_flag(a, "shared") || pe_flag(a, "dll")) {
            cfg.dll = true;
            continue;
        }
        if (pe_bool_option(a))
            continue;
        if (pe_flag(a, "strip-all")) {
            cfg.debug = 0;
            continue;
        }
        if (pe_flag(a, "strip-debug")) {
            if (cfg.debug)
                cfg.debug = 1;
            continue;
        }
        if (pe_flag(a, "version")) {
            fprintf(stdout, "vlink (compatible with GNU linkers)\n");
            return false;
        }
        if (pe_flag(a, "export-all-symbols")) {
            cfg.export_all = cfg.export_all_set = true;
            continue;
        }
        if (pe_flag(a, "build-id")) {
            build_id = true;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "build-id"))) {
            if (!strcmp(v, "none"))
                build_id = false;
            else {
                if (*v && strcmp(v, "fast") && strcmp(v, "md5") &&
                    strcmp(v, "sha1") && strcmp(v, "tree") && strcmp(v, "uuid"))
                    pe_warn("unsupported build id hashing: %s, using default "
                            "hashing.",
                            v);
                build_id = true;
            }
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "entry"))) {
            cfg.entry = v;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "subsystem"))) {
            pe_subsystem_parse(v);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "image-base"))) {
            if (!pe_parse_u64(v, &cfg.image_base))
                pe_error("--image-base: invalid number: %s", v);
            cfg.image_base_set = true;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "stack"))) {
            pe_parse_reserve_commit("--stack", v, &cfg.stack_reserve,
                                    &cfg.stack_commit);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "heap"))) {
            pe_parse_reserve_commit("--heap", v, &cfg.heap_reserve,
                                    &cfg.heap_commit);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "file-alignment"))) {
            uint64_t x = 0;
            if (!pe_parse_u64(v, &x) || !std::has_single_bit(x))
                pe_error("--file-alignment: invalid number: %s", v);
            else
                cfg.file_align = static_cast<uint32_t>(x);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "section-alignment"))) {
            uint64_t x = 0;
            if (!pe_parse_u64(v, &x) || !std::has_single_bit(x))
                pe_error("--section-alignment: invalid number: %s", v);
            else
                cfg.section_align = static_cast<uint32_t>(x);
            continue;
        }
        uint16_t *vmaj = nullptr, *vmin = nullptr;
        bool is_major = false;
        if ((v = pe_value(argc, argv, &i, "major-os-version"))) {
            vmaj = &cfg.major_os;
            is_major = true;
        } else if ((v = pe_value(argc, argv, &i, "minor-os-version")))
            vmin = &cfg.minor_os;
        else if ((v = pe_value(argc, argv, &i, "major-image-version"))) {
            vmaj = &cfg.major_image;
            is_major = true;
        } else if ((v = pe_value(argc, argv, &i, "minor-image-version")))
            vmin = &cfg.minor_image;
        else if ((v = pe_value(argc, argv, &i, "major-subsystem-version"))) {
            vmaj = &cfg.major_subsystem;
            is_major = true;
            cfg.subsystem_version_set = true;
        } else if ((v = pe_value(argc, argv, &i, "minor-subsystem-version"))) {
            vmin = &cfg.minor_subsystem;
            cfg.subsystem_version_set = true;
        }
        if (v) {
            uint64_t x = 0;
            if (!pe_parse_u64(v, &x) || x > 0xffff)
                pe_error("invalid number: %s", v);
            else if (vmaj == &cfg.major_image || vmin == &cfg.minor_image)
                ; /* lld 23 accepts the image version and writes 0.0: so does vlink */
            else if (is_major)
                *vmaj = static_cast<uint16_t>(x);
            else
                *vmin = static_cast<uint16_t>(x);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "out-implib"))) {
            cfg.implib = v;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "output-def"))) {
            pe_error("--output-def is not supported by vlink");
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "Map"))) {
            cfg.map_file = v;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "require-defined"))) {
            cfg.includes.push_back(v);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "undefined"))) {
            cfg.optional_includes.push_back(v);
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "sysroot"))) {
            pe_sysroot = v;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "output"))) {
            cfg.output = v;
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "library-path"))) {
            pe_search_dirs.push_back(pe_with_sysroot(v));
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "library"))) {
            pe_library_add(v, bstatic, whole);
            continue;
        }
        if ((pe_flag(a, "exclude-libs") &&
             (v = pe_value(argc, argv, &i, "exclude-libs")))) {
            for (const char *s = v; *s;) {
                size_t n = strcspn(s, ",:");
                char *lib = pe_strndup(s, n);
                if (!strcmp(lib, "ALL"))
                    cfg.exclude_libs_all = true;
                else if (*lib)
                    cfg.exclude_libs.push_back(lib);
                s += n;
                if (*s)
                    s++;
            }
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "exclude-symbols"))) {
            for (const char *s = v; *s;) {
                size_t n = strcspn(s, ",:");
                if (n)
                    cfg.exclude_symbols.push_back(pe_strndup(s, n));
                s += n;
                if (*s)
                    s++;
            }
            continue;
        }
        if ((v = pe_value(argc, argv, &i, "icf"))) {
            if (strcmp(v, "none"))
                pe_error("--icf=%s is not supported by vlink", v);
            continue;
        }
        /* things lld implements that this linker does not (yet): a clear error */
        {
            static constexpr auto unsupported_values =
                std::to_array<const char *>({
                    "wrap",
                    "defsym",
                    "delayload",
                    "pdb",
                    "reproduce",
                    "Xlink",
                    "guard-cf",
                    "guard-longjmp",
                    "version-script",
                    "retain-symbols-file",
                    "dependency-file",
                    "lto-emit-asm",
                    "use-temp-file",
                    nullptr,
                });
            bool done = false;
            for (const char *const *u = unsupported_values.data(); *u && !done;
                 u++)
                if ((v = pe_value(argc, argv, &i, *u))) {
                    const char *selected = nullptr;
                    if (a[1] == '-') {
                        selected = "-";
                    } else {
                        selected = "";
                    }
                    pe_error("-%s%s is not supported by vlink", selected, *u);
                    done = true;
                }
            if (done)
                continue;
            if (pe_flag(a, "guard-cf") || pe_flag(a, "guard-longjmp") ||
                pe_flag(a, "pdb") || pe_flag(a, "Xlink")) {
                pe_error("%s is not supported by vlink", a);
                continue;
            }
            if (pe_flag(a, "no-guard-cf") || pe_flag(a, "no-guard-longjmp"))
                continue;
        }
        bool ignored = false;
        for (const char *const *f = pe_ignored_flags.data(); *f && !ignored;
             f++)
            ignored = pe_flag(a, *f);
        for (const char *const *f = pe_ignored_values.data(); *f && !ignored;
             f++)
            ignored = pe_value(argc, argv, &i, *f) != nullptr;
        if (ignored)
            continue;
        if (a[1] == '-') {
            pe_error("unknown argument: %s", a);
            continue;
        }
        /* single-letter options (-o -l -L -e -u -m -s -S -O -v), after the long ones */
        switch (a[1]) {
        case 'o':
            cfg.output = pe_short(argc, argv, &i, 'o');
            continue;
        case 'l':
            v = pe_short(argc, argv, &i, 'l');
            pe_library_add(v, bstatic, whole);
            continue;
        case 'L':
            v = pe_short(argc, argv, &i, 'L');
            pe_search_dirs.push_back(pe_with_sysroot(v));
            continue;
        case 'e':
            cfg.entry = pe_short(argc, argv, &i, 'e');
            continue;
        case 'u':
            v = pe_short(argc, argv, &i, 'u');
            cfg.optional_includes.push_back(v);
            continue;
        case 'm':
            m = pe_short(argc, argv, &i, 'm');
            have_m = true;
            continue;
        case 's':
            if (!a[2]) {
                cfg.debug = 0;
                continue;
            }
            break;
        case 'S':
            if (!a[2]) {
                if (cfg.debug)
                    cfg.debug = 1;
                continue;
            }
            break;
        case 'O':
            continue; /* -O<level>: ignored */
        case 'v':
            if (!a[2]) {
                fprintf(stdout, "vlink (compatible with GNU linkers)\n");
                continue;
            }
            break;
        case '(':
        case ')':
            if (!a[2])
                continue;
            break;
        }
        pe_error("unknown argument: %s", a);
    }
    if (have_m && !strcmp(m, "arm64pe"))
        pe_machine = ImageFileMachineArm64;
    else if (have_m)
        pe_machine = ImageFileMachineAmd64;
    if (have_m && strcmp(m, "i386pep")) {
        /* other machines are known to lld; every input then conflicts with them */
        if (!strcmp(m, "i386pe"))
            pe_machine_name = "x86";
        else if (!strcmp(m, "thumb2pe"))
            pe_machine_name = "arm";
        else if (!strcmp(m, "arm64pe"))
            pe_machine = ImageFileMachineArm64;
        else if (!strcmp(m, "arm64ecpe"))
            pe_machine_name = "arm64ec";
        else if (!strcmp(m, "arm64xpe"))
            pe_machine_name = "arm64x";
        else
            pe_error("unknown parameter: -m%s", m);
    }
    pe_options_finish(build_id);
    return true;
}

/* what follows from the options and their absence, once all are read.
   `build_id`: null: nobody said */
static void pe_options_finish(std::optional<bool> build_id)
{
    if (!pe_machine)
        pe_machine = pe_inputs_machine();
    if (pe_msvc)
        pe_msvc_runtime_add();
    /* (link.exe makes none, MinGW's linkers one beside DWARF) */
    cfg.build_id = build_id.value_or(!pe_msvc && cfg.debug == 2);
    for (uint32_t i = 0; pe_msvc && i < pe_inputs.size(); i++) {
        if (!pe_inputs[i].search)
            continue;
        const char *p = pe_msvc_lookup(pe_inputs[i].path);
        if (p) {
            pe_inputs[i].path = p;
        } else if (pe_inputs[i].default_library) {
            pe_inputs[i].path =
                nullptr; /* a default library that is not there: skipped */
        }
    }
    if (pe_msvc && !cfg.msvc_gc_set)
        cfg.gc = true; /* link.exe: /OPT:REF unless /DEBUG */
    if (!cfg.output) {
        if (cfg.dll) {
            cfg.output = "a.dll";
        } else {
            cfg.output = "a.exe";
        }
    }
    if (!cfg.image_base_set) {
        if (cfg.dll) {
            cfg.image_base = 0x180000000ull;
        } else {
            cfg.image_base = 0x140000000ull;
        }
    }
    if (cfg.dll)
        cfg.ts_aware = false;
    if (!cfg.relocatable)
        cfg.dynamic_base = false; /* (lld-link -fixed) */
    if (pe_inputs.empty() && !pe_error_count)
        pe_error("no input files");
}

} // namespace ld
