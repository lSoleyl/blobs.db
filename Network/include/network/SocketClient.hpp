#pragma once

#include "ClientInterface.hpp"
#include "DuplexMessageSocket.hpp"
#include "ReceiveMessageQueue.hpp"
#include "..\win_include.hpp"
#include "Resource.hpp"
#include <thread>

namespace blobs {
namespace network {

class SocketClient final : private DuplexMessageSocket, public ClientInterface {
public:
  SocketClient(std::string serverAddress, std::string serverPort);
  virtual ~SocketClient() override;

  /** Used to send already allocated messages to the server (SendMessage() is sadly already in use by WinAPI)
   */
  virtual void SendMessageToServer(MessagePointer&& message) override;

  /** Wait for the next sever message without a timeout
   */
  virtual MessagePointer AwaitMessage() override;

  /** True if the state is Connecting or Connected
   */
  virtual bool IsConnected() const override;

  /** When in disconnected state call this method to reopen the server connection.
   *  This operation clears the send queue as the send queue may hold a message that was scheduled
   *  on a previous connection before noticing that the connection is broken. In that case the 
   *  message would stay in the send queue and be sent after the reconnect, which is not intended.
   */
  virtual void Reconnect() override;

private:
  void NetworkThreadMain();

  Resource<SOCKET> ConnectToServer() const;

  Resource<addrinfo*> GetServerAddress() const;

  /** Handle closed connection
   */
  virtual void HandleSocketClosed() override;

  /** Handle a new message being fully received
   */
  virtual void HandleMessageReceived(MessagePointer message) override;


  std::thread networkThread;
  std::string serverAddress;
  std::string serverPort;
  IOCompletionPort ioCompletionPort;
  ReceiveMessageQueue receiveQueue;
  
  enum class Status { Connecting, Connected, Disconnected };
  std::atomic<Status> status;
};


}
}