// shared: the friend declaration finds the file's Sheet, or declares it:
// the same class
struct Owner {
    friend struct Sheet;
    int kept = 5;
};
int kept(Owner o)
{
    return o.kept;
}
