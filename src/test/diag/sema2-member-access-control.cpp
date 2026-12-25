/* diag-vxx-flags: -std=c++20 -fsema2 */
class S {
    int x;

  public:
    int y;

  private:
    int z;

  protected:
    int w;
};
int f(S s) { return s.x; }
int g(S s) { return s.y; }
int h(S s) { return s.z; }
int k(S *p) { return p->w; }
struct T {
    int a()
    {
        S s;
        return s.x;
    }
};
