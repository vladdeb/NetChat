#include <iostream>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#include <map>
#include <fstream>
#include <algorithm>

#pragma comment(lib, "ws2_32.lib")

#define BUF_LEN 1024
#define NAME_LEN 64

bool sendFixed(SOCKET s, int total, const char* src);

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

bool sendUsers(SOCKET s, std::map<SOCKET, std::string> list) {
    char srcName[NAME_LEN] = "Server";
    std::string msg = "\n";
    char mode = 'm';
    int cnt = 1;
    for(auto [_, name]: list) {
        msg += "[" + std::to_string(cnt++) + "]" + name + "\n";
    }
    unsigned long netLen = htonl(msg.size());
    if(!sendFixed(s, NAME_LEN, srcName)) {
        return false;
    }
    if(!sendFixed(s, 4, (char*)&netLen)) {
        return false;
    }
    if(!sendFixed(s, 1, &mode)) {
        return false;
    }
    if(!sendFixed(s, msg.size(), msg.c_str())) {
        return false;
    }
    return true;
}

bool discardData(SOCKET s, int total) {
    char buf[BUF_LEN];
    int discarded = 0;
    while (discarded < total) {
        int remain = total - discarded;
        int toRead = std::min(BUF_LEN, remain);
        if (recv(s, buf, toRead, 0) <= 0) return false;
        discarded += toRead;
    }
    return true;
}

//0 - good; 1 - src error; 2 - dest error;
int retranslateAll(SOCKET src, SOCKET dest, int total) {
    char buf[BUF_LEN];
    int retranslated = 0;
    while(retranslated < total) {
        int remain = total - retranslated;
        int toRetranslate = std::min(BUF_LEN, remain);
        if(!recvFixed(src, toRetranslate, buf)) {
            return 1;
        }
        if(!sendFixed(dest, toRetranslate, buf)) {
            return 2;
        }
        retranslated += toRetranslate;
    }
    return 0;
}

