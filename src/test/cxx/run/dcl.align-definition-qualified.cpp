/* [dcl.align]/6: only a variable's definition has the alignment
   (partition_alloc's static data member); [ext:gnu_attributes] visibility
   on the definition of a namespace's variable (boringssl's
   OPENSSL_ia32cap_P). */
struct table {
    struct entries {
        char bytes[8];
    };
    static char pad;
    static entries aligned_table;
};
char table::pad = 1;
alignas(512) constinit table::entries table::aligned_table = {};
namespace n {
extern unsigned words[4];
}
__attribute__((visibility("hidden"))) unsigned n::words[4] = {0, 3};
int main()
{
    unsigned long at = reinterpret_cast<unsigned long>(&table::aligned_table);
    return static_cast<int>(at % 512) + n::words[1] - 3 + table::pad - 1;
}
