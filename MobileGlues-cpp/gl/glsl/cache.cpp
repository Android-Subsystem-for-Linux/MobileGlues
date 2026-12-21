// MobileGlues - gl/glsl/cache.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#include "cache.h"
#include "xxhash32.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

// SHA256
static const uint32_t k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

namespace {
    inline uint32_t rotr(uint32_t x, uint32_t n) {
        return (x >> n) | (x << (32 - n));
    }
    inline uint32_t sigma0(uint32_t x) {
        return rotr(x, 7) ^ rotr(x, 18) ^ (x >> 3);
    }
    inline uint32_t sigma1(uint32_t x) {
        return rotr(x, 17) ^ rotr(x, 19) ^ (x >> 10);
    }
    inline uint32_t Sigma0(uint32_t x) {
        return rotr(x, 2) ^ rotr(x, 13) ^ rotr(x, 22);
    }
    inline uint32_t Sigma1(uint32_t x) {
        return rotr(x, 6) ^ rotr(x, 11) ^ rotr(x, 25);
    }
    inline uint32_t ch(uint32_t x, uint32_t y, uint32_t z) {
        return (x & y) ^ (~x & z);
    }
    inline uint32_t maj(uint32_t x, uint32_t y, uint32_t z) {
        return (x & y) ^ (x & z) ^ (y & z);
    }

    void sha256_compress(uint32_t h[8], const uint8_t* block) {
        uint32_t w[64];
        for (int t = 0; t < 16; ++t) {
            // Widen before shifting: a uint8_t promotes to int, and 0xff << 24
            // overflows a signed int.
            w[t] = (static_cast<uint32_t>(block[t * 4]) << 24) | (static_cast<uint32_t>(block[t * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[t * 4 + 2]) << 8) | static_cast<uint32_t>(block[t * 4 + 3]);
        }

        for (int t = 16; t < 64; ++t) {
            w[t] = sigma1(w[t - 2]) + w[t - 7] + sigma0(w[t - 15]) + w[t - 16];
        }

        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];

        for (int t = 0; t < 64; ++t) {
            uint32_t T1 = hh + Sigma1(e) + ch(e, f, g) + k[t] + w[t];
            uint32_t T2 = Sigma0(a) + maj(a, b, c);
            hh = g;
            g = f;
            f = e;
            e = d + T1;
            d = c;
            c = b;
            b = a;
            a = T1 + T2;
        }

        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }

    // Persistence format: append-only framed journal (MGSC0002).
    //
    // Layout:
    //   Header (8 bytes): "MGSC0002"
    //   Records (repeated):
    //     sha256   : 32 bytes
    //     essl_len : uint32 little-endian (non-zero, excludes NUL)
    //     checksum : uint32 little-endian (XXHash32 over sha256 || essl_len || essl)
    //     essl     : essl_len raw bytes
    //
    // Using an append-only journal avoids spawning background threads inside a
    // guest GL shared library (eliminating fork(), dlclose(), and atexit()
    // hazards) while cutting steady-state flush I/O from O(total cache) (32 MiB)
    // to O(new entries) (~4-64 KiB) with zero disk I/O on Cache::get().
    constexpr char kJournalMagic[8] = {'M', 'G', 'S', 'C', '0', '0', '0', '2'};
    constexpr size_t kJournalHeaderBytes = sizeof(kJournalMagic);
    constexpr size_t kRecordHeaderBytes = 32 + sizeof(uint32_t) + sizeof(uint32_t);
    constexpr uint32_t kChecksumSeed = 0x4D475343u; // "MGSC"

    constexpr size_t kPendingEntriesBeforeFlush = 16;
    constexpr size_t kPendingBytesBeforeFlush = 64ULL * 1024;
    constexpr size_t kCompactMinSlackBytes = 4ULL * 1024 * 1024;

