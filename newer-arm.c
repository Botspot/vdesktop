//performs instructions of newer arm64 processors in software if this processor does not know them, like the Raspberry Pi 5 (ARMv8.2) and 4 (ARMv8.0, without the optional ones)
//loaded into every program of the guest with /etc/ld.so.preload. It only does something when a program would crash otherwise (SIGILL), and then takes about 1 microsecond for each instruction
//covered: ARMv8.1 atomics (LSE) and rounding multiply, 8.2 half-precision numbers and dot product, 8.3 ldapr, pointer authentication (without signatures) and fjcvtzs, 8.4 ldapur/stlur, flag instructions (8.4 and 8.5)
//and the optional aes, sha1, sha2, pmull, and sha3. Not covered: SVE, SME, sha512, sm3, sm4, bf16, i8mm, fhm, fcma, memory tagging, and LSE2. The exception flags of half-precision numbers are not set
//it only uses functions that every version of glibc for arm64 has, so that it also loads in old systems
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include <asm/sigcontext.h>

typedef unsigned __int128 vector;

//the real sigaction. This library replaces the name without underscores
extern int __sigaction(int number, const struct sigaction *new, struct sigaction *old);

static struct sigaction program; //what the program itself wants to do about SIGILL

static uint64_t rotate_right(uint64_t value, int bits) {
  return bits ? value >> bits | value << (64 - bits) : value;
}

//atomics. Everything is done with the strongest order
#define EXCLUSIVE(suffix, r) __asm__ volatile("1: ldaxr" suffix " %" r "0, [%2]\n cmp %" r "0, %" r "3\n b.ne 2f\n stlxr" suffix " %w1, %" r "4, [%2]\n cbnz %w1, 1b\n b 3f\n2: clrex\n3: dmb ish" \
  : "=&r" (seen), "=&r" (failed) : "r" (address), "r" (old), "r" (new) : "cc", "memory")
static uint64_t swap_if(int size, uint64_t address, uint64_t old, uint64_t new) { //write new if the memory has old. Returns what it had
  uint64_t seen, failed;
  if (size == 0) EXCLUSIVE("b", "w");
  else if (size == 1) EXCLUSIVE("h", "w");
  else if (size == 2) EXCLUSIVE("", "w");
  else EXCLUSIVE("", "x");
  return seen;
}

static uint64_t load(int size, uint64_t address) {
  return size == 0 ? __atomic_load_n((uint8_t *)address, __ATOMIC_ACQUIRE) : size == 1 ? __atomic_load_n((uint16_t *)address, __ATOMIC_ACQUIRE)
    : size == 2 ? __atomic_load_n((uint32_t *)address, __ATOMIC_ACQUIRE) : __atomic_load_n((uint64_t *)address, __ATOMIC_ACQUIRE);
}

static void store(int size, uint64_t address, uint64_t value) {
  if (size == 0) __atomic_store_n((uint8_t *)address, value, __ATOMIC_RELEASE);
  if (size == 1) __atomic_store_n((uint16_t *)address, value, __ATOMIC_RELEASE);
  if (size == 2) __atomic_store_n((uint32_t *)address, value, __ATOMIC_RELEASE);
  if (size == 3) __atomic_store_n((uint64_t *)address, value, __ATOMIC_RELEASE);
}

static uint64_t change(int kind, int size, uint64_t old, uint64_t value) { //the new value for ldadd, ldclr and so on
  int shift = 64 - (8 << size);
  int64_t first = (int64_t)(old << shift), second = (int64_t)(value << shift); //with sign, in the top bits
  switch (kind) {
    case 0: return old + value;
    case 1: return old & ~value;
    case 2: return old ^ value;
    case 3: return old | value;
    case 4: return first > second ? old : value;
    case 5: return first < second ? old : value;
    case 6: return (uint64_t)first > (uint64_t)second ? old : value;
    case 7: return (uint64_t)first < (uint64_t)second ? old : value;
  }
  return value; //swp
}

