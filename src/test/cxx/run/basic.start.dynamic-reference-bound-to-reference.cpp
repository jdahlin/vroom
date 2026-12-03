/* [basic.start.dynamic]: a reference initialized dynamically (by a call
   returning a reference) and a second reference bound to it: the second
   names the same object, read at run time, not folded to some other
   object. */
struct bar {
    int a;
};

bar object;
bar &find() { return object; }

const bar &B1 = find();
const bar &B3 = B1;

int main()
{
    if (&B1 != &object)
        return 1;
    if (&B3 != &object)
        return 2;
    object.a = 9;
    if (B3.a != 9)
        return 3;
    return 0;
}
