#include "pch.hpp"
#include <internal/BlobCache.hpp>
#include <internal/MemoryState.hpp>

namespace blobs::internal {


std::pair<const void*, blob_size> BlobCache::CachedBlob::Data() const {
  return std::pair<const void*, blob_size>(data.data(), static_cast<blob_size>(data.size()));
}

BlobCache::CachedBlob::LruEntry::~LruEntry() {
  assert(!owner && !prev && !next); // Should not be in LRU list upon deletion!...
}

void BlobCache::CachedBlob::LruEntry::Evict(MemoryState& memory) {
  if (owner) {
    // First remove from lru list
    memory.Deregister(*this);

    // Then delete the entry from cache
    auto pos = owner->cache.find(location);
    assert(pos != owner->cache.end()); // Otherwise we evict an entry that is not in cache!
    owner->cache.erase(pos);
  }
}


BlobCache::BlobCache(blobs::Session& session) : session(session) {}


BlobCache::CachedBlob* BlobCache::Get(const BlobLocation& location) {
  auto pos = cache.find(location);
  return (pos != cache.end()) ? &pos->second : nullptr;
}

void BlobCache::Update(const BlobLocation& location, std::vector<uint8_t> data, commit_id lastUpdated, uint64_t transactionId) {
  assert(session.OwnsLock()); // No cache update without a session lock!

  static_assert(!"Update LRU structures here?");

  auto& cachedBlob = cache[location];
  cachedBlob.data = std::move(data);
  cachedBlob.lastUpdated = lastUpdated;
  cachedBlob.transactionId = transactionId;
}


void BlobCache::UpdateTxnIdForHeldLocks(const internal::HeldLocks& locks, uint64_t transactionId) {
  for (auto& lock : locks.read) {
    if (auto blob = Get(lock)) {
      blob->transactionId = transactionId;
    }
  }

  for (auto& lock : locks.write) {
    if (auto blob = Get(lock)) {
      blob->transactionId = transactionId;
    }
  }
}


BlobCache::CachedBlob& BlobCache::Set(const BlobLocation& location, const void* data, blob_size size, commit_id lastUpdated, uint64_t transactionId) {

  static_assert(!"If this is a new cached blob, we must enter it into the LRU cache");
  auto& cachedBlob = cache[location];
  cachedBlob.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
  cachedBlob.lastUpdated = lastUpdated;
  cachedBlob.transactionId = transactionId;
  return cachedBlob;
}

void BlobCache::RemoveBlob(const BlobLocation& location) {
  assert(session.OwnsLock());
  static_assert(!"Remove from LRU structure");


  cache.erase(location);
}

void BlobCache::RemoveCluster(segment_id segment, cluster_id cluster) {
  // This operation is not very efficient due to us using an unordered map here, but switch to a regular map
  // just to speed up this rather rare operation doesn't justify the cost.

  // First collect all entries to be deleted
  std::vector<BlobLocation> toDelete;
  for (auto& [location, _] : cache) {
    if (location.segment == segment && location.cluster == cluster) {
      toDelete.push_back(location);
    }
  }

  // Then erase them one by one
  for (auto& location : toDelete) {
    cache.erase(location);
  }
}

void BlobCache::RemoveSegment(segment_id segment) {
  // This operation is not very efficient due to us using an unordered map here, but switch to a regular map
  // just to speed up this rather rare operation doesn't justify the cost.

  // First collect all entries to be deleted
  std::vector<BlobLocation> toDelete;
  for (auto& [location, _] : cache) {
    if (location.segment == segment) {
      toDelete.push_back(location);
    }
  }

  // Then erase them one by one
  for (auto& location : toDelete) {
    cache.erase(location);
  }
}


}