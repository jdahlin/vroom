/* The named runs (named-run.h): the settings the CTest entries used to carry, in C++ beside the suites. */
#include "named-run.h"

namespace vtest_suite
{

namespace
{

/* -O0 also fills regions handed back to the pool with 0xa5 (the compiles share one process) */
const std::array<RunStep, 4> cxx_run_steps = {
    {{.name = "O0",
      .suite = "cxx-run",
      .arguments = {"-O", "0", "--set", "regions.check=1"}},
     {.name = "O1", .suite = "cxx-run", .arguments = {"-O", "1"}},
     {.name = "O2", .suite = "cxx-run", .arguments = {"-O", "2"}},
     {.name = "O3", .suite = "cxx-run", .arguments = {"-O", "3"}}}};
NamedRun cxx_run = {.name = "cxx-run",
                    .about =
                        "src/test/cxx/run at -O0 (region checks on) to -O3",
                    .steps = cxx_run_steps.data(),
                    .step_count = cxx_run_steps.size()};
NamedRunRegistration cxx_run_registration(&cxx_run);

const std::array<RunStep, 4> vcc_steps = {
    {{.name = "O0", .suite = "vcc", .arguments = {"-O", "0"}},
     {.name = "O1", .suite = "vcc", .arguments = {"-O", "1"}},
     {.name = "O2", .suite = "vcc", .arguments = {"-O", "2"}},
     {.name = "O3", .suite = "vcc", .arguments = {"-O", "3"}}}};
NamedRun vcc_levels = {.name = "vcc",
                       .about = "src/test/vcc at -O0 to -O3",
                       .steps = vcc_steps.data(),
                       .step_count = vcc_steps.size()};
NamedRunRegistration vcc_registration(&vcc_levels);

/* the CI `checks` policy over the code generators: VIR's verifier and the allocation check at -O3 */
const std::array<RunStep, 6> verify_steps = {
    {{.name = "vcc",
      .suite = "vcc",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}},
     {.name = "gcc",
      .suite = "gcc",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}},
     {.name = "tcc",
      .suite = "tcc",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}},
     {.name = "inline",
      .suite = "inline",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}},
     {.name = "alias",
      .suite = "alias",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}},
     {.name = "cxx-run",
      .suite = "cxx-run",
      .arguments = {"-O", "3", "--vflags", "-fvir-verify -fvir-check"}}}};
NamedRun verify_run = {.name = "verify",
                       .about = "the code generators at -O3 with VIR's "
                                "verifier and allocation check (--verify-each)",
                       .steps = verify_steps.data(),
                       .step_count = verify_steps.size()};
NamedRunRegistration verify_registration(&verify_run);

/* a child of s1-acceptance: two steps, each with its own arguments and archive */
const std::array<RunStep, 2> probe_steps = {{{.name = "complex",
                                              .suite = "probe-params",
                                              .arguments = {"-k", "complex"}},
                                             {.name = "legacy",
                                              .suite = "probe-params",
                                              .arguments = {"-k", "legacy"}}}};
NamedRun probe_run = {.name = "probe-steps",
                      .about = "child of s1-acceptance: two steps",
                      .steps = probe_steps.data(),
                      .step_count = probe_steps.size(),
                      .probe = true};
NamedRunRegistration probe_registration(&probe_run);

} // namespace

} // namespace vtest_suite
