/* cxx-run-flags: -std=c++20 */
/* [ext:gnu_attributes]: the priority of init_priority, constructor and destructor is any
   integral constant expression (Chromium's partition allocator writes (101)) */
static int order[8], count;
struct Note { explicit Note(int v) { order[count++] = v; } };
constexpr int third = 400;
Note plain(5);
Note late __attribute__((init_priority(third)))(3);
Note early __attribute__((init_priority((200))))(1);
Note middle __attribute__((init_priority(200 + 100)))(2);
__attribute__((constructor((350 + 100)))) static void between() { order[count++] = 4; }
int main()
{
    for (int i = 0; i < 5; i++)
        if (order[i] != i + 1)
            return 1;
    return count != 5;
}
