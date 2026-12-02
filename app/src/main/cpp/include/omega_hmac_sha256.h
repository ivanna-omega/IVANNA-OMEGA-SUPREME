// omega_hmac_sha256.h — SHA-256 (FIPS 180-4) + HMAC-SHA256 (RFC 2104), autocontenido.
//
// Propósito (auditoría 39, 2026-12-01; portado a la 518 como ABI v19):
// autenticar dos canales del daemon sin depender del módulo
// anti-piratería (security/ivanna_integrity.*):
//   - H4b: HMAC(secret, nonce) en HELLO antes de aceptar SET_* por socket.
//   - H6:  HMAC(clave_snapshot, snapshot[0..856)) estampado en publish() y
//          verificado en readLatest() antes de aceptar el snapshot.
//          (v19: crc32 en 852, hmac[32] en 856..887; el HMAC cubre todo
//          incluido crc32, excluido el propio hmac.)
// La duplicación del SHA-256 es DELIBERADA (separación de dominios): el plano
// de control no debe depender del módulo de integridad, marcado CONFIDENCIAL.
//
// Header-only, sin heap, sin excepciones, sin dependencias IVANNA: se compila
// en el daemon, en el efecto (audioserver), en la app (JNI readLatest) y en
// los tests host. Verificado contra vectores NIST en
// tests/test_auditoria518_snapshot_h6.cpp (SHA-256("abc") y HMAC RFC 4231
// caso 1).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace ivanna::crypto {

// ── SHA-256 (FIPS 180-4), incremental ────────────────────────────────────────

namespace detail {
inline constexpr std::array<uint32_t, 64> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

inline constexpr std::array<uint32_t, 8> kSha256H0 = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};

inline uint32_t rotr32(uint32_t x, unsigned n) noexcept {
    return (x >> n) | (x << (32u - n));
}

inline void sha256Block(uint32_t h[8], const uint8_t block[64]) noexcept {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
               (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
        const uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t t1 = hh + s1 + ch + kSha256K[i] + w[i];
        const uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t t2 = s0 + maj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
} // namespace detail

struct Sha256 {
    uint32_t h[8];
    uint8_t block[64] = {};
    std::size_t used = 0;
    uint64_t totalLen = 0;

    Sha256() noexcept { reset(); }
    void reset() noexcept {
        for (int i = 0; i < 8; ++i) h[i] = detail::kSha256H0[i];
        used = 0;
        totalLen = 0;
    }
    void update(const uint8_t* data, std::size_t len) noexcept {
        if (len == 0 || data == nullptr) return;
        totalLen += len;
        while (len > 0) {
            const std::size_t take = (64 - used < len) ? (64 - used) : len;
            std::memcpy(block + used, data, take);
            used += take;
            data += take;
            len -= take;
            if (used == 64) {
                detail::sha256Block(h, block);
                used = 0;
            }
        }
    }
    // final() destruye el estado (no reutilizar el objeto tras llamarlo).
    void final(uint8_t out[32]) noexcept {
        const uint64_t bitLen = totalLen * 8u;
        const uint8_t pad0 = 0x80;
        update(&pad0, 1);
        const uint8_t zero = 0;
        // update() suma a totalLen: el padding no debe contar en bitLen
        // (ya capturado arriba), pero totalLen solo se usa para bitLen.
        while (used != 56) update(&zero, 1);
        uint8_t lenBytes[8];
        for (int i = 0; i < 8; ++i)
            lenBytes[i] = static_cast<uint8_t>(bitLen >> (56 - 8 * i));
        // Alimentar la longitud sin pasar por update() (evita tocar used
        // con la lógica de padding): los 8 bytes completan el bloque.
        std::memcpy(block + used, lenBytes, 8);
        used += 8;
        if (used == 64) detail::sha256Block(h, block);
        for (int i = 0; i < 8; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
            out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
            out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
    }
};

// SHA-256 de `data[0..len)`. `out` recibe 32 bytes. `data` puede ser
// nullptr solo si len == 0.
inline void sha256(const uint8_t* data, std::size_t len, uint8_t out[32]) noexcept {
    Sha256 ctx;
    ctx.update(data, len);
    ctx.final(out);
}

// ── HMAC-SHA256 (RFC 2104) ──────────────────────────────────────────────────

inline void hmacSha256(const uint8_t* key, std::size_t keyLen,
                       const uint8_t* msg, std::size_t msgLen,
                       uint8_t out[32]) noexcept {
    uint8_t keyBlock[64] = {};
    if (keyLen > 64) {
        uint8_t hashed[32];
        sha256(key, keyLen, hashed);
        std::memcpy(keyBlock, hashed, 32);
    } else if (keyLen > 0 && key != nullptr) {
        std::memcpy(keyBlock, key, keyLen);
    }
    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) {
        ipad[i] = static_cast<uint8_t>(keyBlock[i] ^ 0x36u);
        opad[i] = static_cast<uint8_t>(keyBlock[i] ^ 0x5cu);
    }
    uint8_t inner[32];
    {
        Sha256 ctx;
        ctx.update(ipad, 64);
        ctx.update(msg, msgLen);
        ctx.final(inner);
    }
    Sha256 ctx;
    ctx.update(opad, 64);
    ctx.update(inner, 32);
    ctx.final(out);
}

// ── Hex + comparación en tiempo constante ───────────────────────────────────

inline std::string toHex(const uint8_t* data, std::size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(kHex[data[i] >> 4]);
        out.push_back(kHex[data[i] & 0x0fu]);
    }
    return out;
}

inline bool hexNibble(char c, uint8_t& out) noexcept {
    if (c >= '0' && c <= '9') { out = static_cast<uint8_t>(c - '0'); return true; }
    if (c >= 'a' && c <= 'f') { out = static_cast<uint8_t>(c - 'a' + 10); return true; }
    if (c >= 'A' && c <= 'F') { out = static_cast<uint8_t>(c - 'A' + 10); return true; }
    return false;
}

// Decodifica `hexLen` caracteres hex (debe ser 2*outLen) en `out`.
// false si la longitud no cuadra o hay un carácter no-hex.
inline bool fromHex(const char* hex, std::size_t hexLen, uint8_t* out,
                    std::size_t outLen) noexcept {
    if (hex == nullptr || out == nullptr) return false;
    if (hexLen != outLen * 2) return false;
    for (std::size_t i = 0; i < outLen; ++i) {
        uint8_t hi = 0, lo = 0;
        if (!hexNibble(hex[i * 2], hi) || !hexNibble(hex[i * 2 + 1], lo)) return false;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

// Comparación en tiempo constante (no hace early-exit por el primer byte
// distinto): para verificar HMACs sin filtrar la posición del fallo.
inline bool constTimeEqual(const uint8_t* a, const uint8_t* b, std::size_t len) noexcept {
    if (a == nullptr || b == nullptr) return false;
    uint8_t diff = 0;
    for (std::size_t i = 0; i < len; ++i) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    return diff == 0;
}

} // namespace ivanna::crypto
