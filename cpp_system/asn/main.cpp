// file: main_240.cpp
#include <arpa/inet.h>
#include <cstdint>
#include <cstring>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
#include <chrono>
#include <thread>

#define BUFFER_SIZE 100
#define LOCAL_PORT 200
#define TARGET_PORT 100
#define TARGET_IP "192.168.17.246"
#define SEND_INTERVAL_MS 10

static volatile sig_atomic_t running = 1;
static uint32_t tact_counter = 0;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

int main() {
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        std::cerr << "socket() failed" << std::endl;
        return 1;
    }
    
    // Привязываемся к локальному порту 200
    struct sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock, (struct sockaddr*)&local_addr, sizeof(local_addr)) < 0) {
        std::cerr << "bind() failed on port " << LOCAL_PORT << std::endl;
        close(sock);
        return 1;
    }
    
    struct sockaddr_in target_addr{};
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_addr.sin_addr);
    
    uint8_t buffer[BUFFER_SIZE];
    
    std::cout << "Local address: 192.168.17.240:" << LOCAL_PORT << std::endl;
    std::cout << "Sending 100-byte packets every " << SEND_INTERVAL_MS 
              << " ms to " << TARGET_IP << ":" << TARGET_PORT << std::endl;
    std::cout << "Tact counter will wrap to 0 after reaching maximum" << std::endl;
    
    auto next_send_time = std::chrono::steady_clock::now();
    
    while (running) {
        // Заполняем буфер нулями
        std::memset(buffer, 0, BUFFER_SIZE);
        
        // Первые 4 байта - номер такта (сетевой порядок)
        uint32_t tact_network = htonl(tact_counter);
        std::memcpy(buffer, &tact_network, 4);
        
        // Отправляем пакет
        ssize_t sent = sendto(sock, buffer, BUFFER_SIZE, 0,
                               (struct sockaddr*)&target_addr, sizeof(target_addr));
        
        if (sent == BUFFER_SIZE) {
            std::cout << "Sent packet " << tact_counter 
                      << " (0x" << std::hex << tact_counter << std::dec << ")" << std::endl;
        } else {
            std::cerr << "Send failed, sent=" << sent << std::endl;
        }
        
        // Увеличиваем счётчик, при достижении максимума сбрасываем в 0
        if (tact_counter == UINT32_MAX) {
            tact_counter = 0;
        } else {
            tact_counter++;
        }
        
        // Ожидание до следующей отправки
        next_send_time += std::chrono::milliseconds(SEND_INTERVAL_MS);
        std::this_thread::sleep_until(next_send_time);
    }
    
    close(sock);
    std::cout << "Stopped. Total packets sent: " << tact_counter << std::endl;
    return 0;
}