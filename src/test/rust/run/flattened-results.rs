/* rust-run-needs: newer std */
/* What `flatten` gives is decided by a bound of its impl only, of a type that is
not known before the function given by its name is asked. */

fn boxed(x: u8) -> Box<dyn Iterator<Item = u8>> {
    Box::new(0..x)
}

fn listed(x: u8) -> Vec<u8> {
    vec![x, 9]
}

fn main() {
    let most = Some(3).map(boxed).into_iter().flatten().max();
    println!("{:?}", most);
    let last = Some(3u8).map(listed).into_iter().flatten().last();
    println!("{:?}", last);
    let mapped = Some(4).map(listed);
    let least = mapped.into_iter().flatten().min_by_key(|x| *x);
    println!("{:?}", least);
}
