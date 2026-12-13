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
  assert(session.OwnsLock());
  auto pos = cache.find(location);
  if (pos != cache.end()) {
    // Move the requested blob to the head of the LRU list.
    session.Memory().Touch(pos->second.lru);
    return &pos->second;
  }

  return nullptr;
}

void BlobCache::Update(const BlobLocation& location, std::vector<uint8_t> data, commit_id lastUpdated, uint64_t transactionId) {
  assert(session.OwnsLock()); // No cache update without a session lock!

  auto [pos, newEntry] = cache.emplace(location, CachedBlob{});
  auto& cachedBlob = pos->second;

  size_t previousSize = cachedBlob.data.capacity();
  cachedBlob.data = std::move(data);
  cachedBlob.lastUpdated = lastUpdated;
  cachedBlob.transactionId = transactionId;

  if (newEntry) {
    // A new blob -> enter into session's LRU list
    RegisterCachedBlobToLRU(cachedBlob, location);
  } else {
    // An already existing blob -> move to head and update the memory capacity
    auto memoryDelta = static_cast<int64_t>(cachedBlob.data.capacity()) - static_cast<int64_t>(previousSize);
    session.Memory().Touch(cachedBlob.lru, memoryDelta);
  }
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


  auto [pos, newEntry] = cache.emplace(location, CachedBlob{});
  auto& cachedBlob = pos->second;

  size_t previousSize = cachedBlob.data.capacity();
  cachedBlob.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
  cachedBlob.lastUpdated = lastUpdated;
  cachedBlob.transactionId = transactionId;

  if (newEntry) {
    // A new blob -> enter into session's LRU list
    RegisterCachedBlobToLRU(cachedBlob, location);
  } else {
    // An already existing blob -> move to head and update the memory capacity
    auto memoryDelta = static_cast<int64_t>(cachedBlob.data.capacity()) - static_cast<int64_t>(previousSize);
    session.Memory().Touch(cachedBlob.lru, memoryDelta);
  }

  return cachedBlob;
}

void BlobCache::RemoveBlob(const BlobLocation& location) {
  assert(session.OwnsLock());

  auto pos = cache.find(location);

  if (pos != cache.end()) {
    // We usually shouldn't call RemoveBlob on blobs that are not in cache, but LRU eviction may 
    // evict a blob that was inserted into the cache during the current transaction and the database 
    // doesn't know which blobs are evicted from cache and when this happens, so we cannot be too strict here.

    // Remove from LRU list
    pos->second.DeregisterFrom(session.Memory());

    // Erase from cache itself
    cache.erase(pos);
  }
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


void BlobCache::RegisterCachedBlobToLRU(CachedBlob& cachedBlob, const BlobLocation& location) {
  cachedBlob.lru.owner = this;
  cachedBlob.lru.location = location;
  session.Memory().Register(cachedBlob.lru, cachedBlob.MemorySize());
}


}