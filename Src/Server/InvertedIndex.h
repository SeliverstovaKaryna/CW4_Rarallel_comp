#ifndef CW_PARALLEL_COMPUTING_INVERTEDINDEX_H
#define CW_PARALLEL_COMPUTING_INVERTEDINDEX_H

#include "Document.h"

#include <string>
#include <unordered_map>
#include <vector>

#include "ThreadPool.h"

using namespace std;

struct Posting
{
    int charOffset;
    int wordOffset;
};

class InvertedIndex
{
private:
    static constexpr size_t MAX_FILE_SIZE = 5 * 1024 * 1024;
    static constexpr size_t MAX_TOTAL_POSTINGS = 20'000'000;
    static constexpr size_t MAX_PENDING_DOCS = 2000;

    shared_ptr<unordered_map<string, unordered_map<string, vector<Posting>>>> _index;
    mutable mutex _indexMutex;
    mutable mutex _indexPreparingMutex;
    condition_variable _queueCv;

    ThreadPool *_pool;
    thread _updateThread;

    vector<Document> _unIndexedDocuments;
    atomic<bool> _isIndexingNow{false};
    atomic<bool> _wasAddedNewFiles{false};
    atomic<bool> _wasIndexedAtStart{false};

    atomic<size_t> _totalPostings{0};
    atomic<bool> _postingLimitReached{false};

    static vector<pair<string, pair<int, int>>> TokenizeWithBothOffsets(const string &text);
    static string ToLowerLatin(const string &input);

public:
    InvertedIndex(ThreadPool *pool);
    ~InvertedIndex();

    void WaitFinished();
    void GetNewFiles(const vector<Document> &documents);
    void UpdateIndex();
    void ShowIndex();
    bool IsIndexedAtStart();
    void Clear();

    unordered_map<string, vector<Posting>> SearchWord(const string &word) const;
    unordered_map<string, vector<Posting>> SearchPhrase(const string &phrase) const;

    size_t GetTotalPostings() const { return _totalPostings.load(); }
};

#endif // CW_PARALLEL_COMPUTING_INVERTEDINDEX_H