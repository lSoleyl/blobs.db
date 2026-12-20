#include "pch.hpp"

using namespace blobs;
using namespace std::chrono_literals;

namespace {
  struct PushCloseDelay {
    PushCloseDelay(std::chrono::milliseconds newDelay) { oldDelay = standalone::SetDatabaseCloseDelay(newDelay); }
    ~PushCloseDelay() { standalone::SetDatabaseCloseDelay(oldDelay); }
    std::chrono::milliseconds oldDelay;
  };
}



TEST_CASE("Open same database in two sessions in one thread") {
  auto sessionA = Session::Create();
  auto sessionB = Session::Create();

  database_ptr dbA;
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, "localhost", "mem:openIn2Sessions.db")), "Opening the database in the first session shouldn't fail");

  database_ptr dbB;
  REQUIRE_NOTHROW_MESSAGE(dbB.reset(Database::Open(sessionB, "localhost", "mem:openIn2Sessions.db")), "Opening the same database in the second session shouldn't fail");
}

// No test for OpenMode::CreateIfNotExist as this is the default mode and is tested well enough throught all remaining tests

/** OpenFailIfNotExist will as the name suggests only open an existing database and not create it.
 */
TEST_CASE("Test OpenMode::OpenFailIfNotExist") {
  auto sessionA = Session::Create();
  auto sessionB = Session::Create();

  // We must use file databases for this test, because memory databases cannot exist if they are not opened
  auto connString = "localhost/OpenMode/OpenFailIfNotExist.db";


  REQUIRE_THROWS_AS_MESSAGE(Database::Open(sessionA, connString, Database::OpenMode::OpenFailIfNotExist), exception::DbDoesNotExist, "Cannot open database if it doesn't exist");

  database_ptr dbA;
  // Now create the database, fill it with data and close it again
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::CreateFailIfExist)), "Creating the database with CreateFailIfExist should not fail");
  dbA->WriteString(0, 0, 0, "content");
  Transaction::Commit(sessionA);
  dbA.reset(); // close database

  // Now opening the database with OpenFailIfNotExist should open the existing database
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::OpenFailIfNotExist)), "OpenFailIfNotExist should not fail if the database exists");
  REQUIRE_MESSAGE(dbA->ReadString(0, 0, 0) == "content", "The opened database should contain the previously written content");

  // Opening the datbase with the same open mode from a second session should also not fail and open the same database
  database_ptr dbB;
  REQUIRE_NOTHROW_MESSAGE(dbB.reset(Database::Open(sessionB, connString, Database::OpenMode::OpenFailIfNotExist)), "OpenFailIfNotExist should not fail when opening the db from second session");
  REQUIRE_MESSAGE(dbB->ReadString(0, 0, 0) == "content", "The opened database in second session should contain the previously written content");
}


/** CreateFailIfExist will as the name suggests only create a non existing database and not overwrite or open an existing one
 */
TEST_CASE("Test OpenMode::CreateFailIfExist") {
  auto sessionA = Session::Create();

  // We must use file databases for this test, because memory databases cannot exist if they are not opened
  auto connString = "localhost/OpenMode/CreateFailIfExist.db";


  database_ptr dbA;
  // Now create the database, fill it with data and close it again
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::CreateFailIfExist)), "Creating the database with CreateFailIfExist should not fail");
  dbA->WriteString(0, 0, 0, "content");
  Transaction::Commit(sessionA);
  dbA.reset(); // close database

  // Now opening the database a second time with CreateFailIfExists must fail
  REQUIRE_THROWS_AS_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::CreateFailIfExist)), exception::DbAlreadyExists, "CreateFailIfExist should fail if the database already exists");
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString)), "Opening the database in default mode should not fail");
}


/** CreateAlways can only succeed if the database is not opened by any client and will always result in an empty database file.
 */
