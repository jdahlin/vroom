// [temp.spec]/5: an explicit instantiation declaration after a namespace
// variable template's explicit specialization leaves its definition
namespace N {
template <class T>
int v = 1;
template <>
int v<int> = 2;
}
extern template int N::v<int>;

int main()
{
    return N::v<int> != 2;
}
