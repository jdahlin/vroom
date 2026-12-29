/* Wasm32 in a comment is no question */
bool wide(const vir::Function *f)
{
    return f->target == vir::Target::X8664linux || target_is_wasm(f->target);
}
