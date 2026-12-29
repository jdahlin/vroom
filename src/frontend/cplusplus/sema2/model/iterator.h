/*
 * iterator.h: Positions, the model's range of what an owner has at each
 * position, a standard bidirectional range (frontend/cplusplus/
 * standard-iterator.h), so that std::views (zip, enumerate, reverse, ...)
 * take it.  The checks: storage/ranges.cpp.
 */
#pragma once

namespace cplusplus::sema2
{

/* the elements an owner has at positions 0 to count - 1, read by position
   as the walk goes (valid while tables grow): a call's arguments, a
   compound's statements.  Get and Count are the owner's own members,
   private ones too */
template <typename Owner, typename Value, Value (Owner::*Get)(uint32_t) const,
          uint32_t (Owner::*Count)() const>
class Positions
{
  public:
    class Iterator : public BidirectionalIterator<Iterator, Value>
    {
      public:
        Iterator() = default;
        Iterator(Owner owner, uint32_t at) : owner(owner), at(at)
        {
        }
        Value operator*() const
        {
            /* (through a variable: GCC 14 fails on a call of a template
               argument that another unit of the module names) */
            Value (Owner::*get)(uint32_t) const = Get;
            return ((*owner).*get)(at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        Iterator &operator--()
        {
            at--;
            return *this;
        }
        /* (iterators of one range: the same owner) */
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.at == b.at;
        }

      private:
        Optional<Owner> owner;
        uint32_t at = 0;
    };
    explicit Positions(Owner owner) : owner(owner)
    {
    }
    Iterator begin() const
    {
        return {owner, 0};
    }
    Iterator end() const
    {
        return {owner, size()};
    }
    [[nodiscard]] uint32_t size() const
    {
        uint32_t (Owner::*count)() const = Count;
        return (owner.*count)();
    }
    [[nodiscard]] bool empty() const
    {
        return size() == 0;
    }

  private:
    Owner owner;
};

} // namespace cplusplus::sema2
