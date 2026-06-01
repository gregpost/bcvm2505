// file: main.cpp
#include <arpa/inet.h>
#include <cstdint>
#include <cstring>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
#include <poll.h>
#include <iomanip>
#include <string>

#define BUFFER_SIZE 65536
#define LOCAL_TRIGGER_PORT 100
#define LOCAL_SEND_PORT 200
#define REMOTE_TARGET_PORT 101
#define TARGET_IP "192.168.17.230"
#define TRIGGER_IP "192.168.17.240"

static volatile sig_atomic_t running = 1;
static bool enable_log = true;  // Флаг для управления логированием

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

struct YVToYLSPacket {
    uint8_t  yls_index;           // байт 0
    uint8_t  command;              // байт 1
    uint32_t counter;              // байты 2-5
    uint8_t  yps_mask_BKHO_A;     // байт 6
    uint8_t  yps_mask[12];        // байты 7-18
    int16_t  ykp_angel[12][2];    // байты 19-66
    uint8_t  yaz_data[12];        // байты 67-78
    uint32_t trigger_number;       // байты 79-82
    uint8_t  reserv[69];          // байты 83-151
} __attribute__((packed));

void fill_response_packet(YVToYLSPacket& pkt, uint32_t trigger_tact, uint8_t byte7_value) {
    std::memset(&pkt, 0, sizeof(pkt));
    pkt.yls_index = 0;
    pkt.command = 8;
    pkt.counter = htonl(trigger_tact);
    pkt.yps_mask_BKHO_A = 0xFF;
    
    // Устанавливаем 7-й байт (индекс 7, 8-й по счёту) в переданное значение
    pkt.yps_mask[0] = byte7_value;
    
    pkt.trigger_number = htonl(trigger_tact);
}

int main(int argc, char* argv[]) {
    // Обработка аргументов командной строки
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--no-log") {
            enable_log = false;
        }
    }
    
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    // Сокет для приёма триггеров от 240 (порт 100)
    int recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) {
        std::cerr << "recv socket() failed" << std::endl;
        return 1;
    }
    
    // Увеличиваем буфер сокета для приёма больших пакетов
    int rcvbuf = 1024 * 1024;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    
    struct sockaddr_in trigger_addr{};
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        std::cerr << "bind() failed on port " << LOCAL_TRIGGER_PORT << std::endl;
        close(recv_sock);
        return 1;
    }
    
    // Сокет для отправки к 230 и приёма ответов 8192 байт (порт 200)
    int send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        std::cerr << "send socket() failed" << std::endl;
        close(recv_sock);
        return 1;
    }
    
    // Увеличиваем буфер и для send_sock (он же принимает 8192 байт)
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    
    struct sockaddr_in send_addr{};
    send_addr.sin_family = AF_INET;
    send_addr.sin_port = htons(LOCAL_SEND_PORT);
    send_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(send_sock, (struct sockaddr*)&send_addr, sizeof(send_addr)) < 0) {
        std::cerr << "bind() failed on port " << LOCAL_SEND_PORT << std::endl;
        close(recv_sock);
        close(send_sock);
        return 1;
    }
    
    struct sockaddr_in target_addr{};
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_addr.sin_addr);
    
    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr{};
    socklen_t from_len = sizeof(from_addr);
    
    // Настройка poll для двух сокетов
    struct pollfd fds[2];
    fds[0].fd = recv_sock;   // порт 100 — триггеры от 240
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;   // порт 200 — ответы 8192 байт от 230
    fds[1].events = POLLIN;
    
    if (enable_log) {
        std::cout << "Listening for triggers on port " << LOCAL_TRIGGER_PORT 
                  << ", sending from port " << LOCAL_SEND_PORT 
                  << " to " << TARGET_IP << ":" << REMOTE_TARGET_PORT << std::endl;
        std::cout << "Listening for 8192-byte responses on port " << LOCAL_SEND_PORT << std::endl;
    }
    
    // Счётчик для отслеживания 100-х тактов
    uint32_t trigger_counter = 0;
    // Значение для 7-го байта (начинаем с 0)
    uint8_t byte7_value = 0;
    
    while (running) {
        int ret = poll(fds, 2, 10);  // 10 мс таймаут
        
        if (ret < 0) continue;
        if (ret == 0) continue;
        
        // Проверка сокета порта 100 — триггеры от 240
        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;
            
            // Извлечение int32 с байта 2 по байт 5 (включительно)
            int32_t value = 0;
            if (recvd >= 6) {
                value = (buffer[2] << 24) | (buffer[3] << 16) | (buffer[4] << 8) | buffer[5];
            }
            
            if (enable_log) {
                std::cout << "Received trigger from " << from_ip << ":" << ntohs(from_addr.sin_port)
                          << ", size=" << recvd 
                          << ", bytes[2-5] = 0x" << std::hex << std::setw(8) << std::setfill('0') 
                          << value << std::dec << " (" << value << ")" << std::endl;
            }
            
            if (recvd < 4) continue;
            
            uint32_t trigger_tact = ntohl(*(uint32_t*)buffer);
            
            // Увеличиваем счётчик триггеров
            trigger_counter++;
            
            // Каждый 100-й такт увеличиваем значение для 7-го байта
            if (trigger_counter % 100 == 0) {
                byte7_value++;
                if (enable_log) {
                    std::cout << "*** 100th trigger! Setting byte7 to " << (int)byte7_value << " ***" << std::endl;
                }
            }
            
            YVToYLSPacket response_pkt;
            fill_response_packet(response_pkt, trigger_tact, byte7_value);
            
            sendto(send_sock, &response_pkt, sizeof(response_pkt), 0,
                   (struct sockaddr*)&target_addr, sizeof(target_addr));
            
            if (enable_log) {
                std::cout << "Sent response to " << TARGET_IP << ":" << REMOTE_TARGET_PORT 
                          << ", size=" << sizeof(response_pkt) 
                          << ", byte7 = " << (int)byte7_value << std::endl;
            }
        }
        
        // Проверка сокета порта 200 — ответы 8192 байт от 230
        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            // Проверяем, что пакет от 230 и размером 8192 байт
            if (recvd >= 8192 && strcmp(from_ip, TARGET_IP) == 0) {
                if (enable_log) {
                    std::cout << "Received 8192-byte packet from " << from_ip 
                              << ":" << ntohs(from_addr.sin_port)
                              << ", size=" << recvd << std::endl;
                }
            }
        }
    }
    
    close(recv_sock);
    close(send_sock);
    return 0;
}