static int emulate_atomic(uint32_t code, uint64_t *x, uint64_t base) { //returns 1 if it is one of these
  int t = code & 31, s = code >> 16 & 31, size = code >> 30;
  uint64_t value = t == 31 ? 0 : x[t], other = s == 31 ? 0 : x[s], seen, mask = size == 3 ? ~0ull : (1ull << (8 << size)) - 1;
  if ((code & 0x3fa07c00) == 0x08a07c00) { //cas
    seen = swap_if(size, base, other & mask, value & mask);
    if (s != 31) x[s] = seen;
    return 1;
  }
  if ((code & 0xbfa07c00) == 0x08207c00 && !(s & 1) && !(t & 1)) { //casp
    uint64_t value2 = t == 30 ? 0 : x[t + 1], other2 = s == 30 ? 0 : x[s + 1], seen2, failed;
    if (!(code & 1 << 30)) {
      seen = swap_if(3, base, (uint32_t)other | other2 << 32, (uint32_t)value | value2 << 32);
      seen2 = seen >> 32;
      seen = (uint32_t)seen;
    } else //without writing something, it is not certain that both halves were read at the same time
      __asm__ volatile("1: ldaxp %0, %1, [%3]\n cmp %0, %4\n ccmp %1, %5, #0, eq\n b.ne 2f\n stlxp %w2, %6, %7, [%3]\n cbnz %w2, 1b\n b 3f\n2: stlxp %w2, %0, %1, [%3]\n cbnz %w2, 1b\n3: dmb ish"
        : "=&r" (seen), "=&r" (seen2), "=&r" (failed) : "r" (base), "r" (other), "r" (other2), "r" (value), "r" (value2) : "cc", "memory");
    x[s] = seen;
    if (s != 30) x[s + 1] = seen2;
    return 1;
  }
  if ((code & 0x3ffffc00) == 0x38bfc000 || (code & 0x3ffffc00) == 0x08df7c00) { //ldapr, ldlar
    if (t != 31) x[t] = load(size, base);
    return 1;
  }
  if ((code & 0x3ffffc00) == 0x089f7c00) { //stllr
    store(size, base, value);
    return 1;
  }
  int kind = code >> 12 & 15;
  if ((code & 0x3f200c00) == 0x38200000 && kind <= 8) { //ldadd, ldclr, ldeor, ldset, ldsmax, ldsmin, ldumax, ldumin, swp
    uint64_t old;
    do {
      old = load(size, base);
      seen = swap_if(size, base, old, change(kind, size, old, other) & mask);
    } while (seen != old);
    if (t != 31) x[t] = old;
    return 1;
  }
  return 0;
}

static int condition(uint64_t flags, int number) { //is eq, ne, and so on true?
  int N = flags >> 31 & 1, Z = flags >> 30 & 1, C = flags >> 29 & 1, V = flags >> 28 & 1;
  int result = (int[]){Z, C, N, V, C && !Z, N == V, N == V && !Z, 1}[number >> 1];
  return (number & 1) && number != 15 ? !result : result;
}

//half-precision numbers: calculate with bigger ones, which give the same result after rounding
typedef union {uint16_t bits; __fp16 number;} half;
typedef union {uint64_t bits; double number;} real;
#define ASM1(name, x) ({ double result; __asm__(name " %d0, %d1" : "=w" (result) : "w" ((double)(x))); result; })
#define ASM2(name, x, y) ({ double result; __asm__(name " %d0, %d1, %d2" : "=w" (result) : "w" ((double)(x)), "w" ((double)(y))); result; })
static double widen(uint16_t bits) { return ((half){bits}).number; }
static uint16_t narrow(double number) { return ((half){.number = number}).bits; }
static int is_nan(uint16_t bits) { return (bits & 0x7fff) > 0x7c00; }

static uint16_t multiply_add(uint16_t a, uint16_t n, uint16_t m) { //a + n * m, rounded only once
  double first = widen(a), product = widen(n) * widen(m), sum = first + product, part = sum - first;
  real result;
  __asm__("fmadd %d0, %d1, %d2, %d3" : "=w" (result.number) : "w" (widen(n)), "w" (widen(m)), "w" (first));
  double lost = (first - (sum - part)) + (product - part); //what did not fit
  if (lost == lost && lost != 0 && sum - sum == 0) { //an odd last bit keeps the next rounding from seeing a tie
    result.number = sum;
    if (!(result.bits & 1)) result.bits += (lost > 0) == (sum > 0) ? 1 : -1;
  }
  return narrow(result.number);
}

static uint16_t calculate(int kind, uint16_t d, uint16_t n, uint16_t m) { //kind has the bits U, a and opcode of the vector instruction
  double x = widen(n), y = widen(m);
  if ((kind == 0 || kind == 8) && ((is_nan(n) && !(n & 0x200)) || (is_nan(m) && !(m & 0x200)))) return narrow(x + y);
  switch (kind) {
    case 0: return narrow(ASM2("fmaxnm", x, y));
    case 1: return multiply_add(d, n, m);
    case 2: return narrow(x + y);
    case 3: return narrow(ASM2("fmulx", x, y));
    case 4: return x == y ? 0xffff : 0;
    case 6: return narrow(ASM2("fmax", x, y));
    case 7: return narrow(ASM2("frecps", x, y));
    case 8: return narrow(ASM2("fminnm", x, y));
    case 9: return multiply_add(d, n ^ 0x8000, m);
    case 10: return narrow(x - y);
    case 14: return narrow(ASM2("fmin", x, y));
    case 15: return narrow(ASM2("frsqrts", x, y));
    case 19: return narrow(x * y);
    case 20: return x >= y ? 0xffff : 0;
    case 21: return __builtin_fabs(x) >= __builtin_fabs(y) ? 0xffff : 0;
    case 23: return narrow((float)x / (float)y);
    case 26: return narrow(x - y) & 0x7fff;
    case 28: return x > y ? 0xffff : 0;
    case 29: return __builtin_fabs(x) > __builtin_fabs(y) ? 0xffff : 0;
  }
  return 0;
}

