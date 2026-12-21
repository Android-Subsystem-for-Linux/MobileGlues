// Host unit tests for the MGSC0002 append-only framed GLSL cache journal.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "config/config.h"
#include "config/settings.h"
#include "gl/glsl/cache.h"

// Externals referenced by cache.cpp.
global_settings_t global_settings{};
char* glsl_cache_file_path = nullptr;
int __android_log_print(int, const char*, const char*, ...) { return 0; }
extern "C" void write_log(const char*, ...) {}

namespace {

int g_fails = 0;

void check(const char* what, bool cond) {
    if (!cond) {
        std::printf("  FAIL %s\n", what);
        ++g_fails;
    }
}

std::string makeTempCachePath(const char* tag) {
    const char* tmpdir = std::getenv("TEST_TMPDIR");
    if (!tmpdir || tmpdir[0] == '\0') tmpdir = "/tmp";
    return std::string(tmpdir) + "/mg_glsl_cache_test_" + tag + "_" + std::to_string(getpid()) + ".tmp";
}

bool statFile(const std::string& path, struct stat& st) {
    return ::stat(path.c_str(), &st) == 0;
}

void writeRawFile(const std::string& path, const void* data, size_t size) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    check("writeRawFile open", fd >= 0);
    if (fd < 0) return;
    ssize_t written = ::write(fd, data, size);
    check("writeRawFile write", written == static_cast<ssize_t>(size));
    ::close(fd);
}

void appendRawFile(const std::string& path, const void* data, size_t size) {
    int fd = ::open(path.c_str(), O_WRONLY | O_APPEND);
    check("appendRawFile open", fd >= 0);
    if (fd < 0) return;
    ssize_t written = ::write(fd, data, size);
    check("appendRawFile write", written == static_cast<ssize_t>(size));
    ::close(fd);
}

void testRoundTripAndGetZeroIO() {
    std::printf("1. put/get round-trip & get() performs zero disk I/O\n");
    std::string path = makeTempCachePath("roundtrip");
    std::remove(path.c_str());
    glsl_cache_file_path = path.data();
    global_settings.max_glsl_cache_size = 4ULL * 1024 * 1024;

    {
        Cache cache;
        cache.put("shader_a", "essl_body_a");
        cache.put("shader_b", "essl_body_b");
        auto a = cache.get("shader_a");
        check("in-memory hit shader_a", a.has_value() && *a == "essl_body_a");
        auto miss = cache.get("shader_missing");
        check("in-memory miss", !miss.has_value());
        // Below flush threshold (16 entries / 64 KiB) -> still no file created by get().
        struct stat st {};
        check("get() did not flush before threshold", !statFile(path, st));
    } // ~Cache() flushes pending entries

    struct stat beforeGet {};
    check("cache file written on destructor", statFile(path, beforeGet) && beforeGet.st_size > 8);

    {
        Cache reloaded;
        auto a = reloaded.get("shader_a");
        auto b = reloaded.get("shader_b");
        check("reloaded hit shader_a", a.has_value() && *a == "essl_body_a");
        check("reloaded hit shader_b", b.has_value() && *b == "essl_body_b");
        // Insert 1 pending entry, then run many get() calls; get() must never touch disk.
        reloaded.put("shader_c", "essl_body_c");
        for (int i = 0; i < 32; ++i) {
            auto hit = reloaded.get("shader_a");
            check("repeated get() hit", hit.has_value() && *hit == "essl_body_a");
            auto miss = reloaded.get("nonexistent_probe");
            check("repeated get() miss", !miss.has_value());
        }
        struct stat afterGet {};
        check("file still exists", statFile(path, afterGet));
        check("get() kept file size unchanged", afterGet.st_size == beforeGet.st_size);
        check("get() kept file inode unchanged", afterGet.st_ino == beforeGet.st_ino);
    }

    {
        Cache reloaded2;
        auto c = reloaded2.get("shader_c");
        check("shader_c persisted by destructor", c.has_value() && *c == "essl_body_c");
    }
    std::remove(path.c_str());
}

