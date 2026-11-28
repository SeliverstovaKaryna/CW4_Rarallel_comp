#include "Document.h"

using namespace std;

Document::Document(int id, const string &filePath) : _docId(id), _path(filePath)
{
}

int Document::GetId() const
{
    return _docId;
}

const string &Document::GetPath() const
{
    return _path;
}
