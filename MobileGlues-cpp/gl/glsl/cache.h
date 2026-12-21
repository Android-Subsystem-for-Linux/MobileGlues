// MobileGlues - gl/glsl/cache.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header

#ifndef MOBILEGLUES_PLUGIN_CACHE_H
#define MOBILEGLUES_PLUGIN_CACHE_H

#include "../mg.h"
#include "../../config/config.h"
#include "../../config/settings.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class Cache {
public:
    Cache();
    ~Cache();

    // cacheMap holds iterators into cacheList, so a copy would leave the copy's
    // map pointing into the original's list. There is exactly one instance and
    // it is the singleton below; say so structurally rather than by convention.
    Cache(const Cache&) = delete;
    Cache& operator=(const Cache&) = delete;

    std::optional<std::string> get(const char* glsl);
    void put(const char* glsl, const char* essl);
    bool load();
    // Flushes any buffered journal entries (or compacts if the file is missing
    // or past the compaction threshold) immediately.
    void save();

    static Cache& get_instance();

private:
    struct CacheEntry {
        std::array<uint8_t, 32> sha256;
        std::string essl;
        size_t size;
    };

    struct SHA256Hash {
        size_t operator()(const std::array<uint8_t, 32>& key) const;
    };

    using SnapshotList = std::vector<std::pair<std::array<uint8_t, 32>, std::string>>;

    // Lock order invariant: io_mutex_ may enclose mutex_, never the reverse.
    // mutex_ is always a leaf lock protecting in-memory structures.
    mutable std::mutex mutex_;
    std::mutex io_mutex_;
    std::list<CacheEntry> cacheList;
    using ListIterator = std::list<CacheEntry>::iterator;
    UnorderedMap<std::array<uint8_t, 32>, ListIterator, SHA256Hash> cacheMap;
    size_t cacheSize = 0;

    // Newly inserted entries awaiting incremental journal append.
    SnapshotList pendingAppend_;
    size_t pendingAppendBytes_ = 0;
    size_t onDiskBytes_ = 0;
    uint64_t snapshotGen_ = 0;
    uint64_t lastCommittedSnapshotGen_ = 0;

    static std::array<uint8_t, 32> computeSHA256(const uint8_t* data, size_t length);
    void maintainCacheSizeLocked();
    void takeSnapshotLocked(SnapshotList& snapshot, uint64_t& snapshotGen);
    void flush(bool force);
    bool appendBatchIO(const SnapshotList& batch, size_t& updatedDiskBytes);
    bool writeCompactedIO(const SnapshotList& snapshot, uint64_t snapshotGen, size_t& writtenBytes);
    bool loadLocked(bool& needsCompact);
};

#endif
