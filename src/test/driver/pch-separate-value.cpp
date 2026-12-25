/* use of pch-separate-value.hh's PCH: the header is analysed with the
   directory its build named */
static_assert(sizeof(from_system_directory()) == sizeof(int));
