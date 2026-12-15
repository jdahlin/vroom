/* pe-options-msvc.cpp: the PE linker's link.exe command line (see the comment below). */

namespace ld
{
/*
 * link.exe's command line (MSVC mode): /NAME[:VALUE] options, names matched
 * without regard to case, '-' accepted for '/'.  Inputs are .obj, .lib and
 * .a files; a library named without a directory is searched in the /LIBPATH
 * directories, then in the directories of the LIB environment variable.
 * The linking itself is the same as MinGW mode's (COMDAT, .drectve, import
 * libraries); this file only maps the options to PeConfig.
 */

static constexpr std::array pe_msvc_names{
    "out",          "subsystem",
    "stack",        "heap",
    "entry",        "dll",
    "implib",       "map",
    "debug",        "libpath",
    "merge",        "defaultlib",
    "nodefaultlib", "force",
    "opt",          "nologo",
    "machine",      "base",
    "fixed",        "dynamicbase",
    "nxcompat",     "largeaddressaware",
    "incremental",  "export",
    "include",      "alternatename",
    "manifest",     "ltcg",
    "wx",           "guard",
    "noentry",      "release",
    "pdb",          "version",
    "tsaware",      "highentropyva",
    "safeseh",      "errorreport",
    "cetcompat",    "filealign",
    "ignore",       "verbose",
    "brepro",       "msvc",
};

/* "/NAME", "/NAME:V", "-NAME" with NAME one of the above (any case) */
static bool pe_msvc_known(const char *a)
{
    if (a[0] != '/' && a[0] != '-')
        return false;
    size_t n = 0;
    while (a[1 + n] && a[1 + n] != ':')
        n++;
    if (a[0] == '-' && !a[1 + n] && strcasecmp(a + 1, "nologo"))
        return false; /* -dll, -entry ...: GNU's; -nologo only link.exe has */
    bool known = false;
    for (const char *name : pe_msvc_names)
        known |= strlen(name) == n && !strncasecmp(a + 1, name, n);
    return known;
}

/* link.exe's command line: some argument is one of its options */
static bool pe_msvc_style(int argc, char **argv)
{
    bool style = false;
    for (int i = 1; i < argc; i++)
        style |= pe_msvc_known(argv[i]);
    return style;
}

/* NAME or NAME:VALUE; the value (possibly "") or NULL */
static const char *pe_msvc_value(const char *a, const char *name)
{
    size_t n = strlen(name);
    if (strncasecmp(a + 1, name, n))
        return nullptr;
    if (a[1 + n] == ':')
        return a + 2 + n;
    if (!a[1 + n])
        return "";
    return nullptr;
}

/* The path, or a spelling of its extension and name that exists (SDK libraries come as kernel32.Lib; Windows ignores case). */
static const char *pe_msvc_exists(const char *p)
{
    if (pe_file_exists(p))
        return p;
    size_t n = strlen(p);
    if (n < 5 || strcasecmp(p + n - 4, ".lib"))
        return nullptr;
    char *q = pe_strdup(p);
    memcpy(q + n - 3, "Lib", 3);
    if (pe_file_exists(q))
        return q;
    const char *base = pe_basename(q);
    for (char *c = q + (base - q); *c; c++)
        *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
    if (pe_file_exists(q))
        return q;
    memcpy(q + n - 3, "lib", 3);
    if (pe_file_exists(q))
        return q;
    return nullptr;
}

/* the library file for NAME: as given, or in a /LIBPATH directory, or in LIB's; nullptr when there is none */
static const char *pe_msvc_lookup(const char *name)
{
    const char *p = pe_msvc_exists(name);
    if (p || strchr(name, '/') || strchr(name, '\\'))
        return p;
    for (uint32_t d = 0; d < pe_search_dir_count; d++)
        if ((p = pe_msvc_exists(pe_path_join(pe_search_dirs[d], name))))
            return p;
    for (uint32_t d = 0; d < pe_msvc_lib_env_count; d++)
        if ((p = pe_msvc_exists(pe_path_join(pe_msvc_lib_env[d], name))))
            return p;
    return nullptr;
}

/* append to a list kept by this file (short lists, each append reallocates) */
static void pe_msvc_push(const char ***list, uint32_t *count, const char *x)
{
    const char **grown = static_cast<const char **>(
        realloc(static_cast<void *>(*list), (*count + 1) * sizeof **list));
    if (!grown)
        common::out_of_memory();
    grown[(*count)++] = x;
    *list = grown;
}

/* the LIB environment variable's directories; without one, the installed toolchain's (the registry, as cl's
   vcvars would set them: port/msvc-toolchain.h) */
static void pe_msvc_env_read()
{
    const char *lib = getenv("LIB");
    if (!lib || !*lib) {
        static port::MsvcPaths found;
        size_t n = port::msvc_library_directories(found);

        for (size_t k = 0; k < n; k++)
            pe_msvc_push(&pe_msvc_lib_env, &pe_msvc_lib_env_count,
                         pe_strdup(found[k].data()));
        return;
    }
    while (lib && *lib) {
        const char *end = strchr(lib, ';');
        size_t n = strlen(lib);
        if (end)
            n = static_cast<size_t>(end - lib);
        if (n)
            pe_msvc_push(&pe_msvc_lib_env, &pe_msvc_lib_env_count,
                         pe_strndup(lib, n));
        if (!end)
            break;
        lib = end + 1;
    }
}

/* vcc's run-time library for the target (vccrt.lib: __int128 and long double helpers, __cxa_atexit, ...), built
   beside the linker: a default library of every link, as the CRT's own, so a program built outside vtest needs
   nothing more */
static void pe_msvc_runtime_add()
{
    static std::array<char, 4096> self = {};

    port::process_executable(self.data(), self.size());
    char *last = port::path_last_separator(self.data());
    if (!last || static_cast<size_t>(last - self.data()) + sizeof "/vccrt.lib" >
                     self.size())
        return;
    memcpy(last + 1, "vccrt.lib", sizeof "vccrt.lib");
    if (pe_file_exists(self.data()))
        pe_input_add(pe_strdup(self.data()), false, false, true);
    /* the POSIX spellings the CRT's headers declare (strdup, read, ...) are oldnames.lib's, which cl names in
       every object it writes (/DEFAULTLIB:oldnames); ours carry none */
    if (pe_msvc_lookup("oldnames.lib"))
        pe_input_add("oldnames.lib", false, true, true);
}

/* "R,C" and "V,W" as the GNU forms take them */
static const char *pe_msvc_comma(const char *v, char to)
{
    char *s = pe_strdup(v);
    for (char *c = s; *c; c++)
        if (*c == ',')
            *c = to;
    return s;
}

static void pe_msvc_toggle(const char *v, bool *field)
{
    *field = strcasecmp(v, "no") != 0;
}

/* The options that are accepted and change nothing here. */
static bool pe_msvc_ignored(const char *a)
{
    static constexpr std::array names{
        "nologo", "incremental", "manifest",    "ltcg",      "wx",
        "pdb",    "safeseh",     "errorreport", "cetcompat", "filealign",
        "ignore", "verbose",     "release",     "brepro",    "guard",
        "msvc",   "tsaware:no",  "version",
    };
    bool ignored = false;
    for (const char *n : names) {
        size_t len = strlen(n);
        ignored |=
            !strncasecmp(a + 1, n, len) && (!a[1 + len] || a[1 + len] == ':');
    }
    return ignored;
}

/* "/dir/file": an absolute path, not an option */
static bool pe_msvc_is_path(const char *a)
{
    const char *slash = strchr(a + 1, '/'), *colon = strchr(a + 1, ':');
    return slash && (!colon || slash < colon);
}

/* One option of link.exe's command line (argv[*i]); false: not one of its options. */
static bool pe_msvc_option(int, char **argv, int *i)
{
    const char *a = argv[*i];
    const char *v = nullptr;
    if (a[0] != '/' && a[0] != '-')
        return false;
    if (a[0] == '/' && pe_msvc_is_path(a))
        return false;
    if ((v = pe_msvc_value(a, "out"))) {
        cfg.output = v;
    } else if ((v = pe_msvc_value(a, "subsystem"))) {
        pe_subsystem_parse(pe_msvc_comma(v, ':'));
    } else if ((v = pe_msvc_value(a, "stack"))) {
        pe_parse_reserve_commit("/stack", v, &cfg.stack_reserve,
                                &cfg.stack_commit);
    } else if ((v = pe_msvc_value(a, "heap"))) {
        pe_parse_reserve_commit("/heap", v, &cfg.heap_reserve,
                                &cfg.heap_commit);
    } else if ((v = pe_msvc_value(a, "entry"))) {
        cfg.entry = v;
    } else if (pe_msvc_value(a, "noentry")) {
        cfg.entry = "";
    } else if (pe_msvc_value(a, "dll")) {
        cfg.dll = true;
    } else if ((v = pe_msvc_value(a, "implib"))) {
        cfg.implib = v;
    } else if ((v = pe_msvc_value(a, "map"))) {
        if (*v)
            cfg.map_file = v;
    } else if ((v = pe_msvc_value(a, "debug"))) {
        cfg.debug = std::min(cfg.debug, 1);
        cfg.gc = false; /* link.exe: /DEBUG implies /OPT:NOREF */
        cfg.msvc_gc_set = true;
    } else if ((v = pe_msvc_value(a, "libpath"))) {
        pe_msvc_push(&pe_search_dirs, &pe_search_dir_count, v);
    } else if ((v = pe_msvc_value(a, "merge"))) {
        pe_merge_add(v);
    } else if ((v = pe_msvc_value(a, "defaultlib"))) {
        const char *name = v;
        if (!strchr(pe_basename(name), '.'))
            name = pe_format("%s.lib", name);
        pe_input_add(name, false, true, true);
    } else if ((v = pe_msvc_value(a, "nodefaultlib"))) {
        pe_defaultlib_exclude(v);
    } else if ((v = pe_msvc_value(a, "force"))) {
        if (!*v || !strcasecmp(v, "unresolved"))
            cfg.force_unresolved = true;
        else if (!strcasecmp(v, "multiple"))
            cfg.allow_multiple = true;
    } else if ((v = pe_msvc_value(a, "opt"))) {
        /* REF, NOREF, ICF, NOICF, LBR, ...: a comma-separated list; folding is not done */
        char *list = pe_strdup(v);
        for (char *tok = strtok(list, ","); tok; tok = strtok(nullptr, ",")) {
            if (!strcasecmp(tok, "ref")) {
                cfg.gc = true;
                cfg.msvc_gc_set = true;
            } else if (!strcasecmp(tok, "noref")) {
                cfg.gc = false;
                cfg.msvc_gc_set = true;
            }
        }
    } else if ((v = pe_msvc_value(a, "machine"))) {
        if (strcasecmp(v, "x64") && strcasecmp(v, "amd64"))
            pe_error("/machine:%s is not supported by vlink", v);
    } else if ((v = pe_msvc_value(a, "base"))) {
        if (!pe_parse_u64(v, &cfg.image_base))
            pe_error("/base: invalid number: %s", v);
        cfg.image_base_set = true;
    } else if ((v = pe_msvc_value(a, "fixed"))) {
        cfg.relocatable = strcasecmp(v, "no") == 0;
    } else if ((v = pe_msvc_value(a, "dynamicbase"))) {
        pe_msvc_toggle(v, &cfg.dynamic_base);
    } else if ((v = pe_msvc_value(a, "highentropyva"))) {
        pe_msvc_toggle(v, &cfg.high_entropy_va);
    } else if ((v = pe_msvc_value(a, "nxcompat"))) {
        pe_msvc_toggle(v, &cfg.nx_compat);
    } else if ((v = pe_msvc_value(a, "largeaddressaware"))) {
        pe_msvc_toggle(v, &cfg.large_address_aware);
    } else if ((v = pe_msvc_value(a, "export"))) {
        pe_export_parse(v, false);
    } else if ((v = pe_msvc_value(a, "include"))) {
        pe_msvc_push(&cfg.includes, &cfg.nincludes, v);
    } else if ((v = pe_msvc_value(a, "alternatename"))) {
        const char *eq = strchr(v, '=');
        if (!eq || eq == v || !eq[1])
            pe_error("/alternatename: invalid argument: %s", v);
        else
            pe_alternate_name_add(pe_strndup(v, static_cast<size_t>(eq - v)),
                                  pe_strdup(eq + 1));
    } else if (pe_msvc_value(a, "brepro")) {
        cfg.insert_timestamp = false;
    } else if (pe_msvc_ignored(a)) {
        /* nothing */
    } else {
        return false;
    }
    return true;
}

} // namespace ld
