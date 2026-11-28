#include "SearchServer.h"
#include <iostream>
#include <cstdlib>
#include <string>

using namespace std;

static string GetEnvOrDefault(const char *name, const string &def)
{
    const char *val = getenv(name);
    return (val && *val) ? string(val) : def;
}

int main()
{
    try
    {
        int port = stoi(GetEnvOrDefault("SERVER_PORT", "8080"));
        int workers = stoi(GetEnvOrDefault("WORKER_THREADS", "4"));
        int clients = stoi(GetEnvOrDefault("CLIENT_THREADS", "16"));

        string ollamaHost = GetEnvOrDefault("OLLAMA_HOST", "localhost");
        int ollamaPort = stoi(GetEnvOrDefault("OLLAMA_PORT", "11434"));
        string ollamaModel = GetEnvOrDefault("OLLAMA_MODEL", "llama3.2:1b");

        SearchServer server("0.0.0.0", port, workers, clients,
                            ollamaHost, ollamaPort, ollamaModel);
        server.Start();
    }
    catch (const exception &ex)
    {
        cerr << "[FATAL] " << ex.what() << endl;
        return 1;
    }
    return 0;
}