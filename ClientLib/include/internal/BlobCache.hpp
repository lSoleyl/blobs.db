#pragma once

#include <blobs/Config.hpp>
#include <blobs/Session.hpp>
#include <common/BlobLocation.hpp>
#include <internal/HeldLocks.hpp>



namespace blobs::internal {
class MemoryState;
  
/** The blob lookup cache used by every database to store recently touched blobs to avoid
 *  unnecessary database communication if the blob has already been read this transaction.
 */
class BlobCache {
public:
  /** The blob cache is constructed with a reference to the session. We don't take a handle here, because
   *  the database owning this cache already does so and the cache only lives as long as its owning database.
   */
  BlobCache(blobs::Session& session);
  ~BlobCache();

  struct CachedBlob {
    std::vector<uint8_t> data;
    commit_id lastUpdated; // commit id when the blob was last updated (according to the cache)
    uint64_t transactionId; // the id of the client transaction when this blobs was last written to the cache

    struct LruEntry {
      ~LruEntry();

      /** This method will deregister this entry from the LRU list and then delete the cached blob from the blob cache.
       *  It is called by MemoryState::Register() on the LRU's tail if the memory limit has been reached to make space for the new entry.
       */
      void Evict(MemoryState& memory);

      LruEntry* prev = nullptr;
      LruEntry* next = nullptr;
      // The owner and location are required to be able to remove a cached entry from the cache again
      BlobCache* owner = nullptr;
      BlobLocation location;
    };
    
    LruEntry lru;


    std::pair<const void*, blob_size> Data() const;

    /** Calculates the total size of this cached blob
     */
    size_t MemorySize() const;

    /** Deregisters this cached blob from the memory manager's LRU list. This should be called before deleting this cached entry.
     *  This will not remove the noe from Cache itself, just deregister it from the linked LRU list
     * 
     * @post owner == nullptr
     */
    void DeregisterFrom(internal::MemoryState& memory);
  };

  


  /** Read a cached blob from the cache or return nullptr if no blob is cached
   *  The cached blob is moved to the head of the cache LRU list by this operation
   */
  CachedBlob* Get(const BlobLocation& location);

  /** Update stored blob with the specified data and commit id. This is used during transaction commit
   *  to transfer the data written to the blob from the transaction's cache into the database's blob cache 
   *  to avoid re-requesting the just written blob on the next transaction from the server.
   *  The passed data vector is MOVED into the cached blob.
   * 
   *  The cached blob is moved to the head of the cache LRU list by this operation
   */
  void Update(const BlobLocation& location, std::vector<uint8_t> data, commit_id lastUpdated, uint64_t transactionId);


  /** Updates the transaction id for all blob specified in locks to the passed transaction id. This is used when first accessing
   *  a database inside a new transaction to ensure that the blobs for which we kept sticky locks from the last transaction will be directly
   *  read from cache in the next transaction instead of asking the server. (That is the whole point of sticky locks)
   */
  void UpdateTxnIdForHeldLocks(const internal::HeldLocks& locks, uint64_t transactionId);


  /** Store/Update blob data in the cache and return a reference to the stored blob. The passed data is COPIED into the cached blob entry.
   *  The cached blob is moved to the head of the cache LRU list by this operation
   */
  CachedBlob& Set(const BlobLocation& location, const void* data, blob_size size, commit_id lastUpdated, uint64_t transactionId);

  /** Simply removes a cached blob location from the blob cache
   */
  void RemoveBlob(const BlobLocation& location);

  /** Removes all cached blobs in the specified cluster (used during cluster deletion)
   */
  void RemoveCluster(segment_id segment, cluster_id cluster);

  /** Removes all cached blobs in the specified segment (used during segment deletion)
   */
  void RemoveSegment(segment_id segment);

private:
  /** Registers the cached blob to the session's LRU memory manager entering it into the LRU list
   */
  void RegisterCachedBlobToLRU(CachedBlob& cachedBlob, const BlobLocation& location);


  blobs::Session& session;
  std::unordered_map<BlobLocation, CachedBlob> cache;

};

}

