// shared: a file that is not included has an unnamed namespace too; this
// one's is where this file has it
int made();
namespace
{
struct Counted {
    static int count;
};
int Counted::count = 0;
int first = made();
} // namespace
int after()
{
    return first + Counted::count++;
}
