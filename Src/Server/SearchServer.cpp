#include "SearchServer.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <chrono>
#include <algorithm>
#include <unordered_map>
#include <filesystem>
#include <cctype>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>

using json = nlohmann::json;
using namespace std::filesystem;

SearchServer::SearchServer(const string &host, int port, int workersThreadsAmount, int clientsThreadsAmount,
                           const string &ollamaHost, int ollamaPort, const string &ollamaModel)
    : _host(host), _port(port)
{
    if (workersThreadsAmount <= 0 || workersThreadsAmount > 16)
        throw runtime_error("[ERROR] workersThreadsAmount must be in [1, 16]");
    if (clientsThreadsAmount <= 0 || clientsThreadsAmount > 256)
        throw runtime_error("[ERROR] clientsThreadsAmount must be in [1, 256]");

    const char *envData = getenv("DATA_DIR");
    _dataDir = envData ? string(envData) : string(DEFAULT_DATA_DIR_PATH);

    path dataRoot(_dataDir);
    if (!exists(dataRoot) || !is_directory(dataRoot))
        throw runtime_error("[ERROR] Data folder not found at: " + dataRoot.string());

    _pool = new ThreadPool([](int) {}, [](int, int)
                           { return false; },
                           workersThreadsAmount, 1, 60);
    _index = new InvertedIndex(_pool);
    _reader = new DocumentReader(dataRoot.string(), _pool);
    _ollama = new OllamaClient(ollamaHost, ollamaPort, ollamaModel);

    SetupRoutes();
}

SearchServer::~SearchServer()
{
    Stop();
    if (_pool)
        _pool->Shutdown();

    delete _ollama;
    delete _index;
    delete _reader;
    delete _pool;
}

vector<string> SearchServer::SplitWords(const string &text)
{
    vector<string> words;
    string current;
    for (unsigned char c : text)
    {
        if (isalnum(c))
        {
            current.push_back(tolower(c));
        }
        else if (!current.empty())
        {
            words.push_back(current);
            current.clear();
        }
    }
    if (!current.empty())
        words.push_back(current);
    return words;
}

string SearchServer::ReadSnippet(const string &filePath, int charOffset, size_t radius)
{
    ifstream file(filePath, ios::binary);
    if (!file.is_open())
        return "";

    size_t start = (charOffset > static_cast<int>(radius)) ? (charOffset - radius) : 0;
    file.seekg(static_cast<streamoff>(start));

    string buffer(radius * 2, '\0');
    file.read(&buffer[0], static_cast<streamsize>(buffer.size()));
    buffer.resize(static_cast<size_t>(file.gcount()));

    size_t firstValid = 0;
    while (firstValid < buffer.size() && (static_cast<unsigned char>(buffer[firstValid]) & 0xC0) == 0x80)
    {
        ++firstValid;
    }

    string clean;
    clean.reserve(buffer.size() - firstValid);
    for (size_t i = firstValid; i < buffer.size();)
    {
        unsigned char c = static_cast<unsigned char>(buffer[i]);
        if (c == '\n' || c == '\r' || c == '\t')
        {
            clean.push_back(' ');
            ++i;
        }
        else if (c < 0x80)
        {
            if (c >= 0x20)
                clean.push_back(static_cast<char>(c));
            ++i;
        }
        else
        {
            size_t seqLen = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3
                                                 : (c & 0xF8) == 0xF0   ? 4
                                                                        : 0;
            if (seqLen > 0 && i + seqLen <= buffer.size())
            {
                bool valid = true;
                for (size_t k = 1; k < seqLen; ++k)
                {
                    if ((static_cast<unsigned char>(buffer[i + k]) & 0xC0) != 0x80)
                    {
                        valid = false;
                        break;
                    }
                }
                if (valid)
                {
                    clean.append(buffer, i, seqLen);
                    i += seqLen;
                    continue;
                }
            }
            // Пропускаємо битий байт на межі зрізу
            ++i;
        }
    }
    return clean;
}

nlohmann::json SearchServer::ExecuteSearchJson(const vector<string> &terms)
{
    struct DocMatch
    {
        double score = 0.0;
        int firstOffset = 0;
        bool hasOffset = false;
    };

    unordered_map<string, DocMatch> aggregated;

    for (size_t i = 0; i < terms.size(); ++i)
    {
        auto wordHits = _index->SearchWord(terms[i]);
        for (const auto &[docPath, postings] : wordHits)
        {
            auto &entry = aggregated[docPath];
            entry.score += static_cast<double>(postings.size());
            if (!entry.hasOffset && !postings.empty())
            {
                entry.firstOffset = postings.front().charOffset;
                entry.hasOffset = true;
            }
        }
    }

    vector<pair<string, DocMatch>> sorted(aggregated.begin(), aggregated.end());
    sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b)
         { return a.second.score > b.second.score; });

    if (sorted.size() > 20)
        sorted.resize(20);

    json results = json::array();
    for (const auto &[docPath, match] : sorted)
    {
        results.push_back({{"doc_id", path(docPath).filename().string()},
                           {"score", match.score},
                           {"snippet", ReadSnippet(docPath, match.firstOffset)}});
    }
    return results;
}

