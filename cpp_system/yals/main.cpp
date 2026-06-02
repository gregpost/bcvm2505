// file: main_230.cpp
#include <arpa/inet.h>
#include <cstdint>
#include <cstring>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
#include <poll.h>
#include <getopt.h>
#include <chrono>

#define BUFFER_SIZE 65536
#define REQUEST_SIZE 152
#define RESPONSE_SIZE 8192
#define LOCAL_PORT 101
#define SEND_PORT 201

static volatile sig_atomic_t running = 1;
static bool verbose = true;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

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
} __attribute__((packed));

struct ResponsePacket {
    uint8_t data[RESPONSE_SIZE];
} __attribute__((packed));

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

int main(int argc, char* argv[]) {
    static struct option long_options[] = {
        {"quiet", no_argument, 0, 'q'},
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0}
    };
    
    int opt;
    while ((opt = getopt_long(argc, argv, "qh", long_options, nullptr)) != -1) {
        switch (opt) {
            case 'q':
                verbose = false;
                break;
            case 'h':
                print_help(argv[0]);
                return 0;
            default:
                print_help(argv[0]);
                return 1;
        }
    }
    
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    int recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) {
        std::cerr << "recv socket() failed" << std::endl;
        return 1;
    }
    
    int bufsize = 2 * 1024 * 1024;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
    setsockopt(recv_sock, SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
    
    struct sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(recv_sock, (struct sockaddr*)&local_addr, sizeof(local_addr)) < 0) {
        std::cerr << "bind() failed on port " << LOCAL_PORT << std::endl;
        close(recv_sock);
        return 1;
    }
    
    int send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        std::cerr << "send socket() failed" << std::endl;
        close(recv_sock);
        return 1;
    }
    
    struct sockaddr_in send_addr{};
    send_addr.sin_family = AF_INET;
    send_addr.sin_port = htons(SEND_PORT);
    send_addr.sin_addr.s_addr = INADDR_ANY;
    
    bind(send_sock, (struct sockaddr*)&send_addr, sizeof(send_addr));
    
    if (verbose) {
        std::cout << "Simulating 230 host (YALS)" << std::endl;
        std::cout << "Listening for 152-byte requests on port " << LOCAL_PORT << std::endl;
        std::cout << "Sending 8192-byte responses from port " << SEND_PORT << std::endl;
    }
    
    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr{};
    socklen_t from_len = sizeof(from_addr);
    
    struct pollfd fds[1];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    
    uint64_t packet_count = 0;
    auto last_log_time = std::chrono::steady_clock::now();
    
    while (running) {
        int ret = poll(fds, 1, 1);
        
        if (ret < 0) continue;
        if (ret == 0) continue;
        
        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            if (recvd != REQUEST_SIZE) {
                if (verbose) {
                    std::cout << "Received packet with unexpected size: " << recvd 
                              << " (expected " << REQUEST_SIZE << ")" << std::endl;
                }
                continue;
            }
            
            packet_count++;
            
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
            
            ssize_t sent = sendto(send_sock, &response_pkt, sizeof(response_pkt), 0,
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
    }
    
    close(recv_sock);
    close(send_sock);
    
    if (verbose) {
        std::cout << "Stopped. Total packets processed: " << packet_count << std::endl;
    }
    
    return 0;
}