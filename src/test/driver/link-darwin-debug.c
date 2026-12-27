/* -g: the debug map leads dsymutil from the program to this file's DWARF */
struct point {
    int x, y;
};
static int counter = 3;
int total;

static int debugged_area(struct point p)
{
    int product = p.x * p.y;
    return product + counter;
}

int main(void)
{
    struct point p = {3, 4};
    total = debugged_area(p);
    return total != 15;
}