static double round_to_integer(int mode, double x) { //mode: n, p, m, z, a, x, i
  return mode == 0 ? ASM1("frintn", x) : mode == 1 ? ASM1("frintp", x) : mode == 2 ? ASM1("frintm", x) : mode == 3 ? ASM1("frintz", x)
    : mode == 4 ? ASM1("frinta", x) : mode == 5 ? ASM1("frintx", x) : ASM1("frinti", x);
}

static uint64_t to_integer(double x, int mode, int is_unsigned, int bits) { //too big numbers become the biggest one
  uint64_t result;
  x = round_to_integer(mode, x);
  if (is_unsigned) {
    __asm__("fcvtzu %x0, %d1" : "=r" (result) : "w" (x));
    return bits < 64 && result >> bits ? (1ull << bits) - 1 : result;
  }
  __asm__("fcvtzs %x0, %d1" : "=r" (result) : "w" (x));
  int64_t most = (int64_t)(~0ull >> (65 - bits)), number = result;
  return (number > most ? most : number < ~most ? ~most : number) & (~0ull >> (64 - bits));
}

static uint16_t from_integer(uint64_t value, int is_unsigned, int bits, int fraction) { //value / 2^fraction
  int negative = !is_unsigned && value >> (bits - 1) & 1;
  if (bits < 64) value &= (1ull << bits) - 1;
  if (negative) value = (bits < 64 ? 1ull << bits : 0) - value;
  if (value >> 53) value = value >> 11 << 11 | !!(value & 2047) << 11; //more does not fit into a double. The last bit only says that there was something
  real scale = {(uint64_t)(1023 - fraction) << 52};
  double result = (double)value * scale.number;
  return narrow(negative ? -result : result);
}

static int emulate_scalar_half(uint32_t code, uint64_t *x, vector *v, uint64_t *pstate) {
  int d = code & 31, n = code >> 5 & 31, m = code >> 16 & 31, a = code >> 10 & 31;
  uint16_t first = v[n], second = v[m];
  uint64_t value = n == 31 ? 0 : x[n], result, flags;

  if ((code & 0xffe00c00) == 0x1ee00800 && (code >> 12 & 15) <= 8) { //fmul, fdiv, fadd, fsub, fmax, fmin, fmaxnm, fminnm, fnmul
    int kind = (int[]){19, 23, 2, 10, 6, 14, 0, 8, 19}[code >> 12 & 15];
    v[d] = calculate(kind, 0, first, second) ^ ((code >> 12 & 15) == 8 ? 0x8000 : 0);
    return 1;
  }
  if ((code & 0xffc00000) == 0x1fc00000) { //fmadd, fmsub, fnmadd, fnmsub
    int minus = code >> 15 & 1, all = code >> 21 & 1;
    v[d] = multiply_add((uint16_t)v[a] ^ all << 15, first ^ (minus ^ all) << 15, second);
    return 1;
  }
  if ((code & 0xffe0fc07) == 0x1ee02000 || (code & 0xffe00c00) == 0x1ee00400) { //fcmp, fccmp
    double one = widen(first), two = (code & 0xffe0fc0f) == 0x1ee02008 ? 0 : widen(second);
    flags = one < two ? 8 : one == two ? 6 : one > two ? 2 : 3;
    if ((code & 0xc00) == 0x400 && !condition(*pstate, code >> 12 & 15)) flags = code & 15;
    *pstate = (*pstate & ~0xf0000000ull) | flags << 28;
    return 1;
  }
  if ((code & 0xffe00c00) == 0x1ee00c00) { //fcsel
    v[d] = condition(*pstate, code >> 12 & 15) ? first : second;
    return 1;
  }
  if ((code & 0xffe01fe0) == 0x1ee01000) { //fmov with a number
    int number = code >> 13 & 255;
    v[d] = (number >> 7) << 15 | (number & 64 ? 0x3000 : 0x4000) | (number & 63) << 6;
    return 1;
  }
  if ((code & 0xffe07c00) == 0x1ee04000) { //fmov, fabs, fneg, fsqrt, frint*
    int kind = code >> 15 & 63;
    if (kind == 0) v[d] = first;
    else if (kind == 1) v[d] = first & 0x7fff;
    else if (kind == 2) v[d] = first ^ 0x8000;
    else if (kind == 3) v[d] = narrow(ASM1("fsqrt", widen(first)));
    else if (kind >= 8 && kind <= 15 && kind != 13) v[d] = narrow(round_to_integer(kind - 8 - (kind > 13), widen(first)));
    else return 0;
    return 1;
  }
  int bits = code >> 31 ? 64 : 32, mode = code >> 19 & 3, kind = code >> 16 & 7, fraction = 0;
  if ((code & 0x7fe00000) == 0x1ec00000) { //fixed point
    fraction = 64 - (code >> 10 & 63);
    if (fraction > bits || (mode == 3 ? kind > 1 : mode || kind < 2 || kind > 3)) return 0;
  } else if ((code & 0x7fe0fc00) != 0x1ee00000) return 0;
  if (kind < 2 || (kind < 6 && kind > 3 && !mode)) { //fcvt*
    real scale = {(uint64_t)(1023 + fraction) << 52};
    result = to_integer(widen(first) * scale.number, kind > 3 ? 4 : mode, kind & 1, bits);
  } else if (mode) return 0;
  else if (kind == 7) { v[d] = (uint16_t)value; return 1; } //fmov
  else if (kind == 6) result = first;
  else { v[d] = from_integer(value, kind & 1, bits, fraction); return 1; } //scvtf, ucvtf
  if (d != 31) x[d] = result;
  return 1;
}

