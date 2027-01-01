/* getenv("VLD_COMMENT") in a comment */
const char *text = "getenv(\"VLD_TEXT\")";
const char *known = getenv("SDKROOT");
const char *to_go = getenv("VLD_TIME");
const char *added = getenv("VLD_ADDED");
const char *wrapped = getenv(
    "VLD_WRAPPED");
const char *any(const char *name)
{
    return getenv(name);
}
