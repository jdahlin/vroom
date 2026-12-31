/*
 * library-image.h: the library's syntax and names, as they are once it has been
 * read, in a file (-Zlibrary-image=FILE).
 *
 * The unit and all that it points to is at fixed addresses (library-memory.h),
 * so the file is mapped, copy on write, and nothing is decoded: a program pays
 * for the pages it looks at.  What points into the compiler's own data is right
 * only in the same program at the same address, so there is an image only where
 * the program is linked for a fixed one: vrustc on Linux (cmake/tools.cmake).
 *
 * An image that is of another compiler, of options that the library is read
 * otherwise with, or of files that have changed since is made again.  Where none
 * can be had (another compilation of this process has the addresses; a host
 * without such mappings) the library is read as without the option.
 */
#ifndef VCC_FRONTEND_RUST_LIBRARY_IMAGE_H
#define VCC_FRONTEND_RUST_LIBRARY_IMAGE_H

namespace rust
{

/* what of --cfg the library's own text asks for, or nothing */
std::string_view library_condition(std::string_view words);

/* what the library is read by: the compiler, and all options that what it makes
   once can see (library_condition is only for its generic start); has_checks:
   the program's checks too */
void write_library_identity(const CompileOptions &options, int target,
                            bool has_checks, OwnedArray<char> &out);

class LibraryImage
{
  public:
    LibraryImage(const CompileOptions &options, int target);
    ~LibraryImage();
    LibraryImage(const LibraryImage &) = delete;
    LibraryImage &operator=(const LibraryImage &) = delete;

    /* what the crate is compiled in */
    Unit &unit()
    {
        return *made;
    }
    /* ... has the library already */
    bool is_loaded() const
    {
        return loaded;
    }
    /* the library has been read: what follows is the program's.  false: the
       file cannot be written, which is said */
    bool finish(bool is_right);

  private:
    using Identity = std::array<uint8_t, 32>;
    struct Header;

    void find_identity(const CompileOptions &options, int target);
    bool load();
    bool is_current(const char *directory) const;
    bool write() const;

    const char *path;
    Identity identity{};
    size_t mapped = 0;
    bool loaded = false;
    ImageRegion region;
    std::optional<Unit> own; /* where there is no image */
    Unit *made = nullptr;
};

} // namespace rust
#endif
