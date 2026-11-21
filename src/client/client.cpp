#include <iostream>
#include <sys/socket.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;


int main() {
    int client_fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(5000);

    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    connect(client_fd, (sockaddr*)&addr, sizeof(addr));

    write(client_fd, "Hello\n", 6);

    ssize_t nread;
    char buf[256];
    nread = recv(client_fd, buf, sizeof(buf)-1, 0);
    if (nread == -1) {
        perror("read failed");
        exit(EXIT_FAILURE);
    }
    if (nread == 0) {
        cout << "end of file occured" << "\n";
    }

    return 0;
}