#include "CliClient.h"
#include <iostream>
#include <cstdlib>
#include <string>

using namespace std;

static string GetEnvOrDefault(const char *name, const string &def)
{
    const char *val = getenv(name);
    return (val && *val) ? string(val) : def;
}

int main(int argc, char *argv[])
{
    try
    {
        string host = GetEnvOrDefault("SERVER_HOST", "127.0.0.1");
        int port = stoi(GetEnvOrDefault("SERVER_PORT", "8080"));

        CliClient client(host, port);

        // Запуск без аргументів відкриває інтерактивний режим
        if (argc < 2)
        {
            client.InteractiveLoop();
            return 0;
        }

        string arg1 = argv[1];
        if (arg1 == "--help" || arg1 == "-h")
        {
            cout << "Usage:\n"
                 << "  " << argv[0] << " \"your search query\"\n"
                 << "  " << argv[0] << " --index [threads]\n"
                 << "  " << argv[0] << " --stats\n"
                 << "  " << argv[0] << " --health\n";
            return 0;
        }
        if (arg1 == "--health")
            return client.CheckHealth();
        if (arg1 == "--stats")
            return client.PrintStats();
        if (arg1 == "--index")
        {
            int threads = (argc >= 3) ? stoi(argv[2]) : 4;
            return client.TriggerIndex(threads);
        }

        string query = arg1;
        for (int i = 2; i < argc; ++i)
        {
            query += " ";
            query += argv[i];
        }
        return client.Search(query);
    }
    catch (const exception &ex)
    {
        cerr << "[FATAL] " << ex.what() << endl;
        return 1;
    }
}