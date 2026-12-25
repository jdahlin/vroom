/* Unit test of common/itanium-demangle.h: a name per form of the mangling (the expectations are LLVM's), names it
   gives up, and damaged ones, which must neither crash nor read past their end. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "common/itanium-demangle.h"

static const struct { const char *symbol, *name; } cases[] = {
	{"_Z3foov",
	 "foo()"},
	{"_Z3fooiPPc",
	 "foo(int, char**)"},
	{"_ZN6WebKit14GPUProcessMainEiPPc",
	 "WebKit::GPUProcessMain(int, char**)"},
	{"_ZN6WebKit26WebProcessExtensionManager10initializeEPNS_14InjectedBundleEPN3API6ObjectE",
	 "WebKit::WebProcessExtensionManager::initialize(WebKit::InjectedBundle*, API::Object*)"},
	{"_ZNK2ns1C6methodERKS0_S2_",
	 "ns::C::method(ns::C const&, ns::C const&) const"},
	{"_ZNKR2ns1C1fEv",
	 "ns::C::f() const &"},
	{"_ZNO2ns1C1fEv",
	 "ns::C::f() &&"},
	{"_ZN2ns1CC1Ei",
	 "ns::C::C(int)"},
	{"_ZN2ns1CD0Ev",
	 "ns::C::~C()"},
	{"_ZN2ns1CcvbEv",
	 "ns::C::operator bool()"},
	{"_ZN2ns1CplERKS0_",
	 "ns::C::operator+(ns::C const&)"},
	{"_ZN2ns1CnwEm",
	 "ns::C::operator new(unsigned long)"},
	{"_ZdlPv",
	 "operator delete(void*)"},
	{"_Zli3_kmy",
	 "operator\"\" _km(unsigned long long)"},
	{"_ZTVN2ns1CE",
	 "vtable for ns::C"},
	{"_ZTIN2ns1CE",
	 "typeinfo for ns::C"},
	{"_ZTSN2ns1CE",
	 "typeinfo name for ns::C"},
	{"_ZThn16_N2ns1C1fEv",
	 "non-virtual thunk to ns::C::f()"},
	{"_ZTv0_n24_N2ns1C1fEv",
	 "virtual thunk to ns::C::f()"},
	{"_ZGVZ1fvE1x",
	 "guard variable for f()::x"},
	{"_ZZ1fvE1x_0",
	 "f()::x"},
	{"_ZN12_GLOBAL__N_13runEv",
	 "(anonymous namespace)::run()"},
	{"_Z1fILi3EEvv",
	 "void f<3>()"},
	{"_Z1fILb1EEvv",
	 "void f<true>()"},
	{"_Z1fILj3EEvv",
	 "void f<3u>()"},
	{"_Z1fILc65EEvv",
	 "void f<(char)65>()"},
	{"_Z1fILin3EEvv",
	 "void f<-3>()"},
	{"_Z1fIiEvT_",
	 "void f<int>(int)"},
	{"_Z1fIJidEEvDpT_",
	 "void f<int, double>(int, double)"},
	{"_Z1fIJidEEvDpRKT_",
	 "void f<int, double>(int const&, double const&)"},
	{"_Z1fIJEEvDpT_",
	 "void f<>()"},
	{"_Z1fIiLm3EEvRAT0__T_",
	 "void f<int, 3ul>(int (&) [3ul])"},
	{"_Z1fPFivE",
	 "f(int (*)())"},
	{"_Z1fPA3_i",
	 "f(int (*) [3])"},
	{"_Z1fRA3_A4_i",
	 "f(int (&) [3][4])"},
	{"_Z1fM1CFivE",
	 "f(int (C::*)())"},
	{"_Z1fM1CKFivE",
	 "f(int (C::*)() const)"},
	{"_Z1fM1Ci",
	 "f(int C::*)"},
	{"_Z1fPFPFivEcE",
	 "f(int (* (*)(char))())"},
	{"_Z1fDn",
	 "f(std::nullptr_t)"},
	{"_Z1fDv4_i",
	 "f(int vector[4])"},
	{"_Z1fDB37_",
	 "f(_BitInt(37))"},
	{"_Z1fDU37_",
	 "f(unsigned _BitInt(37))"},
	{"_Z1fu14__my_vendor_ty",
	 "f(__my_vendor_ty)"},
	{"_Z1fSsSaIcE",
	 "f(std::string, std::allocator<char>)"},
	{"_ZNSt3mapIiSsE3getEv",
	 "std::map<int, std::string>::get()"},
	{"_ZNSsC1EPKc",
	 "std::basic_string<char, std::char_traits<char>, std::allocator<char>>::basic_string(char const*)"},
	{"_ZSt4moveIRiEONSt16remove_referenceIT_E4typeEOS2_",
	 "std::remove_reference<int&>::type&& std::move<int&>(int&)"},
	{"_ZSt9make_pairIiiESt4pairIT_T0_ES1_S2_",
	 "std::pair<int, int> std::make_pair<int, int>(int, int)"},
	{"_ZZ1fvENKUlvE_clEv",
	 "f()::'lambda'()::operator()() const"},
	{"_ZZ1fvENKUliE0_clEi",
	 "f()::'lambda0'(int)::operator()(int) const"},
	{"_ZZ1fvENKUlT_E_clIiEEDaS_",
	 "auto f()::'lambda'(auto)::operator()<int>(auto) const"},
	{"_ZN1AUt_1fEv",
	 "A::'unnamed'::f()"},
	{"_ZN1A1fB5cxx11Ev",
	 "A::f[abi:cxx11]()"},
	{"_Z1fPrKc",
	 "f(char const restrict*)"},
	{"_Z1fz",
	 "f(...)"},
	{"_Z1fv.cold",
	 "f() (.cold)"},
	{"_ZN3WTF6negateITkSt8integraliEET_S1_",
	 "int WTF::negate<int>(int)"},
	{"_Z1fILm3EdJbEERT0_St5tupleIJXT_ES0_DpT1_EE",
	 "double& f<3ul, double, bool>(std::tuple<3ul, double, bool>)"},
	{"_Z1fPDoFvvE",
	 "f(void (*)() noexcept)"},
	{"_Z1fIXadL_Z1gvEEEvv",
	 "void f<&g()>()"},
	{"_ZTC1D0_1A", "construction vtable for A-in-D"},
	{"_ZNSdC1Ev", "std::basic_iostream<char, std::char_traits<char>>::basic_iostream()"},
	{"_ZNSiD1Ev", "std::basic_istream<char, std::char_traits<char>>::~basic_istream()"},
	{"_ZTv0_n24_NSoD0Ev",
	 "virtual thunk to std::basic_ostream<char, std::char_traits<char>>::~basic_ostream()"},
};

/* no C++ names, incomplete, out of range, or a form that is not known */
static const char *const refused[] = {
	"", "_", "_Z", "main", "Z3foov", "_Z5foov", "_Z3foovv", "_ZN3fooE1", "_Z1fS_", "_Z1fS9_", "_Z1fT_", "_ZN1AC1",
	"_Z99999999999999999999f", "_Z1fDv4_", "_Z1fIXsZT_EEvv",
	/* (a pack of one element where another has fewer) */
	"_Z3getILm0EJiiiiiiiiiiiiiiiiiiiiiiiiiliER5utpleIJDuT0_Ea9tupleIJDpT0_E",
};

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint64_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

