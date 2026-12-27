/* needsver.so: an undefined v_referenced@V2 */
int v_referenced(void);
int needs_version(void) { return v_referenced(); }
