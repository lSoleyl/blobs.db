#pragma once

#include "MessagePointer.hpp"


namespace blobs {
namespace network {

class ClientInterface {
public:
  /** Deleting the client instance should close the existing server connection and stop all running network threads.
   */
  virtual ~ClientInterface() {};

  /** Used to send already allocated messages to the server (SendMessage() is sadly already in use by WinAPI)
   */
  virtual void SendMessageToServer(MessagePointer&& message) = 0;

  /** Wait for the next sever message without a timeout
   */
  virtual MessagePointer AwaitMessage() = 0;

  /** Returns true if the client is in a state where it can accept messages to be sent to the client.
   *  This also includes the "still connecting" state if messages can be queued in that case. 
   */
  virtual bool IsConnected() const = 0;

  /** This method must only be called if IsConnected() returns false to attempt a reconnect.
   */
  virtual void Reconnect() = 0;
};


}
}