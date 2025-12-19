#include <windows.h>
#include <stdio.h>

#define DLL_EXPORT extern "C" __declspec(dllexport)

BOOL APIENTRY DllMain(HMODULE hModule,
                      DWORD ul_reason_for_call,
                      LPVOID lpReserved)
{
    return TRUE;
}

// --- Internal Helper Functions (Not Exported) ---

void swap(int *a, int *b)
{
    int t = *a;
    *a = *b;
    *b = t;
}

int partition(int arr[], int low, int high)
{
    int pivot = arr[high];
    int i = (low - 1);

    for (int j = low; j <= high - 1; j++)
    {
        if (arr[j] < pivot)
        {
            i++;
            swap(&arr[i], &arr[j]);
        }
    }
    swap(&arr[i + 1], &arr[high]);
    return (i + 1);
}

void quickSortInternal(int arr[], int low, int high)
{
    if (low < high)
    {
        int pi = partition(arr, low, high);
        quickSortInternal(arr, low, pi - 1);
        quickSortInternal(arr, pi + 1, high);
    }
}

//------------------------------------------------------

DLL_EXPORT void QuickSort(int *array, int size)
{
    if (size > 0)
    {
        quickSortInternal(array, 0, size - 1);
    }
}

DLL_EXPORT void GetProcessInfo(char *buffer, int size)
{
    DWORD procId = GetCurrentProcessId();
    DWORD threadId = GetCurrentThreadId();

    snprintf(buffer, size, "Process ID: %lu, Thread ID: %lu", procId, threadId);
}