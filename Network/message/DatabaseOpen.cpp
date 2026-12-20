
#include <network/message/DatabaseOpen.hpp>
#include <cassert>


namespace blobs {
namespace network {
namespace message {


DatabaseOpen::DatabaseOpen(message_size messageSize, std::string_view databaseName, OpenMode openMode, bool mvcc) : Message(messageSize, DatabaseOpen::type), openMode(openMode), mvcc(mvcc) {
  std::copy_n(databaseName.data(), databaseName.size(), reinterpret_cast<char*>(this) + sizeof(DatabaseOpen));
}

std::string_view DatabaseOpen::GetDatabaseName() const {
  // Simply read the data following the message header
  return std::string_view(reinterpret_cast<const char*>(this) + sizeof(DatabaseOpen), size - sizeof(DatabaseOpen));
}


MessagePointer DatabaseOpen::Create(std::string_view databaseName, OpenMode openMode, bool mvcc) {
  auto messageSize = static_cast<message_size>(sizeof(DatabaseOpen) + databaseName.size());
  return MessagePointer(new (new char[messageSize]) DatabaseOpen(messageSize, databaseName, openMode, mvcc));
}


DatabaseOpen::StructuredOpenMode DatabaseOpen::GetStructuredOpenMode(OpenMode openMode) {
  StructuredOpenMode result;
  result.exclusive = openMode >= OpenMode::CreateIfNotExistExclusive;
  if (result.exclusive) {
    result.baseMode = static_cast<OpenMode>(static_cast<std::underlying_type_t<OpenMode>>(openMode) - static_cast<std::underlying_type_t<OpenMode>>(OpenMode::CreateIfNotExistExclusive));
  } else {
    result.baseMode = openMode;
  }
  return result;
}


std::ostream& operator<<(std::ostream& out, const DatabaseOpen& message) {
  return out << message.type << '(' << message.GetDatabaseName() << ", " << message.openMode << ", " << (message.mvcc ? "mvcc" : "update") << ')';
}


std::ostream& operator<<(std::ostream& out, DatabaseOpen::OpenMode openMode) {
  auto [baseMode, exclusive] = DatabaseOpen::GetStructuredOpenMode(openMode);

  switch (baseMode) {
    case DatabaseOpen::OpenMode::CreateIfNotExist: out << "CreateIfNotExist"; break;
    case DatabaseOpen::OpenMode::OpenFailIfNotExist: out << "OpenFailIfNotExist"; break;
    case DatabaseOpen::OpenMode::CreateFailIfExist: out << "CreateFailIfExist"; break;
    case DatabaseOpen::OpenMode::CreateAlways: out << "CreateAlways"; break;
    default: assert(false); // unhandled type
  }

  if (exclusive) {
    out << "Exclusive";
  }
  return out;
}

}}}
