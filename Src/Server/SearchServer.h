#ifndef CW_PARALLEL_COMPUTING_SEARCHSERVER_H
#define CW_PARALLEL_COMPUTING_SEARCHSERVER_H

#include "InvertedIndex.h"
#include "ThreadPool.h"
#include "DocumentReader.h"
#include "OllamaClient.h"

#include <crow.h>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <atomic>

using namespace std;

class SearchServer
{
private:
    string _host;
    int _port;
    string _dataDir;

    InvertedIndex *_index;
    ThreadPool *_pool;
    DocumentReader *_reader;
    OllamaClient *_ollama;

    crow::SimpleApp _app;

    atomic<size_t> _indexedDocsCount{0};
    atomic<long long> _lastBuildTimeMs{0};
    atomic<int> _lastThreadsUsed{0};

    void SetupRoutes();
    nlohmann::json ExecuteSearchJson(const vector<string> &terms);
    static vector<string> SplitWords(const string &text);
    static string ReadSnippet(const string &filePath, int charOffset, size_t radius = 60);

public:
    SearchServer(const string &host, int port, int workersThreadsAmount, int clientsThreadsAmount,
                 const string &ollamaHost, int ollamaPort, const string &ollamaModel);
    ~SearchServer();

    void Start();
    void Stop();
};

#endif