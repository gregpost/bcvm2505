// file: main_230.cpp
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>    // socket, bind, sendto, recvfrom, sockaddr_in, htons, htonl, ntohl, inet_ntop
#include <ws2tcpip.h>    // INET_ADDRSTRLEN
#include <cstdint>       // uint8_t, uint16_t, uint32_t, int16_t, uint64_t
#include <cstring>       // memset, memcpy
#include <csignal>       // signal, SIGINT, SIGTERM, sig_atomic_t
#include <iostream>      // cout, cerr, endl
#include <chrono>        // steady_clock, duration

#pragma comment(lib, "ws2_32.lib")

#define BUFFER_SIZE 65536
#define REQUEST_SIZE 152
#define RESPONSE_SIZE 1432
#define LOCAL_PORT 101
#define SEND_PORT 200
#define YALS_VERSION "1.0.0"

static volatile sig_atomic_t running = 1;
static bool verbose = true;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

#pragma pack(push, 1)
struct YVToYLSPacket {
    uint8_t  yls_index;
    uint8_t  command;
    uint32_t counter;
    uint8_t  yps_mask_BKHO_A;
    uint8_t  yps_mask[12];
    int16_t  ykp_angel[12][2];
    uint8_t  yaz_data[12];
    uint32_t trigger_number;
    uint8_t  reserv[69];
};
#pragma pack(pop)

#pragma pack(push, 1)
struct ResponsePacket {
    uint8_t data[RESPONSE_SIZE];
};
#pragma pack(pop)

void fill_response_packet(ResponsePacket& pkt, uint32_t tact) {
    std::memset(&pkt, 0, sizeof(pkt));
    uint32_t tact_net = htonl(tact);
    std::memcpy(pkt.data + 0, &tact_net, 4);
    std::memcpy(pkt.data + 59, &tact_net, 4);
    std::memcpy(pkt.data + 189, &tact_net, 4);
    std::memcpy(pkt.data + 381, &tact_net, 4);
}

void print_help(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [OPTIONS]\n"
              << "Options:\n"
              << "  -q, --quiet     Disable logging (minimal output)\n"
              << "  -h, --help      Show this help\n"
              << "\nDefault: listening on port " << LOCAL_PORT 
              << ", sending responses from port " << SEND_PORT << std::endl;
}

bool parse_args(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            verbose = false;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_help(argv[0]);
            return false;
        }
    }
    return true;
}

int main(int argc, char* argv[]) {
    if (!parse_args(argc, argv)) {
        return 0;
    }
    
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed" << std::endl;
        return 1;
    }
    
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    SOCKET recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock == INVALID_SOCKET) {
        std::cerr << "recv socket() failed" << std::endl;
        WSACleanup();
        return 1;
    }
    
    int bufsize = 2 * 1024 * 1024;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, (char*)&bufsize, sizeof(bufsize));
    setsockopt(recv_sock, SOL_SOCKET, SO_SNDBUF, (char*)&bufsize, sizeof(bufsize));
    
    struct sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(recv_sock, (struct sockaddr*)&local_addr, sizeof(local_addr)) == SOCKET_ERROR) {
        std::cerr << "bind() failed on port " << LOCAL_PORT << std::endl;
        closesocket(recv_sock);
        WSACleanup();
        return 1;
    }
    
    SOCKET send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock == INVALID_SOCKET) {
        std::cerr << "send socket() failed" << std::endl;
        closesocket(recv_sock);
        WSACleanup();
        return 1;
    }
    
    struct sockaddr_in send_addr{};
    send_addr.sin_family = AF_INET;
    send_addr.sin_port = htons(SEND_PORT);
    send_addr.sin_addr.s_addr = INADDR_ANY;
    
    bind(send_sock, (struct sockaddr*)&send_addr, sizeof(send_addr));
    
    if (verbose) {
        std::cout << "Simulating 230 host (YALS) v" << YALS_VERSION << std::endl;
        std::cout << "Listening for 152-byte requests on port " << LOCAL_PORT << std::endl;
        std::cout << "Sending " << RESPONSE_SIZE << "-byte responses from port " << SEND_PORT << std::endl;
    }
    
    u_long nonblock = 1;
    ioctlsocket(recv_sock, FIONBIO, &nonblock);
    
    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr{};
    int from_len = sizeof(from_addr);
    
    uint64_t packet_count = 0;
    auto last_log_time = std::chrono::steady_clock::now();
    
    while (running) {
        int recvd = recvfrom(recv_sock, (char*)buffer, sizeof(buffer), 0,
                              (struct sockaddr*)&from_addr, &from_len);
        if (recvd == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK) {
                Sleep(1);
                continue;
            }
            continue;
        }
        
        if (recvd != REQUEST_SIZE) {
            if (verbose) {
                std::cout << "Received packet with unexpected size: " << recvd 
                          << " (expected " << REQUEST_SIZE << ")" << std::endl;
            }
            continue;
        }
        
        packet_count++;
        
        if (recvd >= 8 && buffer[0] == 8) {
            std::cout << "Byte 7: " << (int)buffer[7] << std::endl;
        }
        
        uint32_t tact = 0;
        if (recvd >= 4) {
            tact = ntohl(*(uint32_t*)buffer);
        }
        
        if (verbose) {
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            std::cout << "Request from " << from_ip << ":" << ntohs(from_addr.sin_port)
                      << ", tact=" << tact << " (0x" << std::hex << tact << std::dec << ")"
                      << ", total=" << packet_count << std::endl;
        }
        
        ResponsePacket response_pkt;
        fill_response_packet(response_pkt, tact);
        
        struct sockaddr_in target_addr = from_addr;
        target_addr.sin_port = htons(SEND_PORT);
        
        int sent = sendto(send_sock, (char*)&response_pkt, sizeof(response_pkt), 0,
                           (struct sockaddr*)&target_addr, sizeof(target_addr));
        
        if (verbose && sent != RESPONSE_SIZE) {
            std::cerr << "Send failed, sent=" << sent << std::endl;
        } else if (verbose) {
            std::cout << "Response sent, size=" << RESPONSE_SIZE << std::endl;
        }
        
        if (!verbose) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration<double>(now - last_log_time).count();
            if (elapsed >= 1.0) {
                std::cout << "Packets/sec: " << packet_count << std::endl;
                packet_count = 0;
                last_log_time = now;
            }
        }
    }
    
    closesocket(recv_sock);
    closesocket(send_sock);
    WSACleanup();
    
    if (verbose) {
        std::cout << "Stopped. Total packets processed: " << packet_count << std::endl;
    }
    
    return 0;
}