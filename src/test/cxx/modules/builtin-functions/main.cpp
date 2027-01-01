import parts;
int main()
{
	int x = __builtin_annotation(3, "the importer's");
	return noted(4) != 4 || same(5L) != 5 || x != 3 || hidden(&x) != __builtin_extend_pointer(&x);
}