void testIncrementalAppend() {
    std::printf("2. incremental append writes O(new entries), not full cache\n");
    std::string path = makeTempCachePath("append");
    std::remove(path.c_str());
    glsl_cache_file_path = path.data();
    global_settings.max_glsl_cache_size = 8ULL * 1024 * 1024;

    // Seed ~2 MiB warm cache (64 entries x 32 KiB).
    const std::string bigEssl(32ULL * 1024, 'X');
    {
        Cache seed;
        for (int i = 0; i < 64; ++i) {
            std::string key = "seed_shader_" + std::to_string(i);
            seed.put(key.c_str(), bigEssl.c_str());
        }
        seed.save();
    }

    struct stat stBefore {};
    check("seeded file exists", statFile(path, stBefore));
    check("seeded file >= 2 MiB", static_cast<size_t>(stBefore.st_size) >= 2ULL * 1024 * 1024);

    // Reload and insert 32 small shaders (2 batches of 16 entries).
    const std::string smallEssl = "void main(){gl_FragColor=vec4(1.0);}";
    {
        Cache warm;
        for (int i = 0; i < 32; ++i) {
            std::string key = "small_shader_" + std::to_string(i);
            warm.put(key.c_str(), smallEssl.c_str());
        }
        struct stat stAfter {};
        check("file exists after incremental appends", statFile(path, stAfter));
        // Same inode proves O_APPEND in-place rather than full-file rename rewrite.
        check("incremental append preserved inode (no full rewrite)", stAfter.st_ino == stBefore.st_ino);
        const size_t expectedDelta = 32 * (40 + smallEssl.size());
        const size_t actualDelta = static_cast<size_t>(stAfter.st_size - stBefore.st_size);
        check("incremental append delta matches 32 records exactly", actualDelta == expectedDelta);
    }

    // Verify both seeded and appended shaders reload intact.
    {
        Cache verify;
        auto s0 = verify.get("seed_shader_0");
        auto s63 = verify.get("seed_shader_63");
        auto n0 = verify.get("small_shader_0");
        auto n31 = verify.get("small_shader_31");
        check("seed_shader_0 intact", s0.has_value() && *s0 == bigEssl);
        check("seed_shader_63 intact", s63.has_value() && *s63 == bigEssl);
        check("small_shader_0 intact", n0.has_value() && *n0 == smallEssl);
        check("small_shader_31 intact", n31.has_value() && *n31 == smallEssl);
    }
    std::remove(path.c_str());
}

void testTruncatedAndCorruptTailRecovery() {
    std::printf("3. truncated & checksum-corrupted tail preserves prior valid records\n");
    std::string path = makeTempCachePath("tail");
    std::remove(path.c_str());
    glsl_cache_file_path = path.data();
    global_settings.max_glsl_cache_size = 4ULL * 1024 * 1024;

    {
        Cache cache;
        cache.put("valid_1", "essl_1");
        cache.put("valid_2", "essl_2");
        cache.save();
    }

    // Case 3a: append 17 bytes of truncated garbage record at EOF.
    const uint8_t junk[17] = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    appendRawFile(path, junk, sizeof(junk));

    {
        Cache recovered;
        auto v1 = recovered.get("valid_1");
        auto v2 = recovered.get("valid_2");
        check("truncated tail kept valid_1", v1.has_value() && *v1 == "essl_1");
        check("truncated tail kept valid_2", v2.has_value() && *v2 == "essl_2");
        // Appending after load must succeed because load compacted away the torn tail.
        recovered.put("after_tail", "essl_after_tail");
        recovered.save();
    }

    {
        Cache verify;
        auto v3 = verify.get("after_tail");
        check("new entry appended after tail recovery persists", v3.has_value() && *v3 == "essl_after_tail");
    }

    // Case 3b: append a well-framed record with a bad checksum at EOF.
    std::vector<uint8_t> badRecord(40 + 6, 0);
    badRecord[32] = 6; // essl_len = 6
    badRecord[36] = 0x12; // wrong checksum
    memcpy(badRecord.data() + 40, "broken", 6);
    appendRawFile(path, badRecord.data(), badRecord.size());

    {
        Cache recovered;
        auto v1 = recovered.get("valid_1");
        auto v3 = recovered.get("after_tail");
        check("bad checksum tail kept valid_1", v1.has_value() && *v1 == "essl_1");
        check("bad checksum tail kept after_tail", v3.has_value() && *v3 == "essl_after_tail");
    }
    std::remove(path.c_str());
}