    void writeLe32(uint8_t* dst, uint32_t value) {
        dst[0] = static_cast<uint8_t>(value & 0xFFu);
        dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
        dst[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
        dst[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
    }

    uint32_t readLe32(const uint8_t* src) {
        return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8) |
               (static_cast<uint32_t>(src[2]) << 16) | (static_cast<uint32_t>(src[3]) << 24);
    }

    uint32_t computeRecordChecksum(const uint8_t sha256[32], uint32_t esslLen, const uint8_t* esslBytes) {
        uint8_t lenBytes[4];
        writeLe32(lenBytes, esslLen);
        XXHash32 hasher(kChecksumSeed);
        hasher.add(sha256, 32);
        hasher.add(lenBytes, sizeof(lenBytes));
        hasher.add(esslBytes, esslLen);
        return hasher.hash();
    }

    void appendEncodedRecord(std::vector<uint8_t>& out, const std::array<uint8_t, 32>& sha256,
                             const std::string& essl) {
        if (essl.empty() || essl.size() > std::numeric_limits<uint32_t>::max()) return;
        const uint32_t esslLen = static_cast<uint32_t>(essl.size());
        const uint32_t checksum =
            computeRecordChecksum(sha256.data(), esslLen, reinterpret_cast<const uint8_t*>(essl.data()));

        const size_t offset = out.size();
        out.resize(offset + kRecordHeaderBytes + esslLen);
        uint8_t* dst = out.data() + offset;
        memcpy(dst, sha256.data(), 32);
        writeLe32(dst + 32, esslLen);
        writeLe32(dst + 36, checksum);
        memcpy(dst + kRecordHeaderBytes, essl.data(), esslLen);
    }

    bool writeAll(int fd, const uint8_t* data, size_t size) {
        size_t written = 0;
        while (written < size) {
            const ssize_t n = ::write(fd, data + written, size - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            if (n == 0) return false;
            written += static_cast<size_t>(n);
        }
        return true;
    }

    bool readAll(int fd, uint8_t* data, size_t size) {
        size_t total = 0;
        while (total < size) {
            const ssize_t n = ::read(fd, data + total, size - total);
            if (n < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            if (n == 0) return false;
            total += static_cast<size_t>(n);
        }
        return true;
    }

    size_t compactThresholdFor(size_t maxCacheSize) {
        return std::max(maxCacheSize * 2, maxCacheSize + kCompactMinSlackBytes);
    }

    // get() and put() are called back to back with the same source on every miss
    // -- once to discover the miss, once to file what the translator produced --
    // and shader pack sources run to tens of kilobytes, so hashing twice per
    // compile is half the hashing done for nothing. A missing get() parks its
    // digest here together with the bytes it was computed from, and put() reuses
    // it when the source matches byte for byte.
    thread_local string g_hash_memo_source;
    thread_local array<uint8_t, 32> g_hash_memo_digest{};
    thread_local bool g_hash_memo_valid = false;
} // namespace

array<uint8_t, 32> Cache::computeSHA256(const uint8_t* data, size_t length) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    size_t offset = 0;
    for (; length - offset >= 64; offset += 64) {
        sha256_compress(h, data + offset);
    }

    const size_t remainder = length - offset;
    uint8_t tail[128] = {0};
    if (remainder > 0) memcpy(tail, data + offset, remainder);
    tail[remainder] = 0x80;
    const size_t tail_size = (remainder < 56) ? 64 : 128;

    const uint64_t bit_length = static_cast<uint64_t>(length) * 8;
    for (int i = 0; i < 8; ++i) {
        tail[tail_size - 8 + i] = static_cast<uint8_t>(bit_length >> (56 - i * 8));
    }
    for (size_t i = 0; i < tail_size; i += 64) {
        sha256_compress(h, tail + i);
    }

    array<uint8_t, 32> hash{};
    for (int i = 0; i < 8; ++i) {
        hash[i * 4] = static_cast<uint8_t>(h[i] >> 24);
        hash[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
        hash[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
        hash[i * 4 + 3] = static_cast<uint8_t>(h[i]);
    }
    return hash;
}

size_t Cache::SHA256Hash::operator()(const array<uint8_t, 32>& key) const {
    size_t hash = 0;
    for (int i = 0; i < 4; ++i) {
        hash = (hash << 8) | key[i];
    }
    for (int i = 28; i < 32; ++i) {
        hash = (hash << 8) | key[i];
    }
    return hash;
}

Cache::Cache() {
    if (global_settings.max_glsl_cache_size > 0) {
        load();
    }
}

Cache::~Cache() {
    // Best-effort flush of any remaining buffered entries on orderly unload or
    // exit. Both globals reached by flush() outlive the function-local static
    // instance: global_settings is trivially destructible and
    // glsl_cache_file_path is a never-freed raw pointer.
    flush(/*force=*/true);
}

void Cache::takeSnapshotLocked(SnapshotList& snapshot, uint64_t& snapshotGen) {
    snapshotGen = ++snapshotGen_;
    pendingAppend_.clear();
    pendingAppendBytes_ = 0;
    snapshot.clear();
    snapshot.reserve(cacheList.size());
    for (const auto& entry : cacheList) {
        snapshot.emplace_back(entry.sha256, entry.essl);
    }
}

std::optional<std::string> Cache::get(const char* glsl) {
    if (global_settings.max_glsl_cache_size <= 0 || glsl == nullptr) return std::nullopt;

    const size_t length = strlen(glsl);
    const auto hash = computeSHA256(reinterpret_cast<const uint8_t*>(glsl), length);

    std::optional<std::string> result;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cacheMap.find(hash);
        if (it != cacheMap.end()) {
            cacheList.splice(cacheList.end(), cacheList, it->second);
            result = it->second->essl;
        }
    }

    if (!result.has_value()) {
        g_hash_memo_valid = false;
        g_hash_memo_source.assign(glsl, length);
        g_hash_memo_digest = hash;
        g_hash_memo_valid = true;
    }

    return result;
}

void Cache::put(const char* glsl, const char* essl) {
    if (global_settings.max_glsl_cache_size <= 0 || glsl == nullptr || essl == nullptr) return;

    const size_t esslLen = strlen(essl);
    if (esslLen == 0 || esslLen > std::numeric_limits<uint32_t>::max()) return;

    const size_t length = strlen(glsl);
    array<uint8_t, 32> hash;
    if (g_hash_memo_valid && g_hash_memo_source.size() == length &&
        memcmp(g_hash_memo_source.data(), glsl, length) == 0) {
        hash = g_hash_memo_digest;
    } else {
        hash = computeSHA256(reinterpret_cast<const uint8_t*>(glsl), length);
    }

    const size_t esslStrSize = esslLen + 1;
    const size_t entryMemory = sizeof(CacheEntry::sha256) + sizeof(size_t) + esslStrSize;

    bool shouldFlush = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto it = cacheMap.find(hash); it != cacheMap.end()) {
            cacheSize -= (sizeof(CacheEntry::sha256) + sizeof(size_t) + it->second->size);
            cacheList.erase(it->second);
            cacheMap.erase(it);
        }

        string esslStr(essl, esslLen);
        cacheList.emplace_back(CacheEntry{hash, esslStr, esslStrSize});
        cacheMap[hash] = prev(cacheList.end());
        cacheSize += entryMemory;

        maintainCacheSizeLocked();

        if (cacheMap.count(hash) > 0) {
            pendingAppend_.emplace_back(hash, move(esslStr));
            pendingAppendBytes_ += kRecordHeaderBytes + esslLen;
            shouldFlush = pendingAppend_.size() >= kPendingEntriesBeforeFlush ||
                          pendingAppendBytes_ >= kPendingBytesBeforeFlush;
        }
    }

    if (shouldFlush) {
        flush(/*force=*/false);
    }
}

void Cache::maintainCacheSizeLocked() {
    if (global_settings.max_glsl_cache_size <= 0) return;
    while (cacheSize > global_settings.max_glsl_cache_size && !cacheList.empty()) {
        const auto& oldEntry = cacheList.front();
        size_t removedMemory = sizeof(CacheEntry::sha256) + sizeof(size_t) + oldEntry.size;
        cacheSize -= removedMemory;
        cacheMap.erase(oldEntry.sha256);
        cacheList.pop_front();
    }
}

bool Cache::load() {
    if (global_settings.max_glsl_cache_size <= 0 || !glsl_cache_file_path) return false;

    std::lock_guard<std::mutex> io_lock(io_mutex_);
    bool loaded = false;
    bool needsCompact = false;
    SnapshotList snapshot;
    uint64_t snapshotGen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        loaded = loadLocked(needsCompact);
        if (loaded && needsCompact) {
            takeSnapshotLocked(snapshot, snapshotGen);
        }
    }

