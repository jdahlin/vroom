/* [temp.explicit]/12, [class.dtor]/12: the defaulted virtual destructor of
   an explicitly instantiated class, which its virtual table names, uses the
   destructors of its members and bases.  Boost.Beast's basic_parser */
int destroyed;

template <class T> struct Owner {
    T *owned = nullptr;
    ~Owner() { destroyed += 1; }
};

template <class T> struct Base {
    ~Base() { destroyed += 10; }
};

template <bool> struct Parser : Base<char> {
    Owner<int> buffer;
    Parser() = default;
    virtual ~Parser() = default;
    virtual int parse() = 0;
};

struct Virtual {
    virtual ~Virtual() {}
};
template <bool> struct Implicit : Virtual {
    Owner<long> buffer;
};

template struct Parser<true>;
template struct Implicit<true>;

int main()
{
    struct Final : Parser<true> {
        int parse() override { return 0; }
    };
    {
        Final parser;
    }
    /* (Implicit<true> is used by nothing: its virtual table alone needs
       ~Owner<long>()) */
    return destroyed != 11;
}
