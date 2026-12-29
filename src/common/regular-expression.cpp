/* POSIX extended regular expressions: a pattern compiled to a program whose
 * every state is followed at once (Thompson's construction). */
#include "common/regular-expression.h"
#include <array>
#include <ctype.h>
#include <string.h>

namespace common
{

RegularExpression::RegularExpression(const char *pattern, size_t length)
    : next_(pattern), end_(pattern + length)
{
    alternatives();
    if (!error_ && next_ != end_)
        fail("parentheses not balanced");
    append({.op = Op::Match});
}

uint32_t RegularExpression::append(Instruction instruction)
{
    if (program_.size() >= program_limit) {
        fail("regular expression too big");
        return 0;
    }
    program_.push_back(instruction);
    return program_.size() - 1;
}

void RegularExpression::fail(const char *what)
{
    if (!error_)
        error_ = what;
    next_ = end_;
}

/* branch ( | branch )* */
void RegularExpression::alternatives()
{
    if (++nesting_ > nesting_limit) {
        fail("regular expression too big");
        return;
    }
    Marks ends;
    while (true) {
        const uint32_t from = program_.size();
        branch();
        if (error_ || next_ == end_ || *next_ != '|')
            break;
        next_++;
        Program block;
        block.append_range(program_);
        block.erase(block.begin(), block.begin() + from);
        program_.resize(from);
        const uint32_t split = append({.op = Op::Split, .first = from + 1});
        emit(block, from);
        ends.push_back(append({.op = Op::Jump}));
        if (error_)
            break;
        program_[split].second = program_.size();
    }
    for (uint32_t jump : ends)
        if (!error_)
            program_[jump].first = program_.size();
    nesting_--;
}

void RegularExpression::branch()
{
    while (!error_ && next_ != end_ && *next_ != '|' && *next_ != ')')
        piece();
}

bool RegularExpression::number(uint32_t *value)
{
    if (next_ == end_ || !isdigit(static_cast<unsigned char>(*next_)))
        return false;
    *value = 0;
    for (; next_ != end_ && isdigit(static_cast<unsigned char>(*next_));
         next_++)
        if (*value <= 1000)
            *value = *value * 10 + static_cast<uint32_t>(*next_ - '0');
    return true;
}

/* atom, and what repeats it */
void RegularExpression::piece()
{
    const uint32_t from = program_.size();
    if (*next_ == '*' || *next_ == '+' || *next_ == '?') {
        fail("repetition-operator operand invalid");
        return;
    }
    atom();
    while (!error_ && next_ != end_) {
        if (*next_ == '*') {
            next_++;
            repeat(from, 0, 0, true);
        } else if (*next_ == '+') {
            next_++;
            repeat(from, 1, 0, true);
        } else if (*next_ == '?') {
            next_++;
            repeat(from, 0, 1, false);
        } else if (*next_ == '{' && end_ - next_ > 1 &&
                   isdigit(static_cast<unsigned char>(next_[1]))) {
            next_++;
            uint32_t least = 0;
            number(&least);
            uint32_t most = least;
            bool unlimited = false;
            if (next_ != end_ && *next_ == ',') {
                next_++;
                unlimited = !number(&most);
            }
            if (next_ == end_ || *next_ != '}') {
                fail("braces not balanced");
                return;
            }
            next_++;
            if (least > 255 || most > 255 || (!unlimited && most < least)) {
                fail("invalid repetition count(s)");
                return;
            }
            repeat(from, least, most, unlimited);
        } else {
            return;
        }
    }
}

/* `block`, which was compiled at `from`, once more at the end */
void RegularExpression::emit(const Program &block, uint32_t from)
{
    const uint32_t moved = program_.size() - from;
    for (Instruction i : block) {
        if (i.op == Op::Split || i.op == Op::Jump) {
            i.first += moved;
            i.second += moved;
        }
        append(i);
    }
}

/* the program from `from` on repeated */
void RegularExpression::repeat(uint32_t from, uint32_t least, uint32_t most,
                               bool unlimited)
{
    Program block;
    block.append_range(program_);
    block.erase(block.begin(), block.begin() + from);
    program_.resize(from);
    for (uint32_t i = 0; i < least && !error_; i++)
        emit(block, from);
    if (unlimited) {
        const uint32_t split = append({.op = Op::Split});
        emit(block, from);
        append({.op = Op::Jump, .first = split});
        if (error_)
            return;
        program_[split].first = split + 1;
        program_[split].second = program_.size();
        return;
    }
    Marks splits;
    for (uint32_t i = least; i < most && !error_; i++) {
        splits.push_back(append({.op = Op::Split}));
        emit(block, from);
    }
    for (uint32_t split : splits) {
        if (error_)
            return;
        program_[split].first = split + 1;
        program_[split].second = program_.size();
    }
}

void RegularExpression::atom()
{
    const char c = *next_++;
    switch (c) {
    case '(':
        alternatives();
        if (error_)
            return;
        if (next_ == end_) {
            fail("parentheses not balanced");
            return;
        }
        next_++; /* ) */
        return;
    case '[': {
        bracket();
        return;
    }
    case '.':
        append({.op = Op::Any});
        return;
    case '^':
        append({.op = Op::Begin});
        return;
    case '$':
        append({.op = Op::End});
        return;
    case '\\':
        if (next_ == end_) {
            fail("trailing backslash (\\)");
            return;
        }
        append({.op = Op::Byte, .byte = static_cast<uint8_t>(*next_++)});
        return;
    default:
        append({.op = Op::Byte, .byte = static_cast<uint8_t>(c)});
        return;
    }
}

namespace
{

struct CharacterClass {
    const char *name;
    int (*has)(int);
};
constexpr auto character_classes = std::to_array<CharacterClass>({
    {.name = "alnum", .has = isalnum},
    {.name = "alpha", .has = isalpha},
    {.name = "blank", .has = isblank},
    {.name = "cntrl", .has = iscntrl},
    {.name = "digit", .has = isdigit},
    {.name = "graph", .has = isgraph},
    {.name = "lower", .has = islower},
    {.name = "print", .has = isprint},
    {.name = "punct", .has = ispunct},
    {.name = "space", .has = isspace},
    {.name = "upper", .has = isupper},
    {.name = "xdigit", .has = isxdigit},
});

} // namespace

/* a bracket expression, after its [ */
void RegularExpression::bracket()
{
    Set set;
    bool negated = false;
    if (next_ != end_ && *next_ == '^') {
        negated = true;
        next_++;
    }
    for (bool first = true;; first = false) {
        if (next_ == end_) {
            fail("brackets ([ ]) not balanced");
            return;
        }
        if (*next_ == ']' && !first)
            break;
        if (*next_ == '[' && end_ - next_ > 1 && next_[1] == ':') {
            next_ += 2;
            const char *name = next_;
            while (next_ != end_ && *next_ != ':')
                next_++;
            const auto length = static_cast<size_t>(next_ - name);
            if (end_ - next_ < 2 || next_[1] != ']') {
                fail("invalid character class");
                return;
            }
            next_ += 2;
            bool known = false;
            for (const CharacterClass &each : character_classes) {
                if (strlen(each.name) != length ||
                    memcmp(each.name, name, length))
                    continue;
                known = true;
                for (uint32_t b = 0; b < 128; b++)
                    if (each.has(static_cast<int>(b)))
                        set.bits[b / 64] |= uint64_t{1} << (b % 64);
            }
            if (!known) {
                fail("invalid character class");
                return;
            }
            continue;
        }
        const auto low = static_cast<uint8_t>(*next_++);
        uint8_t high = low;
        if (end_ - next_ > 1 && *next_ == '-' && next_[1] != ']') {
            high = static_cast<uint8_t>(next_[1]);
            next_ += 2;
            if (high < low) {
                fail("invalid character range");
                return;
            }
        }
        for (unsigned b = low; b <= high; b++)
            set.bits[b / 64] |= uint64_t{1} << (b % 64);
    }
    next_++;
    if (negated)
        for (uint64_t &bits : set.bits)
            bits = ~bits;
    sets_.push_back(set);
    append({.op = Op::Set, .first = sets_.size() - 1});
}

/* the states in *pending, and those they go on to without reading a byte,
   added to *states; true: one is the match */
bool RegularExpression::follow(Marks *states, Marks *pending, Marks *seen,
                               uint32_t step, bool at_begin, bool at_end) const
{
    while (!pending->empty()) {
        const uint32_t at = pending->back();
        pending->pop_back();
        if ((*seen)[at] == step)
            continue;
        (*seen)[at] = step;
        const Instruction &i = program_[at];
        switch (i.op) {
        case Op::Match:
            return true;
        case Op::Split:
            pending->push_back(i.first);
            pending->push_back(i.second);
            break;
        case Op::Jump:
            pending->push_back(i.first);
            break;
        case Op::Begin:
            if (at_begin)
                pending->push_back(at + 1);
            break;
        case Op::End:
            if (at_end)
                pending->push_back(at + 1);
            break;
        case Op::Byte:
        case Op::Any:
        case Op::Set:
            states->push_back(at);
            break;
        }
    }
    return false;
}

bool RegularExpression::search(const char *text, size_t length) const
{
    if (error_)
        return false;
    Marks states, following, pending, seen;
    seen.resize(program_.size());
    for (size_t position = 0;; position++) {
        /* (a match may begin anywhere) */
        pending.push_back(0);
        if (follow(&states, &pending, &seen,
                   static_cast<uint32_t>(position) + 1, position == 0,
                   position == length))
            return true;
        if (position == length)
            return false;
        const auto byte = static_cast<uint8_t>(text[position]);
        following.clear();
        for (uint32_t at : states) {
            const Instruction &i = program_[at];
            bool reads = i.op == Op::Any;
            if (i.op == Op::Byte)
                reads = i.byte == byte;
            else if (i.op == Op::Set)
                reads = sets_[i.first].bits[byte / 64] >> (byte % 64) & 1;
            if (reads)
                following.push_back(at + 1);
        }
        states.clear();
        pending.append_range(following);
    }
}

} // namespace common
