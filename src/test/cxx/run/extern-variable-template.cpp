/* [basic.def]/2: an extern variable template declared, then defined */
/* cxx-run-flags: -std=c++14 */
template<typename T> extern T scale;
template<typename T> T scale = T(3);
int main()
{
  if (scale<int> != 3)
    return 1;
  return 0;
}
