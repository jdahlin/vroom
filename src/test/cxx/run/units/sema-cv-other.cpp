/* a unit of sema-cv.cpp: its own internal `limit`, an external const */
const int limit = 30;
extern const int shared = 11;
int other_limit()
{
    return limit;
}
