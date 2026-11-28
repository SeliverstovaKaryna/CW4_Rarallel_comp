#ifndef CW_PARALLEL_COMPUTING_CLICLIENT_H
#define CW_PARALLEL_COMPUTING_CLICLIENT_H

#include <string>

using namespace std;

class CliClient
{
private:
    string _host;
    int _port;

public:
    CliClient(const string &host, int port);

    int Search(const string &query);
    int TriggerIndex(int threads);
    int PrintStats();
    int CheckHealth();
    void InteractiveLoop();
};

#endif