/* A call that is a constant in static data is one at link time too, also when nothing else names the function or the
   array it reads (vcc-link-time compiles this with -flto) */
typedef __SIZE_TYPE__ Size;
Size strlen(const char *);
int memcmp(const void *, const void *, Size);

static const char builtin_only[] = {'a', 'b', 0}, called_only[9] = "abc", compared[2] = {1, 2};
static const long values[] = {__builtin_strlen(builtin_only), strlen(called_only), memcmp(compared, "\1\3", 2)};

int main(int count, char **arguments)
{
	return values[count - 1] != 2 || values[count] != 3 || values[count + 1] != -1;
}
