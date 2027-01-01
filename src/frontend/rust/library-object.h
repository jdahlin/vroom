/*
 * library-object.h: the library's functions, compiled once
 * (-Zlibrary-object=FILE, which -Zbuild-library has made), and those of the
 * crates that the program uses (CompileOptions::crate_objects).
 *
 * As in rustc's libraries, the object has each function that is made once, in
 * the crate that it is written in: neither generic nor #[inline].  A program
 * declares those, and makes the others itself, with its own checks.  Of the
 * library's statics it declares what a program can change or tell the address
 * of; one that is constant is copied, as the program's constants may read it.
 *
 * The symbols are the only thing that the two agree on, so a library's name
 * may not depend on what else has been read (Unit::block_number).
 */
#ifndef VCC_FRONTEND_RUST_LIBRARY_OBJECT_H
#define VCC_FRONTEND_RUST_LIBRARY_OBJECT_H

namespace rust
{

class LibraryObject
{
  public:
    /* the compiler, the library's files and the options that an object is of:
       the same for all of a compilation */
    using Identity = std::array<uint8_t, 16>;
    static Identity identity_of(const Unit &unit,
                                const CompileOptions &options);
    /* the symbol that says by what an object was made: the library's, or the
       crate's */
    static void write_mark(const Unit &unit, const Identity &identity,
                           const Module *crate, OwnedArray<char> &out);
    /* the symbols of options.library_object.  false: it is none for this
       compilation, which is said */
    bool open(Unit &unit, const CompileOptions &options);
    bool is_open() const
    {
        return !symbols.empty();
    }
    /* the crate has an object that is used.  Those that it uses have one, too:
       else it would have no mark */
    bool has_crate(const Module *root) const;
    bool has(const OwnedArray<char> &name) const;

  private:
    bool read(std::string_view file);
    /* ... of the first that is in an archive */
    bool read_member(std::string_view file);
    /* false: errno has why */
    bool read_path(const char *directory, const char *path, bool &is_object);
    void open_crates(const Unit &unit, const CompileOptions &options);

    OwnedSet<uint64_t> symbols;        /* their names' digests */
    OwnedArray<const Module *> crates; /* with an object */
};

} // namespace rust
#endif
