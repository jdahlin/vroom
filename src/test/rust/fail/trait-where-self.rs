// an impl whose type does not have what the trait's `where Self:` asks

trait Below {}
trait OnTop
where
    Self: Below,
{
}
impl OnTop for u8 {}

fn main() {}
