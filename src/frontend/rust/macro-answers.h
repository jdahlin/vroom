/*
 * macro-answers.h: what a crate's procedural macros said as it was compiled.
 *
 * Who uses a crate reads its source, and each call of a macro in it is hundreds
 * of questions of the macro's program (macro-server.cpp).  A crate's file
 * (command/crate-record.h) keeps them, so the macros run once, as with rustc:
 * for a call that is there the program is not asked, and the questions that it
 * had are answered again.  What they are about are numbers that this end gives
 * out in their order, so nothing in them is of the compilation that they are
 * from.
 *
 *   vroom macros 1\n, the identity; then for each call its key, how many bytes
 *   follow, and the messages, each a length and its bytes
 */
#ifndef VCC_FRONTEND_RUST_MACRO_ANSWERS_H
#define VCC_FRONTEND_RUST_MACRO_ANSWERS_H

namespace rust
{

class MacroAnswers
{
  public:
    /* of a call: its macro, its tokens and where they are in their files */
    using Key = std::array<uint8_t, 16>;
    /* the compiler, the library and the options: LibraryObject::identity_of */
    using Identity = std::array<uint8_t, 16>;

    MacroAnswers(const Identity &made_by, bool is_kept)
        : identity(made_by), keeps(is_kept)
    {
    }
    ~MacroAnswers();
    MacroAnswers(const MacroAnswers &) = delete;
    MacroAnswers &operator=(const MacroAnswers &) = delete;

    /* the crates' files, each a path and a NUL.  One that has none, or another
       compiler's, is passed over: its macros run */
    void read(const char *directory, std::string_view paths);
    /* the messages of the call, or nothing */
    std::string_view find(const Key &key) const;

    /* those of the crate that is compiled are asked for */
    bool is_kept() const
    {
        return keeps;
    }
    void keep(const Key &key, const OwnedArray<uint8_t> &messages);
    void write(common::Buffer &out) const;

  private:
    struct KeyHash {
        uint32_t operator()(const Key &key) const
        {
            return common::vbytes_load_u32(key.data());
        }
    };
    void read_member(std::string_view text);

    const Identity identity;
    const bool keeps;
    /* (on the heap: they are not the unit's, whose image has no use for
       them) */
    common::Owned<common::vector<port::FileMapping>> files;
    common::Owned<common::unordered_map<Key, std::string_view, KeyHash>> known;
    common::Owned<common::vector<uint8_t>> kept;
};

} // namespace rust
#endif
