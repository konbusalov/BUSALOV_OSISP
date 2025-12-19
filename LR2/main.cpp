#include <iostream>
#include <windows.h>
#include <string>
#include <cstring>

// --- 1. Определение структур данных ---
// [cite: 35]

// "Метаданные" - описание структуры базы
// Эта структура будет в самом начале файла.
struct FileHeader
{
    char signature[4]; // "MYDB"
    int version;
    int recordCapacity; // Макс. кол-во записей в файле
    int recordCount;    // Текущий "верхний" индекс (для простоты)
};

// Структура для одной записи
struct StudentRecord
{
    int id;
    char name[80];
    float averageGrade;
    bool isDeleted; // Флаг для "мягкого" удаления ("дырка")
};

// --- Константы ---
const char *FILENAME = "students.db";
const int INITIAL_CAPACITY = 100; // Начальная емкость базы

/**
 * @brief Вспомогательный класс для управления БД.
 * Автоматически открывает и закрывает все дескрипторы (RAII).
 */
class DatabaseManager
{
private:
    HANDLE hFile;
    HANDLE hFileMapping;
    void *pBaseAddress; // Указатель на начало отображенного файла

    // Указатели на конкретные части отображенной памяти
    FileHeader *pHeader;
    StudentRecord *pRecords;

    /**
     * @brief Инициализирует новый файл, если он только что создан.
     */
    void InitializeNewFile()
    {
        std::cout << "Creating new database file: " << FILENAME << std::endl;

        // 1. Устанавливаем заголовок (Метаданные)
        pHeader->signature[0] = 'M';
        pHeader->signature[1] = 'Y';
        pHeader->signature[2] = 'D';
        pHeader->signature[3] = 'B';
        pHeader->version = 1;
        pHeader->recordCapacity = INITIAL_CAPACITY;
        pHeader->recordCount = 0;

        // 2. Инициализируем все записи как "удаленные" (пустые)
        for (int i = 0; i < pHeader->recordCapacity; ++i)
        {
            pRecords[i].isDeleted = true;
        }
    }

public:
    /**
     * @brief Конструктор: открывает/создает файл и отображает его в память.
     */
    DatabaseManager(const char *filename)
        : hFile(INVALID_HANDLE_VALUE),
          hFileMapping(NULL),
          pBaseAddress(NULL),
          pHeader(NULL),
          pRecords(NULL)
    {
        bool isNewFile = false;

        // 1. Открыть/создать файл на диске
        hFile = CreateFileA(
            filename,
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ,
            NULL,
            OPEN_ALWAYS, // Открыть, если есть; создать, если нет
            FILE_ATTRIBUTE_NORMAL,
            NULL);

        if (hFile == INVALID_HANDLE_VALUE)
        {
            throw std::runtime_error("Error: CreateFile failed.");
        }

        // Проверяем, новый ли это файл
        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            isNewFile = false;
        }
        else
        {
            isNewFile = true;
        }

        // 2. Установить размер файла (решение вопроса о "расширении")
        // Мы сразу выделяем место под заголовок + 100 записей
        DWORD fileSize = sizeof(FileHeader) + INITIAL_CAPACITY * sizeof(StudentRecord);

        // Если это новый файл, его нужно "расширить"
        if (isNewFile)
        {
            LARGE_INTEGER liSize;
            liSize.QuadPart = fileSize;
            if (!SetFilePointerEx(hFile, liSize, NULL, FILE_BEGIN) || !SetEndOfFile(hFile))
            {
                CloseHandle(hFile);
                throw std::runtime_error("Error: Failed to set file size.");
            }
        }
        // (Для существующего файла мы *предполагаем*, что размер правильный)

        // 3. Создать объект "отображение файла" [cite: 12]
        hFileMapping = CreateFileMappingA(
            hFile,
            NULL,
            PAGE_READWRITE, // Доступ на чтение-запись
            0,
            fileSize, // Размер = наш расчетный размер
            NULL      // Имя (не нужно)
        );

        if (hFileMapping == NULL)
        {
            CloseHandle(hFile);
            throw std::runtime_error("Error: CreateFileMapping failed.");
        }

        // 4. Получить указатель на память, куда отображен файл [cite: 12]
        pBaseAddress = MapViewOfFile(
            hFileMapping,
            FILE_MAP_ALL_ACCESS, // Доступ на чтение-запись
            0, 0,
            fileSize);

        if (pBaseAddress == NULL)
        {
            CloseHandle(hFileMapping);
            CloseHandle(hFile);
            throw std::runtime_error("Error: MapViewOfFile failed.");
        }

        // 5. "Разметить" память: установить указатели на структуры
        pHeader = (FileHeader *)pBaseAddress;
        pRecords = (StudentRecord *)((char *)pBaseAddress + sizeof(FileHeader));

