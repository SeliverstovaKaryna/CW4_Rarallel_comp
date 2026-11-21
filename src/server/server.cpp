#include <iostream>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdio.h>

using namespace std;


int main() {
    int server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = {0};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(5000);

    int res = bind(server, (sockaddr*)&addr, sizeof(addr));
    listen(server, 5);  
    socklen_t adrlen = sizeof(addr);

    int client_fd = accept(server, (sockaddr*)&addr, &adrlen);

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

    write(STDOUT_FILENO, buf, nread);
    write(client_fd, buf, nread);
    
    sleep(1);

    close(client_fd);
    close(server);
    return 0;
}
