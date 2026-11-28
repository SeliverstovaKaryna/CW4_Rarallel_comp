#include "InvertedIndex.h"
#include <cctype>
#include <algorithm>
#include <future>
#include <iostream>
#include <mutex>
#include <fstream>
#include <iterator>
#include <filesystem>

namespace
{
    constexpr size_t MAX_FILE_SIZE = 5 * 1024 * 1024; // 5 МБ
}

void InvertedIndex::Clear()
{
    unique_lock<mutex> lock(_indexMutex);
    _index = make_shared<unordered_map<string, unordered_map<string, vector<Posting>>>>();
    _totalPostings.store(0);
    _postingLimitReached.store(false);
    _wasIndexedAtStart.store(false);
}

InvertedIndex::InvertedIndex(ThreadPool *pool) : _pool(pool)
{
    _index = make_shared<unordered_map<string, unordered_map<string, vector<Posting>>>>();
}

InvertedIndex::~InvertedIndex()
{
    if (_updateThread.joinable())
        _updateThread.join();
}

static bool IsTokenChar(unsigned const char currentChar)
{
    return isalnum(currentChar) || currentChar == '_';
}

string InvertedIndex::ToLowerLatin(const string &input)
{
    string lowered;
    lowered.reserve(input.size());
    for (unsigned char character : input)
        lowered.push_back((char)tolower(character));
    return lowered;
}

vector<pair<string, pair<int, int>>> InvertedIndex::TokenizeWithBothOffsets(const string &text)
{
    vector<pair<string, pair<int, int>>> tokens;
    string currentToken;
    currentToken.reserve(32);

    int startCharOffset = -1;
    int currentWordIndex = 0;

    for (size_t charIndex = 0; charIndex < text.size(); ++charIndex)
    {
        unsigned char character = text[charIndex];
        if (IsTokenChar(character))
        {
            if (currentToken.empty())
                startCharOffset = static_cast<int>(charIndex);
            currentToken.push_back(tolower(character));
        }
        else if (!currentToken.empty())
        {
            tokens.emplace_back(currentToken, make_pair(startCharOffset, currentWordIndex++));
            currentToken.clear();
        }
    }
    if (!currentToken.empty())
        tokens.emplace_back(currentToken, make_pair(startCharOffset, currentWordIndex));

    return tokens;
}

void InvertedIndex::WaitFinished()
{
    if (_updateThread.joinable())
        _updateThread.join();
}

void InvertedIndex::GetNewFiles(const vector<Document> &documents)
{
    unique_lock lock(_indexPreparingMutex);
    _queueCv.wait(lock, [this]()
                  { return _unIndexedDocuments.size() < MAX_PENDING_DOCS; });

    _unIndexedDocuments.reserve(_unIndexedDocuments.size() + documents.size());
    _unIndexedDocuments.insert(_unIndexedDocuments.end(),
                               documents.begin(), documents.end());
    lock.unlock();

    if (_isIndexingNow.load())
    {
        _wasAddedNewFiles.store(true);
        return;
    }

    if (_updateThread.joinable())
        _updateThread.join();

    _updateThread = thread([this]
                           { UpdateIndex(); });
}

void InvertedIndex::UpdateIndex()
{
    _isIndexingNow.store(true);
    _wasAddedNewFiles.store(false);

    vector<Document> indexingDocuments;
    {
        unique_lock indexPreparingLock(_indexPreparingMutex);
        indexingDocuments = std::move(_unIndexedDocuments);
        _unIndexedDocuments.clear();
    }
    _queueCv.notify_all();

    if (indexingDocuments.empty())
    {
        _isIndexingNow.store(false);
        return;
    }

    using IndexMap = unordered_map<string, unordered_map<string, vector<Posting>>>;

    size_t workersCount = max(1, _pool->GetThreadCount());
    size_t totalDocs = indexingDocuments.size();
    size_t chunkSize = (totalDocs + workersCount - 1) / workersCount;

    vector<future<pair<IndexMap, size_t>>> futures;
    futures.reserve(workersCount);

    for (size_t startIdx = 0; startIdx < totalDocs; startIdx += chunkSize)
    {
        size_t endIdx = min(startIdx + chunkSize, totalDocs);

        futures.push_back(_pool->Submit([this, &indexingDocuments, startIdx, endIdx]() -> pair<IndexMap, size_t>
                                        {
            IndexMap localIndex;
            size_t processedInChunk = 0;

            for (size_t i = startIdx; i < endIdx; ++i)
            {
                if (_postingLimitReached.load(memory_order_relaxed))
                    break;

                const string& docPath = indexingDocuments[i].GetPath();

                std::error_code ec;
                auto sz = std::filesystem::file_size(docPath, ec);
                if (ec || sz == 0 || sz > MAX_FILE_SIZE)
                    continue;

                string content;
                content.resize(sz);
                ifstream file(docPath, ios::binary);
                if (!file.is_open())
                    continue;

                file.read(content.data(), static_cast<streamsize>(sz));
                file.close();

                auto tokens = TokenizeWithBothOffsets(content);
                for (const auto& token : tokens)
                {
                    localIndex[token.first][docPath].push_back({
                        token.second.first,
                        token.second.second
                    });
                }
                ++processedInChunk;
            }

            return {std::move(localIndex), processedInChunk}; }));
    }

    size_t docsMerged = 0;
    size_t postingsAddedThisRun = 0;

    for (auto &fut : futures)
    {
        auto [localIndex, processedCount] = fut.get();
        docsMerged += processedCount;

        if (_postingLimitReached.load())
            continue;

        unique_lock indexLock(_indexMutex);
        for (auto &[word, docMap] : localIndex)
        {
            for (auto &[docPath, postings] : docMap)
            {
                size_t current = _totalPostings.load();
                if (current + postings.size() > MAX_TOTAL_POSTINGS)
                {
                    _postingLimitReached.store(true);
                    break;
                }

                auto &dst = (*_index)[word][docPath];
                dst.insert(dst.end(),
                           make_move_iterator(postings.begin()),
                           make_move_iterator(postings.end()));
                _totalPostings.fetch_add(postings.size());
                postingsAddedThisRun += postings.size();
            }
            if (_postingLimitReached.load())
                break;
        }
    }

    _wasIndexedAtStart.store(true);
    _isIndexingNow.store(false);

    cout << "[INDEX] Batch done: " << docsMerged << " docs, "
         << postingsAddedThisRun << " postings added, total="
         << _totalPostings.load() << "/" << MAX_TOTAL_POSTINGS << endl;

    if (_wasAddedNewFiles.load())
        UpdateIndex();
}