TEST_CASE("Test OpenMode::CreateAlways") {
  auto sessionA = Session::Create();
  auto sessionB = Session::Create();

  // We must use file databases for this test, because memory databases cannot exist if they are not opened
  auto connString = "localhost/OpenMode/CreateAlways.db";

  database_ptr dbA;
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::CreateAlways)), "Opening the database the first time with CreateAlways should not fail");

  // Write something into the database to be able to later verify that the database is cleared.
  dbA->WriteString(0, 0, 0, "content");
  Transaction::Commit(sessionA);

  REQUIRE_THROWS_AS_MESSAGE(Database::Open(sessionB, connString, Database::OpenMode::CreateAlways), exception::OverwriteOpenedDatabase, "A second client cannot open the database with CreateAlways while it is open");

  // But he can open the database in default open mode
  database_ptr dbB;
  REQUIRE_NOTHROW_MESSAGE(dbB.reset(Database::Open(sessionB, connString)), "The second client should be able to open the database in default open mode.");
  REQUIRE_MESSAGE(dbB->ReadString(0,0,0) == "content", "Expected other value in database after opening it in the second session");
  dbB.reset(); // <- close the database to be able to re-open the database in the first session with CreateAlways.

  dbA.reset(); // <- close the first database to be able to reopen it with CreateAlways without conflict.
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connString, Database::OpenMode::CreateAlways)), "Re-Opening the database with CreateAlways should not fail if the database is not opened.");

  REQUIRE_MESSAGE(dbA->ReadString(0, 0, 0) == "", "After re-opening the database with CreateAlways the database should be empty again");
}


/** Test to ensure that opening more than one database per session behaves as expected
 */
TEST_CASE("Test open 2 databases in single session") {
  auto session = Session::Create();

  // Here open both databses before starting the transaction
  database_ptr dbA(Database::Open(session, "localhost/mem:testOpenMultipleA"));
  database_ptr dbB(Database::Open(session, "localhost/mem:testOpenMultipleB"));

  REQUIRE(dbA->ReadString(0, 0, 0) == "");
  REQUIRE(dbB->ReadString(0, 0, 0) == "");

  dbA->WriteString(0, 0, 0, "a");
  dbB->WriteString(0, 0, 0, "b");

  Transaction::Commit(session);

  {
    // Now check in a second session that the data has actually been written 
    auto session = Session::Create();

    database_ptr dbA(Database::Open(session, "localhost/mem:testOpenMultipleA"));
    REQUIRE(dbA->ReadString(0, 0, 0) == "a");

    // Here open the second db after starting the transaction
    database_ptr dbB(Database::Open(session, "localhost/mem:testOpenMultipleB"));
    REQUIRE(dbB->ReadString(0, 0, 0) == "b");
  }
}

/** Regression test for server crash that happened due to wrong handling of close delay with CreateAlways
 */
TEST_CASE("Test CreateAlways with close delay") {
  auto connStr = "localhost/mem:testCreateAlwaysCloseDelay";
  auto session = Session::Create();
  
  {
    PushCloseDelay pushedDelay(5ms); // 5ms should be enough to reproduce it

    // Open the database and close it
    database_ptr db(Database::Open(session, connStr));
    db->WriteString(0, 0, 0, "TEST");
    Transaction::Commit(session);
  } // <- database closed here

  // Now before the close delay runs out, we re-open the database with CreateAlways
  database_ptr db(Database::Open(session, connStr, Database::OpenMode::CreateAlways));
  REQUIRE(db->ReadString(0, 0, 0) == "");

  // Now wait for 10ms to let the close delay trigger.
  // Because the debug build sets the 0xdd debug pattern, the access violation may only be detectable in Release builds
  std::this_thread::sleep_for(10ms);
}


/** Test case to make sure the exclusive database open modes are handled correctly
 */ 
