/* --noinhibit-exec: the undefined symbol is a warning and the program is written */
void nowhere(void);
int main(int argc, char **argv)
{
	(void)argv;
	if (argc > 100)
		nowhere();
	return 0;
}