static int calculate_one(int kind, uint16_t n, uint16_t *result) { //kind: U, a and opcode. Returns 0 if it does not exist
  double x = widen(n);
  int is_unsigned = kind >> 6, mode;
  switch (kind) {
    case 0x18: mode = 0; break; //frintn, and so on
    case 0x19: mode = 2; break;
    case 0x38: mode = 1; break;
    case 0x39: mode = 3; break;
    case 0x58: mode = 4; break;
    case 0x59: mode = 5; break;
    case 0x79: mode = 6; break;
    case 0x1a: case 0x5a: *result = to_integer(x, 0, is_unsigned, 16); return 1; //fcvtns, and so on
    case 0x1b: case 0x5b: *result = to_integer(x, 2, is_unsigned, 16); return 1;
    case 0x1c: case 0x5c: *result = to_integer(x, 4, is_unsigned, 16); return 1;
    case 0x3a: case 0x7a: *result = to_integer(x, 1, is_unsigned, 16); return 1;
    case 0x3b: case 0x7b: *result = to_integer(x, 3, is_unsigned, 16); return 1;
    case 0x1d: case 0x5d: *result = from_integer(n, is_unsigned, 16, 0); return 1;
    case 0x2c: *result = x > 0 ? 0xffff : 0; return 1;
    case 0x2d: *result = x == 0 ? 0xffff : 0; return 1;
    case 0x2e: *result = x < 0 ? 0xffff : 0; return 1;
    case 0x6c: *result = x >= 0 ? 0xffff : 0; return 1;
    case 0x6d: *result = x <= 0 ? 0xffff : 0; return 1;
    case 0x2f: *result = n & 0x7fff; return 1;
    case 0x6f: *result = n ^ 0x8000; return 1;
    case 0x3d: *result = narrow(ASM1("frecpe", x)); return 1;
    case 0x7d: *result = narrow(ASM1("frsqrte", x)); return 1;
    case 0x3f: *result = is_nan(n) ? n | 0x200 : (n & 0x8000) | (n & 0x7c00 ? ~n & 0x7c00 : 0x7800); return 1; //frecpx
    case 0x7f: *result = narrow(ASM1("fsqrt", x)); return 1;
    default: return 0;
  }
  *result = narrow(round_to_integer(mode, x));
  return 1;
}

static int emulate_vector_half(uint32_t code, vector *v) {
  int d = code & 31, n = code >> 5 & 31, m = code >> 16 & 31, scalar = code >> 28 & 1, count = scalar ? 1 : code >> 30 & 1 ? 8 : 4, i;
  if (code >> 31 || (scalar && !(code >> 30 & 1))) return 0;
  int is_unsigned = code >> 29 & 1, high = code >> 23 & 1, kind;
  union {vector all; uint16_t part[8];} one = {v[n]}, two = {v[m]}, old = {v[d]}, result = {0};

  if ((code & 0x8f60c400) == 0x0e400400) { //two vectors
    kind = is_unsigned << 4 | high << 3 | (code >> 11 & 7);
    if (!((scalar ? 0x34308098 : 0x75fdc7df) >> kind & 1)) return 0;
    if (!scalar && (0x41450000 >> kind & 1)) //pairs: fmaxnmp, faddp, fmaxp, fminnmp, fminp
      for (i = 0; i < count; i++) {
        uint16_t *from = i < count / 2 ? one.part + i * 2 : two.part + i * 2 - count;
        result.part[i] = calculate(kind & 15, 0, from[0], from[1]);
      }
    else
      for (i = 0; i < count; i++) result.part[i] = calculate(kind, old.part[i], one.part[i], two.part[i]);
  } else if ((code & 0x8f7e0c00) == 0x0e780800) { //one vector
    kind = is_unsigned << 6 | high << 5 | (code >> 12 & 31);
    if (kind == 0x3f && !scalar) return 0;
    if (scalar && (kind == 0x7f || ((kind & 0x1f) < 0x1a && (kind & 0x2c) != 0x2c))) return 0; //these only exist for vectors
    if (scalar && (kind & 0x1f) == 0x0f) return 0;
    for (i = 0; i < count; i++)
      if (!calculate_one(kind, one.part[i], result.part + i)) return 0;
  } else if ((code & 0xaf7f8c00) == 0x0e308800 && (code & 0x4000)) { //everything in one vector: fmaxnmv, fmaxv, fminnmv, fminv, or with only two numbers: fmaxnmp, faddp, fmaxp, fminnmp, fminp
    kind = code >> 12 & 3;
    if (kind == 2 || (kind == 1 && (!scalar || high))) return 0;
    kind = (kind == 0 ? 0 : kind == 1 ? 2 : 6) + high * 8;
    if (scalar) count = 2;
    for (; count > 1; count /= 2)
      for (i = 0; i < count / 2; i++) one.part[i] = calculate(kind, 0, one.part[i * 2], one.part[i * 2 + 1]);
    result.part[0] = one.part[0];
  } else if ((code & 0x8fc00400) == 0x0f000000) { //one number of the other vector: fmla, fmls, fmul, fmulx
    kind = code >> 12 & 15;
    if (is_unsigned ? kind != 9 : kind != 1 && kind != 5 && kind != 9) return 0;
    two.all = v[m & 15];
    uint16_t number = two.part[(code >> 11 & 1) << 2 | (code >> 21 & 1) << 1 | (code >> 20 & 1)];
    for (i = 0; i < count; i++) result.part[i] = calculate(is_unsigned ? 3 : kind == 9 ? 19 : kind == 5 ? 9 : 1, old.part[i], one.part[i], number);
  } else if ((code & 0xbff8fc00) == 0x0f00fc00) { //fmov with a number
    int number = (code >> 16 & 7) << 5 | (code >> 5 & 31);
    for (i = 0; i < count; i++) result.part[i] = (number >> 7) << 15 | (number & 64 ? 0x3000 : 0x4000) | (number & 63) << 6;
  } else if ((code & 0x8ff0e400) == 0x0f10e400 && ((code >> 11 & 3) == 0 || (code >> 11 & 3) == 3)) { //fixed point: scvtf, ucvtf, fcvtzs, fcvtzu
    int fraction = 32 - (code >> 16 & 31);
    real scale = {(uint64_t)(1023 + fraction) << 52};
    for (i = 0; i < count; i++)
      result.part[i] = code & 0x800 ? to_integer(widen(one.part[i]) * scale.number, 3, is_unsigned, 16) : from_integer(one.part[i], is_unsigned, 16, fraction);
  } else return 0;
  v[d] = result.all;
  return 1;
}

