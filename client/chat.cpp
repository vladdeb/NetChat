#include <iostream>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#include <fstream>
#include <thread>
#include <chrono>
#include <filesystem>
#include <conio.h>

#pragma comment(lib, "ws2_32.lib")

#define BUF_LEN 1024
#define NAME_LEN 64

bool sendFixed(SOCKET s, int total, const char* src);

bool receiveAll(SOCKET s, int total, const char *fileName) {
    std::ofstream F(fileName, std::ios::binary | std::ios::trunc);
    if(!F.is_open()) return false;
    int received = 0;
    char buf[BUF_LEN];
    while(received < total) {
        int retval = recv(s, buf, std::min(BUF_LEN, total - received), 0);
        if(retval <= 0) {
            F.close();
            return false;
        }
        F.write(buf, retval);
        received += retval;
    }
    return true;
}

bool recvFixed(SOCKET s, int total, char *dest) {
    int received = 0;
    while(received < total) {
        int retval = recv(s, dest + received, total - received, 0);
        if(retval <= 0) {
            return false;
        }
        received += retval;
    }
    return true;
}

bool sendAll(SOCKET s, int total, const char *fileName) {
    std::ifstream F(fileName, std::ios::binary | std::ios::in);
    if(!F.is_open()) return false;
    int sent = 0;
    char buf[BUF_LEN];
    while(sent < total) {
        int toSend = std::min(BUF_LEN, total - sent);
        F.read(buf, toSend);
        int readBytes = F.gcount();
        if(readBytes <= 0) {
            F.close();
            return false;
        }
        if(!sendFixed(s, readBytes, buf)) {
            F.close();
            return false;
        }
        sent += readBytes;
    }
    F.close();
    return true;
}

bool sendFixed(SOCKET s, int total, const char *src) {
    int sent = 0;
    while(sent < total) {
        int retval = send(s, src + sent, total - sent, 0);
        if(retval <= 0) {
            return false;
        }
        sent += retval;
    }
    return true;
}


bool listenThread(SOCKET s, int timeout_ms) {
    int retval;
    int messages = 0;
    fd_set readfds;

    for(;;) {
        FD_ZERO(&readfds);
        FD_SET(s, &readfds);
        TIMEVAL tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        retval = select(0, &readfds, NULL, NULL, &tv);
        if(retval == SOCKET_ERROR) {
            return false;
        }
        if(retval == 0) {
            break;
        }
        messages++;
        char name[NAME_LEN + 1] = {0};
        unsigned long len;
        char mode;
        if(!recvFixed(s, NAME_LEN, name)) {
            return false;
        }
        if(!recvFixed(s, sizeof(long), (char*)&len)) {
            return false;
        }
        len = ntohl(len);
        if(!recvFixed(s, 1, &mode)){
            return false;
        }        
        if(mode == 'f') {
            std::time_t now_c = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            struct tm parts;
            localtime_s(&parts, &now_c); 
            char timeBuf[64];
            std::strftime(timeBuf, sizeof(timeBuf), "%d-%m-%Y_%H-%M-%S", &parts);
            std::string time = std::string(timeBuf) + ".bin";
            if(!receiveAll(s, len, time.c_str())){
                return false;
            }
            std::cout << "\n>>Received file from: " << name << '\n';
        }
        if(mode == 'm') {
            char *buf = (char*)malloc(len + 1);
            if(!recvFixed(s, len, buf)) {
                free(buf);
                return false;
            }
            buf[len] = '\0';
            std::cout << "Message from " << name << ": " << buf << '\n';
            free(buf);
        }   
        
        std::cout << "---\n";
    }
    if(messages == 0) {
        std::cout << "No messages received\n";
    }
    else {
        std::cout << messages << " messages in total\n";
    }
    return true;
}

bool sendUserRecv(SOCKET s) {
    std::string UsersRecv(NAME_LEN, 255);
    return sendFixed(s, NAME_LEN, UsersRecv.c_str());
}