TEST_CASE("Test exclusive open mode without close delay") {
  auto connStr = "localhost/mem:testExclusiveOpen";
  auto sessionA = Session::Create();
  auto sessionB = Session::Create();


  // Session A will open the database in exclusive mode
  database_ptr dbA(Database::Open(sessionA, connStr, Database::OpenMode::CreateIfNotExistExclusive));

  // Now neither a regular open, nor an exclusive open will succeed on session B
  database_ptr dbB;
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr)), exception::DbOpenedWithExclusiveAccess, "Opening db in regular mode after it is opened in exclusive mode should fail");
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr, Database::OpenMode::CreateIfNotExistExclusive)), exception::DbOpenedWithExclusiveAccess, "Opening db in exclusive mode after it is opened in exclusive mode should fail");

  dbA.reset(); // close the database

  // Now opening the database in regular mode should not fail on the second session
  REQUIRE_NOTHROW_MESSAGE(dbB.reset(Database::Open(sessionB, connStr)), "Opening db in regular mode after closing it in exclusive mode should not fail");


  // Now while B is opened in regular mode, opening the database for exclusive mode must fail on A
  REQUIRE_THROWS_AS_MESSAGE(dbA.reset(Database::Open(sessionA, connStr, Database::OpenMode::CreateIfNotExistExclusive)), exception::CannotOpenForExclusiveAccess,
    "Opening the database for exclusive access should fail while it is already opened for regular access");

  // But opening it in regular mode should not fail (i.e. the database should not accidentially keep the exclusive flag)
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connStr)), "Opening db in regular mode while another client opens it in regular mode should not fail");

  // Fully close the database again
  dbA.reset();
  dbB.reset();

  // Make sure, we can re-open a database in exclusive mode after it has been opened in regular mode
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connStr, Database::OpenMode::CreateIfNotExistExclusive)), "Opening db in exclusive mode after closing it in regular mode should not fail");

  // Validate that it really has been opened in exclusive mode
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr)), exception::DbOpenedWithExclusiveAccess, "Opening db in regular mode after it is opened in exclusive mode should fail");
}


/** Test case to make sure the exclusive database open modes are handled correctly with close delay > 0
 */
TEST_CASE("Test exclusive open mode with close delay") {
  auto connStr = "localhost/mem:testExclusiveOpenWithCloseDelay";
  auto sessionA = Session::Create();
  auto sessionB = Session::Create();

  PushCloseDelay closeDelay(5ms); // any value > 0 should be enough as long as this thread isn't interrupted for too long


  // Session A will open the database in exclusive mode
  database_ptr dbA(Database::Open(sessionA, connStr, Database::OpenMode::CreateIfNotExistExclusive));

  // Now neither a regular open, nor an exclusive open will succeed on session B
  database_ptr dbB;
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr)), exception::DbOpenedWithExclusiveAccess, "Opening db in regular mode after it is opened in exclusive mode should fail");
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr, Database::OpenMode::CreateIfNotExistExclusive)), exception::DbOpenedWithExclusiveAccess, "Opening db in exclusive mode after it is opened in exclusive mode should fail");

  
  dbA.reset(); // close the database

  // Now re-opening the database in regular mode (within the close delay) should not fail on the second session (pass OpenFailIfNotExists to make sure the database is re-opened)
  REQUIRE_NOTHROW_MESSAGE(dbB.reset(Database::Open(sessionB, connStr, Database::OpenMode::OpenFailIfNotExist)), "Re-Opening db in regular mode after closing it in exclusive mode should not fail");

  // Now while B is opened in regular mode, opening the database for exclusive mode must fail on A
  REQUIRE_THROWS_AS_MESSAGE(dbA.reset(Database::Open(sessionA, connStr, Database::OpenMode::OpenFailIfNotExistExclusive)), exception::CannotOpenForExclusiveAccess,
    "Opening the database for exclusive access should fail while it is already opened for regular access");

  // But opening it in regular mode should not fail (i.e. the database should not accidentially keep the exclusive flag)
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connStr, Database::OpenMode::OpenFailIfNotExist)), "Opening db in regular mode while another client opens it in regular mode should not fail");

  // Fully close the database again
  dbA.reset();
  dbB.reset();

  // Make sure, we can re-open a database in exclusive mode after it has been opened in regular mode (pass OpenFailIfNotExists to make sure the database is re-opened)
  REQUIRE_NOTHROW_MESSAGE(dbA.reset(Database::Open(sessionA, connStr, Database::OpenMode::OpenFailIfNotExistExclusive)), "Re-Opening db in exclusive mode after closing it in regular mode should not fail");

  // Validate that it really has been opened in exclusive mode
  REQUIRE_THROWS_AS_MESSAGE(dbB.reset(Database::Open(sessionB, connStr)), exception::DbOpenedWithExclusiveAccess, "Opening db in regular mode after it is opened in exclusive mode should fail");
}
