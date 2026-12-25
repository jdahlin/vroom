// A lambda, its conversion function and __invoke; what it returns when deduced.
extern "C" int puts(const char*);
int g() {
  auto a = [](int x) { return x; };
  auto b = [](int x) -> long { return x; };
  auto c = [](auto x) { return x; };
  auto d = [](auto x) -> decltype(auto) { return x; };
  int (*pa)(int) = a; long (*pb)(int) = b; int (*pc)(int) = c; int (*pd)(int)=d;
  auto e = [](int x) noexcept { return x; };
  int (*pe)(int) noexcept = e;
  auto f = [](const char *) -> auto * { return "a"; };
  const char *(*pf)(const char*) = f;
  auto h = []() { };
  void (*ph)() = h;
  ph(); f("a"); h();
  return pa(1) + pb(2) + pc(3) + pd(4) + pe(1)+*pf("a");
}

// MANGLE: ??$?BH@<lambda_0>@?0??g@@YAHXZ@QEBAP6A?A_PH@ZXZ
// MANGLE: ??$?BH@<lambda_1>@?0??g@@YAHXZ@QEBAP6A?A_TH@ZXZ
// MANGLE: ??$?RH@<lambda_0>@?0??g@@YAHXZ@QEBA?A?<auto>@@H@Z
// MANGLE: ??$?RH@<lambda_1>@?0??g@@YAHXZ@QEBA?A?<decltype-auto>@@H@Z
// MANGLE: ??$__invoke@H@<lambda_0>@?0??g@@YAHXZ@CA?A?<auto>@@H@Z
// MANGLE: ??$__invoke@H@<lambda_1>@?0??g@@YAHXZ@CA?A?<decltype-auto>@@H@Z
// MANGLE: ??B<lambda_2>@?0??g@@YAHXZ@QEBAP6A?A_PH@ZXZ
// MANGLE: ??B<lambda_3>@?0??g@@YAHXZ@QEBAP6AJH@ZXZ
// MANGLE: ??B<lambda_4>@?0??g@@YAHXZ@QEBAP6A?A_PH@_EXZ
// MANGLE: ??B<lambda_5>@?0??g@@YAHXZ@QEBAP6APEA_PPEBD@ZXZ
// MANGLE: ??B<lambda_6>@?0??g@@YAHXZ@QEBAP6A?A_PXZXZ
// MANGLE: ??R<lambda_2>@?0??g@@YAHXZ@QEBA?A?<auto>@@H@Z
// MANGLE: ??R<lambda_3>@?0??g@@YAHXZ@QEBA@H@Z
// MANGLE: ??R<lambda_4>@?0??g@@YAHXZ@QEBA?A?<auto>@@H@Z
// MANGLE: ??R<lambda_5>@?0??g@@YAHXZ@QEBA?A?<auto>@@PEBD@Z
// MANGLE: ??R<lambda_6>@?0??g@@YAHXZ@QEBA?A?<auto>@@XZ
// MANGLE: ?__invoke@<lambda_2>@?0??g@@YAHXZ@CA?A?<auto>@@H@Z
// MANGLE: ?__invoke@<lambda_3>@?0??g@@YAHXZ@CA@H@Z
// MANGLE: ?__invoke@<lambda_4>@?0??g@@YAHXZ@CA?A?<auto>@@H@Z
// MANGLE: ?__invoke@<lambda_5>@?0??g@@YAHXZ@CA?A?<auto>@@PEBD@Z
// MANGLE: ?__invoke@<lambda_6>@?0??g@@YAHXZ@CA?A?<auto>@@XZ
// MANGLE: ?g@@YAHXZ
