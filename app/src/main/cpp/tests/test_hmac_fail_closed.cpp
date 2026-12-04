// test_hmac_fail_closed.cpp — 522 (auditoría 521 §7 ítem 13).
//
// REGRESIÓN del fail-open HMAC: el escritor publicaba snapshots con HMAC
// en ceros cuando no podía leer la clave, y el lector los aceptaba por
// CRC en silencio (eso hizo silencioso el fallo de la 519: daemon 517
// sin HMAC + efecto 518 con clave). Desde la 522:
//   1. Camino daemon-arranca -> efecto-lee con clave válida: el escritor
//      genera la clave en openWriter, estampa el HMAC y el lector lo
//      verifica (sin romper el camino de confianza).
//   2. Clave EXISTENTE pero corrupta (tamaño != 32 B): el escritor SE
//      NIEGA a publicar (publish() == false) y un lector fresco RECHAZA
//      el snapshot CRC-only de otro escritor (readLatest() == false).
//   3. Bootstrap (fichero clave aún inexistente): el escritor publica en
//      CRC-only y el lector acepta por CRC (camino acotado: en cuanto el
//      daemon crea la clave, el lector la recoge <= 1/s y exige HMAC).
//   4. Reparación: tras reponer una clave válida de 32 B, el escritor
//      vuelve a publicar y el lector vuelve a aceptar (fail-closed con
//      recuperación, no bloqueo permanente).
//
// La ruta de la clave se redirige con setHmacKeyPathForTest() a ficheros
// temporales (nunca /data/adb): el test es host puro, sin NDK ni root.
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <chrono>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../include/omega_control_bus.h"

using ivanna::OmegaControlBus;
using ivanna::OmegaDspSnapshot;

namespace {

std::string tmpPath(const char* name) {
    return std::string("/tmp/hmac522_") + name;
}

void writeFile(const std::string& path, const void* data, std::size_t n) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return;
    const auto* p = static_cast<const uint8_t*>(data);
    std::size_t done = 0;
    while (done < n) {
        const ssize_t w = ::write(fd, p + done, n - done);
        if (w <= 0) break;
        done += static_cast<std::size_t>(w);
    }
    ::close(fd);
}

void writeCorruptKey(const std::string& path) {
    const uint8_t junk[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    writeFile(path, junk, sizeof(junk));
}

void writeValidKey(const std::string& path) {
    uint8_t key[32];
    for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(0xA0 + i);
    writeFile(path, key, sizeof(key));
}

OmegaDspSnapshot makeSnap() {
    OmegaDspSnapshot s = OmegaDspSnapshot::makeNeutral();
    s.orbe_amount = 1.0f;
    s.holos_amount = 0.5f;
    return s;
}

}  // namespace

// 1. Camino de confianza con clave válida: publish estampa, readLatest acepta.
TEST(HmacFailClosed, ValidKeyEndToEnd) {
    const std::string snap = tmpPath("valid.bin");
    const std::string key = tmpPath("valid.key");
    ::remove(snap.c_str());
    ::remove(key.c_str());
    OmegaControlBus writer, reader;
    writer.setHmacKeyPathForTest(key.c_str());
    reader.setHmacKeyPathForTest(key.c_str());
    ASSERT_TRUE(writer.openWriter(snap.c_str()));
    ASSERT_TRUE(reader.openReader(snap.c_str()));
    EXPECT_TRUE(writer.hasHmacKey());
    EXPECT_TRUE(writer.publish(makeSnap()));
    OmegaDspSnapshot out{};
    uint64_t seen = 0;
    EXPECT_TRUE(reader.readLatest(out, seen));
    EXPECT_FLOAT_EQ(out.orbe_amount, 1.0f);
    EXPECT_FLOAT_EQ(out.holos_amount, 0.5f);
    EXPECT_GT(seen, 0u);
    ::remove(snap.c_str());
    ::remove(key.c_str());
}

// 2a. Escritor con clave corrupta existente: se niega a publicar.
TEST(HmacFailClosed, WriterRefusesWithCorruptKey) {
    const std::string snap = tmpPath("corrupt_w.bin");
    const std::string key = tmpPath("corrupt_w.key");
    ::remove(snap.c_str());
    writeCorruptKey(key);
    OmegaControlBus writer;
    writer.setHmacKeyPathForTest(key.c_str());
    ASSERT_TRUE(writer.openWriter(snap.c_str()));
    EXPECT_FALSE(writer.publish(makeSnap()));
    ::remove(snap.c_str());
    ::remove(key.c_str());
}

