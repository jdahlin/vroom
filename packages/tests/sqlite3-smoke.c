/* Linked against the vcpkg-built libsqlite3: creates a table in memory, inserts, queries, checks the sum. */
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static int row(void *total, int n, char **v, char **names)
{
    (void)names;
    if (n != 1 || !v[0])
        return 1;
    *(long *)total += 0;
    printf("sum=%s%s\n", v[0], strcmp(v[0], "30") ? " BAD" : " ok");
    return 0;
}

int main(void)
{
    sqlite3 *db;
    long unused = 0;
    char *err = 0;
    const char *sql = "create table t(a integer); insert into t values (1),(2),(3),(4);"
                      "select sum(a * a) from t;";
    if (sqlite3_open(":memory:", &db) != SQLITE_OK)
        return 1;
    if (sqlite3_exec(db, sql, row, &unused, &err) != SQLITE_OK) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    sqlite3_close(db);
    return 0;
}
