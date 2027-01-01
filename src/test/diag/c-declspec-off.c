/* a name without -fdeclspec */
int __declspec;
int *p = &__declspec;
char *s = &p;