// 2b. Lector fresco con clave corrupta existente: rechaza el snapshot
// CRC-only (gen 1, CRC válido) de un escritor sin clave. La generación
// nueva descarta que el false sea "nada nuevo".
TEST(HmacFailClosed, ReaderRejectsCrcOnlyWhenKeyUnreadable) {
    const std::string snap = tmpPath("corrupt_r.bin");
    const std::string key = tmpPath("corrupt_r.key");
    const std::string noKey = tmpPath("nokey_dir_xyz/key");
    ::remove(snap.c_str());
    writeCorruptKey(key);
    OmegaControlBus plainWriter;  // sin clave: publica en CRC-only
    plainWriter.setHmacKeyPathForTest(noKey.c_str());
    ASSERT_TRUE(plainWriter.openWriter(snap.c_str()));
    ASSERT_TRUE(plainWriter.publish(makeSnap()));
    OmegaControlBus reader;
    reader.setHmacKeyPathForTest(key.c_str());
    ASSERT_TRUE(reader.openReader(snap.c_str()));
    OmegaDspSnapshot out{};
    uint64_t seen = 0;
    EXPECT_FALSE(reader.readLatest(out, seen));
    EXPECT_EQ(seen, 0u);
    ::remove(snap.c_str());
    ::remove(key.c_str());
}

// 3. Bootstrap sin fichero clave: CRC-only acotado (publica y acepta).
TEST(HmacFailClosed, BootstrapWithoutKeyFileIsCrcOnly) {
    const std::string snap = tmpPath("boot.bin");
    const std::string noKey = tmpPath("boot_nokey_dir_xyz/key");
    ::remove(snap.c_str());
    OmegaControlBus writer, reader;
    writer.setHmacKeyPathForTest(noKey.c_str());
    reader.setHmacKeyPathForTest(noKey.c_str());
    ASSERT_TRUE(writer.openWriter(snap.c_str()));
    ASSERT_TRUE(reader.openReader(snap.c_str()));
    EXPECT_TRUE(writer.publish(makeSnap()));
    OmegaDspSnapshot out{};
    uint64_t seen = 0;
    EXPECT_TRUE(reader.readLatest(out, seen));
    EXPECT_FLOAT_EQ(out.orbe_amount, 1.0f);
    ::remove(snap.c_str());
}

// 4. Reparación: clave corrupta -> válida; escritor y lector se recuperan.
TEST(HmacFailClosed, RecoversAfterKeyRepair) {
    const std::string snap = tmpPath("repair.bin");
    const std::string key = tmpPath("repair.key");
    const std::string noKey = tmpPath("repair_nokey_dir_xyz/key");
    ::remove(snap.c_str());
    writeCorruptKey(key);
    // Escritor sin clave publica gen 1 en CRC-only; el lector con clave
    // corrupta lo rechaza (fail-closed, no "nada nuevo": gen 1 != 0).
    OmegaControlBus plainWriter;
    plainWriter.setHmacKeyPathForTest(noKey.c_str());
    ASSERT_TRUE(plainWriter.openWriter(snap.c_str()));
    ASSERT_TRUE(plainWriter.publish(makeSnap()));
    OmegaControlBus writer, reader;
    writer.setHmacKeyPathForTest(key.c_str());
    reader.setHmacKeyPathForTest(key.c_str());
    // El escritor con clave corrupta se adhiere al SHM existente (gen 1
    // CRC-only); su publish() se niega hasta que la clave se repare.
    ASSERT_TRUE(writer.openWriter(snap.c_str()));
    ASSERT_TRUE(reader.openReader(snap.c_str()));
    OmegaDspSnapshot out{};
    uint64_t seen = 0;
    EXPECT_FALSE(reader.readLatest(out, seen));
    // Reparar la clave y dejar pasar el reintento espaciado (<= 1/s).
    writeValidKey(key);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    EXPECT_TRUE(writer.publish(makeSnap()));
    EXPECT_TRUE(reader.readLatest(out, seen));
    EXPECT_FLOAT_EQ(out.orbe_amount, 1.0f);
    ::remove(snap.c_str());
    ::remove(key.c_str());
}
