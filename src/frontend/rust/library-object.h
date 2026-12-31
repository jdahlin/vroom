/*
 * library-object.h: the library's functions, compiled once
 * (-Zlibrary-object=FILE, which -Zbuild-library has made).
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
    /* the symbol that says by what a library object was made */
    static void write_mark(const Unit &unit, const CompileOptions &options,
                           OwnedArray<char> &out);
    /* the symbols of options.library_object.  false: it is none for this
       compilation, which is said */
    bool open(Unit &unit, const CompileOptions &options);
    bool is_open() const
    {
        return !symbols.empty();
    }
    bool has(const OwnedArray<char> &name) const;

  private:
    bool read(std::string_view file);

    OwnedSet<uint64_t> symbols; /* their names' digests */
};

} // namespace rust
#endif