    if (loaded && needsCompact) {
        size_t writtenBytes = 0;
        if (writeCompactedIO(snapshot, snapshotGen, writtenBytes)) {
            std::lock_guard<std::mutex> lock(mutex_);
            onDiskBytes_ = writtenBytes;
        }
    }
    return loaded;
}

bool Cache::loadLocked(bool& needsCompact) {
    needsCompact = false;
    if (global_settings.max_glsl_cache_size <= 0) return false;
    if (!glsl_cache_file_path) return false;

    cacheMap.clear();
    cacheList.clear();
    cacheSize = 0;
    pendingAppend_.clear();
    pendingAppendBytes_ = 0;
    onDiskBytes_ = 0;

    auto discardCorrupt = [&]() {
        LOG_W_FORCE("Error while loading glsl cache file. Clearing it...")
        cacheMap.clear();
        cacheList.clear();
        cacheSize = 0;
        onDiskBytes_ = 0;
        std::remove(glsl_cache_file_path);
        return false;
    };

    const int fd = ::open(glsl_cache_file_path, O_RDONLY);
    if (fd < 0) return false;

    struct stat st {};
    if (::fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(kJournalHeaderBytes)) {
        ::close(fd);
        return discardCorrupt();
    }

    const size_t fileSize = static_cast<size_t>(st.st_size);
    const size_t maxCacheSize = global_settings.max_glsl_cache_size;
    // Allow generous headroom over the live budget so journals pending startup
    // compaction are still read cleanly, while bounding allocations on corrupt files.
    const size_t maxAllowedFileSize = std::max(compactThresholdFor(maxCacheSize) * 2, maxCacheSize * 4) +
                                      kJournalHeaderBytes;
    if (fileSize > maxAllowedFileSize) {
        ::close(fd);
        return discardCorrupt();
    }

    std::vector<uint8_t> buf(fileSize);
    const bool readOk = readAll(fd, buf.data(), fileSize);
    ::close(fd);
    if (!readOk) {
        return discardCorrupt();
    }

    if (memcmp(buf.data(), kJournalMagic, kJournalHeaderBytes) != 0) {
        return discardCorrupt();
    }

    bool truncatedOrCorruptTail = false;
    size_t pos = kJournalHeaderBytes;
    while (pos < fileSize) {
        const size_t remaining = fileSize - pos;
        if (remaining < kRecordHeaderBytes) {
            truncatedOrCorruptTail = true;
            break;
        }

        const uint8_t* rec = buf.data() + pos;
        const uint32_t esslLen = readLe32(rec + 32);
        const uint32_t storedChecksum = readLe32(rec + 36);
        if (esslLen == 0 || esslLen > maxCacheSize || esslLen > remaining - kRecordHeaderBytes) {
            truncatedOrCorruptTail = true;
            break;
        }

        const uint8_t* esslBytes = rec + kRecordHeaderBytes;
        const uint32_t actualChecksum = computeRecordChecksum(rec, esslLen, esslBytes);
        if (actualChecksum != storedChecksum) {
            truncatedOrCorruptTail = true;
            break;
        }

        array<uint8_t, 32> hash{};
        memcpy(hash.data(), rec, hash.size());

        if (auto it = cacheMap.find(hash); it != cacheMap.end()) {
            cacheSize -= (sizeof(CacheEntry::sha256) + sizeof(size_t) + it->second->size);
            cacheList.erase(it->second);
            cacheMap.erase(it);
        }

        const size_t storedSize = static_cast<size_t>(esslLen) + 1;
        const size_t entryMemory = sizeof(CacheEntry::sha256) + sizeof(size_t) + storedSize;
        cacheList.emplace_back(CacheEntry{hash, string(reinterpret_cast<const char*>(esslBytes), esslLen), storedSize});
        cacheMap[hash] = prev(cacheList.end());
        cacheSize += entryMemory;

        pos += kRecordHeaderBytes + esslLen;
    }

    maintainCacheSizeLocked();
    onDiskBytes_ = fileSize;

    // Compact on load if a crash left corrupt trailing bytes (so future
    // O_APPEND writes never land behind an unreadable tail) or if the journal
    // has grown past 1.5x the configured memory budget.
    needsCompact = truncatedOrCorruptTail || (fileSize > maxCacheSize + maxCacheSize / 2);
    return true;
}

