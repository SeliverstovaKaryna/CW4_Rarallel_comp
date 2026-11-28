#ifndef CW_PARALLEL_COMPUTING_OLLAMACLIENT_H
#define CW_PARALLEL_COMPUTING_OLLAMACLIENT_H

#include <string>
#include <vector>
#include <mutex>

using namespace std;

class OllamaClient
{
private:
    string _host;
    int _port;
    string _model;
    mutable mutex _ollamaMutex;

    static vector<string> ParseTerms(const string &rawResponse);

public:
    OllamaClient(const string &host, int port, const string &model = "llama3.2:1b");

    bool IsHealthy() const;
    vector<string> ExpandQuery(const string &query);
};

#endif