int main() {
    std::string UsersReq(NAME_LEN, (char)255);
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

    SOCKET sock = INVALID_SOCKET;

    sockaddr_in servAddr;
    servAddr.sin_addr.S_un.S_addr = INADDR_ANY;
    servAddr.sin_family = hints.ai_family;

    sock = socket(hints.ai_family, hints.ai_socktype, hints.ai_protocol);
    if(INVALID_SOCKET == sock) {
        std::cerr << "socket failed with error: " << WSAGetLastError() << '\n';
        WSACleanup();
        return 1;
    }

    do {
        int port;
        std::cout << "Server port: ";
        std:: cin >> port;
        servAddr.sin_port = htons(port);
        retval = bind(sock, (sockaddr*)&servAddr, sizeof(servAddr));
        if(retval == SOCKET_ERROR) {
            std::cout << "Binding error, try use other port\n";
        }
    } while(retval == SOCKET_ERROR);
    
    listen(sock, SOMAXCONN);
    std::cout << "Server is listening...\n";

    std::map<SOCKET, std::string> clientSockets = {};
    fd_set readfds;

    int nUsers = 0;

    FD_ZERO(&readfds);

    for(;;) {
        FD_ZERO(&readfds);
        FD_SET(sock, &readfds);

        for (auto [s, _] : clientSockets) {
            FD_SET(s, &readfds);
        }

        TIMEVAL timeout = {1, 0};
        int retval = select(0, &readfds, NULL, NULL, &timeout);
        if(retval == SOCKET_ERROR) {
            std::cerr << "Error: " << WSAGetLastError() << '\n';
            break;
        }
        if(retval == 0) {
            continue;
        }
        if(FD_ISSET(sock, &readfds)) {
            sockaddr_in clientAddr;
            int addrLen = sizeof(clientAddr);
            SOCKET newSocket = accept(sock, (sockaddr*)&clientAddr, &addrLen);
            if(newSocket != SOCKET_ERROR) {
                clientSockets[newSocket] = "";
                std::cout << "New client connected from "
                          << inet_ntoa(clientAddr.sin_addr) << "\n";
            }
        }

        for(auto it = clientSockets.begin(); it != clientSockets.end(); ) {
            SOCKET s = it->first;
            if(FD_ISSET(s, &readfds)) {
                if(it->second == "") {
                    char name[NAME_LEN + 1] = {0};
                    if(!recvFixed(s, NAME_LEN, name)) {
                        it = clientSockets.erase(it);
                        closesocket(s);
                        continue;
                    }
                    bool used = (name == "Server");
                    for(auto [_, name1]: clientSockets) {
                        if(name1 == name) {
                            used = 1;
                            break;
                        }
                    }
                    if(!sendFixed(s, 1, (char*)&used)) {
                        it = clientSockets.erase(it);
                        closesocket(s);
                        continue;
                    }
                    if(!used) {    
                        it->second = name;
                        std::cout << "User registered: " << name << "\n";
                    }
                    else {
                        std::cout << "Name " << name << " is taken\n";
                    }
                }
                else {
                    char destName[NAME_LEN + 1] = {0};
                    if(!recvFixed(s, NAME_LEN, destName)) {
                        it = clientSockets.erase(it);
                        closesocket(s);
                        continue;
                    }
                    if(UsersReq == destName) {
                        std::cout << "Received user request\n";
                        if(!sendUsers(s, clientSockets)) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                            continue;
                        }
                        std::cout << "Users list sent\n";
                        it++;
                        continue;
                    }
                    std::cout << "Destination name: " << destName << '\n';
                    unsigned long netLen;
                    if(!recvFixed(s, 4, (char*)&netLen)) {
                        it = clientSockets.erase(it);
                        closesocket(s);
                        continue;
                    }
                    unsigned long len = ntohl(netLen);
                    char srcName[NAME_LEN + 1] = {0};
                    strncpy(srcName, it->second.c_str(), NAME_LEN);
                    SOCKET destSock = INVALID_SOCKET;
                    auto it1 = clientSockets.end();
                    for(it1 = clientSockets.begin(); it1 != clientSockets.end(); ++it1) {
                        if(it1->second == destName) {
                            destSock = it1->first;
                            break;
                        }
                    }
                    std::cout << "Message length: " << len << '\n';
                    if (destSock == INVALID_SOCKET) {
                        discardData(s, len + 1);
                        char srcName[NAME_LEN] = "Server";
                        std::string msg = "Destination user " + std::string(destName) + " not found.\n";
                        char mode = 'm';
                        std::cout << msg;
                        netLen = htonl(msg.size());
                        if(!sendFixed(s, NAME_LEN, srcName)) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                            continue;
                        }
                        if(!sendFixed(s, 4, (char*)&netLen)) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                            continue;
                        }
                        if(!sendFixed(s, 1, &mode)) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                            continue;
                        }
                        if(!sendFixed(s, msg.size(), msg.c_str())) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                            continue;
                        }
                    }
                    else {
                        if (!sendFixed(destSock, NAME_LEN, srcName) ||
                                !sendFixed(destSock, 4, (char*)&netLen)) 
                        {
                            std::cout << "Failed to relay to " << destName << ". Closing that socket.\n";
                            closesocket(destSock);
                            if(it == it1)
                                it = clientSockets.erase(it1); 
                            else {
                                clientSockets.erase(it1);
                            }
                        }
                        retval = retranslateAll(s, destSock, len + 1);
                        if(retval == 1) {
                            it = clientSockets.erase(it);
                            closesocket(s);
                        }
                        if(retval == 2) {
                            std::cout << "Failed to relay to " << destName << ". Closing that socket.\n";
                            closesocket(destSock);
                            if(it == it1)
                                it = clientSockets.erase(it1); 
                            else {
                                clientSockets.erase(it1);
                            }
                        }
                    }
                }
            }   
            it++;
        }
    }

    for(auto [s, _]: clientSockets) {
        closesocket(s);
    }
    closesocket(sock);
    WSACleanup();
    return 0;
}