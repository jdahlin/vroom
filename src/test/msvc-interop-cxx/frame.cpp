/* a vcc frame with destructors between cl.exe's throw and cl.exe's catch (doc/PLAN-msvc.md EW2) */
extern int log_count;
extern int log_order[8];
void note(int);
void cl_throw(int);
struct Guard {
    int id;
    explicit Guard(int i) : id(i) {}
    ~Guard() { note(id); }
};
int through(int k)
{
    Guard outer(1);
    {
        Guard inner(2);
        cl_throw(k);
    }
    return 0;
}
int nested(int k)
{
    Guard g(3);
    return through(k) + 1;
}
