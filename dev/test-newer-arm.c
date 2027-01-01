//checks newer-arm.c: runs every kind of instruction with random registers, and writes what they look like afterwards. Compare the output of these with cmp:
//  gcc -O2 -D_GNU_SOURCE -fno-stack-protector -o test dev/test-newer-arm.c            then: ./test emulate
//  gcc -O2 -D_GNU_SOURCE -DREAL -o real dev/test-newer-arm.c                          then: ./real real, or qemu-aarch64 -cpu max ./real real
//real uses the processor. It says "illegal" for what that does not know, unless newer-arm.so is in LD_PRELOAD
//a second argument is the number of runs for each kind, a third one is a part of the names to test
#ifdef REAL
#include <signal.h>
#include <stdint.h>
typedef unsigned __int128 vector;
static int is_nan(uint16_t bits) { return (bits & 0x7fff) > 0x7c00; }
#else
#include "../newer-arm.c"
#endif
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

enum {PLAIN, HALF, MEMORY, PAIR};
//name, type, code, and which bits are random. Register fields are limited to 0 to 7 (and 31 for normal registers). m is at 16, a at 10, n at 5, d at 0
#define V3 0x00070000 | 0xe0 | 7
#define V2 0xe0 | 7
static const struct {const char *name; int type; uint32_t code, random;} kinds[] = {
  {"cas", MEMORY, 0x08a07c00, 0xc0408000}, {"casp", PAIR, 0x08207c00, 0x40408000},
  {"ldadd", MEMORY, 0x38200000, 0xc0c00000}, {"ldclr", MEMORY, 0x38201000, 0xc0c00000}, {"ldeor", MEMORY, 0x38202000, 0xc0c00000}, {"ldset", MEMORY, 0x38203000, 0xc0c00000},
  {"ldsmax", MEMORY, 0x38204000, 0xc0c00000}, {"ldsmin", MEMORY, 0x38205000, 0xc0c00000}, {"ldumax", MEMORY, 0x38206000, 0xc0c00000}, {"ldumin", MEMORY, 0x38207000, 0xc0c00000}, {"swp", MEMORY, 0x38208000, 0xc0c00000},
  {"ldapr", MEMORY, 0x38bfc000, 0xc0000000}, {"ldlar", MEMORY, 0x08df7c00, 0xc0000000}, {"stllr", MEMORY, 0x089f7c00, 0xc0000000},
  {"sqrdmlah vector", PLAIN, 0x2e008400, 0x40c00800 | V3}, {"sqrdmlah scalar", PLAIN, 0x7e008400, 0x00c00800 | V3}, {"sqrdmlah element", PLAIN, 0x2f00d000, 0x40f02800 | V3}, {"sqrdmlah scalar element", PLAIN, 0x7f00d000, 0x00f02800 | V3},
  {"dot vector", PLAIN, 0x0e809400, 0x60000000 | V3}, {"dot element", PLAIN, 0x0f80e000, 0x60200800 | V3},
  {"half 2", HALF, 0x1ee00800, 0xf000 | V3}, {"half 3", HALF, 0x1fc00000, 0x00209c00 | V3}, {"half fcmp", HALF, 0x1ee02000, 0x18 | 0x70000 | 0xe0}, {"half fccmp", HALF, 0x1ee00400, 0xf010 | 0x70000 | 0xe0 | 15}, {"half fcsel", HALF, 0x1ee00c00, 0xf000 | V3},
  {"half fmov number", HALF, 0x1ee01000, 0x1fe000 | 7}, {"half 1", HALF, 0x1ee04000, 0x78000 | V2},
  {"half to integer", HALF, 0x1ee00000, 0x80180000 | V2}, {"half to unsigned", HALF, 0x1ee10000, 0x80180000 | V2}, {"half from integer", HALF, 0x1ee20000, 0x80010000 | V2}, {"half fcvta", HALF, 0x1ee40000, 0x80010000 | V2}, {"half fmov", HALF, 0x1ee60000, 0x80010000 | V2},
  {"half to fixed", HALF, 0x1ed80000, 0x8001fc00 | V2}, {"half from fixed", HALF, 0x1ec20000, 0x8001fc00 | V2},
  {"vector half 2", HALF, 0x0e400400, 0x60803800 | V3}, {"scalar half 2", HALF, 0x5e400400, 0x20803800 | V3}, {"vector half 1", HALF, 0x0e780800, 0x6081f000 | V2}, {"scalar half 1", HALF, 0x5e780800, 0x2081f000 | V2},
  {"half pair", HALF, 0x5e30c800, 0x00803000 | V2}, {"half across", HALF, 0x0e30c800, 0x40803000 | V2}, {"half element", HALF, 0x0f001000, 0x6030e800 | V3}, {"half scalar element", HALF, 0x5f001000, 0x2030e800 | V3},
  {"vector half fmov number", HALF, 0x0f00fc00, 0x400703e0 | 7}, {"vector half from fixed", HALF, 0x0f10e400, 0x600f0000 | V2}, {"vector half to fixed", HALF, 0x0f10fc00, 0x600f0000 | V2}, {"scalar half from fixed", HALF, 0x5f10e400, 0x200f0000 | V2}, {"scalar half to fixed", HALF, 0x5f10fc00, 0x200f0000 | V2},
  {"aes", PLAIN, 0x4e284800, 0x3000 | V2}, {"pmull", PLAIN, 0x0ee0e000, 0x40000000 | V3}, {"sha 3", PLAIN, 0x5e000000, 0x7000 | V3}, {"sha 2", PLAIN, 0x5e280800, 0x3000 | V2},
  {"fjcvtzs", PLAIN, 0x1e7e0000, V2}, {"sha3", PLAIN, 0xce000000, 0x00200c00 | 0x1000 | V3}, {"rax1", PLAIN, 0xce608c00, V3}, {"xar", PLAIN, 0xce800000, 0xfc00 | V3},
  {"rmif", PLAIN, 0xba000400, 0x1f800f | 0xe0}, {"setf", PLAIN, 0x3a00080d, 0x40e0}, {"cfinv", PLAIN, 0xd500401f, 0}, {"xaflag", PLAIN, 0xd500403f, 0}, {"axflag", PLAIN, 0xd500405f, 0}};

