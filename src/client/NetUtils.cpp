#include "NetUtils.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <iostream>

using namespace std;

int CreateListenSocket(const string& host, int port) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        cerr << "[ERROR] socket: " << strerror(errno) << "\n";
        return INVALID_SOCKET_FD;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(static_cast<uint16_t>(port));
    if (host.empty()) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        cerr << "[ERROR] invalid host: " << host << "\n";
        ::close(fd);
        return INVALID_SOCKET_FD;
    }

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        cerr << "[ERROR] bind: " << strerror(errno) << "\n";
        ::close(fd);
        return INVALID_SOCKET_FD;
    }
    if (listen(fd, SOMAXCONN) < 0) {
        cerr << "[ERROR] listen: " << strerror(errno) << "\n";
        ::close(fd);
        return INVALID_SOCKET_FD;
    }
    return fd;
}

int AcceptSocket(int listenFd) {
    if (listenFd == INVALID_SOCKET_FD) return INVALID_SOCKET_FD;
    return ::accept(listenFd, nullptr, nullptr);
}

bool ReadLine(int fd, string& out) {
    out.clear();
    char c;
    while (true) {
        ssize_t n = ::recv(fd, &c, 1, 0);
        if (n <= 0) return false;
        if (c == '\n') break;
        if (c != '\r') out.push_back(c);
    }
    return true;
}

bool WriteAll(int fd, const string& data) {
    const char* p = data.data();
    size_t left = data.size();
    while (left > 0) {
        ssize_t sent = ::send(fd, p, left, 0);
        if (sent <= 0) return false;
        p += sent;
        left -= static_cast<size_t>(sent);
    }
    return true;
}

void CloseSocket(int fd) {
    if (fd != INVALID_SOCKET_FD) ::close(fd);
}

string Trim(const string& s) {
    size_t start = s.find_first_not_of(" \r\n\t");
    if (start == string::npos) return "";
    size_t end = s.find_last_not_of(" \r\n\t");
    return s.substr(start, end - start + 1);
}