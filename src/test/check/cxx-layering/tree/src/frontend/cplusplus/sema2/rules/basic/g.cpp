/* a rule reaching a record through the context, not a mutation */
void inline_(Context &context, Function f) { context.get_record(f).inline_ = true; }
