#include <network/DuplexMessageSocket.hpp>
#include <network/Network.hpp>

#include <cassert>

namespace blobs {
namespace network {

DuplexMessageSocket::DuplexMessageSocket() : ioCompletionPort(nullptr) {}

DuplexMessageSocket::DuplexMessageSocket(Resource<SOCKET>&& socket, IOCompletionPort& ioCompletionPort) {
  InitializeMessageSocket(std::move(socket), ioCompletionPort);
}

void DuplexMessageSocket::InitializeMessageSocket(Resource<SOCKET>&& socket, IOCompletionPort& ioCompletionPort) {
  this->socket = std::move(socket);
  this->ioCompletionPort = &ioCompletionPort;

  // Associate the given socket with our io completion port
  ioCompletionPort.AssociateSocket(*this->socket, this);

  // Immediately start listening
  ReceiveData();

  // We must also start sending any data, which may have been posted into the message queue BEFORE IntializeMessageSocket() has been
  // called (eg. for client sockets before connect() completed) and thus BEFORE the IO completion port has been associated with this
  // DuplexMessageSocket, so no IO completion packet could have been posted for enqueuing the first message then.
  SendData();
}

void DuplexMessageSocket::CloseSocket() {
  if (socket) {
    if (shutdown(*socket, SD_BOTH) == SOCKET_ERROR) {
      throw network::exception("shutdown() failed with: ");
    }
    socket.Reset();

    // Also reset the IO completion port. Otherwise we have a race condition in SocketClient::Reconnect(). 
    // If a new message is enqueued with AccessSendQueue() before the network thread completes its SendData() method, 
    // then SendData() is called twice for the first message to be sent, which should not happen.
    ioCompletionPort = nullptr;

    FIXME("If the socket is closed before a full message has been received, then we must also reset the receive data structure here!");
    FIXME("If the socket is closed before a complete message has been sent, then we must also reset the send data structure here!");
  }
}

void DuplexMessageSocket::ClearSendQueueForReconnect() {
  std::scoped_lock<std::mutex> lock(send.mutex);
  send.queue.clear();

  // Just clearing the buffers is a bit risky in case a send operation is currently in process, but that should usually not happen, because
  // the socket is fully closed before a reconnect, so any incomplete IO operations should have been cancelled by then.
  send.buffers.clear();
}


void DuplexMessageSocket::HandleIOCompletion(DWORD bytesTransferred, OVERLAPPED* overlapped) {
  if (bytesTransferred == 0) {
    // No bytes being transferred on a stream socket is used to indicate a closed connection
    HandleSocketClosed();
    FIXME("We probably should also cancel outstanding IO on this socket here...")
  } else if (overlapped == &receive.overlapped) {
    // We received some data
    ProcessReceivedData(bytesTransferred);
  } else if (overlapped == &send.overlapped) {
    // We completed sending data
    ProcessSentData(bytesTransferred);
  } else if (bytesTransferred == 1 && !overlapped) {
    // Notification that there are new messages to send in the queue
    SendData();
  }
}




void DuplexMessageSocket::ReceiveData(size_t bufferOffset) {
  receive.bufferInfo.buf = receive.buffer + bufferOffset;
  receive.bufferInfo.len = static_cast<ULONG>(sizeof(receive.buffer) - bufferOffset);

  receive.flags = 0;
  receive.overlapped = { 0 }; // re initialize the overlapped structure before reusing it
  auto result = WSARecv(*socket, &receive.bufferInfo, 1, nullptr, &receive.flags, &receive.overlapped, nullptr);
  if (result == SOCKET_ERROR) {
    auto errorCode = WSAGetLastError();
    if (errorCode == WSA_IO_PENDING) {
      // Recevie successfully scheduled
      return;
    }
    throw network::exception("WSARecv() failed with: ", errorCode);
  } else {
    // Otherwise Recv() completed synchronously (because the client is sending so much), which we will ignore here
    // because the completion port has still been signalled and we will get the message from the completion port.
    // I verified this behavior in a simple test with a too small receive buffer
  }
}


void DuplexMessageSocket::ProcessReceivedData(DWORD bytesTransferred) {
  // Add the buffer offset in case the last receive operation was performed with an offset
  bytesTransferred += static_cast<DWORD>(receive.bufferInfo.buf - receive.buffer);
  std::string_view dataToProcess(receive.buffer, bytesTransferred);


  size_t receiveOffset = 0;

  while (!dataToProcess.empty()) {
    if (receive.message) {
      // We already have a paritally transferred message
      // First bytes go into the partially transferred message
      auto bytesToCopy = std::min(dataToProcess.size(), receive.message->size - receive.writeOffset);
      std::copy_n(dataToProcess.data(), bytesToCopy, reinterpret_cast<char*>(receive.message.Get()) + receive.writeOffset);
      receive.writeOffset += bytesToCopy;
      dataToProcess.remove_prefix(bytesToCopy);
      if (receive.writeOffset == receive.message->size) {
        // Message fully read -> process it
        HandleMessageReceived(std::move(receive.message));
      }
    } else if (dataToProcess.size() >= sizeof(message_size)) {
      // We need to read at least the size of the message to be able to allocate anything
      auto messageSize = *reinterpret_cast<const message_size*>(dataToProcess.data());
      // Allocating as char[] and deleting as Message may be UB, but has always worked with msvc as the underlying allocation/deallocation function is the same.
      receive.message.Reset(reinterpret_cast<message::Message*>(new char[messageSize]));

      // We must write at least the message size, otherwise the code in the above if-branch won't be able to tell how many
      // bytes are left to copy
      receive.message->size = messageSize;
      receive.writeOffset = sizeof(message_size);
      dataToProcess.remove_prefix(sizeof(message_size));

      // The remaining message bytes be written in the next iteration
    } else {
      // Not enough bytes to allocate the Message structure -> we must wait for more data
      // Copy the bytes to the start of the buffer if they aren't already and start receiving after these bytes.
      receiveOffset = dataToProcess.size();
      if (dataToProcess.data() > receive.buffer) {
        std::copy(dataToProcess.begin(), dataToProcess.end(), receive.buffer);
      }
      dataToProcess = std::string_view(); // reset to empty string view to break the loop and continue with ReceiveData()
    }
  }


  // And listen for more data
  ReceiveData(receiveOffset);
}

void DuplexMessageSocket::SendData() {
  std::unique_lock<std::mutex> lock(send.mutex);
  if (send.queue.empty()) {
    return; // nothing to send
  }

  if (!send.buffers.empty()) {
    // Current send has not yet been completed. ProcessSentData() will automatically call WSASend() on 
    // all messages, which have been enqueued in the meantime.
    assert(false); // In that case SendData() shouldn't have been called in the first place...
    return;
  }

  send.buffers.reserve(send.queue.size());
  for (auto& message : send.queue) {
    send.buffers.push_back({ static_cast<ULONG>(message->size), reinterpret_cast<char*>(message.Get()) });
  }
  lock.unlock(); // send.queue mutex not needed after this point

  // Reinitialize our overlapped
  send.overlapped = { 0 };
  if (WSASend(*socket, send.buffers.data(), static_cast<DWORD>(send.buffers.size()), NULL, NULL, &send.overlapped, nullptr) == SOCKET_ERROR) {
    auto error = WSAGetLastError();
    if (error == WSA_IO_PENDING) {
      // send has been scheduled
      return;
    }

    // Send failed
    throw network::exception("WSASend() failed with: ", error);
  }

  // Otherwise send completed synchronously -> the message will be processed when handling the IOCOmpletionPort notification
}


void DuplexMessageSocket::ProcessSentData(DWORD bytesTransferred) {
  std::unique_lock<std::mutex> lock(send.mutex);

  // Remove fully transmitted buffers from the send buffer queue
  while (!send.buffers.empty() && bytesTransferred >= send.buffers.front().len) {
    bytesTransferred -= send.buffers.front().len;
    send.buffers.erase(send.buffers.begin());
    send.queue.pop_front();
  }

  // Update first partially transmitted buffer
  if (!send.buffers.empty() && bytesTransferred > 0) {
    assert(bytesTransferred < send.buffers.front().len); // if this fails, then WSASend() has sent more bytes than we requested, which should not be possible
    send.buffers.front().buf += bytesTransferred;
    send.buffers.front().len -= bytesTransferred;
    bytesTransferred = 0;
  }

  // Schedule the send of the next entries in the queue if there are more than currently scheduled
  if (send.queue.size() > send.buffers.size()) {
    for (auto i = send.buffers.size(); i < send.queue.size(); ++i) {
      auto& message = send.queue[i];
      send.buffers.push_back({ static_cast<ULONG>(message->size), reinterpret_cast<char*>(message.Get()) });
    }
  }
  lock.unlock(); // send.queue mutex not needed after this point

  // If there is more data to send, trigger another WSASend()
  if (!send.buffers.empty()) {
    send.overlapped = { 0 };
    if (WSASend(*socket, send.buffers.data(), static_cast<DWORD>(send.buffers.size()), NULL, NULL, &send.overlapped, nullptr) == SOCKET_ERROR) {
      auto error = WSAGetLastError();
      if (error == WSA_IO_PENDING) {
        // send has been scheduled
        return;
      }

      // Send failed
      throw network::exception("WSASend() failed with: ", error);
    }
  }
}

DuplexMessageSocket::SendQueueAccessToken DuplexMessageSocket::AccessSendQueue() {
  return SendQueueAccessToken(*this);
}

DuplexMessageSocket::SendQueueAccessToken::SendQueueAccessToken(DuplexMessageSocket& socket) : socket(socket), lock(socket.send.mutex), messageAdded(false) {
  wasEmpty = socket.send.queue.empty();
}

DuplexMessageSocket::SendQueueAccessToken::~SendQueueAccessToken() {
  lock.unlock(); // not needed anymore
  if (wasEmpty && messageAdded && socket.ioCompletionPort) {
    // We have to check for the existence of the ioCompletionPort, because we may attempt to schedule messages to send on a client socket
    // BEFORE connect() has finished and thus BEFORE the DuplexMessageSocket has been associated with a completion port.
    // Notify the socket about new available messages to send
    socket.ioCompletionPort->PostIOCompletionPacket(&socket, 1, nullptr);
  }
}

DuplexMessageSocket::SendQueueAccessToken& DuplexMessageSocket::SendQueueAccessToken::operator<<(MessagePointer&& message) {
  socket.send.queue.push_back(std::move(message));
  messageAdded = true;
  return *this;
}



}}