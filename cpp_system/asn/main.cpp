#include <iostream>
#include <vector>
#include <string>
#include <thread>
#include <chrono>
#include <cstring>
#include <atomic>
#include <sstream>
#include <iomanip>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
#endif

// ===== КОНФИГУРАЦИЯ (зашита в код) =====
constexpr const char* ASN_IP = "192.168.17.240";
constexpr int ASN_PORT = 200;
constexpr const char* YAV_IP = "192.168.17.246";
constexpr int YAV_ASN_PORT = 100;
constexpr int TELEMETRY_PORT = 5006;
constexpr int ASN_PACKET_SIZE = 100;  // Размер пакета АСН в байтах
// ========================================

// CRC XOR over bytes 0..6
uint8_t calculate_crc8(const uint8_t* data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
    }
    return crc;
}

void close_socket(int s) {
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

struct LogNode {
    std::string name;
    std::string ip;
    int port;
};

void send_telemetry(int tel_socket, int telemetry_port, const std::string& msg, const std::string& level, 
                    const LogNode& sender, const LogNode& receiver,
                    const uint8_t* raw = nullptr, int raw_len = 0) {
    if (tel_socket < 0) return;

    sockaddr_in ts_addr;
    memset(&ts_addr, 0, sizeof(ts_addr));
    ts_addr.sin_family = AF_INET;
    ts_addr.sin_port = htons(telemetry_port);
    inet_pton(AF_INET, "127.0.0.1", &ts_addr.sin_addr);

    std::stringstream ss;
    ss << R"({"level":")" << level << R"(","message":")" << msg << R"(",)";
    ss << R"("sender":{"name":")" << sender.name << R"(","ip":")" << sender.ip << R"(","port":)" << sender.port << "},";
    ss << R"("receiver":{"name":")" << receiver.name << R"(","ip":")" << receiver.ip << R"(","port":)" << receiver.port << "}";
    
    if (raw && raw_len > 0) {
        ss << R"(,"size":)" << raw_len;
        
        std::stringstream hex_ss;
        for (int i = 0; i < raw_len; ++i) {
            hex_ss << std::hex << std::setw(2) << std::setfill('0') << std::uppercase << (int)raw[i];
            if (i < raw_len - 1) hex_ss << " ";
        }
        ss << R"(,"payload":")" << hex_ss.str() << R"(")";
    }
    ss << R"(})";

    std::string payload = ss.str();
    sendto(tel_socket, payload.c_str(), payload.length(), 0, (struct sockaddr*)&ts_addr, sizeof(ts_addr));
}

int main(int argc, char* argv[]) {
    std::string asn_ip = ASN_IP;
    std::string yav_ip = YAV_IP;
    int asn_port = ASN_PORT;
    int yav_asn_port = YAV_ASN_PORT;
    int telemetry_port = TELEMETRY_PORT;
    int packet_size = ASN_PACKET_SIZE;
	int period_ms = 10;   // Отправка каждые 10 мс

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: " << argv[0] << " [OPTIONS]\n"
                      << "Options:\n"
                      << "  --asn_ip <ip>          ASN local IP (default: " << ASN_IP << ")\n"
                      << "  --asn_port <port>      ASN local port (default: " << ASN_PORT << ")\n"
                      << "  --yav_ip <ip>          YAV target IP (default: " << YAV_IP << ")\n"
                      << "  --yav_asn_port <port>  YAV target port (default: " << YAV_ASN_PORT << ")\n"
                      << "  --telemetry_port <port> Telemetry port (default: " << TELEMETRY_PORT << ")\n"
                      << "  --packet_size <size>   Packet size in bytes (default: " << ASN_PACKET_SIZE << ")\n"
                      << "  --period_ms <ms>       Tick period in ms (default: 10)\n"
                      << "  -h, --help             Show this help\n";
            return 0;
        }
        else if (arg == "--asn_ip" && i + 1 < argc) asn_ip = argv[++i];
        else if (arg == "--asn_port" && i + 1 < argc) asn_port = std::stoi(argv[++i]);
        else if (arg == "--yav_ip" && i + 1 < argc) yav_ip = argv[++i];
        else if (arg == "--yav_asn_port" && i + 1 < argc) yav_asn_port = std::stoi(argv[++i]);
        else if (arg == "--telemetry_port" && i + 1 < argc) telemetry_port = std::stoi(argv[++i]);
        else if (arg == "--packet_size" && i + 1 < argc) packet_size = std::stoi(argv[++i]);
        else if (arg == "--period_ms" && i + 1 < argc) period_ms = std::stoi(argv[++i]);
    }

    std::cout << "ASN simulator VERSION: 1.0.0" << std::endl;
    std::cout << "ASN IP: " << asn_ip << ", Port: " << asn_port << std::endl;
    std::cout << "Target YAV IP: " << yav_ip << ", Port: " << yav_asn_port << std::endl;
    std::cout << "Tick period: " << period_ms << " ms" << std::endl;
    std::cout << "Packet size: " << packet_size << " bytes" << std::endl;
    std::cout << "Telemetry port: " << telemetry_port << std::endl;
	
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

    int server_sock = socket(AF_INET, SOCK_DGRAM, 0);
    int tel_sock = socket(AF_INET, SOCK_DGRAM, 0);

    if (server_sock < 0 || tel_sock < 0) {
        std::cerr << "ASN: failed to create sockets" << std::endl;
        return 1;
    }

    sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(asn_port);

    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cerr << "ASN: failed to bind to port " << asn_port << std::endl;
        return 1;
    }

    bool ticking = true;  // Сразу начинаем тактирование
    uint32_t ts_counter = 0;

    auto last_tick_time = std::chrono::steady_clock::now();

    // Отправляем первый такт сразу при запуске
    std::cout << "АСН: Автоматический старт тактирования (период " << period_ms << " мс)" << std::endl;
    
    uint16_t current_ts = ts_counter;
    ts_counter = (ts_counter + 1) % 65536;
    uint8_t ts_H = (current_ts >> 8) & 0xFF;
    uint8_t ts_L = current_ts & 0xFF;

    std::vector<uint8_t> pkt(packet_size, 0);
    pkt[0] = 0xBB;
    pkt[1] = 0x00;
    pkt[2] = ts_H;
    pkt[3] = ts_L;
	pkt[packet_size - 1] = calculate_crc8(pkt.data(), packet_size - 1);

    sockaddr_in target_yav_addr;
    memset(&target_yav_addr, 0, sizeof(target_yav_addr));
    target_yav_addr.sin_family = AF_INET;
    target_yav_addr.sin_port = htons(yav_asn_port);
    inet_pton(AF_INET, yav_ip.c_str(), &target_yav_addr.sin_addr);

    send_telemetry(tel_sock, telemetry_port, 
        "АСН: Автоматический старт. Отправка первого такта " + std::to_string(current_ts), 
        "INFO",
        { "АСН", asn_ip.c_str(), asn_port },
        { "БЦВМ", yav_ip, yav_asn_port },
        pkt.data(), packet_size
    );

	sendto(server_sock, (const char*)pkt.data(), packet_size, 0, (struct sockaddr*)&target_yav_addr, sizeof(target_yav_addr));

    while (true) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_tick_time).count();
        
        if (elapsed >= period_ms) {
            last_tick_time = now;

            uint16_t current_ts = ts_counter;
            ts_counter = (ts_counter + 1) % 65536;
            uint8_t ts_H = (current_ts >> 8) & 0xFF;
            uint8_t ts_L = current_ts & 0xFF;

            std::vector<uint8_t> pkt(packet_size, 0);
            pkt[0] = 0xBB;
            pkt[1] = 0x00;
            pkt[2] = ts_H;
            pkt[3] = ts_L;
            pkt[packet_size - 1] = calculate_crc8(pkt.data(), packet_size - 1);

            std::stringstream ss_msg;
            ss_msg << "АСН: Отправка такта " << current_ts << " (" << period_ms << " мс)";
            
            LogNode asn_node = { "АСН", asn_ip, asn_port };
            LogNode yav_node = { "БЦВМ", yav_ip, yav_asn_port };
            send_telemetry(tel_sock, telemetry_port, ss_msg.str(), "INFO",
                asn_node,
                yav_node,
                pkt.data(), packet_size
            );

            sendto(server_sock, (const char*)pkt.data(), packet_size, 0, 
                   (struct sockaddr*)&target_yav_addr, sizeof(target_yav_addr));
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
	
    close_socket(server_sock);
    close_socket(tel_sock);
    return 0;
}
