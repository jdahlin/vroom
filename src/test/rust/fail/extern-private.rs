/* what another crate keeps for itself */
/* rust-fail-flags: --cfg open --extern keeper=crates/keeper.rs */
fn main() {
    let k = keeper::Keeper { kept: 1 };
    keeper::own();
    keeper::within();
    keeper::opened();
    ::keeper::uses(&k);
    keeper::hidden::Inner;
    ::keper::uses(&k);
}