void testLegacyAndGarbageHeaderReset() {
    std::printf("4. legacy/garbage header resets cleanly without crash or OOM\n");
    std::string path = makeTempCachePath("legacy");
    std::remove(path.c_str());
    glsl_cache_file_path = path.data();
    global_settings.max_glsl_cache_size = 2ULL * 1024 * 1024;

    // Simulate an old binary count-prefixed file with bogus huge count.
    const uint64_t legacyHeader[4] = {0xFFFFFFFFULL, 0x12345678ULL, 0xCAFEBABEULL, 0x0ULL};
    writeRawFile(path, legacyHeader, sizeof(legacyHeader));

    {
        Cache cache;
        check("legacy file discarded cleanly", !cache.get("anything").has_value());
        struct stat st {};
        check("legacy file unlinked", !statFile(path, st));
        cache.put("fresh_key", "fresh_essl");
        cache.save();
    }

    {
        Cache verify;
        auto fresh = verify.get("fresh_key");
        check("fresh entry persisted after legacy reset", fresh.has_value() && *fresh == "fresh_essl");
    }
    std::remove(path.c_str());
}

void testCompactionOnLoadAndPut() {
    std::printf("5. bounded compaction triggers on load (>1.5x) and put (>max(2x, +4MiB))\n");
    // 5a: load compaction when journal exceeds 1.5x maxCacheSize.
    {
        std::string path = makeTempCachePath("compact_load");
        std::remove(path.c_str());
        glsl_cache_file_path = path.data();
        global_settings.max_glsl_cache_size = 256ULL * 1024;

        const std::string payload(8ULL * 1024, 'L');
        {
            Cache writer;
            // Write 64 distinct 8 KiB shaders (~512 KiB appended > 1.5 * 256 KiB = 384 KiB,
            // while below the 4 MiB + 256 KiB runtime compaction threshold).
            for (int i = 0; i < 64; ++i) {
                std::string key = "load_k_" + std::to_string(i);
                writer.put(key.c_str(), payload.c_str());
            }
            writer.save();
        }

        struct stat beforeLoad {};
        check("pre-load file > 1.5x budget",
              statFile(path, beforeLoad) && static_cast<size_t>(beforeLoad.st_size) > 384ULL * 1024);

        {
            Cache loader;
            struct stat afterLoad {};
            check("load compacted oversized journal",
                  statFile(path, afterLoad) && static_cast<size_t>(afterLoad.st_size) <= 256ULL * 1024 + 4096);
            auto newest = loader.get("load_k_63");
            check("newest entry survived load compaction", newest.has_value() && *newest == payload);
            auto evicted = loader.get("load_k_0");
            check("oldest entry evicted by LRU budget", !evicted.has_value());
        }
        std::remove(path.c_str());
    }

    // 5b: runtime compaction on put() when onDiskBytes_ > max(maxCacheSize * 2, maxCacheSize + 4 MiB).
    {
        std::string path = makeTempCachePath("compact_put");
        std::remove(path.c_str());
        glsl_cache_file_path = path.data();
        global_settings.max_glsl_cache_size = 256ULL * 1024;

        const std::string payload(16ULL * 1024, 'P');
        Cache cache;
        // Write 260 x 16 KiB = 4.16 MiB (below 4.25 MiB threshold -> still appended, not compacted).
        for (int i = 0; i < 260; ++i) {
            std::string key = "put_k_" + std::to_string(i);
            cache.put(key.c_str(), payload.c_str());
        }
        cache.save();

        struct stat beforeCompact {};
        check("pre-threshold journal > 4 MiB",
              statFile(path, beforeCompact) && static_cast<size_t>(beforeCompact.st_size) > 4ULL * 1024 * 1024);

        // Continue inserting until crossing the 4.25 MiB threshold triggers atomic compaction.
        struct stat afterCompact {};
        bool compacted = false;
        int lastInserted = 259;
        for (int i = 260; i < 290; ++i) {
            std::string key = "put_k_" + std::to_string(i);
            cache.put(key.c_str(), payload.c_str());
            lastInserted = i;
            if (statFile(path, afterCompact) && afterCompact.st_ino != beforeCompact.st_ino) {
                compacted = true;
                break;
            }
        }

        check("runtime put() compaction atomically replaced inode", compacted);
        check("runtime put() compaction shrank journal <= budget",
              compacted && static_cast<size_t>(afterCompact.st_size) <= 256ULL * 1024 + 4096);
        std::string newestKey = "put_k_" + std::to_string(lastInserted);
        auto newest = cache.get(newestKey.c_str());
        check("most recent entry intact after runtime compaction", newest.has_value() && *newest == payload);
        auto oldest = cache.get("put_k_0");
        check("oldest entry evicted by LRU budget", !oldest.has_value());
        std::remove(path.c_str());
    }
}

