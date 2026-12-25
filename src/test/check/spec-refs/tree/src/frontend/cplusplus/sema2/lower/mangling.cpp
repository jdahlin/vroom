/* "Dp" in a comment is fine */
const char *a = "Dp";
const char *b = "plain";
void g(vbuffer *out) { vbuffer_put(out, 1); out->x = 1; }
