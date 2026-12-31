#include "pch.hpp"
#include <internal/Network.hpp>
#include <network/Factory.hpp>
#include <network/message/NetworkException.hpp>
#include <blobs/Exception.hpp>
#include <blobs/Session.hpp>

#include <algorithm>

namespace blobs {
namespace internal {


Network::ConnectionIdHandle::ConnectionIdHandle(Network* network, connection_id id) : network(network), id(id) {}

Network::ConnectionIdHandle::ConnectionIdHandle(ConnectionIdHandle&& other) : network(other.network), id(other.id) {
  other.network = nullptr; // take ownership of the id
}

Network::ConnectionIdHandle& Network::ConnectionIdHandle::operator=(ConnectionIdHandle&& other) {
  this->~ConnectionIdHandle();
  new (this) ConnectionIdHandle(std::move(other));
  return *this;
}

Network::ConnectionIdHandle::~ConnectionIdHandle() {
  if (network) {
    network->Release(id);
  }
}

connection_id Network::ConnectionIdHandle::operator*() const {
  return id;
}

connection_id Network::ConnectionIdHandle::Keep() {
  network = nullptr;
  return id;
}




Network::Network(Session& session) : session(session) {}

Network::~Network() {
  // Deleting the network while a connection is still in use means we did something wrong with the use count an have a connection resource leak!
  assert(std::all_of(connections.begin(), connections.end(), [](const Connection& connection) { return !connection.client; }));
}

Network::ConnectionIdHandle Network::GetConnectionId(std::string_view host, int port) {
  if (port > std::numeric_limits<uint16_t>::max()) {
    throw Exception("Specified connection port too large in '" + std::string(host) + ":" + std::to_string(port) + "'");
  }

  // First check for an existing client
  for (auto& entry : connections) {
    if (entry.host == host && entry.port == port) {
      if (!entry.client) {
        // Connection has been closed (by the server when closing the last database) -> reopen it
        entry.client = network::Factory::Instance().CreateClient(std::string(host), port);
      }

      // Return the index into the vector as the client id
      ++entry.useCount;
      return ConnectionIdHandle(this, static_cast<connection_id>(&entry - connections.data()));
    }
  }

  if (connections.size() == std::numeric_limits<connection_id>::max() - 1) {
    // Should this happen -> recompile with larger connection_id type
    throw Exception("Maximum number of server connections reached");
  }


  // No connection to that server made yet -> create a new entry
  connections.push_back({ std::string(host), port, network::Factory::Instance().CreateClient(std::string(host), port), 1 });
  return ConnectionIdHandle(this, static_cast<connection_id>(connections.size() - 1));
}

void Network::Release(connection_id connectionId) {
  assert(connectionId < connections.size() && connections[connectionId].useCount > 0);
  if (--connections[connectionId].useCount == 0) {
    // Last user released the connection -> close it
    connections[connectionId].client.reset();
  }
}


void Network::ServerClosedConnection(connection_id connectionId) {
  assert(connectionId < connections.size());
  
  // The server should only close the connection if the last database has been closed, but then again
  // we could lose the connection due to network failure inside a Database::Close() in which case we don't want to 
  // report this as an error and just carry on.
  if (--connections[connectionId].useCount == 0) {
    // Last user released the connection -> close it
    connections[connectionId].client.reset();
  }
}




network::ClientInterface& Network::Get(connection_id connectionId) {
  assert(connectionId < connections.size());
  auto& client = connections[connectionId].client;
  if (!client) {
    // Database attempting to access an already closed connection.
    
    // The client pointer is only reset when the last database using the connection is closed and the server
    // closes the connection in response. So accessing this connection should not be possible from a library perspective
    // and this situation indicates a programming error on the library side.
    assert(false); 
    throw Exception("Server connection already closed");
  }

  if (!client->IsConnected()) {
    // Attempt to access a connection, which has either failed to open or was closed by the server after being opened.
    // Notify the session about this to abort any currently running transaction and mark all databases as disconnected.
    session.ConnectionLost(connectionId);

    // To avoid handling this on each call site, we throw an exception here.
    throw exception::ConnectionLost();
  }

  return *client;
}


network::ClientInterface& Network::GetOrReconnect(connection_id connectionId) {
  assert(connectionId < connections.size());
  auto& client = connections[connectionId].client;
  if (!client) {
    // The client pointer is only reset when the last database using the connection is closed and the server
    // closes the connection in response. So accessing this connection should not be possible from a library perspective
    // and this situation indicates a programming error on the library side.
    assert(false);
  }

  if (!client->IsConnected()) {
    // Attempt to access a connection, which has either failed to open or was closed by the server after being opened.
    // This is used by Database::Open(), so we should try to reconnect here... after aborting any currently running transaction and marking 
    // all currently opened databases as disconnected
    session.ConnectionLost(connectionId);
    client->Reconnect();
  }

  return *client;
}


network::ClientInterface* Network::GetIfConnected(connection_id connectionId) {
  assert(connectionId < connections.size());
  auto& client = connections[connectionId].client;
  return (client && client->IsConnected()) ? client.get() : nullptr;
}


network::MessagePointer Network::AwaitMessage(network::ClientInterface& connection) {
  auto message = connection.AwaitMessage();
  if (auto ex = message.Get<network::message::NetworkException>()) {
    // Notify the session about the closed connection (this will abort any running transaction)
    // For that we must lookup the connection_id from the client instance
    auto pos = std::find_if(connections.begin(), connections.end(), [&](Connection& entry) { return entry.client.get() == &connection; });
    assert(pos != connections.end());
    session.ConnectionLost(static_cast<connection_id>(std::distance(connections.begin(), pos)));

    // Translate any network exception into blobs::exception::ConnectionLost
    throw blobs::exception::ConnectionLost(ex->GetExceptionMessage());
  }
  return message;
}


}}

