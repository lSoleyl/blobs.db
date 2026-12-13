#include "pch.hpp"

using namespace blobs;

/** Test for reading from database with a very small session memory limit
 */
TEST_CASE("Test small memory limit read") {
  auto connStr = "localhost/mem:testMemoryLimitRead";

  // Prepare the database
  auto session = Session::Create();
  database_ptr db(Database::Open(session, connStr));
  db->WriteString(0, 0, 0, "AAAA"); // blob 0 already exists
  db->CreateString(0, 0, "BBBB");
  db->CreateString(0, 0, "CCCC");
  Transaction::Commit(session);


  {
    // Now create the session which will read these blobs in order with a memory limit of 0
    auto session = Session::Create();
    session->SetMemoryLimit(0);
    database_ptr db(Database::Open(session, connStr));
    
    REQUIRE(db->ReadString(0, 0, 0) == "AAAA");
    REQUIRE(db->ReadString(0, 0, 1) == "BBBB");
    REQUIRE(db->ReadString(0, 0, 2) == "CCCC");
    // Now re-read the same blobs, which should not be in cache and thus need to be re-requested from the server
    REQUIRE(db->ReadString(0, 0, 0) == "AAAA");
    REQUIRE(db->ReadString(0, 0, 1) == "BBBB");
    REQUIRE(db->ReadString(0, 0, 2) == "CCCC");
  }
}

/** Test for reading multiple blobs at once from the database using multi blob read with a memory limit of 0
 */
TEST_CASE("Test small memory limit multi blob read") {
  auto connStr = "localhost/mem:testMemoryLimitMultiRead";

  // Prepare the database
  auto session = Session::Create();
  database_ptr db(Database::Open(session, connStr));
  db->WriteString(0, 0, 0, "AAAA"); // blob 0 already exists
  db->CreateString(0, 0, "BBBB");
  db->CreateString(0, 0, "CCCC");
  db->CreateString(0, 0, "DDDD");
  Transaction::Commit(session);

  {
    // Now create the session which will read these blobs at once
    auto session = Session::Create();
    session->SetMemoryLimit(0);
    database_ptr db(Database::Open(session, connStr));

    auto request = MultiBlobRequest::Create(4);
    request->SetBlobRange(0, 0, 0);
    auto& blobs = *request;
    db->ReadBlobs(blobs);

    // Now even though the memory limit is 0 thus caching is disabled every entry of the multi blob read should be in cache and readable
    // ... at least until the next read operation is performed, but we cannot really test for cache invalidation
    
    REQUIRE(blobs[0].GetStringView() == "AAAA");
    REQUIRE(blobs[1].GetStringView() == "BBBB");
    REQUIRE(blobs[2].GetStringView() == "CCCC");
    REQUIRE(blobs[3].GetStringView() == "DDDD");
  }
}


/** Test for reading and writing blobs with a session memory limit of 0
 */
TEST_CASE("Test small memory limit blob read write") {
  auto connStr = "localhost/mem:testMemoryLimitReadWrite";

  // Create database structure
  auto session = Session::Create();
  session->SetMemoryLimit(0);
  database_ptr db(Database::Open(session, connStr));

  db->WriteString(0, 0, 0, "AAAA"); // blob 0 already exists
  db->CreateString(0, 0, "BBBB");
  db->CreateString(0, 0, "CCCC");
  db->CreateString(0, 0, "DDDD");
  Transaction::Commit(session);

  REQUIRE(db->ReadString(0, 0, 0) == "AAAA");
  REQUIRE(db->ReadString(0, 0, 1) == "BBBB");
  REQUIRE(db->ReadString(0, 0, 2) == "CCCC");

  db->WriteString(0, 0, 0, "AXXX");
  db->WriteString(0, 0, 1, "BXXX");
  db->WriteString(0, 0, 2, "CXXX");
  db->WriteString(0, 0, 3, "DXXX");
  Transaction::Commit(session);


  // Now re-read the same blobs in the next transaction
  REQUIRE(db->ReadString(0, 0, 0) == "AXXX");
  REQUIRE(db->ReadString(0, 0, 1) == "BXXX");
  REQUIRE(db->ReadString(0, 0, 2) == "CXXX");
  REQUIRE(db->ReadString(0, 0, 3) == "DXXX");
}