//ARMv8.1 rounding multiply, and dot product
static int emulate_integer(uint32_t code, vector *v, uint32_t *fpsr) {
  int d = code & 31, n = code >> 5 & 31, m = code >> 16 & 31, size = code >> 22 & 3, scalar = (code >> 28 & 1), bytes = scalar ? 1 << size : code >> 30 & 1 ? 16 : 8, i;
  int H = code >> 11 & 1, L = code >> 21 & 1, M = code >> 20 & 1, element = code >> 24 & 1;
  union {vector all; int8_t b[16]; uint8_t u[16]; int16_t h[8]; int32_t s[4]; uint32_t w[4];} one = {v[n]}, two, old = {v[d]}, result = {0};
  if (code >> 31 || (scalar && !(code >> 30 & 1))) return 0;

  int multiply = (code & 0x2f20f400) == 0x2e008400 || (code & 0x2f00d400) == 0x2f00d000;
  if (multiply && (size == 1 || size == 2)) { //sqrdmlah, sqrdmlsh
    int minus = element ? code >> 13 & 1 : code >> 11 & 1, index = size == 1 ? H << 2 | L << 1 | M : H << 1 | L, bits = 8 << size;
    two.all = v[element && size == 1 ? m & 15 : m];
    for (i = 0; i < bytes >> size; i++) {
      int j = element ? index : i;
      __int128 product = (__int128)(size == 1 ? one.h[i] : one.s[i]) * (size == 1 ? two.h[j] : two.s[j]) * 2;
      __int128 sum = ((__int128)(size == 1 ? old.h[i] : old.s[i]) << bits) + (minus ? -product : product) + ((__int128)1 << (bits - 1));
      int64_t number = sum >> bits, most = (1ll << (bits - 1)) - 1;
      if (number > most || number < ~most) {
        number = number > most ? most : ~most;
        *fpsr |= 1 << 27; //it did not fit
      }
      if (size == 1) result.h[i] = number; else result.s[i] = number;
    }
    v[d] = result.all;
    return 1;
  }
  if ((code & 0x9fe0fc00) == 0x0e809400 || (code & 0x9fc0f400) == 0x0f80e000) { //sdot, udot
    two.all = v[m];
    for (i = 0; i < bytes; i++) {
      int j = element ? (H << 1 | L) * 4 + i % 4 : i;
      old.w[i / 4] += code >> 29 & 1 ? one.u[i] * two.u[j] : one.b[i] * two.b[j];
    }
    v[d] = bytes == 8 ? (uint64_t)old.all : old.all;
    return 1;
  }
  return 0;
}

static uint8_t sbox[2][256]; //the second one is for decryption

static uint8_t twice(uint8_t x) { return x << 1 ^ (x >> 7) * 27; }

static void make_sbox(void) {
  uint8_t p = 1, q = 1;
  do { //p goes through all numbers, and q is 1 / p
    p ^= twice(p);
    q ^= q << 1;
    q ^= q << 2;
    q ^= q << 4;
    if (q & 128) q ^= 9;
    uint8_t x = q ^ (uint8_t)(q << 1 | q >> 7) ^ (uint8_t)(q << 2 | q >> 6) ^ (uint8_t)(q << 3 | q >> 5) ^ (uint8_t)(q << 4 | q >> 4) ^ 99;
    sbox[0][p] = x;
    sbox[1][x] = p;
  } while (p != 1);
  sbox[1][99] = 0;
  __atomic_store_n(&sbox[0][0], 99, __ATOMIC_RELEASE); //this one comes last, so that other threads can see that it is complete
}

