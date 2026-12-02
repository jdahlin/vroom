// Our own TableGen records for what LLVM's AArch64 files leave to
// AArch64AsmParser.cpp: mnemonics that are fixed rewrites of an instruction.
// Read by src/bindings/generate/a64-isa.cpp after AArch64.td.  An alias gets
// an op of its own and the forms of the instructions it stands for.

class A64Alias<string mnemonic, list<Instruction> targets> {
  string Mnemonic = mnemonic;
  list<Instruction> Targets = targets;
}

// bitfield aliases of BFM, SBFM, UBFM
def A64_bfc    : A64Alias<"bfc",    [BFMWri, BFMXri]>;
def A64_bfi    : A64Alias<"bfi",    [BFMWri, BFMXri]>;
def A64_bfxil  : A64Alias<"bfxil",  [BFMWri, BFMXri]>;
def A64_sbfiz  : A64Alias<"sbfiz",  [SBFMWri, SBFMXri]>;
def A64_sbfx   : A64Alias<"sbfx",   [SBFMWri, SBFMXri]>;
def A64_ubfiz  : A64Alias<"ubfiz",  [UBFMWri, UBFMXri]>;
def A64_ubfx   : A64Alias<"ubfx",   [UBFMWri, UBFMXri]>;

// system instruction aliases of SYS
def A64_at     : A64Alias<"at",     [SYSxt]>;
def A64_dc     : A64Alias<"dc",     [SYSxt]>;
def A64_ic     : A64Alias<"ic",     [SYSxt]>;
def A64_tlbi   : A64Alias<"tlbi",   [SYSxt]>;
