// [basic.scope.hiding]/2, [class.nest]/3: a nested class that a data member or function of its class hides is still the
// one a class-head-name `Outer::Name` defines (clang's APINotesReader: `class Implementation;` and a unique_ptr of it)
struct Reader {
    class Implementation;
    Implementation *Implementation = nullptr;
    struct open;
    static int open();
    Reader();
    ~Reader();
    int value();
};
namespace files
{
struct stat;
int stat();
}
struct files::stat {
    int size = 4;
};
class Reader::Implementation {
  public:
    int held = 3;
    int twice() const;
};
struct Reader::open {
    int mode = 2;
};
int Reader::Implementation::twice() const { return 2 * held; }
int Reader::open() { return (struct open){}.mode; }
Reader::Reader() : Implementation(new class Implementation) {}
Reader::~Reader() { delete Implementation; }
int Reader::value() { return Implementation->twice(); }

int main()
{
    struct files::stat s;
    return Reader().value() == 6 && Reader::open() == 2 && s.size == 4 ? 0 : 1;
}
