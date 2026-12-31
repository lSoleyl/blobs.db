#pragma once

#include <network/MessagePointer.hpp>
#include "..\blobs\Exception.hpp"

#include <sstream>

namespace blobs {

class Session;

namespace network { class ClientInterface; }

namespace internal {

class Network {
public:
  Network(Session& session);
  ~Network();

  /** A handle class, which ensures that Release() is called on the connection id unless Keep() is called
   */
  class ConnectionIdHandle {
    public:
      ConnectionIdHandle(Network* network = nullptr, connection_id id = 0);
      ConnectionIdHandle(ConnectionIdHandle&& other);
      ConnectionIdHandle& operator=(ConnectionIdHandle&& other);
      ~ConnectionIdHandle();

      /** Access to the connection id
       */
      connection_id operator*() const;

      /** Access to the connection id and takes ownership of the connection_id... Release() is not called anymore
       */
      connection_id Keep();

    private:
      Network* network;
      connection_id id;
  };

  /** Opens a new client connection and returns a connection id, which can be used to reference this client or 
   *  returns the id of an already existing connection if the connection parameters match.
   * 
   *  The returned connection id is wrapped inside a handle, which will automatically call Network::Release() with the connection id
   *  upon falling out of scope unless ConnectionIdHandle::Keep() is called on it.
   */
  ConnectionIdHandle GetConnectionId(std::string_view host, int port);

  /** When a connection retrieved through Get(connectionString) is no longer needed, Release should be called to close it once
   *  the last user releases it.
   */
  void Release(connection_id connectionId);

  /** When receiving a close notification from the server, this should be called to properly deinitialize the client connection and thread.
   */
  void ServerClosedConnection(connection_id connectionId);

  /** Returns the previously initialized client connection instance
   * 
   * @throws blobs::exception::Disconnected if the client connection is a closed connection
   */
  network::ClientInterface& Get(connection_id connectionId);


  /** Returns the previously initialized client connection instance. 
   *  In case the connection is not in a connected state, the client will attempt to reconnect to the server automatically.
   */
  network::ClientInterface& GetOrReconnect(connection_id connectionId);

  /** Returns a pointer to a previously initialized client connection instance, but only
   *  if that client holds a currently connected connection, otherwise nullptr is returned.
   */
  network::ClientInterface* GetIfConnected(connection_id connectionId);

  /** A wrapper around Client::AwaitMessage, which will automatically translate a NetworkException message into a thrown blobs::Exception
   */
  network::MessagePointer AwaitMessage(network::ClientInterface& connection);

  /** A wrapper around AwaitMessage, which ensures that the returned message is of the correct type and casts it into the given message pointer.
   *  T should obviously be a type derived from network::Message
   */
  template<typename T>
  network::MessagePointer_T<T> ExpectMessage(network::ClientInterface& connection) {
    auto message = AwaitMessage(connection);
    if (!message.Is<T>()) {
      std::ostringstream errorMsg;
      errorMsg << "Expected " << T::type << ", but server replied with " << *message;
      throw blobs::Exception(errorMsg.str());
    }
    return message.Cast<T>();
  }


private:
  /** The session to which this network class belongs (needed to be able to abort a running transaction in face of a connection abort)
   *  This is NOT a session handle, because it is not known during construction of this object and it would introduce a cyclic refrence, which 
   *  would keep the session alive forever.
   */
  blobs::Session& session;

  struct Connection {
    std::string host;
    int port;
    std::unique_ptr<network::ClientInterface> client;
    uint32_t useCount; // how many databases are using this connection right now
  };

  /** All currently connected clients (and all previously connected clients)
   *  This vector is not cleared as we assume that we will not constantly change the database servers
   *  and are more likely to resue previously closed connections
   */
  std::vector<Connection> connections;


  // Type is neither copyable not movable
  Network(const Network&) = delete;
  Network(Network&&) = delete;
  Network& operator=(const Network&) = delete;
  Network& operator=(Network&&) = delete;
};


}}