void testConcurrentStress() {
    std::printf("6. multi-threaded concurrent get/put/save stress test\n");
    std::string path = makeTempCachePath("concurrent");
    std::remove(path.c_str());
    glsl_cache_file_path = path.data();
    global_settings.max_glsl_cache_size = 8ULL * 1024 * 1024;

    constexpr int kThreads = 4;
    constexpr int kPerThread = 80;
    {
        Cache cache;
        std::vector<std::thread> workers;
        for (int t = 0; t < kThreads; ++t) {
            workers.emplace_back([&cache, t]() {
                for (int i = 0; i < kPerThread; ++i) {
                    std::string key = "mt_t" + std::to_string(t) + "_i" + std::to_string(i);
                    std::string val = "essl_t" + std::to_string(t) + "_i" + std::to_string(i) + "_payload";
                    cache.put(key.c_str(), val.c_str());
                    auto got = cache.get(key.c_str());
                    if (!got.has_value() || *got != val) {
                        std::printf("  FAIL concurrent immediate read mismatch for %s\n", key.c_str());
                        ++g_fails;
                    }
                    if ((i % 25) == 0) {
                        cache.save();
                    }
                }
            });
        }
        for (auto& w : workers) w.join();
        cache.save();
    }

    {
        Cache verify;
        int matched = 0;
        for (int t = 0; t < kThreads; ++t) {
            for (int i = 0; i < kPerThread; ++i) {
                std::string key = "mt_t" + std::to_string(t) + "_i" + std::to_string(i);
                std::string want = "essl_t" + std::to_string(t) + "_i" + std::to_string(i) + "_payload";
                auto got = verify.get(key.c_str());
                if (got.has_value() && *got == want) {
                    ++matched;
                }
            }
        }
        check("all concurrent entries persisted without clobber", matched == kThreads * kPerThread);
    }
    std::remove(path.c_str());
}

} // namespace

int main() {
    testRoundTripAndGetZeroIO();
    testIncrementalAppend();
    testTruncatedAndCorruptTailRecovery();
    testLegacyAndGarbageHeaderReset();
    testCompactionOnLoadAndPut();
    testConcurrentStress();

    if (g_fails != 0) {
        std::printf("\n%d failure(s)\n", g_fails);
        return 1;
    }
    std::printf("All glsl_cache_test checks passed.\n");
    return 0;
}