void SearchServer::SetupRoutes()
{
    CROW_ROUTE(_app, "/").methods("GET"_method)([]()
                                                {
        const char* envWeb = getenv("WEB_DIR");
        string webDir = envWeb ? string(envWeb) : "../Web";
        ifstream file(webDir + "/index.html");
        if (!file.is_open()) {
            return crow::response(404, "Web UI not found at " + webDir + "/index.html");
        }
        stringstream buffer;
        buffer << file.rdbuf();
        crow::response r(200, buffer.str());
        r.set_header("Content-Type", "text/html; charset=utf-8");
        return r; });
    // 1. GET /api/health
    CROW_ROUTE(_app, "/api/health").methods("GET"_method)([this]()
                                                          {
        json res = {
            {"status", "ok"},
            {"ollama", _ollama->IsHealthy()}
        };
        crow::response r(200, res.dump());
        r.set_header("Content-Type", "application/json");
        return r; });

    CROW_ROUTE(_app, "/api/index").methods("POST"_method)([this](const crow::request &req)
                                                          {
        auto body = json::parse(req.body, nullptr, false);
        int threads = (!body.is_discarded() && body.contains("threads"))
                          ? body["threads"].get<int>() : 4;
        _index->Clear();
        threads = clamp(threads, 1, 16);

        _pool->Start(threads, 1);

        auto startTime = chrono::steady_clock::now();

        vector<string> files;
        for (const auto& entry : recursive_directory_iterator(_dataDir)) {
            if (entry.is_regular_file()) {
                files.push_back(entry.path().string());
            }
        }

        auto docs = _reader->LoadDocuments(files);
        _index->GetNewFiles(docs);
        _index->WaitFinished();

        auto elapsedMs = chrono::duration_cast<chrono::milliseconds>(
            chrono::steady_clock::now() - startTime).count();

        _indexedDocsCount.store(docs.size());
        _lastBuildTimeMs.store(elapsedMs);
        _lastThreadsUsed.store(threads);

        json res = {
            {"status", "ok"},
            {"documents_indexed", docs.size()},
            {"time_ms", elapsedMs}
        };
        crow::response r(200, res.dump());
        r.set_header("Content-Type", "application/json");
        return r; });

    CROW_ROUTE(_app, "/api/search").methods("POST"_method)([this](const crow::request &req)
                                                           {
        auto startTime = chrono::steady_clock::now();
        auto body = json::parse(req.body, nullptr, false);
        string query = (!body.is_discarded()) ? body.value("query", "") : "";

        auto fut = _pool->Submit([this, query]() {
            auto terms = SplitWords(query);
            return ExecuteSearchJson(terms);
        });

        json results = fut.get();
        auto elapsedMs = chrono::duration_cast<chrono::milliseconds>(
            chrono::steady_clock::now() - startTime).count();

        json res = {
            {"results", results},
            {"time_ms", elapsedMs}
        };
        crow::response r(200, res.dump());
        r.set_header("Content-Type", "application/json");
        return r; });

    CROW_ROUTE(_app, "/api/stats").methods("GET"_method)([this]()
                                                         {
        json res = {
            {"documents", _indexedDocsCount.load()},
            {"index_build_time_ms", _lastBuildTimeMs.load()},
            {"threads_used", _lastThreadsUsed.load()}
        };
        crow::response r(200, res.dump());
        r.set_header("Content-Type", "application/json");
        return r; });

    static mutex wsClientsMtx;
    static unordered_set<crow::websocket::connection *> activeWsClients;

    auto isAlive = [](crow::websocket::connection *c)
    {
        lock_guard<mutex> lock(wsClientsMtx);
        return activeWsClients.count(c) > 0;
    };

    CROW_WEBSOCKET_ROUTE(_app, "/ws/search")
        .onopen([](crow::websocket::connection &conn)
                {
            lock_guard<mutex> lock(wsClientsMtx);
            activeWsClients.insert(&conn); })
        .onclose([](crow::websocket::connection &conn, const string & /*reason*/)
                 {
            lock_guard<mutex> lock(wsClientsMtx);
            activeWsClients.erase(&conn); })
        .onmessage([this, isAlive](crow::websocket::connection &conn, const string &data, bool /*is_binary*/)
                   {
            try {
                auto body = json::parse(data, nullptr, false);
                string query = (!body.is_discarded()) ? body.value("query", "") : "";

                auto expanded = _ollama->ExpandQuery(query);
                if (!isAlive(&conn)) return;

                json stage1 = {
                    {"stage", "query_expansion"},
                    {"data", {{"original", query}, {"expanded_terms", expanded}}}
                };
                conn.send_text(stage1.dump(-1, ' ', false, json::error_handler_t::replace));

                auto searchStart = chrono::steady_clock::now();
                auto allTerms = SplitWords(query);
                allTerms.insert(allTerms.end(), expanded.begin(), expanded.end());

                auto fut = _pool->Submit([this, allTerms]() {
                    return ExecuteSearchJson(allTerms);
                });
                json results = fut.get();
                if (!isAlive(&conn)) return;

                auto searchMs = chrono::duration_cast<chrono::milliseconds>(
                    chrono::steady_clock::now() - searchStart).count();

                json stage2 = {
                    {"stage", "keyword_search"},
                    {"data", {{"results", results}, {"time_ms", searchMs}}}
                };
                conn.send_text(stage2.dump(-1, ' ', false, json::error_handler_t::replace));

                if (!isAlive(&conn)) return;
                json stage3 = {{"stage", "done"}};
                conn.send_text(stage3.dump());
            } catch (const exception& ex) {
                cerr << "[WS ERROR] " << ex.what() << endl;
            } });
}

void SearchServer::Start()
{
    cout << "Starting HTTP/WebSocket SearchServer on " << _host << ":" << _port << endl;
    _app.bindaddr(_host).port(_port).multithreaded().run();
}

void SearchServer::Stop()
{
    _app.stop();
}