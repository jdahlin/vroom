#ifndef VCC_COMMON_REGULAR_EXPRESSION_H
#define VCC_COMMON_REGULAR_EXPRESSION_H
/*
 * POSIX extended regular expressions, as far as a test asks whether a text
 * has a match: ( ) | * + ? {m,n} . [...] with ranges and classes, ^ and $,
 * and \c.  No groups are reported.  Every match of the program is followed
 * at once, so the time is the text's length times the program's.
 */
#include "common/vector.h"

namespace common
{

class RegularExpression
{
  public:
    /* error(): what is wrong with the pattern, null for nothing */
    explicit RegularExpression(const char *pattern, size_t length);
    const char *error() const
    {
        return error_;
    }
    /* whether a part of the text matches */
    bool search(const char *text, size_t length) const;

  private:
    enum class Op : uint8_t { Byte, Any, Set, Begin, End, Split, Jump, Match };
    struct Instruction {
        Op op = Op::Match;
        uint8_t byte = 0;
        /* Split, Jump: where to go on; Set: which of sets_ */
        uint32_t first = 0, second = 0;
    };
    struct Set {
        std::array<uint64_t, 4> bits{};
    };
    /* instructions by number, and per instruction the step it was reached */
    using Marks = Owned<vector<uint32_t>>;

    static constexpr uint32_t program_limit = 1u << 16;
    static constexpr int nesting_limit = 200;

    uint32_t append(Instruction instruction);
    void fail(const char *what);
    void alternatives();
    void branch();
    void piece();
    void atom();
    void bracket();
    bool number(uint32_t *value);
    using Program = Owned<vector<Instruction>>;
    void emit(const Program &block, uint32_t from);
    void repeat(uint32_t from, uint32_t least, uint32_t most, bool unlimited);
    bool follow(Marks *states, Marks *pending, Marks *seen, uint32_t step,
                bool at_begin, bool at_end) const;

    const char *next_, *end_;
    const char *error_ = nullptr;
    int nesting_ = 0;
    Program program_;
    Owned<vector<Set>> sets_;
};

} // namespace common
#endif