static uint32_t left(uint32_t value, int bits) { return value << bits | value >> (32 - bits); }
static uint32_t right(uint32_t value, int bits) { return left(value, 32 - bits); }

static int emulate_crypto(uint32_t code, vector *v) {
  int d = code & 31, n = code >> 5 & 31, m = code >> 16 & 31, i;
  typedef union {vector all; uint8_t b[16]; uint32_t s[4]; uint64_t d[2];} parts;
  parts one = {v[n]}, two = {v[m]}, old = {v[d]}, result;

  if ((code & 0xffffcc00) == 0x4e284800) {
    int decrypt = code >> 12 & 1;
    if (!(code & 0x2000)) { //aese, aesd
      if (!__atomic_load_n(&sbox[0][0], __ATOMIC_ACQUIRE)) make_sbox();
      old.all ^= one.all;
      for (i = 0; i < 16; i++) result.b[i] = sbox[decrypt][old.b[(i * (decrypt ? 13 : 5)) & 15]];
    } else //aesmc, aesimc
      for (i = 0; i < 16; i++) {
        uint8_t *column = one.b + (i & 12), a = column[i & 3], b = column[(i + 1) & 3], c = column[(i + 2) & 3], e = column[(i + 3) & 3];
        result.b[i] = twice(a ^ b) ^ b ^ c ^ e;
        if (decrypt) result.b[i] ^= twice(twice(twice(a ^ b ^ c ^ e) ^ a ^ c));
      }
    v[d] = result.all;
    return 1;
  }
  if ((code & 0xbfe0fc00) == 0x0ee0e000) { //pmull with 64 bits
    int top = code >> 30 & 1;
    result.all = 0;
    for (i = 0; i < 64; i++)
      if (two.d[top] >> i & 1) result.all ^= (vector)one.d[top] << i;
    v[d] = result.all;
    return 1;
  }
  if ((code & 0xffe08c00) == 0x5e000000 && (code >> 12 & 7) < 7) {
    int kind = code >> 12 & 7;
    if (kind < 3) { //sha1c, sha1p, sha1m
      uint32_t e = one.s[0];
      for (i = 0; i < 4; i++) {
        uint32_t x = old.s[1], y = old.s[2], z = old.s[3];
        uint32_t sum = e + left(old.s[0], 5) + two.s[i] + (kind == 0 ? ((y ^ z) & x) ^ z : kind == 1 ? x ^ y ^ z : (x & y) | ((x | y) & z));
        e = z;
        old = (parts){.s = {sum, old.s[0], left(x, 30), y}};
      }
    } else if (kind == 3) { //sha1su0
      uint32_t a = old.s[2], b = old.s[3];
      old.all = old.all ^ two.all ^ ((vector)one.d[0] << 64 | (uint64_t)b << 32 | a);
    } else if (kind < 6) { //sha256h, sha256h2
      parts x = kind == 4 ? old : one, y = kind == 4 ? one : old;
      for (i = 0; i < 4; i++) {
        uint32_t sum = y.s[3] + (right(y.s[0], 6) ^ right(y.s[0], 11) ^ right(y.s[0], 25)) + (((y.s[1] ^ y.s[2]) & y.s[0]) ^ y.s[2]) + two.s[i];
        uint32_t other = sum + (right(x.s[0], 2) ^ right(x.s[0], 13) ^ right(x.s[0], 22)) + ((x.s[0] & x.s[1]) | ((x.s[0] | x.s[1]) & x.s[2]));
        uint32_t next = sum + x.s[3];
        x = (parts){.s = {other, x.s[0], x.s[1], x.s[2]}};
        y = (parts){.s = {next, y.s[0], y.s[1], y.s[2]}};
      }
      old = kind == 4 ? x : y;
    } else { //sha256su1
      uint32_t w[8] = {two.s[2], two.s[3]}, rest[4] = {one.s[1], one.s[2], one.s[3], two.s[0]};
      for (i = 0; i < 4; i++) w[i + 2] = (right(w[i], 17) ^ right(w[i], 19) ^ w[i] >> 10) + old.s[i] + rest[i];
      for (i = 0; i < 4; i++) old.s[i] = w[i + 2];
    }
    v[d] = old.all;
    return 1;
  }
  if ((code & 0xfffffc00) == 0x5e280800) { v[d] = left(one.s[0], 30); return 1; } //sha1h
  if ((code & 0xfffffc00) == 0x5e281800) { //sha1su1
    uint32_t a = old.s[0] ^ one.s[1];
    old = (parts){.s = {left(a, 1), left(old.s[1] ^ one.s[2], 1), left(old.s[2] ^ one.s[3], 1), left(old.s[3], 1) ^ left(a, 2)}};
    v[d] = old.all;
    return 1;
  }
  if ((code & 0xfffffc00) == 0x5e282800) { //sha256su0
    uint32_t next[4] = {old.s[1], old.s[2], old.s[3], one.s[0]};
    for (i = 0; i < 4; i++) old.s[i] += right(next[i], 7) ^ right(next[i], 18) ^ next[i] >> 3;
    v[d] = old.all;
    return 1;
  }
  return 0;
}

