#include "OllamaClient.h"
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sstream>
#include <algorithm>
#include <cctype>

using json = nlohmann::json;

OllamaClient::OllamaClient(const string &host, int port, const string &model)
    : _host(host), _port(port), _model(model) {}

bool OllamaClient::IsHealthy() const
{
    httplib::Client cli(_host, _port);
    cli.set_connection_timeout(1, 0);
    cli.set_read_timeout(2, 0);

    auto res = cli.Get("/api/tags");
    return res && res->status == 200;
}

vector<string> OllamaClient::ParseTerms(const string &rawResponse)
{
    vector<string> terms;
    stringstream ss(rawResponse);
    string item;

    while (getline(ss, item, ','))
    {
        size_t start = item.find_first_not_of(" \r\n\t\"'.-");
        if (start == string::npos)
            continue;
        size_t end = item.find_last_not_of(" \r\n\t\"'.-");
        string token = item.substr(start, end - start + 1);

        transform(token.begin(), token.end(), token.begin(),
                  [](unsigned char c)
                  { return tolower(c); });

        if (!token.empty())
        {
            terms.push_back(token);
        }
    }
    return terms;
}

vector<string> OllamaClient::ExpandQuery(const string &query)
{
    lock_guard<mutex> lock(_ollamaMutex);

    httplib::Client cli(_host, _port);
    cli.set_connection_timeout(2, 0);
    cli.set_read_timeout(30, 0);

    json reqBody = {
        {"model", _model},
        {"prompt", "Generate 5 single-word English synonyms or related keywords for the search query. "
                   "Return ONLY comma-separated words without any extra text. Query: " +
                       query},
        {"stream", false},
        {"options", {{"num_predict", 25}, {"temperature", 0.2}}}};

    auto res = cli.Post("/api/generate", reqBody.dump(), "application/json");
    if (!res || res->status != 200)
    {
        return {};
    }

    auto parsed = json::parse(res->body, nullptr, false);
    if (parsed.is_discarded() || !parsed.contains("response"))
    {
        return {};
    }

    return ParseTerms(parsed["response"].get<string>());
}