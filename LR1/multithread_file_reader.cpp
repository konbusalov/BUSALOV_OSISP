#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
#include <windows.h> 

struct ThreadData {
    std::string filepath;
    long long offset;
    long long bytes_to_read;
    std::vector<char>* result_buffer; 
};

DWORD WINAPI ReadFileChunk(LPVOID lpParam) {
    ThreadData* data = static_cast<ThreadData*>(lpParam);

    try {
        std::ifstream file(data->filepath, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Error: Thread " << GetCurrentThreadId() << " could not open the file.\n";
            return 1; 
        }

        file.seekg(data->offset);

        data->result_buffer->resize(data->bytes_to_read);
        file.read(data->result_buffer->data(), data->bytes_to_read);

        long long gcount = file.gcount();
        if (gcount < data->bytes_to_read) {
            data->result_buffer->resize(gcount);
        }
        
        file.close();
    } catch (const std::exception& e) {
        std::cerr << "Exception in thread " << GetCurrentThreadId() << ": " << e.what() << '\n';
        return 1; 
    }

    delete data; 
    return 0; 
}

int main() {
    std::string filepath;
    int thread_count;

    std::cout << "Enter the full path to the file to read: ";
    std::getline(std::cin, filepath);

    std::cout << "Enter the number of threads to use (e.g., 1, 2, 4, 8): ";
    std::cin >> thread_count;

    if (thread_count <= 0) {
        std::cerr << "Error: The number of threads must be a positive number.\n";
        return 1;
    }

    long long file_size;
    {
        std::ifstream file_for_size(filepath, std::ios::binary | std::ios::ate);
        if (!file_for_size.is_open()) {
            std::cerr << "Error: Could not access the file. Please ensure the path is correct.\n";
            return 1;
        }
        file_size = file_for_size.tellg();
    }

    std::cout << "File found. Size: " << file_size << " bytes.\n";
    std::cout << "Starting read operation using " << thread_count << " threads...\n";

    auto start_time = std::chrono::high_resolution_clock::now();

    std::vector<HANDLE> thread_handles;
    std::vector<std::vector<char>> results(thread_count);

    long long chunk_size = file_size / thread_count;
    long long current_offset = 0;

    for (int i = 0; i < thread_count; ++i) {
        long long bytes_to_read = (i == thread_count - 1) ? (file_size - current_offset) : chunk_size;
        
        ThreadData* data = new ThreadData();
        data->filepath = filepath;
        data->offset = current_offset;
        data->bytes_to_read = bytes_to_read;
        data->result_buffer = &results[i];

        HANDLE hThread = CreateThread(
            NULL,                  
            0,                      
            ReadFileChunk,          
            data,                   
            0,                      
            NULL                    
        );

        if (hThread != NULL) {
            thread_handles.push_back(hThread);
        } else {
            std::cerr << "Error: Failed to create thread.\n";
            delete data;
        }
        
        current_offset += bytes_to_read;
    }

    if (!thread_handles.empty()) {
        WaitForMultipleObjects(thread_handles.size(), thread_handles.data(), TRUE, INFINITE);
    }
    
    for (HANDLE h : thread_handles) {
        CloseHandle(h);
    }

    const std::string output_filepath = "output_file.dat";
    std::ofstream output_file(output_filepath, std::ios::binary);
    if (!output_file.is_open()) {
        std::cerr << "Error: Could not create the output file.\n";
        return 1;
    }

    for (const auto& buffer : results) {
        output_file.write(buffer.data(), buffer.size());
    }
    output_file.close();

    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double, std::milli> elapsed_time = end_time - start_time;

    std::cout << "\nFile read and assembly completed successfully.\n";
    std::cout << "Result saved to file: " << output_filepath << "\n";
    std::cout << "Time elapsed: " << elapsed_time.count() << " ms\n";

    return 0;
}

