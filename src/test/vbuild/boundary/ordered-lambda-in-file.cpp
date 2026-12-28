// missed: the lambdas of a file that is included are numbered among this
// file's, in an order that is not known
#include "ordered-lambda-file.h"
int lambda_in_file()
{
    return in_file();
}