bool sendFile(SOCKET s) {
    std::cout << "Input receiver name: ";
    char receiverName[NAME_LEN];
    std::cin >> receiverName;

    std::cout << "Input file name: ";
    std::string fileName;
    std::cin >> fileName;

    int total;
    try {
        total = std::filesystem::file_size(fileName);
    }
    catch (std::filesystem::filesystem_error& e) {
        std::cerr << "Reading file " << fileName << " failed: " << e.what() << '\n';
        return true;
    }
    int netTotal = htonl(total);
    if(!sendFixed(s, NAME_LEN, receiverName)) {
        return false;
    }
    if(!sendFixed(s, 4, (char*)&netTotal)) {
        return false;
    }
    char mode = 'f';
    if(!sendFixed(s, 1, &mode)) {
        return false;
    }
    if(!sendAll(s, total, fileName.c_str())) {
        return false;
    }
    return true;
}

bool sendMessage(SOCKET s) {
    std::cout << "Input receiver name: ";
    char receiverName[NAME_LEN];
    std::cin >> receiverName;

    std::cout << "Input message: ";
    std::string msg;
    std::cin.ignore();
    std::getline(std::cin, msg);

    int total = msg.size();
    int netTotal = htonl(total);
    if(!sendFixed(s, NAME_LEN, receiverName)) {
        return false;
    }
    if(!sendFixed(s, 4, (char*)&netTotal)) {
        return false;
    }
    char mode = 'm';
    if(!sendFixed(s, 1, &mode)) {
        return false;
    }
    if(!sendFixed(s, total, msg.c_str())) {
        return false;
    }
    return true;
}


int main() {
    WSADATA wsaData;
    int retval;
    if((retval = WSAStartup(MAKEWORD(2, 2), &wsaData)) != 0) {
        std::cerr << "WSAStartup failed with error: " << retval;
        return 1;
    }
    
    struct addrinfo hints;
    ZeroMemory(&hints, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    SOCKET clientSocket = INVALID_SOCKET;
    clientSocket = socket(hints.ai_family, hints.ai_socktype, hints.ai_protocol);
    std::string ip_s;
    int ip, port;
    sockaddr_in addr;
    do {
        std::cout << "Input server IP: ";
        std::cin >> ip_s;
        if(inet_pton(AF_INET, ip_s.c_str(), &ip) != 1) {
            std::cerr << "Invalid ip\n";
            continue;
        }
        std::cout << "Input server port: ";
        std::cin >> port;
        addr.sin_addr.S_un.S_addr = ip;
        addr.sin_family = hints.ai_family;
        addr.sin_port = htons(port);
    
        retval = connect(clientSocket, (sockaddr*)&addr, sizeof(addr));
        if(retval != 0) {
            std::cerr << "Connection failed, try change port or ip\n";
            continue;
        }
        break;
    } while(true);
    bool accepted = 0;
    while(!accepted) {
        std::string clientName;
        std::cout << "Input Your name: ";
        std::cin >> clientName;
        while(clientName.size() < NAME_LEN) {
            clientName += '\0';
        }
        if(!sendFixed(clientSocket, NAME_LEN, clientName.c_str())) {
            std::cerr << "Connection failed\n";
            return 1;
        }
        bool used;
        if(!recvFixed(clientSocket, 1, (char*)&used)) {
            closesocket(clientSocket);
            return 1;
        }
        if(used) {
            std::cout << "This name is already taken\n";
        }
        else {
            accepted = 1;
        }
    }
    //std::thread listenTask(listenThread, clientSocket);
    bool running = true;
    while(running) {
        std::cout << "\n[1]-Get all users\n[2]-Send message\n[3]-Send file\n[4]-Receive\n[0]-Exit\n";

        std::string choice;
        std::cin >> choice;

        std::cout << "---\n";

        if (choice == "1") {
            if (!sendUserRecv(clientSocket)) running = false;
        } else if (choice == "2") {
            if (!sendMessage(clientSocket)) running = false;
        } else if (choice == "3") {
            if (!sendFile(clientSocket)) running = false;
        } else if (choice == "4") {
            if (!listenThread(clientSocket, 0)) running = false;
        } else if (choice == "0") {
            running = false;
        }
    }

    closesocket(clientSocket);
    return 0;
}