/* atomics_test — the player's __sync helpers (src/atomics_mt.c, Addendum 55) are atomic. ARMv5 has no atomic
 * instruction, so every compare-and-swap, exchange, fetch-and-add and acquire or release access the compiler emits for
 * the player — and the lock of zig's malloc — is a call into them. Threads that really run in parallel (qemu-arm runs
 * each guest thread on a host core) hammer each helper on shared words and check what only an atomic operation keeps:
 *   - fetch-and-add and compare-and-swap loops of 1, 2 and 4 bytes lose no increment, and a 1- or 2-byte one leaves the
 *     other bytes of its word alone (four threads each own one byte of a word, two each own one half of another);
 *   - exchanges of 1, 2 and 4 bytes conserve values: threads swap the tokens they hold with a shared slot, and at the
 *     end the tokens held plus the slot are the tokens there were, each once;
 *   - a byte spinlock (test-and-set, released by a release store) keeps a plain counter exact;
 *   - acquire / release message passing: a writer fills a record and publishes it with a release store, readers that
 *     see it with an acquire load see the whole record (on an x86 host, which keeps stores in order by itself, that
 *     shows the helpers carry the values through, not that they order anything; on the unit's one core program order is
 *     the order); every read is checked, also one made before the writer's first round: the record starts whole, as seq
 *     0 says it is (since release A60, FINDINGS Addendum 87 §2: it started all zero, and a reader that ran first
 *     counted it as torn, a failure of the test by chance under host load, test player 6f2's last check, L4; a seq that
 *     a helper fails to carry through, left at 0, still shows as torn records);
 *   - malloc and free from every thread at once: each block keeps the pattern its owner wrote until its owner frees it.
 * First, one thread: the compiler passes a 1- or 2-byte value in a register whose upper bits it leaves as they are (an
 * expected 0xff as 0xffffffff, o + 1 as 0x100 when o is 0xff): the helpers must still compare and store just the byte
 * or half, and give back the old value zero-extended — the first version of atomics_mt.c did not (its uint8_t
 * parameters let the compiler drop the masks: a byte that wrapped carried into the next one).
 * Linked with atomics.c instead (non-atomic: a load, a compare, a store), the one-thread checks catch its 0xff compare
 * and the threaded ones lose updates, or the spinlock deadlocks on a release overwritten by a racing test-and-set
 * (Addendum 55).
 *   build: $ARM -Isrc -o atomics_test.armv5 tests/atomics_test.c src/atomics_mt.c -lpthread; run under qemu-arm
 *   atomics_test [ROUNDS [threads]]   -> "ALL ATOMICS TESTS PASSED"; exit code 1 when a check fails */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

enum { T = 4 };

static unsigned rounds = 200000;

static volatile uint32_t add32;                                 /* fetch-and-add */
static volatile uint32_t cas32, bcas32;                         /* 4-byte compare-and-swap loops (value / bool) */
static volatile uint8_t cas8[4] __attribute__((aligned(4)));    /* thread i: byte i, 1-byte CAS (value) */
static volatile uint8_t bcas8[4] __attribute__((aligned(4)));   /* thread i: byte i, 1-byte CAS (bool) */
static volatile uint16_t cas16[2] __attribute__((aligned(4)));  /* threads 0,1: half 0,1, 2-byte CAS (value) */
static volatile uint16_t bcas16[2] __attribute__((aligned(4))); /* threads 2,3: half 0,1, 2-byte CAS (bool) */
static volatile uint8_t slot8[4] __attribute__((aligned(4)));   /* exchange slots: byte 1 (the rest must stay 0xa5) */
static volatile uint16_t slot16[2] __attribute__((aligned(4))); /* half 1 (half 0 must stay 0x5a5a) */
static volatile uint32_t slot32;
static volatile uint8_t lock8; /* a byte spinlock */
static uint32_t locked_count;  /* plain, under lock8 */

/* published by seq (release), read after it (acquire); whole from the start: the record an even seq of 0 stands for,
 * round 0's, there before any thread runs (release A60: all zero until then, it read as torn whenever a reader ran
 * before the writer's first round; FINDINGS Addendum 87 §2) */
static struct {
  uint32_t a, b, c, d;
} rec = {0, 0, 0x5a5a5a5au, 0xffffffffu};

