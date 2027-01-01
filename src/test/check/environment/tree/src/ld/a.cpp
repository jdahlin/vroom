/* getenv("VLD_COMMENT") in a comment */
const char *text = "getenv(\"VLD_TEXT\")";
const char *known = getenv("SDKROOT");
const char *also_known = getenv("TMPDIR");
const char *added = getenv("VLD_ADDED");
const char *wrapped = getenv(
    "VLD_WRAPPED");
const char *any(const char *name)
{
    return getenv(name);
}
