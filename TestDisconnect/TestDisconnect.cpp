#include <blobs/Blobs.hpp>

#include <iostream>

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
      database_ptr db(blobs::Database::Open("127.0.0.1", L"testDisconnect.db"));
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

  try {
    // First test connection error recovery during Database::Open()
    std::cout << "Starting client and opening database\n";
    auto db = TryOpenDatabase();
    std::cout << "Database opened\n";

  
    //TODO: Test connection errors during regular processing
    

    std::cout << "Exiting client\n";
    system("PAUSE");
  } catch (blobs::Exception& ex) {
    std::cerr << "[ERR] Exiting client with exception: " << ex.what() << "\n";
  }

  blobs::Shutdown();
}