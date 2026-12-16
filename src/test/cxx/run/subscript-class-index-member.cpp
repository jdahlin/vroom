/* a member subscript beats the built-in one through a conversion to
   pointer when the index is a class converting to an integer (harfbuzz
   hb_array_t indexed by HBUINT16) */
struct be16 { unsigned char b; operator unsigned() const { return b; } };
struct arr {
  int d[4];
  int &operator[](int i) { return d[i + 1]; }
  operator int *() { return d; }
};
int main() { arr a = {{5, 6, 7, 8}}; be16 i = {2}; return a[i] != 8; }
