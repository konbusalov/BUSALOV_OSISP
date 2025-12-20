// PipelineApp.cpp
// Lab 3: Process Interaction (IPC)
// Simulating pipeline processing using Anonymous Pipes.

#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <ctime>

// Data structure passed through the pipeline
struct DataPackage
{
    int id;
    int value;
};

// Prototypes for different process roles
void RunGenerator(const std::string &exePath);
void RunWorker(const std::string &exePath, HANDLE hInputPipe);
void RunViewer(HANDLE hInputPipe);

int main(int argc, char *argv[])
{
    // Standard locale
    srand(static_cast<unsigned int>(time(NULL)));

    // Determine process role based on command line arguments
    if (argc == 1)
    {
        // No arguments -> First process (Generator)
        RunGenerator(argv[0]);
    }
    else if (argc == 3 && std::string(argv[1]) == "worker")
    {
        // "worker" argument -> Second process (Worker)
        // argv[2] contains the read pipe handle from generator
        HANDLE hIn = (HANDLE)(uintptr_t)std::stoull(argv[2]);
        RunWorker(argv[0], hIn);
    }
    else if (argc == 3 && std::string(argv[1]) == "viewer")
    {
        // "viewer" argument -> Third process (Viewer)
        // argv[2] contains the read pipe handle from worker
        HANDLE hIn = (HANDLE)(uintptr_t)std::stoull(argv[2]);
        RunViewer(hIn);
    }
    else
    {
        std::cerr << "Invalid arguments." << std::endl;
        return 1;
    }

    return 0;
}

// -----------------------------------------------------------------------
// ROLE 1: GENERATOR
// Creates a pipe, launches Worker, writes data to pipe.
// -----------------------------------------------------------------------
void RunGenerator(const std::string &exePath)
{
    std::cout << "=== [STAGE 1] GENERATOR STARTED ===" << std::endl;
    std::cout << "Process ID: " << GetCurrentProcessId() << std::endl;

    HANDLE hPipeRead, hPipeWrite;
    SECURITY_ATTRIBUTES saAttr;

    // Configure security attributes for handle inheritance
    saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
    saAttr.bInheritHandle = TRUE; // Allow inheritance
    saAttr.lpSecurityDescriptor = NULL;

    // 1. Create anonymous pipe (Generator -> Worker)
    if (!CreatePipe(&hPipeRead, &hPipeWrite, &saAttr, 0))
    {
        std::cerr << "CreatePipe failed." << std::endl;
        return;
    }

    // Ensure write handle is not inherited
    SetHandleInformation(hPipeWrite, HANDLE_FLAG_INHERIT, 0);

    // 2. Create Worker process
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    // Command line: "App.exe worker <Handle>"
    std::string cmdLine = "\"" + exePath + "\" worker " + std::to_string((uintptr_t)hPipeRead);

    // IMPORTANT: bInheritHandles = TRUE
    if (!CreateProcessA(NULL, &cmdLine[0], NULL, NULL, TRUE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
    {
        std::cerr << "CreateProcess (Worker) failed." << std::endl;
        return;
    }

    // Close read handle in this process (only child needs it)
    CloseHandle(hPipeRead);

    // 3. Generate and send data
    int count = 10;
    for (int i = 1; i <= count; ++i)
    {
        DataPackage pkg;
        pkg.id = i;
        pkg.value = rand() % 100; // Number from 0 to 99

        DWORD written;
        std::cout << "[Gen] Sending ID: " << pkg.id << ", Val: " << pkg.value << "..." << std::endl;

        if (!WriteFile(hPipeWrite, &pkg, sizeof(pkg), &written, NULL))
        {
            std::cerr << "Write to pipe failed." << std::endl;
            break;
        }

        Sleep(500); // Simulate generation delay
    }

    std::cout << "[Gen] Generation complete. Closing pipe." << std::endl;

    // Closing write handle sends EOF to reader
    CloseHandle(hPipeWrite);

    // Wait for child process to finish
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

// -----------------------------------------------------------------------
// ROLE 2: WORKER
// Reads from Generator, processes, creates new pipe, launches Viewer.
// -----------------------------------------------------------------------
void RunWorker(const std::string &exePath, HANDLE hInputPipe)
{
    std::cout << "=== [STAGE 2] WORKER STARTED ===" << std::endl;
    std::cout << "Process ID: " << GetCurrentProcessId() << std::endl;

    HANDLE hPipeReadNext, hPipeWriteNext;
    SECURITY_ATTRIBUTES saAttr;
    saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
    saAttr.bInheritHandle = TRUE;
    saAttr.lpSecurityDescriptor = NULL;

    // 1. Create second pipe (Worker -> Viewer)
    if (!CreatePipe(&hPipeReadNext, &hPipeWriteNext, &saAttr, 0))
    {
        std::cerr << "CreatePipe (2) failed." << std::endl;
        return;
    }
    SetHandleInformation(hPipeWriteNext, HANDLE_FLAG_INHERIT, 0);

    // 2. Create Viewer process
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    std::string cmdLine = "\"" + exePath + "\" viewer " + std::to_string((uintptr_t)hPipeReadNext);

    if (!CreateProcessA(NULL, &cmdLine[0], NULL, NULL, TRUE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
    {
        std::cerr << "CreateProcess (Viewer) failed." << std::endl;
        return;
    }
    CloseHandle(hPipeReadNext); // Read handle needed only by Viewer

    // 3. Processing Loop: Read -> Process -> Write
    DataPackage pkg;
    DWORD bytesRead, bytesWritten;

    while (ReadFile(hInputPipe, &pkg, sizeof(pkg), &bytesRead, NULL) && bytesRead != 0)
    {
        std::cout << "[Work] Received ID: " << pkg.id << ", Val: " << pkg.value;

        // --- PROCESSING (Square the value) ---
        pkg.value = pkg.value * pkg.value;

        std::cout << " -> Processed: " << pkg.value << std::endl;

        if (!WriteFile(hPipeWriteNext, &pkg, sizeof(pkg), &bytesWritten, NULL))
        {
            std::cerr << "Write to next pipe failed." << std::endl;
            break;
        }
    }

    std::cout << "[Work] Data stream ended. Exiting." << std::endl;

    CloseHandle(hInputPipe);
    CloseHandle(hPipeWriteNext); // EOF for Viewer

    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

// -----------------------------------------------------------------------
// ROLE 3: VIEWER
// Reads from Worker and displays result.
// -----------------------------------------------------------------------
void RunViewer(HANDLE hInputPipe)
{
    std::cout << "=== [STAGE 3] VIEWER STARTED ===" << std::endl;
    std::cout << "Process ID: " << GetCurrentProcessId() << std::endl;

    DataPackage pkg;
    DWORD bytesRead;

    while (ReadFile(hInputPipe, &pkg, sizeof(pkg), &bytesRead, NULL) && bytesRead != 0)
    {
        std::cout << "\n==============================\n";
        std::cout << " RESULT (Package #" << pkg.id << ")\n";
        std::cout << " Value: " << pkg.value << "\n";
        std::cout << "==============================\n";
    }

    std::cout << "[View] Pipe closed. Press Enter to exit..." << std::endl;
    std::cin.get(); // Pause so window doesn't close immediately
    CloseHandle(hInputPipe);
}