static int emulate(ucontext_t *context) { //returns 1 if the instruction is known
  mcontext_t *cpu = &context->uc_mcontext;
  uint32_t code = *(uint32_t *)cpu->pc;
  uint64_t *x = (uint64_t *)cpu->regs;
  int d = code & 31, n = code >> 5 & 31, a = code >> 10 & 31, m = code >> 16 & 31;
  uint64_t base = n == 31 ? cpu->sp : x[n]; //for addresses, register 31 is the stack pointer. For values, it is 0
  uint64_t value = n == 31 ? 0 : x[n], result;

  if ((code & 0x3f200c00) == 0x19000000) { //stlur, ldapur: size in the top bits, then 0 = store, 1 = load, 2 and 3 = load with sign
    int size = code >> 30, kind = code >> 22 & 3;
    uint64_t address = base + ((int32_t)(code << 11) >> 23);
    if ((size == 3 && kind > 1) || (size == 2 && kind == 3)) return 0;
    if (kind == 0) {
      result = d == 31 ? 0 : x[d];
      store(size, address, result);
      return 1;
    }
    result = load(size, address);
    if (kind > 1) result = size == 0 ? (int64_t)(int8_t)result : size == 1 ? (int64_t)(int16_t)result : (int64_t)(int32_t)result;
    if (kind == 3) result = (uint32_t)result;
    if (d != 31) x[d] = result;
    return 1;
  }

  if (emulate_atomic(code, x, base)) return 1;
  if ((code & 0xfffffee0) == 0xd50b7c20) { //dc cvap, dc cvadp: for memory that keeps its data without power. The normal one has to do
    __asm__ volatile("dc cvac, %0" : : "r" (d == 31 ? 0 : x[d]) : "memory");
    return 1;
  }

  //pointer authentication: nothing is ever signed here, so signing and checking do nothing
  if ((code & 0xffff0000) == 0xdac10000 && a <= 17) return 1; //pac*, aut*, xpac*
  if ((code & 0xffe0fc00) == 0x9ac03000) { //pacga
    if (d != 31) x[d] = 0;
    return 1;
  }
  if ((code & 0xfedff800) == 0xd61f0800) { //braa, blraa and their variants
    if (code & 0x200000) x[30] = cpu->pc + 4;
    cpu->pc = value - 4;
    return 1;
  }
  if (code == 0xd65f0bff || code == 0xd65f0fff) { //retaa, retab
    cpu->pc = x[30] - 4;
    return 1;
  }
  if ((code & 0xff200400) == 0xf8200400) { //ldraa, ldrab
    int64_t offset = ((int64_t)((code >> 22 & 1) << 9 | (code >> 12 & 511)) ^ 512) - 512;
    base += offset * 8;
    result = *(uint64_t *)base;
    if (code & 0x800) {
      if (n == 31) cpu->sp = base; else x[n] = base;
    }
    if (d != 31) x[d] = result;
    return 1;
  }

  //flags: N, Z, C and V are the bits 31 to 28
  uint64_t flags = cpu->pstate;
  int N = flags >> 31 & 1, Z = flags >> 30 & 1, C = flags >> 29 & 1, V = flags >> 28 & 1, changed = 1;
  if (code == 0xd500401f) C = !C; //cfinv
  else if (code == 0xd500403f) { //xaflag
    int n2 = !C && !Z, z2 = Z && C, c2 = C || Z, v2 = !C && Z;
    N = n2; Z = z2; C = c2; V = v2;
  } else if (code == 0xd500405f) { //axflag
    Z = Z || V; C = C && !V; N = V = 0;
  } else if ((code & 0xffe07c10) == 0xba000400) { //rmif
    uint64_t bits = rotate_right(value, code >> 15 & 63);
    if (code & 8) N = bits >> 3 & 1;
    if (code & 4) Z = bits >> 2 & 1;
    if (code & 2) C = bits >> 1 & 1;
    if (code & 1) V = bits & 1;
  } else if ((code & 0xffffbc1f) == 0x3a00080d) { //setf8, setf16
    int top = code & 0x4000 ? 15 : 7;
    N = value >> top & 1;
    Z = !(value & ((2ull << top) - 1));
    V = (value >> (top + 1) ^ value >> top) & 1;
  } else changed = 0;
  if (changed) {
    cpu->pstate = (flags & ~0xf0000000ull) | (uint64_t)(N << 3 | Z << 2 | C << 1 | V) << 28;
    return 1;
  }

  struct fpsimd_context *fpsimd = (void *)cpu->__reserved;
  while (fpsimd->head.magic && fpsimd->head.magic != FPSIMD_MAGIC) fpsimd = (void *)((char *)fpsimd + fpsimd->head.size);
  if (!fpsimd->head.magic) return 0;
  vector *v = (vector *)fpsimd->vregs;
  if (emulate_integer(code, v, &fpsimd->fpsr) || emulate_scalar_half(code, x, v, (uint64_t *)&cpu->pstate) || emulate_vector_half(code, v) || emulate_crypto(code, v)) return 1;

  if ((code & 0xffe08000) == 0xce000000) { v[d] = v[n] ^ v[m] ^ v[a]; return 1; } //eor3
  if ((code & 0xffe08000) == 0xce200000) { v[d] = v[n] ^ (v[m] & ~v[a]); return 1; } //bcax
  int xar = (code & 0xffe00000) == 0xce800000;
  if (xar || (code & 0xffe0fc00) == 0xce608c00) { //xar, rax1
    vector both = 0;
    for (int half = 0; half < 128; half += 64) {
      uint64_t first = v[n] >> half, second = v[m] >> half;
      both |= (vector)(xar ? rotate_right(first ^ second, code >> 10 & 63) : first ^ rotate_right(second, 63)) << half;
    }
    v[d] = both;
    return 1;
  }
  if ((code & 0xfffffc00) == 0x1e7e0000) { //fjcvtzs: number to integer like in javascript, modulo 2^32
    uint64_t number = v[n], fraction = (number & 0xfffffffffffffull) | 1ull << 52;
    int exponent = number >> 52 & 2047, shift = exponent - 1075, exact;
    if (exponent == 0) { result = 0; exact = number == 0; }
    else if (shift >= 0) { result = shift > 31 || exponent == 2047 ? 0 : fraction << shift; exact = 0; } //at least 2^52, too big
    else {
      result = shift < -52 ? 0 : fraction >> -shift;
      exact = shift >= -52 && result << -shift == fraction && result <= 0x7fffffffull + (number >> 63);
    }
    if (number >> 63) result = -result;
    if (d != 31) x[d] = (uint32_t)result;
    cpu->pstate = (flags & ~0xf0000000ull) | (exact ? 1ull << 30 : 0);
    return 1;
  }
  return 0;
}

