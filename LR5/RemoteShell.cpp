#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <cstdio>
#include <memory>
#include <array>

// Для MinGW необходимо явно указать линковку библиотеки Winsock
// При компиляции: g++ -o RemoteShell.exe RemoteShell.cpp -lws2_32

#pragma comment(lib, "Ws2_32.lib")

const int BUFFER_SIZE = 4096;

// --- Протокол прикладного уровня ---
// Формат сообщения: [4 байта: длина сообщения N] + [N байт: данные]
// Это позволяет клиенту знать, сколько байт читать, и не зависать в recv.

bool SendMessagePacket(SOCKET sock, const std::string &data)
{
    // 1. Отправляем длину (в сетевом порядке байт - big endian)
    uint32_t len = static_cast<uint32_t>(data.size());
    uint32_t netLen = htonl(len);

    int sent = send(sock, (char *)&netLen, sizeof(netLen), 0);
    if (sent == SOCKET_ERROR)
        return false;

    // 2. Отправляем данные
    if (len > 0)
    {
        sent = send(sock, data.c_str(), len, 0);
        if (sent == SOCKET_ERROR)
            return false;
    }
    return true;
}

bool ReceiveMessagePacket(SOCKET sock, std::string &outData)
{
    // 1. Читаем длину
    uint32_t netLen = 0;
    int received = recv(sock, (char *)&netLen, sizeof(netLen), 0);
    if (received <= 0)
        return false; // Соединение закрыто или ошибка

    uint32_t len = ntohl(netLen);

    // 2. Читаем данные
    outData.resize(len);
    if (len > 0)
    {
        uint32_t totalRead = 0;
        while (totalRead < len)
        {
            int r = recv(sock, &outData[totalRead], len - totalRead, 0);
            if (r <= 0)
                return false;
            totalRead += r;
        }
    }
    else
    {
        outData.clear();
    }
    return true;
}

// --- Функционал Агента (Сервера) ---

// Выполнение команды и захват вывода
std::string ExecuteCommand(const std::string &cmd)
{
    std::string result;
    // Добавляем 2>&1, чтобы перехватить и ошибки (stderr)
    std::string fullCmd = cmd + " 2>&1";

    // Используем _popen для открытия процесса с пайпом
    FILE *pipe = _popen(fullCmd.c_str(), "r");
    if (!pipe)
        return "Error: Failed to execute command.";

    std::array<char, 128> buffer;
    while (fgets(buffer.data(), buffer.size(), pipe) != NULL)
    {
        result += buffer.data();
    }

    int returnCode = _pclose(pipe);
    if (result.empty())
    {
        result = "(Command executed successfully, no output)\n";
    }
    return result;
}

void RunServer(int port)
{
    std::cout << "=== REMOTE SHELL AGENT (SERVER) ===\n";
    std::cout << "Port: " << port << "\n";

    // 1. Инициализация Winsock
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        std::cerr << "WSAStartup failed.\n";
        return;
    }

    // 2. Создание сокета
    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET)
    {
        std::cerr << "Socket creation failed.\n";
        WSACleanup();
        return;
    }

    // 3. Биндинг (привязка к адресу и порту)
    sockaddr_in serverAddr;
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = INADDR_ANY; // Слушаем все интерфейсы
    serverAddr.sin_port = htons(port);

    if (bind(listenSock, (sockaddr *)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR)
    {
        std::cerr << "Bind failed. Port might be in use.\n";
        closesocket(listenSock);
        WSACleanup();
        return;
    }

    // 4. Прослушивание
    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR)
    {
        std::cerr << "Listen failed.\n";
        return;
    }

    std::cout << "Waiting for connection...\n";

    // 5. Прием подключения (Accept)
    SOCKET clientSock = accept(listenSock, NULL, NULL);
    if (clientSock == INVALID_SOCKET)
    {
        std::cerr << "Accept failed.\n";
        return;
    }

    std::cout << "[Client Connected]\n";
    closesocket(listenSock); // Больше не слушаем, работаем с одним клиентом (упрощение)

    // 6. Цикл обработки команд
    std::string command;
    while (ReceiveMessagePacket(clientSock, command))
    {
        if (command == "exit")
        {
            std::cout << "[Client requested exit]\n";
            break;
        }

        std::cout << "Executing: " << command << "\n";
        std::string output = ExecuteCommand(command);

        if (!SendMessagePacket(clientSock, output))
        {
            std::cerr << "Failed to send response.\n";
            break;
        }
    }

    std::cout << "Connection closed.\n";
    closesocket(clientSock);
    WSACleanup();
}

// --- Функционал Менеджера (Клиента) ---

void RunClient(const std::string &ip, int port)
{
    std::cout << "=== REMOTE SHELL MANAGER (CLIENT) ===\n";
    std::cout << "Connecting to " << ip << ":" << port << "...\n";

    // 1. Инициализация Winsock
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
        return;

    // 2. Создание сокета
    SOCKET connectSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connectSock == INVALID_SOCKET)
    {
        std::cerr << "Socket error.\n";
        return;
    }

    // 3. Подключение (Connect)
    sockaddr_in clientService;
    clientService.sin_family = AF_INET;
    clientService.sin_addr.s_addr = inet_addr(ip.c_str());
    clientService.sin_port = htons(port);

    if (connect(connectSock, (SOCKADDR *)&clientService, sizeof(clientService)) == SOCKET_ERROR)
    {
        std::cerr << "Connection failed. Is the agent running?\n";
        WSACleanup();
        return;
    }

    std::cout << "[Connected to Agent]\n";
    std::cout << "Type 'exit' to disconnect.\n\n";

    // 4. Цикл ввода команд
    std::string cmd;
    while (true)
    {
        std::cout << "RemoteShell> ";
        std::getline(std::cin, cmd);

        if (cmd.empty())
            continue;

        if (!SendMessagePacket(connectSock, cmd))
        {
            std::cerr << "Connection lost.\n";
            break;
        }

        if (cmd == "exit")
            break;

        std::string response;
        if (!ReceiveMessagePacket(connectSock, response))
        {
            std::cerr << "Failed to receive response.\n";
            break;
        }

        std::cout << response << "\n";
    }

    closesocket(connectSock);
    WSACleanup();
}

int main(int argc, char *argv[])
{
    // Настройка кодировки консоли (для корректного вывода русского текста из cmd)
    SetConsoleOutputCP(1251);
    SetConsoleCP(1251);

    if (argc < 2)
    {
        std::cout << "Usage:\n";
        std::cout << "  Start Server: " << argv[0] << " server <port>\n";
        std::cout << "  Start Client: " << argv[0] << " client <ip> <port>\n";
        return 1;
    }

    std::string mode = argv[1];
    if (mode == "server" && argc == 3)
    {
        RunServer(std::stoi(argv[2]));
    }
    else if (mode == "client" && argc == 4)
    {
        RunClient(argv[2], std::stoi(argv[3]));
    }
    else
    {
        std::cerr << "Invalid arguments.\n";
    }

    return 0;
}