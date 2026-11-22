#ifndef NETUTILS_H
#define NETUTILS_H

#include <string>
#include <netinet/in.h>

using namespace std;

constexpr int INVALID_SOCKET_FD = -1;

int CreateListenSocket(const string& host, int port);
int AcceptSocket(int listenFd);
bool ReadLine(int fd, string& out);
bool WriteAll(int fd, const string& data);
void CloseSocket(int fd);
string Trim(const string& s);

#endif