static void on_illegal_instruction(int number, siginfo_t *info, void *context) {
  if (info->si_code > 0 && emulate(context)) {
    ((ucontext_t *)context)->uc_mcontext.pc += 4;
    return;
  }
  //really unknown: do what would have happened without this library
  if (program.sa_flags & SA_SIGINFO) program.sa_sigaction(number, info, context);
  else if (program.sa_handler == SIG_DFL || (program.sa_handler == SIG_IGN && info->si_code > 0)) {
    struct sigaction standard = {.sa_handler = SIG_DFL};
    __sigaction(number, &standard, NULL); //returning runs the instruction again, which ends the program
    if (info->si_code <= 0) raise(number);
  } else if (program.sa_handler != SIG_IGN) program.sa_handler(number);
}

//linux ends a program if it blocks SIGILL and then needs it
static int set_mask(int how, const sigset_t *new, sigset_t *old) {
  sigset_t mask;
  if (new) {
    mask = *new;
    if (how != SIG_UNBLOCK) sigdelset(&mask, SIGILL);
    ((unsigned long *)&mask)[0] &= ~(3ul << 31); //glibc needs 32 and 33 for its threads
  }
  return syscall(SYS_rt_sigprocmask, how, new ? &mask : NULL, old, 8);
}
int sigprocmask(int how, const sigset_t *new, sigset_t *old) { return set_mask(how, new, old); }
int pthread_sigmask(int how, const sigset_t *new, sigset_t *old) {
  int before = errno, result = set_mask(how, new, old) ? errno : 0;
  errno = before;
  return result;
}

__attribute__((constructor)) static void start(void) {
  struct sigaction ours = {.sa_sigaction = on_illegal_instruction, .sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK | SA_RESTART}, old;
  __sigaction(SIGILL, NULL, &old);
  if ((old.sa_flags & SA_SIGINFO) && old.sa_sigaction == on_illegal_instruction) return;
  program = old;
  __sigaction(SIGILL, &ours, NULL);
  sigset_t mask;
  sigemptyset(&mask);
  sigaddset(&mask, SIGILL);
  set_mask(SIG_UNBLOCK, &mask, NULL); //the program that started this one may have blocked it
}

//programs may have their own function for SIGILL. Remember it, and keep ours in front
int sigaction(int number, const struct sigaction *new, struct sigaction *old) {
  if (number != SIGILL) {
    struct sigaction copy;
    if (new) {
      copy = *new;
      sigdelset(&copy.sa_mask, SIGILL);
    }
    return __sigaction(number, new ? &copy : NULL, old);
  }
  start();
  struct sigaction before = program;
  if (new) program = *new;
  if (old) *old = before;
  return 0;
}

static sighandler_t set(int number, sighandler_t function, int flags) {
  struct sigaction new = {.sa_handler = function, .sa_flags = flags}, old;
  return sigaction(number, &new, &old) ? SIG_ERR : old.sa_handler;
}
sighandler_t signal(int number, sighandler_t function) { return set(number, function, SA_RESTART); }
sighandler_t bsd_signal(int number, sighandler_t function) { return set(number, function, SA_RESTART); }
sighandler_t ssignal(int number, sighandler_t function) { return set(number, function, SA_RESTART); }
