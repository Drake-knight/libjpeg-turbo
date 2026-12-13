/*
 * fdct12_bound.c - verify the range of the 12-bit integer forward DCT outputs
 *
 * Copyright (C) 2026, Vishal Jakhar.
 * For conditions of distribution and use, see the accompanying README.ijg
 * file.
 *
 * jquanti12-avx2.asm relies on |x| < 2^22 for the outputs of the 12-bit
 * accurate (islow) and fast (ifast) integer forward DCTs, given inputs in
 * [-34816, 30719] (any 16-bit sample minus CENTERJ12SAMPLE.)  This program
 * searches for the largest output magnitude of the library's actual DCT
 * implementations:  for each of the 64 outputs and both signs, it starts from
 * the extreme-valued input block whose signs match the DCT basis function and
 * then greedily flips inputs between the two extremes while the output
 * magnitude increases.  A random search follows.
 */

#define BITS_IN_JSAMPLE  12
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jdct.h"
#include <math.h>
#include <stdint.h>

#define LO  (-32768L - 2048L)
#define HI  (32767L - 2048L)

static long run(void (*fdct)(DCTELEM *), const long *in, int k)
{
  DCTELEM d[DCTSIZE2];
  int i;
  for (i = 0; i < DCTSIZE2; i++) d[i] = in[i];
  (*fdct)(d);
  return labs((long)d[k]);
}

static double basis(int u, int x)
{
  return cos((2 * x + 1) * u * M_PI / 16) * (u ? 0.5 : sqrt(0.125));
}

static uint64_t rs = 0x2545F4914F6CDD1DULL;
static uint64_t rng(void)
{
  rs ^= rs >> 12;  rs ^= rs << 25;  rs ^= rs >> 27;
  return rs * 2685821657736338717ULL;
}

static long search(const char *name, void (*fdct)(DCTELEM *), long doc_bound)
{
  long best = 0, in[DCTSIZE2], cur;
  int k, s, i, improved, r;

  for (k = 0; k < DCTSIZE2; k++) {
    for (s = 0; s < 2; s++) {
      for (i = 0; i < DCTSIZE2; i++) {
        double w = basis(k / 8, i / 8) * basis(k % 8, i % 8);
        in[i] = ((w > 0) ^ s) ? HI : LO;
      }
      cur = run(fdct, in, k);
      do {
        improved = 0;
        for (i = 0; i < DCTSIZE2; i++) {
          long v;
          in[i] = (in[i] == HI) ? LO : HI;
          v = run(fdct, in, k);
          if (v > cur) { cur = v;  improved = 1; }
          else in[i] = (in[i] == HI) ? LO : HI;
        }
      } while (improved);
      if (cur > best) best = cur;
    }
  }
  for (r = 0; r < 200000; r++) {
    for (i = 0; i < DCTSIZE2; i++) {
      uint64_t x = rng();
      in[i] = (x & 3) ? ((x & 4) ? HI : LO) : LO + (long)((x >> 8) % (HI - LO + 1));
    }
    for (k = 0; k < DCTSIZE2; k++) {
      cur = run(fdct, in, k);
      if (cur > best) best = cur;
    }
  }
  printf("  %-6s max |output| found = %8ld   documented bound = %8ld   2^22 = %ld\n",
         name, best, doc_bound, 1L << 22);
  return best;
}

int main(void)
{
  long islow = search("islow", jpeg12_fdct_islow, 2228224L);
  long ifast = search("ifast", jpeg12_fdct_ifast, 3519796L);
  int ok = islow <= 2228224L && ifast <= 3519796L && ifast < (1L << 22);
  printf("%s\n", ok ? "PASSED" : "FAILED");
  return ok ? 0 : 1;
}