        // 6. Если файл новый, инициализировать его
        if (isNewFile)
        {
            InitializeNewFile();
        }
        // Проверка "старого" файла
        else if (pHeader->signature[0] != 'M' || pHeader->signature[1] != 'Y')
        {
            CloseHandle(hFileMapping);
            CloseHandle(hFile);
            throw std::runtime_error("Error: Not a valid MYDB file.");
        }
    }

    /**
     * @brief Деструктор: очищает все ресурсы.
     */
    ~DatabaseManager()
    {
        std::cout << "\n--- Shutting down database ---" << std::endl;
        if (pBaseAddress)
        {
            UnmapViewOfFile(pBaseAddress);
            std::cout << "Unmapped view of file." << std::endl;
        }
        if (hFileMapping)
        {
            CloseHandle(hFileMapping);
            std::cout << "Closed file mapping handle." << std::endl;
        }
        if (hFile != INVALID_HANDLE_VALUE)
        {
            CloseHandle(hFile);
            std::cout << "Closed file handle." << std::endl;
        }
    }

    // --- 2. Примитивы доступа к данным ---
    // [cite: 36]

    /**
     * @brief Добавляет новую запись в БД.
     * Использует "дырки" от удаленных записей.
     */
    void AddRecord(int id, const char *name, float grade)
    {
        int indexToAdd = -1;

        // Сначала ищем "дырку"
        for (int i = 0; i < pHeader->recordCount; ++i)
        {
            if (pRecords[i].isDeleted)
            {
                indexToAdd = i;
                break;
            }
        }

        // Если дырку не нашли, добавляем в конец
        if (indexToAdd == -1)
        {
            if (pHeader->recordCount < pHeader->recordCapacity)
            {
                indexToAdd = pHeader->recordCount;
                pHeader->recordCount++; // Увеличиваем "верхний" индекс
            }
            else
            {
                std::cout << "Error: Database is full. Cannot add record." << std::endl;
                // Здесь должна быть логика "расширения базы", которая
                // требует Unmap, Close, Resize, Remap...
                return;
            }
        }

        // Заполняем данные прямо в отображенной памяти
        pRecords[indexToAdd].id = id;
        strcpy(pRecords[indexToAdd].name, name);
        pRecords[indexToAdd].averageGrade = grade;
        pRecords[indexToAdd].isDeleted = false;

        std::cout << "Added record for: " << name << std::endl;
    }

    /**
     * @brief "Удаляет" запись, помечая ее флагом.
     */
    void DeleteRecord(int id)
    {
        for (int i = 0; i < pHeader->recordCount; ++i)
        {
            if (pRecords[i].id == id && !pRecords[i].isDeleted)
            {
                pRecords[i].isDeleted = true; // Создаем "дырку"
                std::cout << "Deleted record for: " << pRecords[i].name << std::endl;
                return;
            }
        }
        std::cout << "Error: Record with ID " << id << " not found." << std::endl;
    }

    /**
     * @brief Печатает все АКТИВНЫЕ записи.
     */
    void PrintAllRecords()
    {
        std::cout << "\n--- Current Database Records ---" << std::endl;
        std::cout << "Total Active/Deleted: " << pHeader->recordCount << "/" << pHeader->recordCapacity << std::endl;

        int activeCount = 0;
        for (int i = 0; i < pHeader->recordCount; ++i)
        {
            if (!pRecords[i].isDeleted)
            {
                std::cout << "  [" << i << "] ID: " << pRecords[i].id
                          << ", Name: " << pRecords[i].name
                          << ", Grade: " << pRecords[i].averageGrade << std::endl;
                activeCount++;
            }
        }
        if (activeCount == 0)
        {
            std::cout << "  No active records found." << std::endl;
        }
        std::cout << "----------------------------------" << std::endl;
    }
};

// --- 3. Точка входа ---
int main()
{
    try
    {
        // Объект db создается на стеке.
        // Конструктор все откроет и отобразит.
        DatabaseManager db(FILENAME);

        db.PrintAllRecords();

        // Добавляем записи
        db.AddRecord(101, "Ivan Ivanov", 4.5f);
        db.AddRecord(102, "Petr Petrov", 3.2f);
        db.AddRecord(103, "Anna Sidorova", 5.0f);

        db.PrintAllRecords();

        // Удаляем запись
        db.DeleteRecord(102); // Создаем "дырку"

        db.PrintAllRecords();

        // Добавляем новую запись. Она должна занять "дырку" (индекс 1)
        db.AddRecord(104, "Maria Kuznetsova", 4.8f);

        db.PrintAllRecords();
    }
    catch (const std::exception &e)
    {
        std::cerr << "FATAL ERROR: " << e.what() << std::endl;
        return 1;
    }

    // Деструктор DatabaseManager автоматически вызовется здесь,
    // корректно закрыв все дескрипторы и сохранив данные на диск.
    return 0;
}