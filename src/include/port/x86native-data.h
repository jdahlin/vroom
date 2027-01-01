/* -march=native's policy: the host CPU's name and its features from CPUID, read through
 * port::X86NativeIo (x86native-io.h); x86native.h calls these.
 * Generated from LLVM llvm/lib/TargetParser/Host.cpp c47d7823685a.
 * Copyright LLVM contributors. Apache-2.0 WITH LLVM-exception.
 * See x86native-LICENSE.txt. Adapted to vcc's feature masks and style by
 * src/tools/gen-x86native.py; no runtime LLVM dependency.
 * Source SHA256 aa72fa102140de2f8a28b195f7b18bb25b44bbc9d19295c14a5991c212c8af52
 */
#pragma once
#include <array>
#include <cstdint>
#include "arch/x64/x86features.h"
#include "port/x86native-io.h"

namespace port
{
inline const char *x86_native_intel(unsigned family, unsigned model, X86Features features) {
  (void)features;
  const char *cpu = nullptr;

  switch (family) {
  case 0x3:
    cpu = "i386";
    break;
  case 0x4:
    cpu = "i486";
    break;
  case 0x5:
    if (x64::x86_feature_has(features, X86_FEATURE_MMX)) {
      cpu = "pentium-mmx";
      break;
    }
    cpu = "pentium";
    break;
  case 0x6:
    switch (model) {
    case 0x0f: // Intel Core 2 Duo processor, Intel Core 2 Duo mobile
               // processor, Intel Core 2 Quad processor, Intel Core 2 Quad
               // mobile processor, Intel Core 2 Extreme processor, Intel
               // Pentium Dual-Core processor, Intel Xeon processor, model
               // 0Fh. All processors are manufactured using the 65 nm process.
    case 0x16: // Intel Celeron processor model 16h. All processors are
               // manufactured using the 65 nm process
      cpu = "core2";
      break;
    case 0x17: // Intel Core 2 Extreme processor, Intel Xeon processor, model
               // 17h. All processors are manufactured using the 45 nm process.
               //
               // 45nm: Penryn , Wolfdale, Yorkfield (XE)
    case 0x1d: // Intel Xeon processor MP. All processors are manufactured using
               // the 45 nm process.
      cpu = "penryn";
      break;
    case 0x1a: // Intel Core i7 processor and Intel Xeon processor. All
               // processors are manufactured using the 45 nm process.
    case 0x1e: // Intel(R) Core(TM) i7 CPU         870  @ 2.93GHz.
               // As found in a Summer 2010 model iMac.
    case 0x1f:
    case 0x2e:              // Nehalem EX
      cpu = "nehalem";
      break;
    case 0x25: // Intel Core i7, laptop version.
    case 0x2c: // Intel Core i7 processor and Intel Xeon processor. All
               // processors are manufactured using the 32 nm process.
    case 0x2f: // Westmere EX
      cpu = "westmere";
      break;
    case 0x2a: // Intel Core i7 processor. All processors are manufactured
               // using the 32 nm process.
    case 0x2d:
      cpu = "sandybridge";
      break;
    case 0x3a:
    case 0x3e:              // Ivy Bridge EP
      cpu = "ivybridge";
      break;

    // Haswell:
    case 0x3c:
    case 0x3f:
    case 0x45:
    case 0x46:
      cpu = "haswell";
      break;

    // Broadwell:
    case 0x3d:
    case 0x47:
    case 0x4f:
    case 0x56:
      cpu = "broadwell";
      break;

    // Skylake:
    case 0x4e:              // Skylake mobile
    case 0x5e:              // Skylake desktop
    case 0x8e:              // Kaby Lake mobile
    case 0x9e:              // Kaby Lake desktop
    case 0xa5:              // Comet Lake-H/S
    case 0xa6:              // Comet Lake-U
      cpu = "skylake";
      break;

    // Rocketlake:
    case 0xa7:
      cpu = "rocketlake";
      break;

    // Skylake Xeon:
    case 0x55:
      if (x64::x86_feature_has(features, X86_FEATURE_AVX512BF16)) {
        cpu = "cooperlake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512VNNI)) {
        cpu = "cascadelake";
      } else {
        cpu = "skylake-avx512";
      }
      break;

    // Cannonlake:
    case 0x66:
      cpu = "cannonlake";
      break;

    // Icelake:
    case 0x7d:
    case 0x7e:
      cpu = "icelake-client";
      break;

    // Tigerlake:
    case 0x8c:
    case 0x8d:
      cpu = "tigerlake";
      break;

    // Alderlake:
    case 0x97:
    case 0x9a:
      cpu = "alderlake";
      break;

    // Gracemont
    case 0xbe:
      cpu = "gracemont";
      break;

    // Raptorlake:
    case 0xb7:
    case 0xba:
    case 0xbf:
      cpu = "raptorlake";
      break;

    // Meteorlake:
    case 0xaa:
    case 0xac:
      cpu = "meteorlake";
      break;

    // Arrowlake:
    case 0xc5:
    // Arrowlake U:
    case 0xb5:
      cpu = "arrowlake";
      break;

    // Arrowlake S:
    case 0xc6:
      cpu = "arrowlake-s";
      break;

    // Lunarlake:
    case 0xbd:
      cpu = "lunarlake";
      break;

    // Pantherlake:
    case 0xcc:
      cpu = "pantherlake";
      break;

    // Wildcatlake:
    case 0xd5:
      cpu = "wildcatlake";
      break;

    // Graniterapids:
    case 0xad:
      cpu = "graniterapids";
      break;

    // Granite Rapids D:
    case 0xae:
      cpu = "graniterapids-d";
      break;

    // Icelake Xeon:
    case 0x6a:
    case 0x6c:
      cpu = "icelake-server";
      break;

    // Emerald Rapids:
    case 0xcf:
      cpu = "emeraldrapids";
      break;

    // Sapphire Rapids:
    case 0x8f:
      cpu = "sapphirerapids";
      break;

    case 0x1c: // Most 45 nm Intel Atom processors
    case 0x26: // 45 nm Atom Lincroft
    case 0x27: // 32 nm Atom Medfield
    case 0x35: // 32 nm Atom Midview
    case 0x36: // 32 nm Atom Midview
      cpu = "bonnell";
      break;

    // Atom Silvermont codes from the Intel software optimization guide.
    case 0x37:
    case 0x4a:
    case 0x4d:
    case 0x5a:
    case 0x5d:
    case 0x4c: // really airmont
      cpu = "silvermont";
      break;
    // Goldmont:
    case 0x5c: // Apollo Lake
    case 0x5f: // Denverton
      cpu = "goldmont";
      break;
    case 0x7a:
      cpu = "goldmont-plus";
      break;
    case 0x86:
    case 0x8a: // Lakefield
    case 0x96: // Elkhart Lake
    case 0x9c: // Jasper Lake
      cpu = "tremont";
      break;

    // Sierraforest:
    case 0xaf:
      cpu = "sierraforest";
      break;

    // Grandridge:
    case 0xb6:
      cpu = "grandridge";
      break;

    // Clearwaterforest:
    case 0xdd:
      cpu = "clearwaterforest";
      break;

    // Xeon Phi (Knights Landing + Knights Mill):
    case 0x57:
      cpu = "knl";
      break;
    case 0x85:
      cpu = "knm";
      break;

    default: // Unknown family 6 CPU, try to guess.
      // Don't both with Type/Subtype here, they aren't used by the caller.
      // They're used above to keep the code in sync with compiler-rt.
      // TODO detect tigerlake host from model
      if (x64::x86_feature_has(features, X86_FEATURE_AVX512VP2INTERSECT)) {
        cpu = "tigerlake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512VBMI2)) {
        cpu = "icelake-client";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512VBMI)) {
        cpu = "cannonlake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512BF16)) {
        cpu = "cooperlake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512VNNI)) {
        cpu = "cascadelake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX512VL)) {
        cpu = "skylake-avx512";
      } else if (x64::x86_feature_has(features, X86_FEATURE_CLFLUSHOPT)) {
        if (x64::x86_feature_has(features, X86_FEATURE_SHA))
          cpu = "goldmont";
        else
          cpu = "skylake";
      } else if (x64::x86_feature_has(features, X86_FEATURE_ADX)) {
        cpu = "broadwell";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX2)) {
        cpu = "haswell";
      } else if (x64::x86_feature_has(features, X86_FEATURE_AVX)) {
        cpu = "sandybridge";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSE4_2)) {
        if (x64::x86_feature_has(features, X86_FEATURE_MOVBE))
          cpu = "silvermont";
        else
          cpu = "nehalem";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSE4_1)) {
        cpu = "penryn";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSSE3)) {
        if (x64::x86_feature_has(features, X86_FEATURE_MOVBE))
          cpu = "bonnell";
        else
          cpu = "core2";
      } else if (x64::x86_feature_has(features, X86_FEATURE_64BIT)) {
        cpu = "core2";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSE3)) {
        cpu = "yonah";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSE2)) {
        cpu = "pentium-m";
      } else if (x64::x86_feature_has(features, X86_FEATURE_SSE)) {
        cpu = "pentium3";
      } else if (x64::x86_feature_has(features, X86_FEATURE_MMX)) {
        cpu = "pentium2";
      } else {
        cpu = "pentiumpro";
      }
      break;
    }
    break;
  case 0xf: {
    if (x64::x86_feature_has(features, X86_FEATURE_64BIT)) {
      cpu = "nocona";
      break;
    }
    if (x64::x86_feature_has(features, X86_FEATURE_SSE3)) {
      cpu = "prescott";
      break;
    }
    cpu = "pentium4";
    break;
  }
  case 0x13:
    switch (model) {
    // Diamond Rapids:
    case 0x01:
      cpu = "diamondrapids";
      break;

    default: // Unknown family 19 CPU.
      break;
    }
    break;
  case 0x12:
    switch (model) {
    // Novalake:
    case 0x1:
    case 0x3:
      cpu = "novalake";
      break;
    default: // Unknown family 0x12 CPU.
      break;
    }
    break;

  default:
    break; // Unknown.
  }

  return cpu;
}
inline const char *x86_native_amd(unsigned family, unsigned model, X86Features features) {
  (void)features;
  const char *cpu = nullptr;

  switch (family) {
  case 4:
    cpu = "i486";
    break;
  case 5:
    cpu = "pentium";
    switch (model) {
    case 6:
    case 7:
      cpu = "k6";
      break;
    case 8:
      cpu = "k6-2";
      break;
    case 9:
    case 13:
      cpu = "k6-3";
      break;
    case 10:
      cpu = "geode";
      break;
    }
    break;
  case 6:
    if (x64::x86_feature_has(features, X86_FEATURE_SSE)) {
      cpu = "athlon-xp";
      break;
    }
    cpu = "athlon";
    break;
  case 15:
    if (x64::x86_feature_has(features, X86_FEATURE_SSE3)) {
      cpu = "k8-sse3";
      break;
    }
    cpu = "k8";
    break;
  case 16:
  case 18:
    cpu = "amdfam10";
    break;
  case 20:
    cpu = "btver1";
    break;
  case 21:
    cpu = "bdver1";
    if (model >= 0x60 && model <= 0x7f) {
      cpu = "bdver4";
      break; // 60h-7Fh: Excavator
    }
    if (model >= 0x30 && model <= 0x3f) {
      cpu = "bdver3";
      break; // 30h-3Fh: Steamroller
    }
    if ((model >= 0x10 && model <= 0x1f) || model == 0x02) {
      cpu = "bdver2";
      break; // 02h, 10h-1Fh: Piledriver
    }
    if (model <= 0x0f) {
      break; // 00h-0Fh: Bulldozer
    }
    break;
  case 22:
    cpu = "btver2";
    break;
  case 23:
    cpu = "znver1";
    if ((model >= 0x30 && model <= 0x3f) || (model == 0x47) ||
        (model >= 0x60 && model <= 0x67) || (model >= 0x68 && model <= 0x6f) ||
        (model >= 0x70 && model <= 0x7f) || (model >= 0x84 && model <= 0x87) ||
        (model >= 0x90 && model <= 0x97) || (model >= 0x98 && model <= 0x9f) ||
        (model >= 0xa0 && model <= 0xaf)) {
      // Family 17h Models 30h-3Fh (Starship) Zen 2
      // Family 17h Models 47h (Cardinal) Zen 2
      // Family 17h Models 60h-67h (Renoir) Zen 2
      // Family 17h Models 68h-6Fh (Lucienne) Zen 2
      // Family 17h Models 70h-7Fh (Matisse) Zen 2
      // Family 17h Models 84h-87h (ProjectX) Zen 2
      // Family 17h Models 90h-97h (VanGogh) Zen 2
      // Family 17h Models 98h-9Fh (Mero) Zen 2
      // Family 17h Models A0h-AFh (Mendocino) Zen 2
      cpu = "znver2";
      break;
    }
    if ((model >= 0x10 && model <= 0x1f) || (model >= 0x20 && model <= 0x2f)) {
      // Family 17h Models 10h-1Fh (Raven1) Zen
      // Family 17h Models 10h-1Fh (Picasso) Zen+
      // Family 17h Models 20h-2Fh (Raven2 x86) Zen
      break;
    }
    break;
  case 25:
    cpu = "znver3";
    if (model <= 0x0f || (model >= 0x20 && model <= 0x2f) ||
        (model >= 0x30 && model <= 0x3f) || (model >= 0x40 && model <= 0x4f) ||
        (model >= 0x50 && model <= 0x5f)) {
      // Family 19h Models 00h-0Fh (Genesis, Chagall) Zen 3
      // Family 19h Models 20h-2Fh (Vermeer) Zen 3
      // Family 19h Models 30h-3Fh (Badami) Zen 3
      // Family 19h Models 40h-4Fh (Rembrandt) Zen 3+
      // Family 19h Models 50h-5Fh (Cezanne) Zen 3
      break;
    }
    if ((model >= 0x10 && model <= 0x1f) || (model >= 0x60 && model <= 0x6f) ||
        (model >= 0x70 && model <= 0x77) || (model >= 0x78 && model <= 0x7f) ||
        (model >= 0xa0 && model <= 0xaf)) {
      // Family 19h Models 10h-1Fh (Stones; Storm Peak) Zen 4
      // Family 19h Models 60h-6Fh (Raphael) Zen 4
      // Family 19h Models 70h-77h (Phoenix, Hawkpoint1) Zen 4
      // Family 19h Models 78h-7Fh (Phoenix 2, Hawkpoint2) Zen 4
      // Family 19h Models A0h-AFh (Stones-Dense) Zen 4
      cpu = "znver4";
      break; //  "znver4"
    }
    break; // family 19h
  case 26:
    cpu = "znver5";
    if (model <= 0x4f || (model >= 0x60 && model <= 0x77) ||
        (model >= 0xd0 && model <= 0xd7)) {
      // Models 00h-0Fh (Breithorn).
      // Models 10h-1Fh (Breithorn-Dense).
      // Models 20h-2Fh (Strix 1).
      // Models 30h-37h (Strix 2).
      // Models 38h-3Fh (Strix 3).
      // Models 40h-4Fh (Granite Ridge).
      // Models 60h-6Fh (Krackan1).
      // Models 70h-77h (Sarlak).
      // Models D0h-D7h (Annapurna).
      cpu = "znver5";
      break; //  "znver5"
    }
    if ((model >= 0x50 && model <= 0x5f) || (model >= 0x80 && model <= 0xcf) ||
        (model >= 0xd8 && model <= 0xe7)) {
      cpu = "znver6";
      break; //  "znver6"
    }
    break;

  default:
    break; // Unknown AMD CPU.
  }

  return cpu;
}
inline const char *x86_native_hygon(unsigned family, unsigned model, X86Features features) {
  (void)features;
  const char *cpu = nullptr;

  switch (family) {
  case 24:
    switch (model) {
    case 4:
      cpu = "c86-4g-m4";
      break; // c86-4g-m4
    case 6:
      cpu = "c86-4g-m6";
      break; // c86-4g-m6
    case 7:
      cpu = "c86-4g-m7";
      break; // c86-4g-m7
    case 8:
      cpu = "c86-4g-m8";
      break; // c86-4g-m8
    }
    break; // Hygon Family 18H
  default:
    break; // Unknown Hygon CPU.
  }

  return cpu;
}
inline X86Features x86_native_name_features(const port::X86NativeIo *io, unsigned ecx, unsigned edx, unsigned max_leaf) {
  X86Features features = {};
  unsigned eax = 0, ebx = 0;



  if ((edx >> 15) & 1)
    features.bits[X86_FEATURE_CMOV / 64] |= UINT64_C(1) << (X86_FEATURE_CMOV % 64);
  if ((edx >> 23) & 1)
    features.bits[X86_FEATURE_MMX / 64] |= UINT64_C(1) << (X86_FEATURE_MMX % 64);
  if ((edx >> 25) & 1)
    features.bits[X86_FEATURE_SSE / 64] |= UINT64_C(1) << (X86_FEATURE_SSE % 64);
  if ((edx >> 26) & 1)
    features.bits[X86_FEATURE_SSE2 / 64] |= UINT64_C(1) << (X86_FEATURE_SSE2 % 64);

  if ((ecx >> 0) & 1)
    features.bits[X86_FEATURE_SSE3 / 64] |= UINT64_C(1) << (X86_FEATURE_SSE3 % 64);
  if ((ecx >> 1) & 1)
    features.bits[X86_FEATURE_PCLMUL / 64] |= UINT64_C(1) << (X86_FEATURE_PCLMUL % 64);
  if ((ecx >> 9) & 1)
    features.bits[X86_FEATURE_SSSE3 / 64] |= UINT64_C(1) << (X86_FEATURE_SSSE3 % 64);
  if ((ecx >> 12) & 1)
    features.bits[X86_FEATURE_FMA / 64] |= UINT64_C(1) << (X86_FEATURE_FMA % 64);
  if ((ecx >> 19) & 1)
    features.bits[X86_FEATURE_SSE4_1 / 64] |= UINT64_C(1) << (X86_FEATURE_SSE4_1 % 64);
  if ((ecx >> 20) & 1) {
    features.bits[X86_FEATURE_SSE4_2 / 64] |= UINT64_C(1) << (X86_FEATURE_SSE4_2 % 64);
    features.bits[X86_FEATURE_CRC32 / 64] |= UINT64_C(1) << (X86_FEATURE_CRC32 % 64);
  }
  if ((ecx >> 23) & 1)
    features.bits[X86_FEATURE_POPCNT / 64] |= UINT64_C(1) << (X86_FEATURE_POPCNT % 64);
  if ((ecx >> 25) & 1)
    features.bits[X86_FEATURE_AES / 64] |= UINT64_C(1) << (X86_FEATURE_AES % 64);

  if ((ecx >> 22) & 1)
    features.bits[X86_FEATURE_MOVBE / 64] |= UINT64_C(1) << (X86_FEATURE_MOVBE % 64);

  // If CPUID indicates support for XSAVE, XRESTORE and AVX, and XGETBV
  // indicates that the AVX registers will be saved and restored on context
  // switch, then we have full AVX support.
  const unsigned avxbits = (1 << 27) | (1 << 28);
  bool has_avx = ((ecx & avxbits) == avxbits) && !port::x86_native_xcr0(io, &eax, &edx) &&
                ((eax & 0x6) == 0x6);
#if defined(__APPLE__)
  // Darwin lazily saves the AVX512 context on first use: trust that the OS will
  // save the AVX512 context if we use AVX512 instructions, even the bit is not
  // set right now.
  bool has_avx512_save = true;
#else
  // AVX512 requires additional context to be saved by the OS.
  bool has_avx512_save = has_avx && ((eax & 0xe0) == 0xe0);
#endif

  if (has_avx)
    features.bits[X86_FEATURE_AVX / 64] |= UINT64_C(1) << (X86_FEATURE_AVX % 64);

  bool has_leaf7 =
      max_leaf >= 0x7 && !port::x86_native_cpuid(io, 0x7, 0x0, &eax, &ebx, &ecx, &edx);

  if (has_leaf7 && ((ebx >> 3) & 1))
    features.bits[X86_FEATURE_BMI / 64] |= UINT64_C(1) << (X86_FEATURE_BMI % 64);
  if (has_leaf7 && ((ebx >> 5) & 1) && has_avx)
    features.bits[X86_FEATURE_AVX2 / 64] |= UINT64_C(1) << (X86_FEATURE_AVX2 % 64);
  if (has_leaf7 && ((ebx >> 8) & 1))
    features.bits[X86_FEATURE_BMI2 / 64] |= UINT64_C(1) << (X86_FEATURE_BMI2 % 64);
  if (has_leaf7 && ((ebx >> 16) & 1) && has_avx512_save) {
    features.bits[X86_FEATURE_AVX512F / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512F % 64);
  }
  if (has_leaf7 && ((ebx >> 17) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512DQ / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512DQ % 64);
  if (has_leaf7 && ((ebx >> 19) & 1))
    features.bits[X86_FEATURE_ADX / 64] |= UINT64_C(1) << (X86_FEATURE_ADX % 64);
  if (has_leaf7 && ((ebx >> 21) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512IFMA / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512IFMA % 64);
  if (has_leaf7 && ((ebx >> 23) & 1))
    features.bits[X86_FEATURE_CLFLUSHOPT / 64] |= UINT64_C(1) << (X86_FEATURE_CLFLUSHOPT % 64);
  if (has_leaf7 && ((ebx >> 28) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512CD / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512CD % 64);
  if (has_leaf7 && ((ebx >> 29) & 1))
    features.bits[X86_FEATURE_SHA / 64] |= UINT64_C(1) << (X86_FEATURE_SHA % 64);
  if (has_leaf7 && ((ebx >> 30) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512BW / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512BW % 64);
  if (has_leaf7 && ((ebx >> 31) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VL / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VL % 64);

  if (has_leaf7 && ((ecx >> 1) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VBMI / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VBMI % 64);
  if (has_leaf7 && ((ecx >> 6) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VBMI2 / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VBMI2 % 64);
  if (has_leaf7 && ((ecx >> 8) & 1))
    features.bits[X86_FEATURE_GFNI / 64] |= UINT64_C(1) << (X86_FEATURE_GFNI % 64);
  if (has_leaf7 && ((ecx >> 10) & 1) && has_avx)
    features.bits[X86_FEATURE_VPCLMULQDQ / 64] |= UINT64_C(1) << (X86_FEATURE_VPCLMULQDQ % 64);
  if (has_leaf7 && ((ecx >> 11) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VNNI / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VNNI % 64);
  if (has_leaf7 && ((ecx >> 12) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512BITALG / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512BITALG % 64);
  if (has_leaf7 && ((ecx >> 14) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VPOPCNTDQ / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VPOPCNTDQ % 64);

  if (has_leaf7 && ((edx >> 2) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX5124VNNIW / 64] |= UINT64_C(1) << (X86_FEATURE_AVX5124VNNIW % 64);
  if (has_leaf7 && ((edx >> 3) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX5124FMAPS / 64] |= UINT64_C(1) << (X86_FEATURE_AVX5124FMAPS % 64);
  if (has_leaf7 && ((edx >> 8) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512VP2INTERSECT / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512VP2INTERSECT % 64);

  // EAX from subleaf 0 is the maximum subleaf supported. Some CPUs don't
  // return all 0s for invalid subleaves so check the limit.
  bool has_leaf7_subleaf1 =
      has_leaf7 && eax >= 1 &&
      !port::x86_native_cpuid(io, 0x7, 0x1, &eax, &ebx, &ecx, &edx);
  if (has_leaf7_subleaf1 && ((eax >> 5) & 1) && has_avx512_save)
    features.bits[X86_FEATURE_AVX512BF16 / 64] |= UINT64_C(1) << (X86_FEATURE_AVX512BF16 % 64);

  unsigned max_ext_level{};
  port::x86_native_cpuid0(io, 0x80000000, &max_ext_level, &ebx, &ecx, &edx);

  bool has_ext_leaf1 = max_ext_level >= 0x80000001 &&
                     !port::x86_native_cpuid0(io, 0x80000001, &eax, &ebx, &ecx, &edx);
  if (has_ext_leaf1 && ((ecx >> 6) & 1))
    features.bits[X86_FEATURE_SSE4A / 64] |= UINT64_C(1) << (X86_FEATURE_SSE4A % 64);
  if (has_ext_leaf1 && ((ecx >> 11) & 1))
    features.bits[X86_FEATURE_XOP / 64] |= UINT64_C(1) << (X86_FEATURE_XOP % 64);
  if (has_ext_leaf1 && ((ecx >> 16) & 1))
    features.bits[X86_FEATURE_FMA4 / 64] |= UINT64_C(1) << (X86_FEATURE_FMA4 % 64);

  if (has_ext_leaf1 && ((edx >> 29) & 1))
    features.bits[X86_FEATURE_64BIT / 64] |= UINT64_C(1) << (X86_FEATURE_64BIT % 64);
  return features;
}
inline bool x86_native_values(const port::X86NativeIo *io, std::array<bool, X86_FEATURE_COUNT> &values) {
  unsigned eax = 0, ebx = 0, ecx = 0, edx = 0;
  unsigned max_level{};

  if (port::x86_native_cpuid0(io, 0, &max_level, &ebx, &ecx, &edx) || max_level < 1)
    return false;

  port::x86_native_cpuid0(io, 1, &eax, &ebx, &ecx, &edx);

  values[X86_FEATURE_CX8]    = (edx >>  8) & 1;
  values[X86_FEATURE_CMOV]   = (edx >> 15) & 1;
  values[X86_FEATURE_MMX]    = (edx >> 23) & 1;
  values[X86_FEATURE_FXSR]   = (edx >> 24) & 1;
  values[X86_FEATURE_SSE]    = (edx >> 25) & 1;
  values[X86_FEATURE_SSE2]   = (edx >> 26) & 1;

  values[X86_FEATURE_SSE3]   = (ecx >>  0) & 1;
  values[X86_FEATURE_PCLMUL] = (ecx >>  1) & 1;
  values[X86_FEATURE_SSSE3]  = (ecx >>  9) & 1;
  values[X86_FEATURE_CX16]   = (ecx >> 13) & 1;
  values[X86_FEATURE_SSE4_1] = (ecx >> 19) & 1;
  values[X86_FEATURE_SSE4_2] = (ecx >> 20) & 1;
  values[X86_FEATURE_CRC32]  = values[X86_FEATURE_SSE4_2];
  values[X86_FEATURE_MOVBE]  = (ecx >> 22) & 1;
  values[X86_FEATURE_POPCNT] = (ecx >> 23) & 1;
  values[X86_FEATURE_AES]    = (ecx >> 25) & 1;
  values[X86_FEATURE_RDRND]  = (ecx >> 30) & 1;

  // If CPUID indicates support for XSAVE, XRESTORE and AVX, and XGETBV
  // indicates that the AVX registers will be saved and restored on context
  // switch, then we have full AVX support.
  bool has_xsave = ((ecx >> 27) & 1) && !port::x86_native_xcr0(io, &eax, &edx);
  bool has_avxsave = has_xsave && ((ecx >> 28) & 1) && ((eax & 0x6) == 0x6);
#if defined(__APPLE__)
  // Darwin lazily saves the AVX512 context on first use: trust that the OS will
  // save the AVX512 context if we use AVX512 instructions, even the bit is not
  // set right now.
  bool has_avx512_save = true;
#else
  // AVX512 requires additional context to be saved by the OS.
  bool has_avx512_save = has_avxsave && ((eax & 0xe0) == 0xe0);
#endif
  // AMX requires additional context to be saved by the OS.
  const unsigned amxbits = (1 << 17) | (1 << 18);
  bool has_amxsave = has_xsave && ((eax & amxbits) == amxbits);
  // APX requires additional context to be saved by the OS.
  bool has_apxsave = has_xsave && ((eax >> 19) & 1);

  values[X86_FEATURE_AVX]   = has_avxsave;
  values[X86_FEATURE_FMA]   = ((ecx >> 12) & 1) && has_avxsave;
  // Only enable XSAVE if OS has enabled support for saving YMM state.
  values[X86_FEATURE_XSAVE] = ((ecx >> 26) & 1) && has_avxsave;
  values[X86_FEATURE_F16C]  = ((ecx >> 29) & 1) && has_avxsave;

  unsigned max_ext_level{};
  port::x86_native_cpuid0(io, 0x80000000, &max_ext_level, &ebx, &ecx, &edx);

  bool has_ext_leaf1 = max_ext_level >= 0x80000001 &&
                     !port::x86_native_cpuid0(io, 0x80000001, &eax, &ebx, &ecx, &edx);
  values[X86_FEATURE_SAHF]   = has_ext_leaf1 && ((ecx >>  0) & 1);
  values[X86_FEATURE_LZCNT]  = has_ext_leaf1 && ((ecx >>  5) & 1);
  values[X86_FEATURE_SSE4A]  = has_ext_leaf1 && ((ecx >>  6) & 1);
  values[X86_FEATURE_PRFCHW] = has_ext_leaf1 && ((ecx >>  8) & 1);
  values[X86_FEATURE_XOP]    = has_ext_leaf1 && ((ecx >> 11) & 1) && has_avxsave;
  values[X86_FEATURE_LWP]    = has_ext_leaf1 && ((ecx >> 15) & 1);
  values[X86_FEATURE_FMA4]   = has_ext_leaf1 && ((ecx >> 16) & 1) && has_avxsave;
  values[X86_FEATURE_TBM]    = has_ext_leaf1 && ((ecx >> 21) & 1);
  values[X86_FEATURE_MWAITX] = has_ext_leaf1 && ((ecx >> 29) & 1);

  values[X86_FEATURE_64BIT]  = has_ext_leaf1 && ((edx >> 29) & 1);

  // Miscellaneous memory related features, detected by
  // using the 0x80000008 leaf of the CPUID instruction
  bool has_ext_leaf8 = max_ext_level >= 0x80000008 &&
                     !port::x86_native_cpuid0(io, 0x80000008, &eax, &ebx, &ecx, &edx);
  values[X86_FEATURE_CLZERO]   = has_ext_leaf8 && ((ebx >> 0) & 1);
  values[X86_FEATURE_RDPRU]    = has_ext_leaf8 && ((ebx >> 4) & 1);
  values[X86_FEATURE_WBNOINVD] = has_ext_leaf8 && ((ebx >> 9) & 1);

  bool has_ext_leaf21 = max_ext_level >= 0x80000021 &&
                      !port::x86_native_cpuid0(io, 0x80000021, &eax, &ebx, &ecx, &edx);
  // AMD cpuid bit for prefetchi is different from Intel
  values[X86_FEATURE_PREFETCHI] = has_ext_leaf21 && ((eax >> 20) & 1);
  values[X86_FEATURE_AVX512BMM] = has_ext_leaf21 && ((eax >> 23) & 1) && has_avx512_save;

  bool has_leaf7 =
      max_level >= 7 && !port::x86_native_cpuid(io, 0x7, 0x0, &eax, &ebx, &ecx, &edx);

  values[X86_FEATURE_FSGSBASE]   = has_leaf7 && ((ebx >>  0) & 1);
  values[X86_FEATURE_SGX]        = has_leaf7 && ((ebx >>  2) & 1);
  values[X86_FEATURE_BMI]        = has_leaf7 && ((ebx >>  3) & 1);
  // AVX2 is only supported if we have the OS save support from AVX.
  values[X86_FEATURE_AVX2]       = has_leaf7 && ((ebx >>  5) & 1) && has_avxsave;
  values[X86_FEATURE_BMI2]       = has_leaf7 && ((ebx >>  8) & 1);
  values[X86_FEATURE_INVPCID]    = has_leaf7 && ((ebx >> 10) & 1);
  values[X86_FEATURE_RTM]        = has_leaf7 && ((ebx >> 11) & 1);
  // AVX512 is only supported if the OS supports the context save for it.
  values[X86_FEATURE_AVX512F]    = has_leaf7 && ((ebx >> 16) & 1) && has_avx512_save;
  values[X86_FEATURE_AVX512DQ]   = has_leaf7 && ((ebx >> 17) & 1) && has_avx512_save;
  values[X86_FEATURE_RDSEED]     = has_leaf7 && ((ebx >> 18) & 1);
  values[X86_FEATURE_ADX]        = has_leaf7 && ((ebx >> 19) & 1);
  values[X86_FEATURE_AVX512IFMA] = has_leaf7 && ((ebx >> 21) & 1) && has_avx512_save;
  values[X86_FEATURE_CLFLUSHOPT] = has_leaf7 && ((ebx >> 23) & 1);
  values[X86_FEATURE_CLWB]       = has_leaf7 && ((ebx >> 24) & 1);
  values[X86_FEATURE_AVX512CD]   = has_leaf7 && ((ebx >> 28) & 1) && has_avx512_save;
  values[X86_FEATURE_SHA]        = has_leaf7 && ((ebx >> 29) & 1);
  values[X86_FEATURE_AVX512BW]   = has_leaf7 && ((ebx >> 30) & 1) && has_avx512_save;
  values[X86_FEATURE_AVX512VL]   = has_leaf7 && ((ebx >> 31) & 1) && has_avx512_save;

  values[X86_FEATURE_AVX512VBMI]      = has_leaf7 && ((ecx >>  1) & 1) && has_avx512_save;
  values[X86_FEATURE_PKU]             = has_leaf7 && ((ecx >>  4) & 1);
  values[X86_FEATURE_WAITPKG]         = has_leaf7 && ((ecx >>  5) & 1);
  values[X86_FEATURE_AVX512VBMI2]     = has_leaf7 && ((ecx >>  6) & 1) && has_avx512_save;
  values[X86_FEATURE_SHSTK]           = has_leaf7 && ((ecx >>  7) & 1);
  values[X86_FEATURE_GFNI]            = has_leaf7 && ((ecx >>  8) & 1);
  values[X86_FEATURE_VAES]            = has_leaf7 && ((ecx >>  9) & 1) && has_avxsave;
  values[X86_FEATURE_VPCLMULQDQ]      = has_leaf7 && ((ecx >> 10) & 1) && has_avxsave;
  values[X86_FEATURE_AVX512VNNI]      = has_leaf7 && ((ecx >> 11) & 1) && has_avx512_save;
  values[X86_FEATURE_AVX512BITALG]    = has_leaf7 && ((ecx >> 12) & 1) && has_avx512_save;
  values[X86_FEATURE_AVX512VPOPCNTDQ] = has_leaf7 && ((ecx >> 14) & 1) && has_avx512_save;
  values[X86_FEATURE_RDPID]           = has_leaf7 && ((ecx >> 22) & 1);
  values[X86_FEATURE_KL]              = has_leaf7 && ((ecx >> 23) & 1); // key locker
  values[X86_FEATURE_CLDEMOTE]        = has_leaf7 && ((ecx >> 25) & 1);
  values[X86_FEATURE_MOVDIRI]         = has_leaf7 && ((ecx >> 27) & 1);
  values[X86_FEATURE_MOVDIR64B]       = has_leaf7 && ((ecx >> 28) & 1);
  values[X86_FEATURE_ENQCMD]          = has_leaf7 && ((ecx >> 29) & 1);

  values[X86_FEATURE_UINTR]           = has_leaf7 && ((edx >> 5) & 1);
  values[X86_FEATURE_AVX512VP2INTERSECT] =
      has_leaf7 && ((edx >> 8) & 1) && has_avx512_save;
  values[X86_FEATURE_SERIALIZE]       = has_leaf7 && ((edx >> 14) & 1);
  values[X86_FEATURE_TSXLDTRK]        = has_leaf7 && ((edx >> 16) & 1);
  // There are two CPUID leafs which information associated with the pconfig
  // instruction:
  // EAX=0x7, ECX=0x0 indicates the availability of the instruction (via the 18th
  // bit of EDX), while the EAX=0x1b leaf returns information on the
  // availability of specific pconfig leafs.
  // The target feature here only refers to the the first of these two.
  // Users might need to check for the availability of specific pconfig
  // leaves using cpuid, since that information is ignored while
  // detecting features using the "-march=native" flag.
  // For more info, see X86 ISA docs.
  values[X86_FEATURE_PCONFIG] = has_leaf7 && ((edx >> 18) & 1);
  values[X86_FEATURE_AMX_BF16]   = has_leaf7 && ((edx >> 22) & 1) && has_amxsave;
  values[X86_FEATURE_AVX512FP16] = has_leaf7 && ((edx >> 23) & 1) && has_avx512_save;
  values[X86_FEATURE_AMX_TILE]   = has_leaf7 && ((edx >> 24) & 1) && has_amxsave;
  values[X86_FEATURE_AMX_INT8]   = has_leaf7 && ((edx >> 25) & 1) && has_amxsave;
  // EAX from subleaf 0 is the maximum subleaf supported. Some CPUs don't
  // return all 0s for invalid subleaves so check the limit.
  bool has_leaf7_subleaf1 =
      has_leaf7 && eax >= 1 &&
      !port::x86_native_cpuid(io, 0x7, 0x1, &eax, &ebx, &ecx, &edx);
  values[X86_FEATURE_SHA512]     = has_leaf7_subleaf1 && ((eax >> 0) & 1);
  values[X86_FEATURE_SM3]        = has_leaf7_subleaf1 && ((eax >> 1) & 1);
  values[X86_FEATURE_SM4]        = has_leaf7_subleaf1 && ((eax >> 2) & 1);
  values[X86_FEATURE_RAOINT]     = has_leaf7_subleaf1 && ((eax >> 3) & 1);
  values[X86_FEATURE_AVXVNNI]    = has_leaf7_subleaf1 && ((eax >> 4) & 1) && has_avxsave;
  values[X86_FEATURE_AVX512BF16] = has_leaf7_subleaf1 && ((eax >> 5) & 1) && has_avx512_save;
  values[X86_FEATURE_AMX_FP16]   = has_leaf7_subleaf1 && ((eax >> 21) & 1) && has_amxsave;
  values[X86_FEATURE_CMPCCXADD]  = has_leaf7_subleaf1 && ((eax >> 7) & 1);
  values[X86_FEATURE_HRESET]     = has_leaf7_subleaf1 && ((eax >> 22) & 1);
  values[X86_FEATURE_AVXIFMA]    = has_leaf7_subleaf1 && ((eax >> 23) & 1) && has_avxsave;
  values[X86_FEATURE_MOVRS] = has_leaf7_subleaf1 && ((eax >> 31) & 1);
  values[X86_FEATURE_AVXVNNIINT8] = has_leaf7_subleaf1 && ((edx >> 4) & 1) && has_avxsave;
  values[X86_FEATURE_AVXNECONVERT] = has_leaf7_subleaf1 && ((edx >> 5) & 1) && has_avxsave;
  values[X86_FEATURE_AMX_COMPLEX] = has_leaf7_subleaf1 && ((edx >> 8) & 1) && has_amxsave;
  values[X86_FEATURE_AVXVNNIINT16] = has_leaf7_subleaf1 && ((edx >> 10) & 1) && has_avxsave;
  values[X86_FEATURE_PREFETCHI] |= has_leaf7_subleaf1 && ((edx >> 14) & 1);
  values[X86_FEATURE_USERMSR]  = has_leaf7_subleaf1 && ((edx >> 15) & 1);
  bool has_avx10 = has_leaf7_subleaf1 && ((edx >> 19) & 1);
  bool has_apxf = has_leaf7_subleaf1 && ((edx >> 21) & 1) && has_apxsave;
  values[X86_FEATURE_EGPR] = has_apxf;
  // TODO: We may need to check OS or MSVC version once unwinder opcodes
  // support PUSH2/POP2/PPX.
  values[X86_FEATURE_PUSH2POP2] = has_apxf;
  values[X86_FEATURE_PPX] = has_apxf;
  values[X86_FEATURE_NDD] = has_apxf;
  values[X86_FEATURE_CCMP] = has_apxf;
  values[X86_FEATURE_NF] = has_apxf;
  values[X86_FEATURE_CF] = has_apxf;
  values[X86_FEATURE_ZU] = has_apxf;
  values[X86_FEATURE_JMPABS] = has_apxf;

  bool has_leaf_d = max_level >= 0xd &&
                  !port::x86_native_cpuid(io, 0xd, 0x1, &eax, &ebx, &ecx, &edx);

  // Only enable XSAVE if OS has enabled support for saving YMM state.
  values[X86_FEATURE_XSAVEOPT] = has_leaf_d && ((eax >> 0) & 1) && has_avxsave;
  values[X86_FEATURE_XSAVEC]   = has_leaf_d && ((eax >> 1) & 1) && has_avxsave;
  values[X86_FEATURE_XSAVES]   = has_leaf_d && ((eax >> 3) & 1) && has_avxsave;

  bool has_leaf14 = max_level >= 0x14 &&
                  !port::x86_native_cpuid(io, 0x14, 0x0, &eax, &ebx, &ecx, &edx);

  values[X86_FEATURE_PTWRITE] = has_leaf14 && ((ebx >> 4) & 1);

  bool has_leaf19 =
      max_level >= 0x19 && !port::x86_native_cpuid0(io, 0x19, &eax, &ebx, &ecx, &edx);
  values[X86_FEATURE_WIDEKL] = has_leaf7 && has_leaf19 && ((ebx >> 2) & 1);

  bool has_leaf1_e = max_level >= 0x1e &&
                   !port::x86_native_cpuid(io, 0x1e, 0x1, &eax, &ebx, &ecx, &edx);
  values[X86_FEATURE_AMX_FP8] = has_leaf1_e && ((eax >> 4) & 1) && has_amxsave;
  values[X86_FEATURE_AMX_AVX512] = has_leaf1_e && ((eax >> 7) & 1) && has_amxsave;
  values[X86_FEATURE_AMX_MOVRS] = has_leaf1_e && ((eax >> 8) & 1) && has_amxsave;

  bool has_leaf24 = max_level >= 0x24 &&
                   !port::x86_native_cpuid(io, 0x24, 0x0, &eax, &ebx, &ecx, &edx);

  int avx10_ver = 0;
  if (has_leaf24)
    avx10_ver = static_cast<int>(ebx & 0xff);
  values[X86_FEATURE_AVX10_1] = has_avx10 && avx10_ver >= 1;
  values[X86_FEATURE_AVX10_2] = has_avx10 && avx10_ver >= 2;

  return true;
}
/* the features x86_native_values decides, by id */
inline constexpr auto x86_native_known = std::to_array<unsigned>({
X86_FEATURE_64BIT,X86_FEATURE_ADX,X86_FEATURE_AES,X86_FEATURE_AMX_AVX512,X86_FEATURE_AMX_BF16,X86_FEATURE_AMX_COMPLEX,X86_FEATURE_AMX_FP16,X86_FEATURE_AMX_FP8,X86_FEATURE_AMX_INT8,X86_FEATURE_AMX_MOVRS,X86_FEATURE_AMX_TILE,X86_FEATURE_AVX,X86_FEATURE_AVX10_1,X86_FEATURE_AVX10_2,X86_FEATURE_AVX2,X86_FEATURE_AVX512BF16,X86_FEATURE_AVX512BITALG,X86_FEATURE_AVX512BMM,X86_FEATURE_AVX512BW,X86_FEATURE_AVX512CD,X86_FEATURE_AVX512DQ,X86_FEATURE_AVX512F,X86_FEATURE_AVX512FP16,X86_FEATURE_AVX512IFMA,X86_FEATURE_AVX512VBMI,X86_FEATURE_AVX512VBMI2,X86_FEATURE_AVX512VL,X86_FEATURE_AVX512VNNI,X86_FEATURE_AVX512VP2INTERSECT,X86_FEATURE_AVX512VPOPCNTDQ,X86_FEATURE_AVXIFMA,X86_FEATURE_AVXNECONVERT,X86_FEATURE_AVXVNNI,X86_FEATURE_AVXVNNIINT16,X86_FEATURE_AVXVNNIINT8,X86_FEATURE_BMI,X86_FEATURE_BMI2,X86_FEATURE_CCMP,X86_FEATURE_CF,X86_FEATURE_CLDEMOTE,X86_FEATURE_CLFLUSHOPT,X86_FEATURE_CLWB,X86_FEATURE_CLZERO,X86_FEATURE_CMOV,X86_FEATURE_CMPCCXADD,X86_FEATURE_CRC32,X86_FEATURE_CX16,X86_FEATURE_CX8,X86_FEATURE_EGPR,X86_FEATURE_ENQCMD,X86_FEATURE_F16C,X86_FEATURE_FMA,X86_FEATURE_FMA4,X86_FEATURE_FSGSBASE,X86_FEATURE_FXSR,X86_FEATURE_GFNI,X86_FEATURE_HRESET,X86_FEATURE_INVPCID,X86_FEATURE_JMPABS,X86_FEATURE_KL,X86_FEATURE_LWP,X86_FEATURE_LZCNT,X86_FEATURE_MMX,X86_FEATURE_MOVBE,X86_FEATURE_MOVDIR64B,X86_FEATURE_MOVDIRI,X86_FEATURE_MOVRS,X86_FEATURE_MWAITX,X86_FEATURE_NDD,X86_FEATURE_NF,X86_FEATURE_PCLMUL,X86_FEATURE_PCONFIG,X86_FEATURE_PKU,X86_FEATURE_POPCNT,X86_FEATURE_PPX,X86_FEATURE_PREFETCHI,X86_FEATURE_PRFCHW,X86_FEATURE_PTWRITE,X86_FEATURE_PUSH2POP2,X86_FEATURE_RAOINT,X86_FEATURE_RDPID,X86_FEATURE_RDPRU,X86_FEATURE_RDRND,X86_FEATURE_RDSEED,X86_FEATURE_RTM,X86_FEATURE_SAHF,X86_FEATURE_SERIALIZE,X86_FEATURE_SGX,X86_FEATURE_SHA,X86_FEATURE_SHA512,X86_FEATURE_SHSTK,X86_FEATURE_SM3,X86_FEATURE_SM4,X86_FEATURE_SSE,X86_FEATURE_SSE2,X86_FEATURE_SSE3,X86_FEATURE_SSE4_1,X86_FEATURE_SSE4_2,X86_FEATURE_SSE4A,X86_FEATURE_SSSE3,X86_FEATURE_TBM,X86_FEATURE_TSXLDTRK,X86_FEATURE_UINTR,X86_FEATURE_USERMSR,X86_FEATURE_VAES,X86_FEATURE_VPCLMULQDQ,X86_FEATURE_WAITPKG,X86_FEATURE_WBNOINVD,X86_FEATURE_WIDEKL,X86_FEATURE_XOP,X86_FEATURE_XSAVE,X86_FEATURE_XSAVEC,X86_FEATURE_XSAVEOPT,X86_FEATURE_XSAVES,X86_FEATURE_ZU
});

} // namespace port
