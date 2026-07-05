// TcpJsonServer.h
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

// Pentru TCP server
#include <winsock2.h>
#include <ws2tcpip.h>

#ifdef PASSTHROUGH
#undef PASSTHROUGH // evita conflict cu macro-uri din alte headere
#endif

#pragma comment(lib, "Ws2_32.lib")

class TcpJsonServer 
{
public:
    using LineCallback = std::function<void(const std::string&)>;
    TcpJsonServer();
    ~TcpJsonServer();
    TcpJsonServer(const TcpJsonServer&) = delete;
    TcpJsonServer& operator=(const TcpJsonServer&) = delete;
    bool start(const std::string& host, int port, LineCallback onLine);
    void stop();
    bool isRunning() const { return running.load(); }

private:
    void serverLoop(std::string host, int port);
    std::atomic<bool> running{ false };
    std::atomic<bool> stopRequested{ false };
    std::thread worker;
    LineCallback onLineCb;
    SOCKET listenSock{ INVALID_SOCKET };
};
