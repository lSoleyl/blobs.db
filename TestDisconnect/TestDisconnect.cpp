#include <blobs/Blobs.hpp>

#include <iostream>
#include <cassert>

struct DatabaseCloser { 
  void operator()(blobs::Database* db) { 
    blobs::Transaction::Abort();
    db->Close(); 
  } 
};

using database_ptr = std::unique_ptr<blobs::Database, DatabaseCloser>;



database_ptr TryOpenDatabase() {
  do {
    try {
      database_ptr db(blobs::Database::Open("127.0.0.1", "testDisconnect.db", blobs::Database::OpenMode::CreateAlways)); // start with an empty database each time
      return db;
    } catch (blobs::Exception& ex) {
      std::cerr << "Database open failed with: " << ex.what() << std::endl
                << "Please ensure the database server is running and confirm" << std::endl;
      system("PAUSE");
    }
  } while (true);
}



int main() {
  blobs::Initialize();

  // Don't use sticky locks in the main transaction for more precise locking
  blobs::Transaction::UseStickyLocks(false);

  try {
    // First test connection error recovery during Database::Open()
    std::cout << "Starting client and opening database\n";
    auto db = TryOpenDatabase();
    std::cout << "Database opened\n";

    // Prepare database
    std::cout << "Preparing database... ";
    db->WriteString(0, 0, 0, "000");
    db->CreateString(0, 0, "001");
    db->CreateString(0, 0, "002");
    blobs::Transaction::Commit();
    std::cout << "done\n";

    // Open database in second session
    std::cout << "Opening database in second session... ";
    auto session2 = blobs::Session::Create();
    auto db2 = blobs::Database::Open(session2, "127.0.0.1", "testDisconnect.db");
    std::cout << "done\n";

    try {
      // Now we will make sure that the main session will block inside a write transaction, that later should be aborted
      db->WriteString(0, 0, 0, "000-1");
      db2->WriteString(0, 0, 1, "001-2");
      std::cout << "Client now waits for write lock... close the database server to test disconnect\n";
      db->WriteString(0, 0, 1, "001-1"); // blocked here
      std::cout << "Client proceeded without write lock!";
      assert(false); // this should not happen!
    } catch (blobs::exception::ConnectionLost& ex) {
      std::cout << "Client lost connection as expected: " << ex.what() << "\n";   
    }

    // We must manually reconnect each previously opened database before we can continue
    do {
      std::cout << "Reconnecting database... ";
      try {
        db->Reconnect();
        std::cout << "done\n";
      } catch (blobs::exception::ConnectionLost& ex) {
        // Handle connection loss inside Reconnect()
        std::cout << "connection failed with: " << ex.what() << "\n";
        std::cout << "Please restart the server and confirm\n";
        system("PAUSE");
      }
    } while (!db->IsConnected());


    // Now continue the write and commit
    std::cout << "Writing another blob and committing... ";
    db->WriteString(0, 0, 2, "002-1");
    blobs::Transaction::Commit();
    std::cout << "done\n";

    // And validate that only 0,0,2 has been write
    std::cout << "Validating: \n";
    std::cout << "0,0,0: " << (db->ReadString(0, 0, 0) == "000" ? "OK" : "WRONG!") << '\n';
    std::cout << "0,0,1: " << (db->ReadString(0, 0, 1) == "001" ? "OK" : "WRONG!") << '\n';
    std::cout << "0,0,2: " << (db->ReadString(0, 0, 2) == "002-1" ? "OK" : "WRONG!") << '\n';


    // Now shut down?
    std::cout << "Shutting down second session... ";
    blobs::Transaction::Abort(session2);
    db2->Close();
    std::cout << "done\n";


    std::cout << "Exiting client\n";
  } catch (blobs::Exception& ex) {
    std::cerr << "[ERR] Exiting client with exception: " << ex.what() << "\n";
  }

  blobs::Shutdown();
  system("PAUSE");
}