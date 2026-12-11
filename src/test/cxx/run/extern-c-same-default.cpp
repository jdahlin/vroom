/* two namespaces' defaults of one extern "C" function, the same constant:
   a call passes it whichever set it sees */
namespace X { extern "C" int cxx_same_default(int a = 3); }
namespace Y { extern "C" int cxx_same_default(int a = 3); }
namespace X { extern "C" int cxx_same_default(int a) { return a; } }
int main()
{
    using X::cxx_same_default;
    return !(cxx_same_default() == 3 && cxx_same_default(5) == 5);
}