static struct state {vector v[8]; uint64_t x[10], flags; uint64_t memory[2] __attribute__((aligned(16)));} state;
static uint64_t seed = 88172645463325252ull;
static uint64_t number(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed * 2685821657736338717ull; }

static uint16_t half_number(void) {
  static const uint16_t special[] = {0, 0x8000, 0x3c00, 0xbc00, 0x7c00, 0xfc00, 0x7e00, 0x7c01, 1, 0x8001, 0x3ff, 0x400, 0x7bff, 0xfbff, 0x3800, 0x4000};
  uint64_t r = number();
  return r >> 60 < 4 ? special[r >> 20 & 15] : r >> 60 < 9 ? (r & 0x8fff) | 0x3000 : r;
}

static sigjmp_buf illegal;
static void on_illegal(int signal) { (void)signal; siglongjmp(illegal, 1); }

static void run(void *code) {
  register struct state *s __asm__("x19") = &state;
  register void *to __asm__("x20") = code;
  __asm__ volatile("ldp q0, q1, [x19]\n ldp q2, q3, [x19, #32]\n ldp q4, q5, [x19, #64]\n ldp q6, q7, [x19, #96]\n ldr x9, [x19, #208]\n msr nzcv, x9\n"
    "ldp x0, x1, [x19, #128]\n ldp x2, x3, [x19, #144]\n ldp x4, x5, [x19, #160]\n ldp x6, x7, [x19, #176]\n ldr x8, [x19, #192]\n blr x20\n mrs x9, nzcv\n str x9, [x19, #208]\n"
    "stp q0, q1, [x19]\n stp q2, q3, [x19, #32]\n stp q4, q5, [x19, #64]\n stp q6, q7, [x19, #96]\n stp x0, x1, [x19, #128]\n stp x2, x3, [x19, #144]\n stp x4, x5, [x19, #160]\n stp x6, x7, [x19, #176]\n"
    : : "r" (s), "r" (to) : "memory", "cc", "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x30", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7");
}

#ifdef REAL
static int pretend(uint32_t *code) { (void)code; return 0; }
#else
static int pretend(uint32_t *code) {
  static ucontext_t context;
  memset(&context, 0, sizeof(context));
  struct fpsimd_context *fp = (void *)context.uc_mcontext.__reserved;
  fp->head.magic = FPSIMD_MAGIC;
  fp->head.size = sizeof(*fp);
  memcpy(fp->vregs, state.v, sizeof(state.v));
  memcpy(context.uc_mcontext.regs, state.x, 9 * 8);
  context.uc_mcontext.pstate = state.flags;
  context.uc_mcontext.pc = (uintptr_t)code;
  if (!emulate(&context)) return 0;
  memcpy(state.v, fp->vregs, sizeof(state.v));
  memcpy(state.x, context.uc_mcontext.regs, 9 * 8);
  state.flags = context.uc_mcontext.pstate;
  return 1;
}
#endif

int main(int count, char **arguments) {
  int real_one = count > 1 && !strcmp(arguments[1], "real"), runs = count > 2 ? atoi(arguments[2]) : 2000;
  uint32_t *code = mmap(NULL, runs * 8, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (real_one) signal(SIGILL, on_illegal);
  for (unsigned k = 0; k < sizeof(kinds) / sizeof(*kinds); k++) {
    seed = 88172645463325252ull + k;
    int memory = kinds[k].type == MEMORY || kinds[k].type == PAIR;
    for (int i = 0; i < runs; i++) {
      uint32_t word = kinds[k].code | (number() & kinds[k].random);
      if (memory) {
        int s = number() % 9, t = number() % 9;
        if (kinds[k].type == PAIR) s = s % 4 * 2, t = t % 4 * 2;
        if (s == 8) s = 31;
        if (t == 8) t = 31;
        word |= 8 << 5 | t | (kinds[k].code >> 16 & 31 ? 0 : s << 16);
      }
      code[i * 2] = word;
      code[i * 2 + 1] = 0xd65f03c0; //ret
    }
    __builtin___clear_cache((char *)code, (char *)(code + runs * 2));
    for (int i = 0; i < runs; i++) {
      for (int j = 0; j < 64; j++) ((uint16_t *)state.v)[j] = kinds[k].type == HALF ? half_number() : number();
      for (int j = 0; j < 8; j++) state.x[j] = number() >> (number() & 63);
      for (int j = 0; j < 2; j++) state.memory[j] = number();
      if (memory && number() & 1) { //so that cas finds what it wants
        int s = code[i * 2] >> 16 & 31;
        if (s < 8) memcpy(state.memory, state.x + s, kinds[k].type == PAIR ? 16 : 8);
        if (kinds[k].type == PAIR && !(code[i * 2] >> 30 & 1)) state.memory[0] = (uint32_t)state.x[s] | state.x[s + 1] << 32;
      }
      if (memory) state.x[8] = (uintptr_t)state.memory;
      state.flags = number() & 0xf0000000;
      if (!strcmp(kinds[k].name, "half 1") && (code[i * 2] >> 16 & 7) == 2 && !(code[i * 2] >> 19 & 1)) continue; //fcvt, which every processor has
      if (count > 3 && !strstr(kinds[k].name, arguments[3])) continue;
      printf("%s %08x", kinds[k].name, code[i * 2]);
      for (int j = 0; j < 3 && getenv("SHOW"); j++) printf(" in%d=%016lx%016lx", j, (long)(state.v[j] >> 64), (long)state.v[j]);
      if (real_one ? !sigsetjmp(illegal, 1) && (run(code + i * 2), 1) : pretend(code + i * 2)) {
        for (int j = 0; j < 64 && kinds[k].type == HALF; j++) //which one of several NaN comes out does not matter
          if (is_nan(((uint16_t *)state.v)[j])) ((uint16_t *)state.v)[j] = 0x7e00;
        for (int j = 0; j < 8; j++) printf(" %lx%016lx", (long)(state.v[j] >> 64), (long)state.v[j]);
        for (int j = 0; j < 8; j++) printf(" %lx", (long)state.x[j]);
        printf(" %lx %lx %lx\n", (long)(state.flags & 0xf0000000), (long)state.memory[0], (long)state.memory[1]);
      } else printf(" illegal\n");
    }
  }
}
