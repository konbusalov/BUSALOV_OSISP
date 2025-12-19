#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <limits>

typedef void (*QuickSortFunc)(int *, int);

typedef void (*GetProcessInfoFunc)(char *, int);

int main()
{
    std::cout << "=== Lab Work: Multi-module Applications (Sorting) ===\n";
    std::cout << "[INFO] Attempting to load SystemUtils.dll...\n";

    HMODULE hLib = LoadLibraryA("SystemUtils.dll");

    if (hLib == NULL)
    {
        std::cerr << "[ERROR] Failed to load library! Make sure SystemUtils.dll is in the same folder as the exe.\n";
        return 1;
    }

    std::cout << "[OK] Library successfully loaded into process address space.\n";

    QuickSortFunc quickSort = (QuickSortFunc)GetProcAddress(hLib, "QuickSort");

    GetProcessInfoFunc getProcessInfo = (GetProcessInfoFunc)GetProcAddress(hLib, "GetProcessInfo");

    if (!quickSort || !getProcessInfo)
    {
        std::cerr << "[ERROR] One or more functions were not found in the DLL.\n";
        FreeLibrary(hLib);
        return 1;
    }

    std::cout << "[OK] Function addresses obtained.\n\n";

    std::cout << "--- Testing DLL QuickSort ---\n";

    int size = 0;
    while (true)
    {
        std::cout << "Enter the number of elements to sort: ";
        if (std::cin >> size && size > 0)
        {
            break;
        }
        else
        {
            std::cout << "Invalid input. Please enter a positive integer.\n";
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        }
    }

    std::vector<int> data(size);

    std::cout << "Enter " << size << " numbers:\n";
    for (int i = 0; i < size; ++i)
    {
        std::cout << "Element " << (i + 1) << ": ";
        while (!(std::cin >> data[i]))
        {
            std::cout << "Invalid number. Try again: ";
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        }
    }

    std::cout << "\nOriginal Array: ";
    for (int val : data)
        std::cout << val << " ";
    std::cout << "\n";

    std::cout << "Calling QuickSort from DLL...\n";
    quickSort(data.data(), size);

    std::cout << "Sorted Array:   ";
    for (int val : data)
        std::cout << val << " ";
    std::cout << "\n\n";

    std::cout << "-----------------------------------\n";

    char infoBuffer[256];
    std::cout << "Requesting system info from DLL...\n";
    getProcessInfo(infoBuffer, sizeof(infoBuffer));
    std::cout << "Received from DLL: " << infoBuffer << "\n";

    FreeLibrary(hLib);
    std::cout << "\n[INFO] Library unloaded. Program finished.\n";

    return 0;
}