void InvertedIndex::ShowIndex()
{
    unique_lock indexLock(_indexMutex);
    for (const auto &wordEntry : (*_index))
    {
        cout << wordEntry.first << endl;
        for (const auto &documentEntry : wordEntry.second)
        {
            cout << "  Doc " << documentEntry.first << ": ";
            for (const auto &posting : documentEntry.second)
            {
                cout << "(char=" << posting.charOffset
                     << ", word=" << posting.wordOffset << ") ";
            }
            cout << endl;
        }
        cout << endl;
    }
    indexLock.unlock();
}

bool InvertedIndex::IsIndexedAtStart()
{
    return _wasIndexedAtStart.load();
}

unordered_map<string, vector<Posting>> InvertedIndex::SearchWord(const string &word) const
{
    unique_lock indexLock(_indexMutex);
    auto snapshot = _index;
    indexLock.unlock();

    string loweredWord = ToLowerLatin(word);
    auto indexIterator = snapshot->find(loweredWord);
    if (indexIterator == snapshot->end())
        return {};
    return indexIterator->second;
}

unordered_map<string, vector<Posting>> InvertedIndex::SearchPhrase(const string &phrase) const
{
    unique_lock indexLock(_indexMutex);
    auto snapshot = _index;
    indexLock.unlock();

    auto tokens = TokenizeWithBothOffsets(phrase);
    if (tokens.empty())
        return {};

    vector<string> words;
    words.reserve(tokens.size());
    for (auto &tokenPair : tokens)
        words.push_back(tokenPair.first);

    auto firstWordIterator = snapshot->find(words[0]);
    if (firstWordIterator == snapshot->end())
        return {};

    unordered_map<string, vector<Posting>> result;

    for (const auto &firstWordDocEntry : firstWordIterator->second)
    {
        const string &documentId = firstWordDocEntry.first;
        const auto &firstWordPositions = firstWordDocEntry.second;

        vector<const vector<Posting> *> positionsLists;
        positionsLists.reserve(words.size());
        positionsLists.push_back(&firstWordPositions);

        bool documentContainsAllWords = true;
        for (size_t wordIndex = 1; wordIndex < words.size(); ++wordIndex)
        {
            auto wordIterator = snapshot->find(words[wordIndex]);
            if (wordIterator == snapshot->end())
            {
                documentContainsAllWords = false;
                break;
            }
            auto docIterator = wordIterator->second.find(documentId);
            if (docIterator == wordIterator->second.end())
            {
                documentContainsAllWords = false;
                break;
            }
            positionsLists.push_back(&docIterator->second);
        }
        if (!documentContainsAllWords)
            continue;

        vector<Posting> matches;
        for (const auto &firstPosting : *positionsLists[0])
        {
            bool isSequenceValid = true;
            int baseWordOffset = firstPosting.wordOffset;
            for (size_t wordIndex = 1; wordIndex < positionsLists.size(); ++wordIndex)
            {
                const auto &candidateList = *positionsLists[wordIndex];
                auto candidateIt = find_if(candidateList.begin(), candidateList.end(),
                                           [=](const Posting &posting)
                                           {
                                               return posting.wordOffset == baseWordOffset + (int)wordIndex;
                                           });
                if (candidateIt == candidateList.end())
                {
                    isSequenceValid = false;
                    break;
                }
            }
            if (isSequenceValid)
                matches.push_back(firstPosting);
        }

        if (!matches.empty())
            result.emplace(documentId, matches);
    }

    return result;
}