#include "SearchClient.h"

#include <iostream>
#include <cstdlib>

using namespace std;

int main(int argc, char** argv) {
    string host = "127.0.0.1";
    int port = 5555;
    if (argc > 1) host = argv[1];
    if (argc > 2) port = atoi(argv[2]);

    SearchClient client(host, port);
    if (!client.Connect()) return 1;
    return 0;
}