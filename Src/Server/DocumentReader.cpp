#include "DocumentReader.h"
#include "Document.h"

#include <algorithm>
#include <filesystem>

using namespace std;
using namespace filesystem;

DocumentReader::DocumentReader(const string &path, ThreadPool *pool) : _basePath(path), _pool(pool) {}

vector<Document> DocumentReader::LoadDocuments(const vector<string> &files)
{
    vector<future<Document>> futures;
    vector<Document> result;
    int id = _curIndex;

    for (const auto &file : files)
    {
        futures.push_back(_pool->Submit([id, &file]()
                                        { return Document(id, file); }));
        id++;
    }

    for (auto &fut : futures)
        result.emplace_back(fut.get());

    _curIndex = id;
    return result;
}