void Cache::save() {
    flush(/*force=*/true);
}

void Cache::flush(bool force) {
    if (global_settings.max_glsl_cache_size <= 0 || !glsl_cache_file_path) return;

    std::lock_guard<std::mutex> io_lock(io_mutex_);

    SnapshotList batch;
    SnapshotList snapshot;
    uint64_t snapshotGen = 0;
    bool shouldAppend = false;
    bool shouldCompact = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!force && pendingAppend_.size() < kPendingEntriesBeforeFlush &&
            pendingAppendBytes_ < kPendingBytesBeforeFlush) {
            return;
        }
        if (pendingAppend_.empty()) {
            if (!force || onDiskBytes_ > 0 || cacheList.empty()) {
                return;
            }
            takeSnapshotLocked(snapshot, snapshotGen);
            shouldCompact = true;
        } else {
            const size_t maxCacheSize = global_settings.max_glsl_cache_size;
            if (onDiskBytes_ == 0 || onDiskBytes_ + pendingAppendBytes_ > compactThresholdFor(maxCacheSize)) {
                takeSnapshotLocked(snapshot, snapshotGen);
                shouldCompact = true;
            } else {
                batch.swap(pendingAppend_);
                pendingAppendBytes_ = 0;
                shouldAppend = true;
            }
        }
    }

    if (shouldAppend) {
        size_t updatedDiskBytes = 0;
        if (appendBatchIO(batch, updatedDiskBytes)) {
            std::lock_guard<std::mutex> lock(mutex_);
            onDiskBytes_ = updatedDiskBytes;
            return;
        }
        // File vanished or lost its header (e.g. deleted externally); rebuild
        // atomically from the full in-memory cache so existing entries persist.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cacheList.empty()) return;
            takeSnapshotLocked(snapshot, snapshotGen);
        }
        shouldCompact = true;
    }

    if (shouldCompact) {
        size_t writtenBytes = 0;
        if (writeCompactedIO(snapshot, snapshotGen, writtenBytes)) {
            std::lock_guard<std::mutex> lock(mutex_);
            onDiskBytes_ = writtenBytes;
        }
    }
}