static volatile uint32_t seq;
static volatile uint32_t torn, seen; /* readers: records seen whole / torn */
static volatile uint32_t heap_bad;

static uint32_t rnd(uint32_t *s) {
  *s ^= *s << 13;
  *s ^= *s >> 17;
  *s ^= *s << 5;
  return *s;
}

static void *worker(void *arg) {
  unsigned id = (unsigned)(uintptr_t)arg;
  uint32_t s = 0x9e3779b9u * (id + 1);
  /* held tokens */
  uint8_t h8 = (uint8_t)(id + 1);
  uint16_t h16 = (uint16_t)(0x100 * (id + 1));
  uint32_t h32 = 0x10000u * (id + 1);

  enum { LIVE = 8 };

  unsigned char *blk[LIVE] = {0};
  size_t len[LIVE] = {0};
  for (unsigned n = 0; n < rounds; n++) {
    __sync_fetch_and_add(&add32, 1);
    {
      uint32_t o;
      do
        o = cas32;
      while (__sync_val_compare_and_swap(&cas32, o, o + 1) != o);
    }
    {
      uint32_t o;
      do
        o = bcas32;
      while (!__sync_bool_compare_and_swap(&bcas32, o, o + 1));
    }
    {
      uint8_t o;
      do
        o = cas8[id];
      while (__sync_val_compare_and_swap(&cas8[id], o, (uint8_t)(o + 1)) != o);
    }
    {
      uint8_t o;
      do
        o = bcas8[id];
      while (!__sync_bool_compare_and_swap(&bcas8[id], o, (uint8_t)(o + 1)));
    }
    if (id < 2) {
      uint16_t o;
      do
        o = cas16[id];
      while (__sync_val_compare_and_swap(&cas16[id], o, (uint16_t)(o + 1)) != o);
    } else {
      uint16_t o;
      do
        o = bcas16[id - 2];
      while (!__sync_bool_compare_and_swap(&bcas16[id - 2], o, (uint16_t)(o + 1)));
    }
    h8 = __sync_lock_test_and_set(&slot8[1], h8);
    h16 = __sync_lock_test_and_set(&slot16[1], h16);
    h32 = __sync_lock_test_and_set(&slot32, h32);
    while (__sync_lock_test_and_set(&lock8, 1))
      ;
    locked_count++;
    __atomic_store_n(&lock8, 0, __ATOMIC_RELEASE);
    if (id == 0) { /* the writer: an odd seq while writing, even when whole */
      uint32_t q = __atomic_load_n(&seq, __ATOMIC_RELAXED);
      __atomic_store_n(&seq, q + 1, __ATOMIC_RELEASE);
      rec.a = n;
      rec.b = n * 3u;
      rec.c = n ^ 0x5a5a5a5au;
      rec.d = ~n;
      __atomic_store_n(&seq, q + 2, __ATOMIC_RELEASE);
    } else { /* readers: retry while odd or changed */
      uint32_t q0 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
      if (!(q0 & 1)) {
        uint32_t a = rec.a, b = rec.b, c = rec.c, d = rec.d;
        uint32_t q1 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
        if (q1 == q0) {
          __sync_fetch_and_add(&seen, 1);
          if (b != a * 3u || c != (a ^ 0x5a5a5a5au) || d != ~a)
            __sync_fetch_and_add(&torn, 1);
        }
      }
    }
    if (n % 4 == 0) { /* the heap: free one block (its pattern intact), take another */
      unsigned k = rnd(&s) % LIVE;
      if (blk[k]) {
        for (size_t i = 0; i < len[k]; i++)
          if (blk[k][i] != (unsigned char)(id * 17 + k)) {
            __sync_fetch_and_add(&heap_bad, 1);
            break;
          }
        free(blk[k]);
      }
      len[k] = 1 + rnd(&s) % 3000;
      blk[k] = malloc(len[k]);
      if (!blk[k]) {
        __sync_fetch_and_add(&heap_bad, 1);
        len[k] = 0;
      } else
        memset(blk[k], (int)(id * 17 + k), len[k]);
    }
  }
  for (unsigned k = 0; k < LIVE; k++)
    if (blk[k]) {
      for (size_t i = 0; i < len[k]; i++)
        if (blk[k][i] != (unsigned char)(id * 17 + k)) {
          __sync_fetch_and_add(&heap_bad, 1);
          break;
        }
      free(blk[k]);
    }
  /* the tokens this thread ends with */
  uint32_t *held = malloc(3 * sizeof *held);
  if (!held)
    return 0;
  held[0] = h8;
  held[1] = h16;
  held[2] = h32;
  return held;
}

