/* cxx-run-flags: -std=c++20 */
// [class.access.spec]/4 is of a class's members: `class Data *` in a class
// names the namespace's class a friend declaration declared, whatever the
// access where each is written (Skia's SkPicture).
class Picture {
  public:
    int size() const;

  protected:
    friend class Data;

  private:
    static int size_of(const class Data *);
    class Data *data = nullptr;
    int bytes = 4;
};
class Data {
  public:
    static int bytes_of(const Picture &p) { return p.bytes; }
};
int Picture::size_of(const Data *d) { return d ? 1 : 2; }
int Picture::size() const { return size_of(data); }
int main()
{
    Picture p;
    return p.size() + Data::bytes_of(p) - 6;
}
