/* rq_table_test — libmad's Layer III requantization table, computed at start-up since Addendum 55 (src/mp3/layer3.c,
 * mdj_rq_table_init) instead of compiled in, is the table libmad shipped: all 8207 entries of src/mp3/rq_table.dat,
 * mantissa and exponent, bit for bit. The test includes layer3.c itself, so it reads the very table the player decodes
 * with, as the constructor left it before main(). Run on the host, as a 32-bit x86 binary and, under qemu-arm, as the
 * unit runs it (software double arithmetic). III_requantize, which reads the table, is checked on values that do not
 * overflow mad_fixed_t against value^(4/3) * 2^(exp/4) taken from rq_table.dat.
 *   build: cc -DHAVE_CONFIG_H -Isrc/mp3 tests/rq_table_test.c src/mp3/bit.c src/mp3/fixed.c src/mp3/huffman.c
 *   rq_table_test   -> "ALL RQ TABLE TESTS PASSED"; exit code = failures */
#include "layer3.c"
#include <stdio.h>

static struct fixedfloat const rq_ref[8207] = {
# include "rq_table.dat"
};

int main(void)
{
  unsigned int x, bad = 0, first = 0;
  int fails = 0;

  for (x = 0; x < 8207; ++x)
    if (rq_table[x].mantissa != rq_ref[x].mantissa || rq_table[x].exponent != rq_ref[x].exponent) {
      if (!bad++) first = x;
    }
  if (bad) {
    printf("  FAIL %u of 8207 entries differ from rq_table.dat; the first, x = %u: mantissa 0x%08lx exponent %u, "
           "rq_table.dat 0x%08lx %u\n", bad, first, (unsigned long) rq_table[first].mantissa,
           (unsigned) rq_table[first].exponent, (unsigned long) rq_ref[first].mantissa, (unsigned) rq_ref[first].exponent);
    ++fails;
  }
  else
    printf("  ok   all 8207 entries == rq_table.dat (mantissa and exponent)\n");

  /* the decoder's use of it: III_requantize(value, exp) = value^(4/3) * 2^(exp/4) in mad_fixed_t (28 fraction bits),
     to the 27 significant bits the table keeps (exp/4 non-integer: times root_table, a rounded fixed-point product) */
  {
    static unsigned int const vals[] = { 1, 2, 3, 15, 16, 100, 1000, 4096, 8206 };
    static signed int const exps[] = { -80, -71, -60, -45, -40, -21, -12, -6, -1, 0 };
    unsigned int i, j, worst = 0, n = 0;

    for (i = 0; i < sizeof vals / sizeof vals[0]; ++i)
      for (j = 0; j < sizeof exps / sizeof exps[0]; ++j) {
        mad_fixed_t got = III_requantize(vals[i], exps[j]);
        double w = rq_ref[vals[i]].mantissa;  /* value^(4/3) in LSB of 2^-28, from the shipped table */
        int k;

        for (k = 0; k < rq_ref[vals[i]].exponent; ++k)
          w *= 2.0;
        for (k = 0; k < (exps[j] < 0 ? -exps[j] : exps[j]); ++k)
          w *= exps[j] < 0 ? 0.8408964152537145 : 1.189207115002721;  /* 2^(-1/4), 2^(1/4) */
        if (w >= 1.9e9)
          continue;  /* past MAD_F_MAX: libmad's own overflow rule */
        ++n;
        {
          double d = (double) got - w;
          unsigned int u;

          if (d < 0) d = -d;
          u = d > 4e9 ? 4000000000u : (unsigned int) (d + 0.5);
          if (u > worst) worst = u;
          /* the table keeps 27 significant bits, the root table's product 28 fraction bits: allow 2^-26 relative + 2 LSB */
          if (d > w / 67108864.0 + 2.0) {
            printf("  FAIL III_requantize(%u, %d) = %ld, x^(4/3) * 2^(exp/4) = %.1f (in LSB of 2^-28)\n", vals[i], exps[j],
                   (long) got, w);
            ++fails;
          }
        }
      }
    if (n < 30) {
      printf("  FAIL only %u (value, exp) pairs in range\n", n);
      ++fails;
    }
    printf("  ..   III_requantize on %u (value, exp) pairs within 2^-26 relative + 2 LSB of value^(4/3) * 2^(exp/4) "
           "(largest difference %u LSB)\n", n, worst);
  }

  if (fails)
    printf("RQ TABLE TESTS: %d failure(s)\n", fails);
  else
    printf("ALL RQ TABLE TESTS PASSED\n");
  return fails;
}
