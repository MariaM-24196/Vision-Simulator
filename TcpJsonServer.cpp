// TcpJsonServer.cpp
#include "TcpJsonServer.h"
#include <iostream>

TcpJsonServer::TcpJsonServer() = default;

TcpJsonServer::~TcpJsonServer() { stop(); }

bool TcpJsonServer::start(const std::string& host, int port, LineCallback onLine) 
{
    if (running.load()) return true;
    onLineCb = std::move(onLine);
    stopRequested.store(false);
    worker = std::thread([this, host, port]() { serverLoop(host, port); });
    return true;
}

void TcpJsonServer::stop() 
{
    stopRequested.store(true);
    if (listenSock != INVALID_SOCKET) 
    {
        // Este fortata iesirea din accept()
        closesocket(listenSock);
        listenSock = INVALID_SOCKET;
    }
    if (worker.joinable()) worker.join();
}

static void safeCloseSocket(SOCKET& s) 
{
    if (s != INVALID_SOCKET) 
    {
        closesocket(s);
        s = INVALID_SOCKET;
    }
}

void TcpJsonServer::serverLoop(std::string host, int port) 
{
    running.store(true);
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) 
    {
        std::cerr << "[TCP] WSAStartup a esuat.\n";
        running.store(false);
        return;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* result = nullptr;
    const std::string portStr = std::to_string(port);
    const char* hostC = host.empty() ? nullptr : host.c_str();
    if (getaddrinfo(hostC, portStr.c_str(), &hints, &result) != 0) 
    {
        std::cerr << "[TCP] getaddrinfo a esuat.\n";
        WSACleanup();
        running.store(false);
        return;
    }
    listenSock = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (listenSock == INVALID_SOCKET) 
    {
        std::cerr << "[TCP] socket() a esuat.\n";
        freeaddrinfo(result);
        WSACleanup();
        running.store(false);
        return;
    }
    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    if (bind(listenSock, result->ai_addr, (int)result->ai_addrlen) == SOCKET_ERROR) 
    {
        std::cerr << "[TCP] bind() a esuat.\n";
        freeaddrinfo(result);
        safeCloseSocket(listenSock);
        WSACleanup();
        running.store(false);
        return;
    }
    freeaddrinfo(result);
    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR) 
    {
        std::cerr << "[TCP] listen() a esuat.\n";
        safeCloseSocket(listenSock);
        WSACleanup();
        running.store(false);
        return;
    }
    std::cout << "[TCP] Server pornit pe " << (host.empty() ? "0.0.0.0" : host) << ":" << port << "\n";
    while (!stopRequested.load()) 
    {
        SOCKET clientSock = accept(listenSock, nullptr, nullptr);
        if (clientSock == INVALID_SOCKET) 
        {
            if (stopRequested.load()) break;
            continue;
        }
        std::cout << "[TCP] Client conectat.\n";
        std::string buffer;
        buffer.reserve(4096);
        char recvBuf[2048];
        while (!stopRequested.load()) 
        {
            int bytes = recv(clientSock, recvBuf, (int)sizeof(recvBuf), 0);
            if (bytes <= 0) break;
            buffer.append(recvBuf, recvBuf + bytes);

            // Procesare linii delimitate de '\n'
            size_t pos = 0;
            while (true) 
            {
                size_t nl = buffer.find('\n', pos);
                if (nl == std::string::npos) 
                {
                    buffer.erase(0, pos);
                    break;
                }
                std::string line = buffer.substr(pos, nl - pos);
                pos = nl + 1;

                // Curatare CR pentru Windows
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty() && onLineCb) onLineCb(line);
            }
        }
        std::cout << "[TCP] Client deconectat.\n";
        safeCloseSocket(clientSock);
    }
    safeCloseSocket(listenSock);
    WSACleanup();
    running.store(false);
    std::cout << "[TCP] Server oprit.\n";
}
