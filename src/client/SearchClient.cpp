#include "SearchClient.h"
#include "NetUtils.h"

#include <iostream>
#include <sstream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>

using namespace std;

SearchClient::SearchClient(const string& host, int port)
    : _host(host), _port(port) {}

SearchClient::~SearchClient() { Disconnect(); }

bool SearchClient::SendLine(const string& line) {
    if (_sock == -1) return false;
    string payload = line;
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return ::WriteAll(_sock, payload);
}

string SearchClient::ReadLine() {
    string out;
    if (_sock == -1) return "";
    if (!::ReadLine(_sock, out)) return "";
    return out;
}

bool SearchClient::ReceiveSearchResults(string& header,
        unordered_map<string, vector<int>>& out) {
    out.clear();

    if (header.rfind("OK ", 0) != 0) {
        cout << header << "\n";
        return false;
    }

    int count = 0;
    try {
        count = stoi(header.substr(3));
    } catch (...) { return false; }

    for (int i = 0; i < count; ++i) {
        string dataLine = ReadLine();
        if (dataLine.empty() && i < count) return false;

        size_t tab = dataLine.find('\t');
        string path;
        vector<int> positions;

        if (tab == string::npos) {
            path = dataLine;
        } else {
            path = dataLine.substr(0, tab);
            string csv = dataLine.substr(tab + 1);
            stringstream ss(csv);
            string tok;
            while (getline(ss, tok, ',')) {
                if (tok.empty()) continue;
                try { positions.push_back(stoi(tok)); } catch (...) {}
            }
        }
        out.emplace(move(path), move(positions));
    }
    return true;
}

void SearchClient::InfinityCommandLoop() {
    string input;

    while (true) {
        string line = ReadLine();
        if (line.empty()) {
            cout << "[ERROR] Disconnected\n";
            return;
        }
        if (line == "start") break;
        cout << line << "\n";
    }
    cout << "[INFO] It's your turn!\n";

    while (true) {
        cout << "\n[ping] / [search <phrase>] / [quit]\n> ";
        if (!getline(cin, input)) break;

        if (input == "quit") break;

        if (!SendLine(input)) {
            cout << "[ERROR] Send failed\n";
            continue;
        }

        if (input.rfind("search ", 0) == 0) {
            string header = ReadLine();
            if (header == "in process") {
                cout << "[INFO] Server is preparing\n";
            } else if (ReceiveSearchResults(header, _lastSearchResults)) {
                cout << "[RESULT] Found in " << _lastSearchResults.size()
                     << " document(s):\n";
                for (auto& [path, positions] : _lastSearchResults) {
                    cout << "  " << path << "  offsets:";
                    for (int p : positions) cout << " " << p;
                    cout << "\n";
                }
            } else {
                cout << "[ERROR] Failed to receive search results\n";
            }
        } else {
            string resp = ReadLine();
            if (resp.empty()) {
                cout << "[ERROR] Disconnected\n";
                break;
            }
            cout << resp << "\n";
        }
    }
}

bool SearchClient::Connect() {
    _sock = ::socket(AF_INET, SOCK_STREAM, 0);
    if (_sock < 0) {
        cerr << "[ERROR] socket: " << strerror(errno) << "\n";
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(static_cast<uint16_t>(_port));
    if (inet_pton(AF_INET, _host.c_str(), &addr.sin_addr) != 1) {
        cerr << "[ERROR] invalid host\n";
        CloseSocket(_sock); _sock = -1;
        return false;
    }

    if (::connect(_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        cerr << "[ERROR] connect: " << strerror(errno) << "\n";
        CloseSocket(_sock); _sock = -1;
        return false;
    }

    cout << "[INFO] Connected to " << _host << ":" << _port << "\n";
    InfinityCommandLoop();
    return true;
}

void SearchClient::Disconnect() {
    if (_sock != -1) {
        CloseSocket(_sock);
        _sock = -1;
        cout << "[INFO] Disconnected\n";
    }
}