// Ed25519, only the checking of a signature, after TweetNaCl (public domain; Bernstein, van Gastel,
// Janssen, Lange, Schwabe, Smetsers), with 32-bit limbs: half the memory, and faster on 32-bit boards.
// Nothing in here is secret, so nothing is done about timing.
#include "Verify.h"

namespace {

typedef int32_t Number[16];  // modulo 2^255 - 19, 16 bits in each

const Number ONE = {1};
const Number D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070, 0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
const Number D2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
const Number X = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
const Number Y = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
const Number I = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};

void copy(Number r, const Number a) { memcpy(r, a, sizeof(Number)); }
void add(Number r, const Number a, const Number b) {
  for (int i = 0; i < 16; i++) r[i] = a[i] + b[i];
}
void subtract(Number r, const Number a, const Number b) {
  for (int i = 0; i < 16; i++) r[i] = a[i] - b[i];
}

template <typename T>
void carry(T *a) {
  for (int i = 0; i < 16; i++) {
    const T c = a[i] >> 16;  // rounds down, also below 0
    a[i] -= c * 65536;
    if (i < 15) a[i + 1] += c;
    else a[0] += 38 * c;
  }
}

void multiply(Number r, const Number a, const Number b) {
  int64_t t[32] = {};
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 16; j++) t[i + j] += (int64_t)a[i] * b[j];
  for (int i = 0; i < 16; i++) t[i] += 38 * t[i + 16];
  carry(t);
  carry(t);
  for (int i = 0; i < 16; i++) r[i] = (int32_t)t[i];
}

void pack(uint8_t *out, const Number a) {
  Number t, m;
  copy(t, a);
  for (int i = 0; i < 3; i++) carry(t);
  for (int j = 0; j < 2; j++) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; i++) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    const bool below = (m[15] >> 16) & 1;
    m[14] &= 0xffff;
    if (!below) copy(t, m);
  }
  for (int i = 0; i < 16; i++) {
    out[2 * i] = (uint8_t)t[i];
    out[2 * i + 1] = (uint8_t)(t[i] >> 8);
  }
}

bool same(const Number a, const Number b) {
  uint8_t c[32], d[32];
  pack(c, a);
  pack(d, b);
  return memcmp(c, d, 32) == 0;
}

/// a to the power of 2^`bits` - `less`: the inverse with (255, 21), and what the root needs with (252, 3).
void power(Number r, const Number a, int bits, int less) {
  // 2^bits - less in binary is all ones but in the lowest five.
  const int low = 32 - less;
  Number t;
  copy(t, a);
  for (int i = bits - 2; i >= 0; i--) {
    multiply(t, t, t);
    if (i >= 5 || (low >> i & 1)) multiply(t, t, a);
  }
  copy(r, t);
}

typedef Number Point[4];

void add(Point p, const Point q) {
  Number a, b, c, d, t, e, f, g, h;
  subtract(a, p[1], p[0]);
  subtract(t, q[1], q[0]);
  multiply(a, a, t);
  add(b, p[0], p[1]);
  add(t, q[0], q[1]);
  multiply(b, b, t);
  multiply(c, p[3], q[3]);
  multiply(c, c, D2);
  multiply(d, p[2], q[2]);
  add(d, d, d);
  subtract(e, b, a);
  subtract(f, d, c);
  add(g, d, c);
  add(h, b, a);
  multiply(p[0], e, f);
  multiply(p[1], h, g);
  multiply(p[2], g, f);
  multiply(p[3], e, h);
}

/// r = q * s + base * t
void combine(Point r, const Point q, const uint8_t *s, const uint8_t *t) {
  Point base;
  copy(base[0], X);
  copy(base[1], Y);
  copy(base[2], ONE);
  multiply(base[3], X, Y);
  memset(r, 0, sizeof(Point));
  r[1][0] = r[2][0] = 1;
  for (int i = 255; i >= 0; i--) {
    add(r, r);
    if (s[i / 8] >> (i & 7) & 1) add(r, q);
    if (t[i / 8] >> (i & 7) & 1) add(r, base);
  }
}

void pack(uint8_t *out, const Point p) {
  Number x, y, z;
  uint8_t sign[32];
  power(z, p[2], 255, 21);
  multiply(x, p[0], z);
  multiply(y, p[1], z);
  pack(out, y);
  pack(sign, x);
  out[31] ^= (uint8_t)(sign[0] << 7);
}

