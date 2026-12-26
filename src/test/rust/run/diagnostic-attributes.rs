/* #[diagnostic::...]: advice for a compiler's messages, also what it does not
   know */
#[diagnostic::on_unimplemented(message = "`{Self}` has no name", note = "a [note]")]
trait Named { fn name(&self) -> &str; }
struct S;
#[diagnostic::do_not_recommend]
impl Named for S { fn name(&self) -> &str { "S" } }

fn main() {
    println!("{}", S.name());
}
