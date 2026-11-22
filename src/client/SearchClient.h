#ifndef SEARCHCLIENT_H
#define SEARCHCLIENT_H

#include <string>
#include <vector>
#include <unordered_map>

using namespace std;

class SearchClient {
public:
    SearchClient(const string& host, int port);
    ~SearchClient();

    bool Connect();
    void Disconnect();
    void InfinityCommandLoop();

private:
    string _host;
    int _port;
    int _sock{-1};

    unordered_map<string, vector<int>> _lastSearchResults;

    bool SendLine(const string& line);
    string ReadLine();

    bool ReceiveSearchResults(string& header,
                              unordered_map<string, vector<int>>& out);
};

#endif