/// The point of `in`, negated. False when there is none.
bool unpack(Point r, const uint8_t *in) {
  Number t, check, number, divisor, d2, d4, d6;
  copy(r[2], ONE);
  for (int i = 0; i < 16; i++) r[1][i] = in[2 * i] + (in[2 * i + 1] << 8);
  r[1][15] &= 0x7fff;
  multiply(number, r[1], r[1]);
  multiply(divisor, number, D);
  subtract(number, number, r[2]);
  add(divisor, r[2], divisor);
  multiply(d2, divisor, divisor);
  multiply(d4, d2, d2);
  multiply(d6, d4, d2);
  multiply(t, d6, number);
  multiply(t, t, divisor);
  power(t, t, 252, 3);
  multiply(t, t, number);
  multiply(t, t, divisor);
  multiply(t, t, divisor);
  multiply(r[0], t, divisor);
  multiply(check, r[0], r[0]);
  multiply(check, check, divisor);
  if (!same(check, number)) multiply(r[0], r[0], I);
  multiply(check, r[0], r[0]);
  multiply(check, check, divisor);
  if (!same(check, number)) return false;
  uint8_t sign[32];
  pack(sign, r[0]);
  if ((sign[0] & 1) == in[31] >> 7) {
    const Number zero = {};
    subtract(r[0], zero, r[0]);
  }
  multiply(r[3], r[0], r[1]);
  return true;
}

const uint64_t K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118,
    0xd807aa98a3030242, 0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694,
    0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
    0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725, 0x06ca6351e003826f, 0x142929670a0e6e70,
    0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
    0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
    0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3,
    0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec, 0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b,
    0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b,
    0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};

uint64_t turn(uint64_t x, int n) { return x >> n | x << (64 - n); }

/// SHA-512 of exactly 96 bytes, which is one block.
void sha512of96(uint8_t *out, const uint8_t *in) {
  static const uint64_t start[8] = {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179};
  uint64_t w[16] = {}, v[8];
  memcpy(v, start, sizeof(v));
  for (int i = 0; i < 96; i++) w[i / 8] = w[i / 8] << 8 | in[i];
  w[12] = 1ULL << 63;
  w[15] = 96 * 8;
  for (int i = 0; i < 80; i++) {
    if (i >= 16) {
      const uint64_t a = w[(i + 1) & 15], b = w[(i + 14) & 15];
      w[i & 15] += w[(i + 9) & 15] + (turn(a, 1) ^ turn(a, 8) ^ a >> 7) + (turn(b, 19) ^ turn(b, 61) ^ b >> 6);
    }
    const uint64_t t = v[7] + (turn(v[4], 14) ^ turn(v[4], 18) ^ turn(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i & 15];
    const uint64_t u = (turn(v[0], 28) ^ turn(v[0], 34) ^ turn(v[0], 39)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
    memmove(v + 1, v, 7 * sizeof(v[0]));
    v[4] += t;
    v[0] = t + u;
  }
  for (int i = 0; i < 64; i++) out[i] = (uint8_t)((v[i / 8] + start[i / 8]) >> (56 - 8 * (i % 8)));
}

/// The order of the base point, lowest byte first.
const uint8_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};

/// 64 bytes, lowest first, modulo L: bit by bit from the top.
void reduce(uint8_t *out, const uint8_t *in) {
  uint8_t r[32] = {};
  for (int i = 511; i >= 0; i--) {
    uint8_t in1 = in[i / 8] >> (i & 7) & 1, less[32];
    for (int j = 0; j < 32; j++) {
      const uint8_t top = r[j] >> 7;
      r[j] = (uint8_t)(r[j] << 1 | in1);
      in1 = top;
    }
    int borrow = 0;
    for (int j = 0; j < 32; j++) {
      const int d = r[j] - L[j] - borrow;
      less[j] = (uint8_t)d;
      borrow = d < 0;
    }
    if (!borrow) memcpy(r, less, 32);
  }
  memcpy(out, r, 32);
}

/// Exactly `length` bytes of base64, or false.
bool fromBase64(uint8_t *out, size_t length, const String &text) {
  if (text.length() != (length + 2) / 3 * 4) return false;
  uint32_t bits = 0;
  int have = 0;
  size_t n = 0;
  for (size_t i = 0; i < text.length(); i++) {
    const char c = text.charAt(i);
    if (c == '=') break;
    const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) return false;
    bits = bits << 6 | (uint32_t)v;
    have += 6;
    if (have < 8) continue;
    have -= 8;
    if (n == length) return false;
    out[n++] = (uint8_t)(bits >> have);
  }
  return n == length;
}

bool fromHex(uint8_t *out, size_t length, const String &text) {
  if (text.length() != length * 2) return false;
  for (size_t i = 0; i < length * 2; i++) {
    const char c = text.charAt(i);
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (v < 0) return false;
    out[i / 2] = (uint8_t)(out[i / 2] << 4 | v);
  }
  return true;
}

}  // namespace

bool sandboxKitVerify(const String &signature, const String &sha256, const String &key) {
  uint8_t s[64], all[96], hash[64], k[32], again[32];
  if (!fromBase64(s, 64, signature) || !fromBase64(all + 32, 32, key) || !fromHex(all + 64, 32, sha256)) return false;
  // The second half is a number below L: any other is not what a signer writes.
  int i = 31;
  while (i > 0 && s[32 + i] == L[i]) i--;
  if (s[32 + i] >= L[i]) return false;
  Point p, r;
  if (!unpack(p, all + 32)) return false;
  memcpy(all, s, 32);
  sha512of96(hash, all);
  reduce(k, hash);
  combine(r, p, k, s + 32);
  pack(again, r);
  return memcmp(again, s, 32) == 0;
}
