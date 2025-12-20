#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501 // Target Windows XP or later
#endif

#include <windows.h>
#include <iostream>
#include <vector>
#include <queue>
#include <string>
#include <sstream>
#include <ctime>
#include <iomanip>

// Global Simulation Settings
const int GENERATION_LIMIT = 50;  // Total requests to generate
const int BUFFER_1_CAPACITY = 5;  // Capacity of the first buffer (limited)
const int WORKERS_STAGE_1 = 3;    // Number of threads in Stage 1
const int WORKERS_STAGE_2 = 2;    // Number of threads in Stage 2
const int BATCH_SIZE_STAGE_2 = 3; // "Barrier": accumulate this many requests before Stage 2 runs

// Mutex for synchronized console output
CRITICAL_SECTION consoleCS;

void synchronizedPrint(const std::string &msg)
{
    EnterCriticalSection(&consoleCS);
    std::cout << msg << std::endl;
    LeaveCriticalSection(&consoleCS);
}

// Request Structure
struct Request
{
    int id;
    DWORD createdTime; // GetTickCount() time
    int data;
};

// --- Thread-Safe Queue Class (Monitor Pattern using WinAPI Events) ---
class SafeQueue
{
private:
    std::queue<Request> queue;
    CRITICAL_SECTION cs;
    HANDLE hEventNotEmpty; // Manual-reset event: signaled when queue has data
    HANDLE hEventNotFull;  // Manual-reset event: signaled when queue has space
    int capacity;
    bool finished;

public:
    SafeQueue(int cap) : capacity(cap), finished(false)
    {
        InitializeCriticalSection(&cs);
        // Create manual-reset events, initially signaled (TRUE) if condition met
        hEventNotEmpty = CreateEvent(NULL, TRUE, FALSE, NULL); // Initially empty -> unsignaled
        hEventNotFull = CreateEvent(NULL, TRUE, TRUE, NULL);   // Initially empty -> signaled (has space)
    }

    ~SafeQueue()
    {
        DeleteCriticalSection(&cs);
        CloseHandle(hEventNotEmpty);
        CloseHandle(hEventNotFull);
    }

    // Push with blocking (wait for space) or drop logic
    bool push(const Request &req, bool dropIfFull = false)
    {
        EnterCriticalSection(&cs);

        // Wait for free space if queue is full
        while ((int)queue.size() >= capacity && !finished)
        {
            LeaveCriticalSection(&cs);
            // Wait for "Not Full" event
            WaitForSingleObject(hEventNotFull, INFINITE);
            EnterCriticalSection(&cs);

            // Re-check blocking drop logic after wake up
            if (dropIfFull && (int)queue.size() >= capacity)
            {
                LeaveCriticalSection(&cs);
                return false;
            }
        }

        if (finished)
        {
            LeaveCriticalSection(&cs);
            return false;
        }

        queue.push(req);

        // Update event states
        SetEvent(hEventNotEmpty); // Now we have data
        if ((int)queue.size() >= capacity)
        {
            ResetEvent(hEventNotFull); // Queue is full
        }

        LeaveCriticalSection(&cs);
        return true;
    }

    // Pop (wait for data)
    bool pop(Request &req)
    {
        EnterCriticalSection(&cs);

        while (queue.empty() && !finished)
        {
            LeaveCriticalSection(&cs);
            WaitForSingleObject(hEventNotEmpty, INFINITE);
            EnterCriticalSection(&cs);
        }

        if (queue.empty() && finished)
        {
            LeaveCriticalSection(&cs);
            return false;
        }

        req = queue.front();
        queue.pop();

        // Update event states
        SetEvent(hEventNotFull); // Now we have space
        if (queue.empty())
        {
            ResetEvent(hEventNotEmpty); // Queue is empty
        }

        LeaveCriticalSection(&cs);
        return true;
    }

    // Specific method for Stage 2: wait for batch accumulation (Barrier Logic)
    bool waitForBatch(std::vector<Request> &batch, int batchSize)
    {
        EnterCriticalSection(&cs);

        // Wait until batchSize elements accumulate or finish signal is received
        while ((int)queue.size() < batchSize && !finished)
        {
            // If queue is closed and has leftover items, take them (cleanup)
            if (finished && !queue.empty())
                break;

            LeaveCriticalSection(&cs);
            WaitForSingleObject(hEventNotEmpty, INFINITE);
            EnterCriticalSection(&cs);
        }

        if (queue.empty() && finished)
        {
            LeaveCriticalSection(&cs);
            return false;
        }

        // Take available items (up to batchSize)
        int count = 0;
        while (!queue.empty() && count < batchSize)
        {
            batch.push_back(queue.front());
            queue.pop();
            count++;
        }

        // Update event states
        SetEvent(hEventNotFull);
        if (queue.empty())
        {
            ResetEvent(hEventNotEmpty);
        }

        LeaveCriticalSection(&cs);
        return true;
    }

    void close()
    {
        EnterCriticalSection(&cs);
        finished = true;
        // Wake up everyone
        SetEvent(hEventNotEmpty);
        SetEvent(hEventNotFull);
        LeaveCriticalSection(&cs);
    }
};

// --- Global Statistics ---
struct Statistics
{
    long generatedCount;
    long processedCount;
    long lostCount;
    long long totalProcessingTimeMs;
} stats = {0, 0, 0, 0};

void addTime(long long ms)
{
    EnterCriticalSection(&consoleCS);
    stats.totalProcessingTimeMs += ms;
    LeaveCriticalSection(&consoleCS);
}

// --- Thread Functions ---

struct ThreadArgs
{
    int id;
    SafeQueue *inQ;
    SafeQueue *outQ;
};

