fn main() {
    println!(
        "{} {} {} {}",
        shared::count(),
        between::count_there(),
        shared::twice(),
        shared::adder(5)(between::count_there()),
    );
    println!("{}", between::name_of(&shared::Thing));
}
