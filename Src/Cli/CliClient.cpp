#include "CliClient.h"
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <iostream>
#include <iomanip>

using json = nlohmann::json;

CliClient::CliClient(const string &host, int port)
    : _host(host), _port(port) {}

int CliClient::CheckHealth()
{
    httplib::Client cli(_host, _port);
    cli.set_connection_timeout(2, 0);
    auto res = cli.Get("/api/health");
    if (!res || res->status != 200)
    {
        cerr << "[ERROR] Server unavailable at " << _host << ":" << _port << endl;
        return 1;
    }
    cout << res->body << endl;
    return 0;
}

int CliClient::Search(const string &query)
{
    httplib::Client cli(_host, _port);
    cli.set_connection_timeout(3, 0);
    cli.set_read_timeout(30, 0);

    json reqBody = {
        {"query", query},
        {"mode", "keyword"}};

    auto res = cli.Post("/api/search", reqBody.dump(), "application/json");
    if (!res)
    {
        cerr << "[ERROR] Cannot connect to server at " << _host << ":" << _port << endl;
        return 1;
    }
    if (res->status != 200)
    {
        cerr << "[ERROR] Server returned HTTP " << res->status << ": " << res->body << endl;
        return 1;
    }

    auto parsed = json::parse(res->body, nullptr, false);
    if (parsed.is_discarded())
    {
        cerr << "[ERROR] Invalid JSON response" << endl;
        return 1;
    }

    long long timeMs = parsed.value("time_ms", 0LL);
    const auto &results = parsed["results"];

    cout << "Query: \"" << query << "\" | Found: " << results.size()
         << " docs (" << timeMs << " ms)\n";
    cout << string(60, '-') << "\n";

    if (results.empty())
    {
        cout << "No matching documents found.\n";
        return 0;
    }

    for (size_t i = 0; i < results.size(); ++i)
    {
        string docId = results[i].value("doc_id", "unknown");
        double score = results[i].value("score", 0.0);
        string snippet = results[i].value("snippet", "");

        cout << (i + 1) << ". [" << docId << "] (score: "
             << fixed << setprecision(2) << score << ")\n";
        cout << "   ..." << snippet << "...\n\n";
    }
    return 0;
}

int CliClient::TriggerIndex(int threads)
{
    httplib::Client cli(_host, _port);
    cli.set_connection_timeout(3, 0);
    cli.set_read_timeout(300, 0);

    json reqBody = {{"threads", threads}};
    auto res = cli.Post("/api/index", reqBody.dump(), "application/json");
    if (!res || res->status != 200)
    {
        cerr << "[ERROR] Indexing request failed" << endl;
        return 1;
    }

    cout << res->body << endl;
    return 0;
}

int CliClient::PrintStats()
{
    httplib::Client cli(_host, _port);
    auto res = cli.Get("/api/stats");
    if (!res || res->status != 200)
    {
        cerr << "[ERROR] Stats request failed" << endl;
        return 1;
    }

    cout << res->body << endl;
    return 0;
}

void CliClient::InteractiveLoop()
{
    if (CheckHealth() != 0)
        return;

    string input;
    while (true)
    {
        cout << "\nCommands: [search <phrase>] | [index <threads>] | [stats] | [quit]\n> ";
        if (!getline(cin, input) || input == "quit")
            break;
        if (input.empty())
            continue;

        if (input.rfind("search ", 0) == 0)
        {
            Search(input.substr(7));
        }
        else if (input.rfind("index", 0) == 0)
        {
            int threads = 4;
            if (input.size() > 6)
            {
                try
                {
                    threads = stoi(input.substr(6));
                }
                catch (...)
                {
                }
            }
            TriggerIndex(threads);
        }
        else if (input == "stats")
        {
            PrintStats();
        }
        else
        {
            cout << "[!] Unknown command\n";
        }
    }
}