int main(void)
{
	common::ItaniumDemangler *demangler = common::itanium_demangler_new();
	common::Buffer out{};

	for (const auto &each : cases) {
		out.n = 0;
		bool known = common::itanium_demangle(demangler, each.symbol, &out);
		if (!known || strcmp(out.p, each.name))
			fprintf(stderr, "%s: %s\n", each.symbol, known ? out.p : "not demangled");
		CHECK(known && !strcmp(out.p, each.name));
	}
	for (const char *symbol : refused) {
		out.n = 0;
		bool known = common::itanium_demangle(demangler, symbol, &out);
		if (known)
			fprintf(stderr, "%s: %s\n", symbol, out.p);
		CHECK(!known && !out.n);
	}
	/* deep and doubling ones end at the limits */
	char *deep = (char *)malloc(100000);
	memcpy(deep, "_Z1f", 4);
	memset(deep + 4, 'P', 99990);
	strcpy(deep + 99994, "i");
	out.n = 0;
	CHECK(!common::itanium_demangle(demangler, deep, &out));
	/* a local entity's function that is itself local, and so on */
	size_t at = 2;
	memcpy(deep, "_Z", 2);
	for (int i = 0; i < 2500; i++, at += 4)
		memcpy(deep + at, "Z1aE", 4);
	strcpy(deep + at, "1bv");
	CHECK(!common::itanium_demangle(demangler, deep, &out));
	/* a pack of the pack before it, twice, sixty times */
	strcpy(deep, "_Z1fIJEJT_T_E");
	for (int i = 0; i < 59; i++)
		sprintf(deep + strlen(deep), "JT%d_T%d_E", i, i);
	strcat(deep, "Evv");
	CHECK(!common::itanium_demangle(demangler, deep, &out));
	CHECK(!out.n);
	/* long lists */
	strcpy(deep, "_Z1f");
	for (int i = 0; i < 100; i++)
		sprintf(deep + strlen(deep), "50%050d", i);
	for (char *digit = strstr(deep, "500000"); digit; digit = strstr(digit + 52, "500000"))
		digit[2] = 'x';
	CHECK(common::itanium_demangle(demangler, deep, &out));
	CHECK(out.n == strlen("f()") + 100 * 50 + 99 * 2);
	free(deep);
	/* each case cut short, and with bytes changed: in storage of its size, for ASan */
	for (int round = 0; round < 400; round++)
		for (const auto &each : cases) {
			size_t length = strlen(each.symbol);
			size_t donor = next() % (sizeof cases / sizeof *cases);
			char *damaged = strdup(each.symbol);
			for (uint64_t changes = 1 + next() % 3; changes; changes--) {
				const char *from = cases[donor].symbol;
				damaged[2 + next() % (length - 2)] = from[next() % strlen(from)];
			}
			if (next() % 4 == 0)
				damaged[2 + next() % (length - 2)] = 0;
			out.n = 0;
			(void)common::itanium_demangle(demangler, damaged, &out);
			free(damaged);
		}
	common::itanium_demangler_free(demangler);
	free(out.p);
	return check_failures;
}
