/* The named runs (named-run.h): the process settings the CTest entries used to carry, in C++ beside the suites. */
#include "named-run.h"

namespace vtest_suite
{

namespace
{

/* the c2y caches choose their mode once per process: replay is a run of its own */
const std::array<RunStep, 1> cache_replay_steps = {
    {{.name = "c2y-cache-replay",
      .suite = "c2y-cache",
      .environment = {{{.name = "VCC_DR", .value = "1"},
                       {.name = "VCC_DR_GAIN", .value = "0"}}}}}};
NamedRun cache_replay = {
    .name = "cache-replay",
    .about = "the c2y caches in replay mode (VCC_DR=1, VCC_DR_GAIN=0)",
    .steps = cache_replay_steps.data(),
    .step_count = cache_replay_steps.size()};
NamedRunRegistration cache_replay_registration(&cache_replay);

/* -O0 also fills regions handed back to the pool with 0xa5 (the compiles share one process) */
const std::array<RunStep, 4> cxx_run_steps = {
    {{.name = "O0",
      .suite = "cxx-run",
      .arguments = {"-O", "0"},
      .environment = {{{.name = "VCC_VMREG_CHECK", .value = "1"}}}},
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

/* children of s1-acceptance: a step with the switch present and one without, in both orders */
const std::array<RunStep, 2> env_ab = {
    {{.name = "unset",
      .suite = "probe-env",
      .arguments = {"-k", "expect-unset"}},
     {.name = "set",
      .suite = "probe-env",
      .arguments = {"-k", "expect-set"},
      .environment = {{{.name = "VCC_DR", .value = "0"}}}}}};
const std::array<RunStep, 2> env_ba = {
    {{.name = "set",
      .suite = "probe-env",
      .arguments = {"-k", "expect-set"},
      .environment = {{{.name = "VCC_DR", .value = "0"}}}},
     {.name = "unset",
      .suite = "probe-env",
      .arguments = {"-k", "expect-unset"}}}};
NamedRun probe_env_ab = {
    .name = "probe-env-ab",
    .about = "child of s1-acceptance: switch absent, then present",
    .steps = env_ab.data(),
    .step_count = env_ab.size(),
    .probe = true};
NamedRun probe_env_ba = {
    .name = "probe-env-ba",
    .about = "child of s1-acceptance: switch present, then absent",
    .steps = env_ba.data(),
    .step_count = env_ba.size(),
    .probe = true};
NamedRunRegistration probe_ab_registration(&probe_env_ab);
NamedRunRegistration probe_ba_registration(&probe_env_ba);

} // namespace

} // namespace vtest_suite
