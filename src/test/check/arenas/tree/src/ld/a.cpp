/* struct Block { Block *next; }; */
struct Block {
    Block *next; /* the one before */
    size_t used, cap;
};
struct Chunk { struct Chunk *before; };
class Slab
{
    uint32_t size = 0, used = 0;
    ld::Slab *next = nullptr;
};
struct alignas(16) Aligned { Aligned *next; std::size_t size; };
struct Node { Node *next; const char *name; };
struct Function { Function *next; int count; void run(); };
struct Record { Record *next; uint32_t location, size; };
struct Sizes { size_t used, cap; };
struct Other { Block *next; };
struct Forward;
