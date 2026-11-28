#ifndef CW_PARALLEL_COMPUTING_DOCUMENT_H
#define CW_PARALLEL_COMPUTING_DOCUMENT_H

#include <string>

using namespace std;

class Document
{
private:
    int _docId;
    string _path;

public:
    Document(int id, const string &filePath);

    int GetId() const;
    const string &GetPath() const;
};

#endif // CW_PARALLEL_COMPUTING_DOCUMENT_H