static volatile uint8_t one8[4] __attribute__((aligned(4)));
static volatile uint16_t one16[2] __attribute__((aligned(4)));
static volatile int8_t sone8[4] __attribute__((aligned(4)));

static void one_thread(void) { /* values with upper bits set in their registers */
  one8[0] = 0x11;
  one8[1] = 0xff;
  one8[2] = 0x33;
  one8[3] = 0x44;
  uint8_t r = __sync_val_compare_and_swap(&one8[1], (uint8_t)0xff, (uint8_t)0x00);
  CHECK(
      r == 0xff && one8[1] == 0x00 && one8[0] == 0x11 && one8[2] == 0x33,
      "1-byte CAS expecting 0xff (passed as 0xffffffff): swapped, returned 0xff, neighbours kept (%02x: %02x %02x %02x %02x)",
      r, one8[0], one8[1], one8[2], one8[3]);
  one8[2] = 0xff;
  {
    uint8_t o = one8[2];
    r = __sync_val_compare_and_swap(&one8[2], o, (uint8_t)(o + 1));
  }
  CHECK(r == 0xff && one8[2] == 0x00 && one8[3] == 0x44 && one8[1] == 0x00,
        "1-byte CAS 0xff -> 0xff + 1: stores 0x00, no carry into the next byte (%02x %02x %02x %02x)", one8[0], one8[1],
        one8[2], one8[3]);
  r = __sync_lock_test_and_set(&one8[3], (uint8_t)0xff);
  CHECK(r == 0x44 && one8[3] == 0xff && one8[2] == 0x00,
        "1-byte exchange of 0xff: returned the old 0x44, byte set, neighbours kept");
  CHECK(!__sync_bool_compare_and_swap(&one8[0], (uint8_t)0xff, (uint8_t)0x22) && one8[0] == 0x11 &&
            __sync_bool_compare_and_swap(&one8[3], (uint8_t)0xff, (uint8_t)0x80) && one8[3] == 0x80,
        "1-byte bool CAS: refuses a wrong 0xff, takes a right one");
  one16[0] = 0xffff;
  one16[1] = 0x1234;
  {
    uint16_t o = one16[0];
    uint16_t q = __sync_val_compare_and_swap(&one16[0], o, (uint16_t)(o + 1));
    CHECK(q == 0xffff && one16[0] == 0 && one16[1] == 0x1234,
          "2-byte CAS 0xffff -> 0xffff + 1: stores 0, no carry into the other half (%04x %04x)", one16[0], one16[1]);
  }
  {
    uint16_t q = __sync_lock_test_and_set(&one16[1], (uint16_t)0xfffe);
    CHECK(q == 0x1234 && one16[1] == 0xfffe && one16[0] == 0,
          "2-byte exchange of 0xfffe: old value back, the other half kept");
  }
  sone8[0] = 1;
  sone8[1] = -1;
  sone8[2] = 7;
  {
    int8_t q = __sync_val_compare_and_swap(&sone8[1], (int8_t)-1, (int8_t)-128);
    CHECK(q == -1 && sone8[1] == -128 && sone8[0] == 1 && sone8[2] == 7,
          "signed 1-byte CAS -1 -> -128: swapped, -1 returned, neighbours kept (%d %d %d)", sone8[0], sone8[1],
          sone8[2]);
  }
  {
    int n = 0;
    for (int i = 0; i < 300; i++) {
      int8_t o;
      do
        o = sone8[2];
      while (__sync_val_compare_and_swap(&sone8[2], o, (int8_t)(o + 1)) != o);
      n++;
    }
    CHECK(sone8[2] == (int8_t)(7 + 300) && sone8[1] == -128 && sone8[3] == 0,
          "a signed byte counted 300 times through -128..127 by a CAS loop: %d, neighbours kept", sone8[2]);
  }
}