bool Cache::appendBatchIO(const SnapshotList& batch, size_t& updatedDiskBytes) {
    // Open without O_CREAT so a brand-new or deleted file is always created
    // atomically via writeCompactedIO() with a single header at byte 0.
    const int fd = ::open(glsl_cache_file_path, O_WRONLY | O_APPEND);
    if (fd < 0) return false;

    struct stat st {};
    if (::fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(kJournalHeaderBytes)) {
        ::close(fd);
        return false;
    }

    size_t totalBytes = 0;
    for (const auto& [sha256, essl] : batch) {
        (void)sha256;
        if (!essl.empty() && essl.size() <= std::numeric_limits<uint32_t>::max()) {
            totalBytes += kRecordHeaderBytes + essl.size();
        }
    }
    if (totalBytes == 0) {
        updatedDiskBytes = static_cast<size_t>(st.st_size);
        ::close(fd);
        return true;
    }

    std::vector<uint8_t> encoded;
    encoded.reserve(totalBytes);
    for (const auto& [sha256, essl] : batch) {
        appendEncodedRecord(encoded, sha256, essl);
    }

    const bool writeOk = writeAll(fd, encoded.data(), encoded.size());
    const int closeRc = ::close(fd);
    if (!writeOk || closeRc != 0) return false;

    updatedDiskBytes = static_cast<size_t>(st.st_size) + encoded.size();
    return true;
}

bool Cache::writeCompactedIO(const SnapshotList& snapshot, uint64_t snapshotGen, size_t& writtenBytes) {
    if (snapshotGen < lastCommittedSnapshotGen_) return false;

    static std::atomic<uint64_t> s_save_seq{0};
    const string temp_path = string(glsl_cache_file_path) + ".new." + std::to_string(getpid()) + "." +
                             std::to_string(s_save_seq.fetch_add(1, std::memory_order_relaxed));

    size_t totalBytes = kJournalHeaderBytes;
    for (const auto& [sha256, essl] : snapshot) {
        (void)sha256;
        if (!essl.empty() && essl.size() <= std::numeric_limits<uint32_t>::max()) {
            totalBytes += kRecordHeaderBytes + essl.size();
        }
    }

    std::vector<uint8_t> encoded;
    encoded.reserve(totalBytes);
    encoded.insert(encoded.end(), kJournalMagic, kJournalMagic + kJournalHeaderBytes);
    for (const auto& [sha256, essl] : snapshot) {
        appendEncodedRecord(encoded, sha256, essl);
    }

    const int fd = ::open(temp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;

    const bool writeOk = writeAll(fd, encoded.data(), encoded.size());
    const int closeRc = ::close(fd);
    if (!writeOk || closeRc != 0) {
        std::remove(temp_path.c_str());
        return false;
    }

    if (std::rename(temp_path.c_str(), glsl_cache_file_path) != 0) {
        std::remove(temp_path.c_str());
        return false;
    }

    lastCommittedSnapshotGen_ = snapshotGen;
    writtenBytes = encoded.size();
    return true;
}

Cache& Cache::get_instance() {
    static Cache s_cache;
    return s_cache;
}
