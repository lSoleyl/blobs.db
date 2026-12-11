#include "pch.hpp"
#include <internal/BlobCache.hpp>
#include <internal/MemoryState.hpp>

namespace blobs::internal {


std::pair<const void*, blob_size> BlobCache::CachedBlob::Data() const {
  return std::pair<const void*, blob_size>(data.data(), static_cast<blob_size>(data.size()));
}

size_t BlobCache::CachedBlob::MemorySize() const {
  return sizeof(CachedBlob) + data.capacity(); // capacity is the actually used memory, not size
}

void BlobCache::CachedBlob::DeregisterFrom(internal::MemoryState& memory) {
  assert(lru.owner);
  memory.Deregister(lru, MemorySize());
  lru.owner = nullptr;
}

BlobCache::CachedBlob::LruEntry::~LruEntry() {
  assert(!owner && !prev && !next); // Should not be in LRU list upon deletion!...
}

void BlobCache::CachedBlob::LruEntry::Evict(MemoryState& memory) {
  if (owner) {
    auto& cache = owner->cache; // take a reference to the cache, because owner will be reset to nullptr by DeregisterFrom()
    auto pos = cache.find(location);
    assert(pos != cache.end() && &pos->second.lru == this); // Otherwise we evict an entry that is not in cache, or the lru.location is wrong

    // First remove from lru list
    pos->second.DeregisterFrom(memory);

    // Then delete the entry from cache (thereby deleting the CachedBlob itself)
    cache.erase(pos);
  }
}


BlobCache::BlobCache(blobs::Session& session) : session(session) {}

BlobCache::~BlobCache() {
  // Here we must deregister all cached blobs from the LRU before deleting them.
  // Otherwise the LRU list will contain pointers at deleted entries.
  assert(session.OwnsLock()); // Or should we take the lock here? Will this always be true?

  auto& memory = session.Memory();
  for (auto& [location, cachedBlob] : cache) {
    memory.Deregister(cachedBlob.lru, cachedBlob.MemorySize());
    cachedBlob.lru.owner = nullptr; // see check in ~LruEntry()
  }
}


BlobCache::CachedBlob* BlobCache::Get(const BlobLocation& location) {
  static_assert(!"LRU touch here?");

  auto pos = cache.find(location);
  return (pos != cache.end()) ? &pos->second : nullptr;
}

void BlobCache::Update(const BlobLocation& location, std::vector<uint8_t> data, commit_id lastUpdated, uint64_t transactionId) {
  assert(session.OwnsLock()); // No cache update without a session lock!

  static_assert(!"This is being called when whe update the cached content of a just committed blob... Should we touch the blob here?");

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
  // This is being called when reading a blob for the first time or when receiving an updated version of an already known blob
  // We must handle both cases correctly regarding LRU memory management
  assert(session.OwnsLock()); // no cache access without a session lock


  auto [pos, newEntry] = cache.emplace(location);
  auto& cachedBlob = pos->second;
  cachedBlob.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
  cachedBlob.lastUpdated = lastUpdated;
  cachedBlob.transactionId = transactionId;

  if (newEntry) {
    // Enter into LRU memory management list
    cachedBlob.lru.owner = this;
    cachedBlob.lru.location = location;
    session.Memory().Register(cachedBlob.lru, cachedBlob.MemorySize());
  }

  return cachedBlob;
}

void BlobCache::RemoveBlob(const BlobLocation& location) {
  assert(session.OwnsLock());

  auto pos = cache.find(location);
  assert(pos != cache.end()); // We should not try to remove blobs from the cache that are not there, right?
  static_assert(!"What if the blob has been evicted from cache before?");

  // Remove from LRU list
  pos->second.DeregisterFrom(session.Memory());

  // Erase from cache itself
  cache.erase(pos);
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
    RemoveBlob(location);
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
    RemoveBlob(location);
  }
}


}