int main(int argc, char **argv) {
  if (argc > 1)
    rounds = (unsigned)strtoul(argv[1], 0, 10);
  /* "threads": only the threaded part (to run it on atomics.c) */
  if (!(argc > 2 && !strcmp(argv[2], "threads")))
    one_thread();
  /* neighbours of the exchanged byte / half */
  slot8[0] = slot8[2] = slot8[3] = 0xa5;
  slot16[0] = 0x5a5a;
  __sync_synchronize();
  pthread_t th[T];
  uint32_t *held[T];
  for (unsigned i = 0; i < T; i++)
    if (pthread_create(&th[i], 0, worker, (void *)(uintptr_t)i)) {
      CHECK(0, "pthread_create");
      return verdict();
    }
  for (unsigned i = 0; i < T; i++) {
    void *r;
    pthread_join(th[i], &r);
    held[i] = r;
    if (!r) {
      CHECK(0, "a worker's result");
      return verdict();
    }
  }
  uint32_t want = T * rounds;
  printf("%u threads x %u rounds\n", T, rounds);
  CHECK(add32 == want, "__sync_fetch_and_add_4: %u of %u increments", add32, want);
  CHECK(cas32 == want, "__sync_val_compare_and_swap_4 loop: %u of %u", cas32, want);
  CHECK(bcas32 == want, "__sync_bool_compare_and_swap_4 loop: %u of %u", bcas32, want);
  int ok8 = 1, okb8 = 1;
  for (int i = 0; i < 4; i++) {
    ok8 &= cas8[i] == (uint8_t)rounds;
    okb8 &= bcas8[i] == (uint8_t)rounds;
  }
  CHECK(
      ok8,
      "__sync_val_compare_and_swap_1: four threads, a byte each of one word, every byte == rounds mod 256 (%02x %02x %02x %02x, want %02x)",
      cas8[0], cas8[1], cas8[2], cas8[3], (uint8_t)rounds);
  CHECK(okb8, "__sync_bool_compare_and_swap_1: the same (%02x %02x %02x %02x)", bcas8[0], bcas8[1], bcas8[2], bcas8[3]);
  CHECK(cas16[0] == (uint16_t)rounds && cas16[1] == (uint16_t)rounds,
        "__sync_val_compare_and_swap_2: two threads, a half each of one word (%04x %04x, want %04x)", cas16[0],
        cas16[1], (uint16_t)rounds);
  CHECK(bcas16[0] == (uint16_t)rounds && bcas16[1] == (uint16_t)rounds,
        "__sync_bool_compare_and_swap_2: the same (%04x %04x)", bcas16[0], bcas16[1]);
  {
    uint32_t m8 = 1u << slot8[1], m16 = 1u << (slot16[1] >> 8), m32 = 1u << (slot32 >> 16);
    int dup = 0;
    for (int i = 0; i < T; i++) {
      uint32_t b8 = 1u << (held[i][0] & 31), b16 = 1u << ((held[i][1] >> 8) & 31),
               b32 = 1u << ((held[i][2] >> 16) & 31);
      dup |= (m8 & b8) || (m16 & b16) || (m32 & b32);
      m8 |= b8;
      m16 |= b16;
      m32 |= b32;
    }
    uint32_t all = (1u << (T + 1)) - 1;
    CHECK(
        !dup && m8 == all && held[0][0] <= T && m16 == all && m32 == all,
        "__sync_lock_test_and_set_1/_2/_4: the tokens held + the slot == the tokens there were, each once (masks %x %x %x, want %x)",
        m8, m16, m32, all);
    CHECK(slot8[0] == 0xa5 && slot8[2] == 0xa5 && slot8[3] == 0xa5 && slot16[0] == 0x5a5a,
          "the 1- and 2-byte exchanges left the rest of their word alone");
  }
  CHECK(locked_count == want, "a byte spinlock (test-and-set, release store) keeps a plain counter exact: %u of %u",
        locked_count, want);
  CHECK(torn == 0 && seen > 0, "acquire / release: %u records read whole, %u torn", seen, torn);
  CHECK(heap_bad == 0, "malloc / free from %u threads at once: every block kept its owner's pattern (%u bad)", T,
        heap_bad);
  for (int i = 0; i < T; i++)
    free(held[i]);
  if (fails)
    return verdict();
  printf("ALL ATOMICS TESTS PASSED\n"); /* verify.sh and tools/oldkernel/ ask for this line */
  return 0;
}