// Generator Thread
DWORD WINAPI GeneratorThread(LPVOID param)
{
    SafeQueue *q1 = (SafeQueue *)param;

    for (int i = 0; i < GENERATION_LIMIT; ++i)
    {
        Request req;
        req.id = i + 1;
        req.createdTime = GetTickCount();
        req.data = rand() % 100;

        Sleep(50 + rand() % 100);

        if (q1->push(req, true))
        {
            std::stringstream ss;
            ss << "[Gen] Created ID:" << req.id;
            synchronizedPrint(ss.str());
            InterlockedIncrement(&stats.generatedCount);
        }
        else
        {
            std::stringstream ss;
            ss << "[Gen] BUFFER FULL! Lost ID:" << req.id;
            synchronizedPrint(ss.str());
            InterlockedIncrement(&stats.generatedCount);
            InterlockedIncrement(&stats.lostCount);
        }
    }
    q1->close();
    synchronizedPrint("[Gen] Generation finished.");
    return 0;
}

// Stage 1 Worker (Individual Processing)
DWORD WINAPI WorkerStage1(LPVOID param)
{
    ThreadArgs *args = (ThreadArgs *)param;
    Request req;

    while (args->inQ->pop(req))
    {
        Sleep(200 + rand() % 300);
        req.data *= 2;

        std::stringstream ss;
        ss << "  [Stage1-" << args->id << "] Processed ID:" << req.id;
        synchronizedPrint(ss.str());

        args->outQ->push(req);
    }
    return 0;
}

// Stage 2 Worker (Batch Processing - Barrier)
DWORD WINAPI WorkerStage2(LPVOID param)
{
    ThreadArgs *args = (ThreadArgs *)param;

    while (true)
    {
        std::vector<Request> batch;
        if (!args->inQ->waitForBatch(batch, BATCH_SIZE_STAGE_2))
        {
            break;
        }

        if (batch.empty())
            continue;

        std::stringstream ss;
        ss << "    [Stage2-" << args->id << "] Starting BATCH of " << batch.size() << " items.";
        synchronizedPrint(ss.str());

        Sleep(600);

        DWORD now = GetTickCount();
        for (size_t i = 0; i < batch.size(); i++)
        {
            DWORD duration = now - batch[i].createdTime;
            addTime(duration);
            InterlockedIncrement(&stats.processedCount);
        }
    }
    return 0;
}

int main()
{
    setlocale(LC_ALL, "Russian");
    srand((unsigned)time(NULL));
    InitializeCriticalSection(&consoleCS);

    std::cout << "=== STARTING SMO SIMULATION (WINAPI EVENTS) ===\n";
    std::cout << "Parameters:\n";
    std::cout << "  Generation Limit: " << GENERATION_LIMIT << "\n";
    std::cout << "  Buffer 1 Capacity (Lossy): " << BUFFER_1_CAPACITY << "\n";
    std::cout << "  Stage 1 Workers: " << WORKERS_STAGE_1 << "\n";
    std::cout << "  Stage 2 Workers: " << WORKERS_STAGE_2 << "\n";
    std::cout << "  Stage 2 Batch Size: " << BATCH_SIZE_STAGE_2 << "\n\n";

    SafeQueue queue1(BUFFER_1_CAPACITY);
    SafeQueue queue2(100);

    std::vector<HANDLE> allThreads;

    HANDLE hGen = CreateThread(NULL, 0, GeneratorThread, &queue1, 0, NULL);
    if (hGen)
        allThreads.push_back(hGen);

    std::vector<ThreadArgs *> s1Args;
    std::vector<HANDLE> stage1Handles;
    for (int i = 0; i < WORKERS_STAGE_1; ++i)
    {
        ThreadArgs *args = new ThreadArgs{i + 1, &queue1, &queue2};
        s1Args.push_back(args);
        HANDLE hT = CreateThread(NULL, 0, WorkerStage1, args, 0, NULL);
        if (hT)
        {
            allThreads.push_back(hT);
            stage1Handles.push_back(hT);
        }
    }

    std::vector<ThreadArgs *> s2Args;
    std::vector<HANDLE> stage2Handles;
    for (int i = 0; i < WORKERS_STAGE_2; ++i)
    {
        ThreadArgs *args = new ThreadArgs{i + 1, &queue2, &queue2};
        s2Args.push_back(args);
        HANDLE hT = CreateThread(NULL, 0, WorkerStage2, args, 0, NULL);
        if (hT)
        {
            allThreads.push_back(hT);
            stage2Handles.push_back(hT);
        }
    }

    WaitForSingleObject(hGen, INFINITE);

    WaitForMultipleObjects(stage1Handles.size(), stage1Handles.data(), TRUE, INFINITE);

    queue2.close();

    WaitForMultipleObjects(stage2Handles.size(), stage2Handles.data(), TRUE, INFINITE);

    for (HANDLE h : allThreads)
        CloseHandle(h);
    for (auto a : s1Args)
        delete a;
    for (auto a : s2Args)
        delete a;
    DeleteCriticalSection(&consoleCS);

    std::cout << "\n=== SIMULATION RESULTS ===\n";
    std::cout << "Total Requests: " << stats.generatedCount << "\n";
    std::cout << "Successfully Processed: " << stats.processedCount << "\n";
    std::cout << "Lost (Buffer Overflow): " << stats.lostCount << "\n";

    double lossRate = (stats.generatedCount > 0) ? (double)stats.lostCount / stats.generatedCount * 100.0 : 0.0;
    std::cout << "Loss Rate: " << std::fixed << std::setprecision(2) << lossRate << "%\n";

    double avgTime = (stats.processedCount > 0) ? (double)stats.totalProcessingTimeMs / stats.processedCount : 0.0;
    std::cout << "Average Time in System: " << avgTime << " ms\n";

    return 0;
}