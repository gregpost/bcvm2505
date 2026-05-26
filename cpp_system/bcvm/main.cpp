// file: main.cpp
// <<<BLOCK_1>>> START
#include <iostream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <string>
#include <cstring>
#include <cstdlib>
#include <csignal>
#include <ctime>
#include <cstdint>
#include <algorithm>
#include <getopt.h>
#include <chrono>
#include <thread>
#include <cmath>

#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <net/ethernet.h>

#include <linux/if_packet.h>
#include <linux/if_ether.h>

#include <netinet/ip.h>
#include <netinet/udp.h>
// <<<BLOCK_1>>> END

// <<<BLOCK_1_5>>> START
// Режимы вывода логов
enum LogMode {
    LOG_VERBOSE,
    LOG_TSHARK
};
static LogMode current_log_mode = LOG_VERBOSE;

// ANSI цветовые коды для терминала (работает в PuTTY)
#define COLOR_GREEN     "\033[32m"
#define COLOR_RED       "\033[31m"
#define COLOR_YELLOW    "\033[33m"
#define COLOR_CYAN      "\033[36m"
#define COLOR_RESET     "\033[0m"
#define COLOR_BOLD      "\033[1m"

// Глобальные переменные для отслеживания группы и тактов
static int group_line_counter = 0;
static uint32_t last_trigger_tact = 0;
static uint32_t last_req_tact = 0;
static uint32_t last_resp_tact = 0;

// Новые глобальные переменные для опций
static bool exit_on_tact_mismatch = false;  // Аварийное завершение при ошибке тактов
static bool test_error_mode = false;        // Режим генерации тестовой ошибки
// <<<BLOCK_1_5>>> END

// ==================== ПАКЕТ ЯВ>ЯЛС (152 байта) ==================================
// <<<BLOCK_2>>> START
struct YVToYLSPacket
{
    uint8_t  yls_index;
    uint8_t  command;
    uint32_t counter;
    uint8_t  yps_mask_BKHO_A;
    uint8_t  yps_mask[12];
    int16_t  ykp_angel[12][2];
    uint8_t  yaz_data[12];
    uint32_t trigger_number;      // Номер триггера от 240 хоста (4 байта)
    uint8_t  reserv[69];          // Было reserv[71], стало reserv[69] (71 - 2 = 69)
} __attribute__((packed));
// <<<BLOCK_2>>> END

// ==================== ПАКЕТ ЯЛС БКХО-А > ЯВ =====================================
// <<<BLOCK_3>>> START
struct YLSToYVPacket
{
    uint8_t  yls_index;
    uint8_t  command;
    uint32_t counter;
    uint8_t  yps_mask_BKHO_A[3];
    uint8_t  yps_mask[12][3];
    int16_t  ykp_angel[12][3][2];
    uint8_t  yaz_data[12][3][24];
    uint8_t  ylk_data[12][16];
    uint8_t  yvp_data[12][54];
    uint8_t  reserv[6299];
} __attribute__((packed));
// <<<BLOCK_3>>> END

// <<<BLOCK_4>>> START
static_assert(sizeof(YVToYLSPacket) == 152, "YVToYLSPacket size must be 152");

constexpr int MIN_RESPONSE_SIZE_FOR_ANGLES = 189;
constexpr std::size_t BUFFER_SIZE = 65536;
constexpr int DEFAULT_LOCAL_PORT = 100;
constexpr int DEFAULT_TARGET_PORT = 101;
constexpr int DEFAULT_REQUEST_PORT = 200;
constexpr int DEFAULT_RESPONSE_SIZE = 8192;
constexpr double DEFAULT_SEND_INTERVAL = 0.0;
constexpr double DEFAULT_TIMEOUT = 3.0;
constexpr int DEFAULT_TRIGGER_DELAY_MS = 0;
constexpr const char* DEFAULT_TRIGGER_IP = "192.168.17.240";
constexpr int DEFAULT_TRIGGER_PORT = 200;
constexpr const char* DEFAULT_TARGET_IP = "192.168.17.230";

static volatile sig_atomic_t running = 1;
static uint32_t last_trigger_number = 0;  // Последний полученный номер триггера
// <<<BLOCK_4>>> END

// ===== MAC-АДРЕСА (для RAW-режима без ARP) =====
constexpr const char* DEFAULT_ASN_MAC = "20:40:60:80:a0:c0";
constexpr const char* DEFAULT_YALS_MAC = "20:40:60:80:a0:c0";
constexpr const char* DEFAULT_BCVM_MAC = "5a:67:96:4b:a9:1d";
// ================================================

// Функция парсинга MAC-адреса из строки "xx:xx:xx:xx:xx:xx"
bool parse_mac(const std::string& mac_str, uint8_t* mac_out) {
    unsigned int bytes[6];
    if (sscanf(mac_str.c_str(), "%x:%x:%x:%x:%x:%x",
               &bytes[0], &bytes[1], &bytes[2],
               &bytes[3], &bytes[4], &bytes[5]) != 6) {
        return false;
    }
    for (int i = 0; i < 6; ++i) {
        mac_out[i] = static_cast<uint8_t>(bytes[i]);
    }
    return true;
}

// <<<BLOCK_5>>> START
void signal_handler(int sig)
{
    (void)sig;
    running = 0;
}

std::string get_timestamp_ms()
{
    auto now = std::chrono::system_clock::now();
    auto now_time_t = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;
    struct tm tm_info;
    localtime_r(&now_time_t, &tm_info);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_info);
    std::ostringstream oss;
    oss << buf << "." << std::setw(3) << std::setfill('0') << ms.count();
    return oss.str();
}

std::string get_timestamp_us()
{
    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    auto micros = std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
    auto secs = micros / 1000000;
    auto us = micros % 1000000;
    
    std::ostringstream oss;
    oss << secs << "." << std::setw(6) << std::setfill('0') << us;
    return oss.str();
}

void print_tshark_log(const std::string& timestamp, const std::string& src_ip, int src_port,
                      const std::string& dst_ip, int dst_port, const std::string& protocol,
                      int length, const std::string& info)
{
    // Определяем цвет в зависимости от протокола
    std::string color = COLOR_RESET;
    if (protocol == "TRIGGER") {
        color = COLOR_CYAN;
    } else if (protocol == "YAV_REQ") {
        color = COLOR_GREEN;
    } else if (protocol == "YAV_RESP") {
        color = COLOR_GREEN;
    }
    
    // Выводим строку с цветом
    std::cout << color
              << std::left 
              << std::setw(8) << timestamp.substr(timestamp.find('.') - 10, 8) << "\t"
              << std::setw(18) << timestamp << "\t"
              << std::setw(16) << (src_ip + ":" + std::to_string(src_port)) << "\t"
              << std::setw(16) << (dst_ip + ":" + std::to_string(dst_port)) << "\t"
              << std::setw(8) << protocol << "\t"
              << length << "\t"
              << info
              << COLOR_RESET
              << std::endl;
}
// <<<BLOCK_5>>> END

// <<<BLOCK_5_5>>> START
void print_problem_message(const std::string& message)
{
    std::cout << std::endl;
    std::cout << COLOR_RED << COLOR_BOLD;
    std::cout << "========================================" << std::endl;
    std::cout << "ПРОБЛЕМА: " << message << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << COLOR_RESET;
    std::cout << std::endl;
}

void print_tact_match_message(uint32_t trigger_tact, uint32_t req_tact, uint32_t resp_tact)
{
    std::cout << std::endl;
    std::cout << COLOR_GREEN << COLOR_BOLD;
    std::cout << "========================================" << std::endl;
    std::cout << "ТАКТЫ СОВПАДАЮТ: " << trigger_tact << " = " << req_tact << " = " << resp_tact << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << COLOR_RESET;
    std::cout << std::endl;
}
// <<<BLOCK_5_5>>> END

// <<<BLOCK_6>>> START
std::string format_addr(const std::string& ip, unsigned short port)
{
    std::ostringstream oss;
    oss << ip << ":" << port;
    return oss.str();
}

void fill_angles(YVToYLSPacket& pkt, int tick)
{
    for (int block = 0; block < 12; ++block)
        for (int ang = 0; ang < 2; ++ang)
        {
            int value = -140 + ((tick + block * 10 + ang * 5) % 281);
            pkt.ykp_angel[block][ang] = static_cast<int16_t>(value);
        }
}
// <<<BLOCK_6>>> END

// <<<BLOCK_7>>> START
void print_response(const YLSToYVPacket& pkt, int response_size, uint32_t trigger_num, 
                    const std::string& src_ip, int src_port, const std::string& dst_ip, int dst_port)
{
    last_resp_tact = trigger_num;  // Сохраняем для проверки группы
    
    if (current_log_mode == LOG_TSHARK) {
        print_tshark_log(get_timestamp_us(), src_ip, src_port, dst_ip, dst_port,
                         "YAV_RESP", response_size,
                         "Tact " + std::to_string(trigger_num));
        
        // Проверяем совпадение тактов в группе (если есть все три)
        if (last_trigger_tact != 0 && last_req_tact != 0 && last_resp_tact != 0) {
            if (last_trigger_tact == last_req_tact && last_req_tact == last_resp_tact) {
                print_tact_match_message(last_trigger_tact, last_req_tact, last_resp_tact);
            } else {
                print_problem_message("Такты не совпадают! TRIGGER=" + std::to_string(last_trigger_tact) +
                                      " REQ=" + std::to_string(last_req_tact) +
                                      " RESP=" + std::to_string(last_resp_tact));
                
                // Аварийное завершение, если включена опция
                if (exit_on_tact_mismatch) {
                    std::cout << COLOR_RED << COLOR_BOLD
                              << "АВАРИЙНОЕ ЗАВЕРШЕНИЕ: обнаружено несовпадение тактов!"
                              << COLOR_RESET << std::endl;
                    exit(1);
                }
            }
        }
        
        // Сбрасываем такты для следующей группы
        last_trigger_tact = 0;
        last_req_tact = 0;
        last_resp_tact = 0;
        
    } else {
        std::cout << "\n";  // Пустая строка между пакетами
        std::cout << "=== Response packet (" << response_size << " bytes) ===" << std::endl;
        std::cout << "Tact " << trigger_num << std::endl;
        std::cout << "yls_index: " << static_cast<int>(pkt.yls_index) << std::endl;
        std::cout << "command: " << static_cast<int>(pkt.command) << std::endl;
        std::cout << "counter: " << ntohl(pkt.counter) << std::endl;
        if (response_size >= 189)
        {
            std::cout << "yps_mask_BKHO_A: ";
            for (int i = 0; i < 3; ++i)
                std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(pkt.yps_mask_BKHO_A[i]) << " ";
            std::cout << std::dec << std::endl;
            std::cout << "yps_mask per block:" << std::endl;
            for (int block = 0; block < 12; ++block)
            {
                std::cout << "  Block " << block << ": ";
                for (int i = 0; i < 3; ++i)
                    std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(pkt.yps_mask[block][i]) << " ";
                std::cout << std::dec << std::endl;
            }
            std::cout << "ykp_angel:" << std::endl;
            for (int block = 0; block < 12; ++block)
            {
                std::cout << "  Block " << block << ": ";
                for (int ai = 0; ai < 3; ++ai)
                {
                    std::cout << "[";
                    for (int ax = 0; ax < 2; ++ax)
                    {
                        std::cout << ntohs(pkt.ykp_angel[block][ai][ax]);
                        if (ax == 0) std::cout << ",";
                    }
                    std::cout << "] ";
                }
                std::cout << std::endl;
            }
        }
        else
        {
            std::cout << "Response too small for angles/masks (need " << MIN_RESPONSE_SIZE_FOR_ANGLES << " bytes, got " << response_size << ")" << std::endl;
        }
        std::cout << "=============================" << std::endl;
    }
}
// <<<BLOCK_7>>> END

// <<<BLOCK_9>>> START
#include <sys/ioctl.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <sys/types.h>

std::string get_local_ip(const std::string& interface)
{
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
        return "unknown";
    
    struct ifreq ifr;
    std::memset(&ifr, 0, sizeof(ifr));
    std::strncpy(ifr.ifr_name, interface.c_str(), IFNAMSIZ - 1);
    
    if (ioctl(sock, SIOCGIFADDR, &ifr) < 0)
    {
        close(sock);
        return "unknown";
    }
    
    close(sock);
    
    struct sockaddr_in* addr = reinterpret_cast<struct sockaddr_in*>(&ifr.ifr_addr);
    char ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr->sin_addr, ip_str, sizeof(ip_str));
    
    std::string ip(ip_str);
    return ip.empty() ? "unknown" : ip;
}

std::string get_any_local_ip()
{
    std::string eth0_ip = get_local_ip("eth0");
    if (eth0_ip != "unknown" && !eth0_ip.empty())
        return eth0_ip;

    struct ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) == -1)
        return "unknown";

    std::string found_ip = "unknown";
    for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next)
    {
        if (ifa->ifa_addr == nullptr)
            continue;

        if (ifa->ifa_addr->sa_family == AF_INET)
        {
            struct sockaddr_in* addr = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &addr->sin_addr, ip_str, sizeof(ip_str));
            std::string tmp_ip(ip_str);
            if (tmp_ip != "127.0.0.1" && !tmp_ip.empty())
            {
                found_ip = tmp_ip;
                break;
            }
        }
    }
    freeifaddrs(ifaddr);
    return found_ip;
}

ssize_t receive_udp_with_pktinfo(int sock, void* buf, size_t len, int flags,
                                 struct sockaddr_in& from_addr, struct in_addr& to_addr,
                                 bool& has_to_addr)
{
    has_to_addr = false;
    struct msghdr msg;
    struct iovec iov[1];
    char control_buf[512];

    std::memset(&msg, 0, sizeof(msg));
    std::memset(&from_addr, 0, sizeof(from_addr));

    iov[0].iov_base = buf;
    iov[0].iov_len = len;

    msg.msg_name = &from_addr;
    msg.msg_namelen = sizeof(from_addr);
    msg.msg_iov = iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control_buf;
    msg.msg_controllen = sizeof(control_buf);

    ssize_t recvd = recvmsg(sock, &msg, flags);
    if (recvd >= 0)
    {
        struct cmsghdr* cmsg;
        for (cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg))
        {
            if (cmsg->cmsg_level == IPPROTO_IP && cmsg->cmsg_type == IP_PKTINFO)
            {
                struct in_pktinfo* pktinfo = reinterpret_cast<struct in_pktinfo*>(CMSG_DATA(cmsg));
                to_addr = pktinfo->ipi_addr;
                has_to_addr = true;
                break;
            }
        }
    }
    return recvd;
}
// <<<BLOCK_9>>> END

// <<<BLOCK_10>>> START
void send_request(int udp_sock, const struct sockaddr_in& target_addr, int response_size, int& counter, uint32_t trigger_number = 0)
{
    YVToYLSPacket request_pkt;
    std::memset(&request_pkt, 0, sizeof(request_pkt));
    request_pkt.yls_index = 0;
    request_pkt.command = 1;
    request_pkt.counter = htonl(++counter);
    request_pkt.yps_mask_BKHO_A = 0xFF;
    std::memset(request_pkt.yps_mask, 0xFF, sizeof(request_pkt.yps_mask));
    fill_angles(request_pkt, counter);
    
    // Генерация тестовой ошибки: увеличиваем такт на 1, если включен режим test_error_mode
    uint32_t tact_to_send = trigger_number;
    if (test_error_mode) {
        tact_to_send = trigger_number + 1;
        if (current_log_mode == LOG_VERBOSE) {
            std::cout << COLOR_YELLOW << "[ТЕСТОВАЯ ОШИБКА] Отправляем такт " << tact_to_send 
                      << " вместо " << trigger_number << COLOR_RESET << std::endl;
        }
    }
    request_pkt.trigger_number = htonl(tact_to_send);  // 4 байта
    
    int32_t resp_size_net = htonl(response_size);
    std::memcpy(&request_pkt.reserv[21], &resp_size_net, sizeof(resp_size_net));
    
    // Получаем реальный IP интерфейса
    std::string local_ip = get_any_local_ip();
    
    // Получаем порт из сокета
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    unsigned short local_port = 0;
    if (getsockname(udp_sock, reinterpret_cast<struct sockaddr*>(&local_addr), &local_len) == 0)
    {
        local_port = ntohs(local_addr.sin_port);
    }
    
    ssize_t sent = sendto(udp_sock, &request_pkt, sizeof(request_pkt), 0,
                          reinterpret_cast<const struct sockaddr*>(&target_addr), sizeof(target_addr));
    if (sent != sizeof(request_pkt))
    {
        std::perror("sendto request");
        return;
    }
// <<<BLOCK_10>>> END

// <<<BLOCK_11>>> START
    char target_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &target_addr.sin_addr, target_ip, sizeof(target_ip));
    
    // Сохраняем ТОТ ЖЕ самый такт, который был отправлен (с учетом test_error_mode)
    uint32_t tact_sent = test_error_mode ? (trigger_number + 1) : trigger_number;
    last_req_tact = tact_sent;  // Сохраняем такт запроса для проверки группы
    
    if (current_log_mode == LOG_TSHARK) {
        print_tshark_log(get_timestamp_us(), local_ip, local_port, target_ip, ntohs(target_addr.sin_port),
                        "YAV_REQ", sizeof(request_pkt), 
                        "Tact " + std::to_string(tact_sent));
    } else {
        std::cout << "\n";  // Пустая строка между пакетами
        std::cout << "[" << get_timestamp_ms() << "] Request #" << counter 
                << " (Tact " << tact_sent << ")"
                << " sent " << format_addr(local_ip, local_port)
                << " -> " << format_addr(target_ip, ntohs(target_addr.sin_port))
                << " (" << sizeof(request_pkt) << " bytes)" << std::endl;
    }
}

struct PendingRequest {
    int counter;
    std::chrono::steady_clock::time_point send_time;
    double timeout;
};
// <<<BLOCK_11>>> END

// <<<BLOCK_12>>> START
bool parse_raw_packet(const std::vector<unsigned char>& buffer, ssize_t packet_size,
                      std::string& src_ip, unsigned short& src_port,
                      std::string& dst_ip, unsigned short& dst_port,
                      const unsigned char*& payload, unsigned short& payload_len)
{
    if (packet_size < static_cast<ssize_t>(sizeof(struct ether_header) + sizeof(struct iphdr) + sizeof(struct udphdr)))
        return false;
    const struct ether_header *eth = reinterpret_cast<const struct ether_header*>(buffer.data());
    if (ntohs(eth->ether_type) != ETHERTYPE_IP)
        return false;
    const struct iphdr *ip = reinterpret_cast<const struct iphdr*>(buffer.data() + sizeof(struct ether_header));
    if (ip->protocol != IPPROTO_UDP)
        return false;
    unsigned short ip_header_len = ip->ihl * 4;
    const struct udphdr *udp = reinterpret_cast<const struct udphdr*>(buffer.data() + sizeof(struct ether_header) + ip_header_len);
    char src_ip_str[INET_ADDRSTRLEN];
    char dst_ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &(ip->saddr), src_ip_str, sizeof(src_ip_str));
    inet_ntop(AF_INET, &(ip->daddr), dst_ip_str, sizeof(dst_ip_str));
    src_ip = src_ip_str;
    dst_ip = dst_ip_str;
    src_port = ntohs(udp->source);
    dst_port = ntohs(udp->dest);
    payload = buffer.data() + sizeof(struct ether_header) + ip_header_len + sizeof(struct udphdr);
    payload_len = ntohs(udp->len) - sizeof(struct udphdr);
    return true;
}
// <<<BLOCK_12>>> END

// <<<BLOCK_13>>> START
int main(int argc, char* argv[])
{
    int local_port = DEFAULT_LOCAL_PORT;
    int target_port = DEFAULT_TARGET_PORT;
    int request_port = DEFAULT_REQUEST_PORT;
    int response_size = DEFAULT_RESPONSE_SIZE;
    double send_interval = DEFAULT_SEND_INTERVAL;
    double timeout = DEFAULT_TIMEOUT;
    int trigger_delay_ms = DEFAULT_TRIGGER_DELAY_MS;
    std::string target_ip = DEFAULT_TARGET_IP;
    std::string trigger_ip = DEFAULT_TRIGGER_IP;
    int trigger_port = DEFAULT_TRIGGER_PORT;
    bool disable_send = false, disable_receive = false, disable_listen_trigger = false;
    std::string trigger_mac = DEFAULT_ASN_MAC;
    std::string target_mac = DEFAULT_YALS_MAC;
    std::string local_mac = DEFAULT_BCVM_MAC;
    bool use_mac_for_trigger = false;
    bool use_mac_for_response = false;
    bool use_raw_for_trigger = false, use_raw_for_response = false;

    static struct option long_options[] = {
        {"local-port", required_argument, 0, 'p'},
        {"response-size", required_argument, 0, 'r'},
        {"target-ip", required_argument, 0, 't'},
        {"target-port", required_argument, 0, 'd'},
        {"request-port", required_argument, 0, 'l'},
        {"trigger-ip", required_argument, 0, 's'},
        {"trigger-port", required_argument, 0, 'q'},
        {"interval", required_argument, 0, 'i'},
        {"timeout", required_argument, 0, 'w'},
        {"trigger-delay", required_argument, 0, 'D'},
        {"raw-trigger", no_argument, 0, 1000},
        {"raw-response", no_argument, 0, 1001},
        {"trigger-mac", required_argument, 0, 'M'},
        {"target-mac", required_argument, 0, 'N'},
        {"local-mac", required_argument, 0, 'L'},
        {"use-mac", no_argument, 0, 1004},
// <<<BLOCK_13>>> END

// <<<BLOCK_14>>> START
        {"raw-both", no_argument, 0, 1002},
        {"udp-both", no_argument, 0, 1003},
        {"no-send", no_argument, 0, 'S'},
        {"no-receive", no_argument, 0, 'R'},
        {"no-listen-trigger", no_argument, 0, 'T'},
        {"tshark-log", no_argument, 0, 1005},
        {"exit-on-error", no_argument, 0, 1006},      // Новая опция: аварийное завершение при ошибке
        {"test-error", no_argument, 0, 1007},         // Новая опция: генерация тестовой ошибки
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "p:r:t:d:l:s:q:i:w:D:M:N:L:SRTh", long_options, nullptr)) != -1)
    {
        switch (opt)
        {
            case 'p': local_port = std::stoi(optarg); break;
            case 'r': response_size = std::stoi(optarg); break;
            case 't': target_ip = optarg; break;
            case 'd': target_port = std::stoi(optarg); break;
            case 'l': request_port = std::stoi(optarg); break;
            case 's': trigger_ip = optarg; break;
            case 'q': trigger_port = std::stoi(optarg); break;
            case 'i': send_interval = std::stod(optarg); break;
            case 'w': timeout = std::stod(optarg); break;
            case 'D': trigger_delay_ms = std::stoi(optarg); break;
            case 1000: use_raw_for_trigger = true; break;
            case 1001: use_raw_for_response = true; break;
            case 1002: use_raw_for_trigger = true; use_raw_for_response = true; break;
            case 1003: use_raw_for_trigger = false; use_raw_for_response = false; break;
            case 1004: use_mac_for_trigger = true; use_mac_for_response = true; break;
            case 'M': trigger_mac = optarg; break;
            case 'N': target_mac = optarg; break;
            case 'L': local_mac = optarg; break;
            case 'S': disable_send = true; break;
// <<<BLOCK_14>>> END

// <<<BLOCK_15>>> START
            case 'R': disable_receive = true; break;
            case 'T': disable_listen_trigger = true; break;
            case 1005:
                current_log_mode = LOG_TSHARK;
                break;
            case 1006:
                exit_on_tact_mismatch = true;
                break;
            case 1007:
                test_error_mode = true;
                break;
            case 'h':
                std::cout << "Usage: " << argv[0] << " [OPTIONS]\n"
                          << "Options:\n"
                          << "  --tshark-log        Enable tshark-style compact logging (one line per packet, max 80 chars)\n"
                          << "  --exit-on-error     Exit immediately when tact mismatch is detected\n"
                          << "  --test-error        Generate test error: send tact+1 in YAV_REQ packet\n"
                          << "  -p, --local-port       Local UDP port for trigger (default: " << DEFAULT_LOCAL_PORT << ")\n"
                          << "  -r, --response-size    Expected response size (default: " << DEFAULT_RESPONSE_SIZE << ")\n"
                          << "  -t, --target-ip        Target IP for request (default: " << DEFAULT_TARGET_IP << ")\n"
                          << "  -d, --target-port      Target UDP port (default: " << DEFAULT_TARGET_PORT << ")\n"
                          << "  -l, --request-port     Local port for requests (default: " << DEFAULT_REQUEST_PORT << ")\n"
                          << "  -s, --trigger-ip       Trigger source IP (default: " << DEFAULT_TRIGGER_IP << ")\n"
                          << "  -q, --trigger-port     Trigger source port (default: " << DEFAULT_TRIGGER_PORT << ")\n"
                          << "  -i, --interval         Send interval in seconds (default: " << DEFAULT_SEND_INTERVAL << ")\n"
                          << "  -w, --timeout          Response timeout in seconds (default: " << DEFAULT_TIMEOUT << ")\n"
                          << "  -D, --trigger-delay    Delay after trigger in ms (default: " << DEFAULT_TRIGGER_DELAY_MS << ")\n"
                          << "  --raw-trigger          Use RAW socket for trigger\n"
                          << "  --raw-response         Use RAW socket for response\n"
                          << "  --use-mac              Send directly to MAC (no ARP needed)\n"
                          << "  -M, --trigger-mac      MAC of trigger source (default: " << DEFAULT_ASN_MAC << ")\n"
                          << "  -N, --target-mac       MAC of target device (default: " << DEFAULT_YALS_MAC << ")\n"
                          << "  -L, --local-mac        MAC of local interface (default: " << DEFAULT_BCVM_MAC << ")\n"
                          << "  --raw-both             Use RAW for both\n"
                          << "  --udp-both             Use UDP for both (default)\n"
                          << "  -S, --no-send          Disable sending\n"
                          << "  -R, --no-receive       Disable receiving\n"
                          << "  -T, --no-listen-trigger Disable trigger listening\n"
                          << "  -h, --help             Show this help\n";
                return 0;
            default:
                std::cerr << "Unknown option. Use -h for help." << std::endl;
                return 1;
        }
    }
// <<<BLOCK_15>>> END

// <<<BLOCK_16>>> START
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    int trigger_sock = -1, response_sock = -1, raw_sock = -1;

    
    if (!disable_listen_trigger)
    {
        if (use_raw_for_trigger)
        {
            raw_sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
            if (raw_sock < 0) { std::perror("raw socket for trigger"); return 1; }
            trigger_sock = raw_sock;
        }
        else
        {
            trigger_sock = socket(AF_INET, SOCK_DGRAM, 0);
            if (trigger_sock < 0) { std::perror("udp socket for trigger"); return 1; }
            int opt = 1;
            setsockopt(trigger_sock, IPPROTO_IP, IP_PKTINFO, &opt, sizeof(opt));
            struct sockaddr_in trigger_addr {};
            trigger_addr.sin_family = AF_INET;
            trigger_addr.sin_port = htons(local_port);
            trigger_addr.sin_addr.s_addr = INADDR_ANY;
            if (bind(trigger_sock, reinterpret_cast<struct sockaddr*>(&trigger_addr), sizeof(trigger_addr)) < 0)
            { std::perror("bind trigger socket"); close(trigger_sock); return 1; }
        }
    }
// <<<BLOCK_16>>> END

// <<<BLOCK_17>>> START
    if (!disable_send || !disable_receive)
    {
        if (use_raw_for_response && !disable_receive)
        {
            if (raw_sock < 0)
            {
                raw_sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
                if (raw_sock < 0) { std::perror("raw socket for response"); return 1; }
            }
            response_sock = raw_sock;
        }
        else
        {
            response_sock = socket(AF_INET, SOCK_DGRAM, 0);
            if (response_sock < 0) { std::perror("udp socket for response"); return 1; }
            int opt = 1;
            setsockopt(response_sock, IPPROTO_IP, IP_PKTINFO, &opt, sizeof(opt));
            struct sockaddr_in resp_addr {};
            resp_addr.sin_family = AF_INET;
            resp_addr.sin_port = htons(request_port);
            resp_addr.sin_addr.s_addr = INADDR_ANY;
            if (bind(response_sock, reinterpret_cast<struct sockaddr*>(&resp_addr), sizeof(resp_addr)) < 0)
            { std::perror("bind response socket"); close(response_sock); return 1; }
        }
    }
// <<<BLOCK_17>>> END

// <<<BLOCK_18>>> START
    struct sockaddr_in target_addr {};
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(target_port);
    if (inet_pton(AF_INET, target_ip.c_str(), &target_addr.sin_addr) != 1)
    { std::cerr << "Invalid target IP: " << target_ip << std::endl; return 1; }

    std::cout << "UDP oscilloscope started..." << std::endl;
    std::cout << "  Trigger (" << (use_raw_for_trigger ? "RAW" : "UDP") << "): " 
              << trigger_ip << ":" << trigger_port << " -> :" << local_port << std::endl;
    std::cout << "  Send: " << (!disable_send ? "YES" : "NO") << " (:" << request_port 
              << " -> " << target_ip << ":" << target_port << ")" << std::endl;
    std::cout << "  Receive (" << (use_raw_for_response ? "RAW" : "UDP") << "): " 
              << (!disable_receive ? "YES" : "NO") << " (size: " << response_size 
              << " bytes, timeout: " << timeout << "s)" << std::endl << std::endl;

    if (use_mac_for_trigger || use_mac_for_response) {
        std::cout << "  MAC mode: ENABLED (no ARP)" << std::endl;
        std::cout << "    Trigger MAC: " << trigger_mac << std::endl;
        std::cout << "    Target MAC: " << target_mac << std::endl;
        std::cout << "    Local MAC: " << local_mac << std::endl;
    }

    std::vector<unsigned char> trigger_buffer(BUFFER_SIZE);
    std::vector<unsigned char> response_buffer(BUFFER_SIZE);
    int counter = 0;
    auto last_send_time = std::chrono::steady_clock::now();
    std::vector<PendingRequest> pending_responses;
// <<<BLOCK_18>>> END

// <<<BLOCK_19>>> START
    while (running)
    {
        fd_set readfds;
        FD_ZERO(&readfds);
        int maxfd = -1;
        if (trigger_sock >= 0 && !disable_listen_trigger)
        { FD_SET(trigger_sock, &readfds); maxfd = std::max(maxfd, trigger_sock); }
        if (response_sock >= 0 && !disable_receive)
        { FD_SET(response_sock, &readfds); maxfd = std::max(maxfd, response_sock); }

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 10000;

        auto now = std::chrono::steady_clock::now();
        for (auto it = pending_responses.begin(); it != pending_responses.end(); )
        {
            double elapsed = std::chrono::duration<double>(now - it->send_time).count();
            if (elapsed >= it->timeout)
            {
                std::cout << "[" << get_timestamp_ms() << "] Request #" << it->counter 
                          << " timed out (" << std::fixed << std::setprecision(3) << elapsed * 1000 << " ms)" << std::endl;
                it = pending_responses.erase(it);
            }
            else
            {
                double remaining = it->timeout - elapsed;
                if (remaining < (tv.tv_sec + tv.tv_usec / 1000000.0))
                { tv.tv_sec = static_cast<time_t>(remaining); tv.tv_usec = static_cast<suseconds_t>((remaining - tv.tv_sec) * 1000000); }
                ++it;
            }
        }
// <<<BLOCK_19>>> END

// <<<BLOCK_20>>> START
        int ready = select(maxfd + 1, &readfds, nullptr, nullptr, &tv);
        if (ready < 0) { if (errno == EINTR) continue; std::perror("select"); break; }

        // Обработка ответов от 230
        if (ready > 0 && response_sock >= 0 && FD_ISSET(response_sock, &readfds))
        {
            if (use_raw_for_response)
            {
                ssize_t packet_size = recvfrom(response_sock, response_buffer.data(), response_buffer.size(), MSG_DONTWAIT, nullptr, nullptr);
                if (packet_size > 0)
                {
                    std::string src_ip, dst_ip;
                    unsigned short src_port, dst_port;
                    const unsigned char* payload;
                    unsigned short payload_len;
                    if (parse_raw_packet(response_buffer, packet_size, src_ip, src_port, dst_ip, dst_port, payload, payload_len))
                    {
                        if (current_log_mode == LOG_VERBOSE) {
                            std::cout << "[" << get_timestamp_ms() << "] RAW: " << format_addr(src_ip, src_port) 
                                    << " -> " << format_addr(dst_ip, dst_port) << " (" << payload_len << " bytes payload)" << std::endl;
                        }
                        if (src_ip == target_ip)
                        {
                            if (current_log_mode == LOG_VERBOSE) {
                                if (!pending_responses.empty())
                                {
                                    auto req = pending_responses.front();
                                    double rtt = std::chrono::duration<double>(now - req.send_time).count() * 1000;
                                    std::cout << "  [RTT: " << std::fixed << std::setprecision(1) << rtt << " ms]" << std::endl;
                                    pending_responses.erase(pending_responses.begin());
                                }
                                if (payload_len >= 2)
                                {
                                    uint8_t b0 = payload[0], b1 = payload[1];
                                    std::cout << "  Byte[0]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b0 << std::dec
                                            << " (" << (int)b0 << ")  Byte[1]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b1 << std::dec
                                            << " (" << (int)b1 << ")  Combined: " << ((static_cast<int16_t>(b0) << 8) | b1) << std::endl;
                                }
                            } else {
                                // В режиме TSHARK всё равно нужно удалять pending_responses, но без вывода
                                if (!pending_responses.empty()) {
                                    pending_responses.erase(pending_responses.begin());
                                }
                            }
                        }
                    }
                }
// <<<BLOCK_20>>> END

// <<<BLOCK_21>>> START
            }
            else
            {
                struct sockaddr_in from_addr;
                struct in_addr to_addr;
                bool has_to_addr = false;
                ssize_t recvd = receive_udp_with_pktinfo(response_sock, response_buffer.data(), response_buffer.size(), MSG_DONTWAIT,
                                                         from_addr, to_addr, has_to_addr);
                if (recvd >= 0)
                {
                    char from_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
                    
                    std::string dst_ip_str;
                    if (has_to_addr)
                    {
                        char dst_ip[INET_ADDRSTRLEN];
                        inet_ntop(AF_INET, &to_addr, dst_ip, sizeof(dst_ip));
                        dst_ip_str = dst_ip;
                    }
                    else
                    {
                        dst_ip_str = get_any_local_ip();
                    }

                    unsigned short local_port_val = 0;
                    struct sockaddr_in temp_addr;
                    socklen_t temp_len = sizeof(temp_addr);
                    if (getsockname(response_sock, reinterpret_cast<struct sockaddr*>(&temp_addr), &temp_len) == 0)
                    {
                        local_port_val = ntohs(temp_addr.sin_port);
                    }
                    if (local_port_val == 0)
                    {
                        local_port_val = request_port; // fallback to config
                    }
                    if (current_log_mode == LOG_VERBOSE) {
                        std::cout << "[" << get_timestamp_ms() << "] UDP: " << format_addr(from_ip, ntohs(from_addr.sin_port))
                                << " -> " << format_addr(dst_ip_str, local_port_val) << " (" << recvd << " bytes)" << std::endl;
                    }
// <<<BLOCK_21>>> END

// <<<BLOCK_22>>> START
                    if (current_log_mode == LOG_VERBOSE) {
                        if (!pending_responses.empty())
                        {
                            auto req = pending_responses.front();
                            double rtt = std::chrono::duration<double>(now - req.send_time).count() * 1000;
                            std::cout << "  [RTT: " << std::fixed << std::setprecision(1) << rtt << " ms]" << std::endl;
                            pending_responses.erase(pending_responses.begin());
                        }
                        if (recvd >= 2)
                        {
                            uint8_t b0 = response_buffer[0], b1 = response_buffer[1];
                            std::cout << "  Byte[0]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b0 << std::dec
                                    << " (" << (int)b0 << ")  Byte[1]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b1 << std::dec
                                    << " (" << (int)b1 << ")  Combined: " << ((static_cast<int16_t>(b0) << 8) | b1) << std::endl;
                        }
                    } else {
                        // В режиме TSHARK всё равно нужно удалять pending_responses, но без вывода
                        if (!pending_responses.empty()) {
                            pending_responses.erase(pending_responses.begin());
                        }
                    }
                    if (recvd >= MIN_RESPONSE_SIZE_FOR_ANGLES)
                    {
                        const YLSToYVPacket* rpkt = reinterpret_cast<const YLSToYVPacket*>(response_buffer.data());
                        print_response(*rpkt, recvd, last_trigger_number, from_ip, ntohs(from_addr.sin_port), dst_ip_str, local_port_val);
                    }
                }
            }
        }
// <<<BLOCK_22>>> END

// <<<BLOCK_23>>> START
        // Обработка триггеров от 240
        if (ready > 0 && trigger_sock >= 0 && FD_ISSET(trigger_sock, &readfds))
        {
            if (use_raw_for_trigger)
            {
                ssize_t packet_size = recvfrom(trigger_sock, trigger_buffer.data(), trigger_buffer.size(), MSG_DONTWAIT, nullptr, nullptr);
                if (packet_size > 0)
                {
                    std::string src_ip, dst_ip;
                    unsigned short src_port, dst_port;
                    const unsigned char* payload;
                    unsigned short payload_len;
                    if (parse_raw_packet(trigger_buffer, packet_size, src_ip, src_port, dst_ip, dst_port, payload, payload_len))
                    {
                        if (current_log_mode == LOG_VERBOSE) {
                            std::cout << "[" << get_timestamp_ms() << "] RAW: " << format_addr(src_ip, src_port)
                                      << " -> " << format_addr(dst_ip, dst_port) << " (" << payload_len << " bytes payload)" << std::endl;
                        }
                        if (src_ip == trigger_ip && src_port == trigger_port && dst_port == local_port)
                        {
                            if (payload_len >= 4)
                            {
                                uint32_t tick = ntohl(*reinterpret_cast<const uint32_t*>(payload));
                                last_trigger_number = tick;
                                last_trigger_tact = tick;  // Сохраняем такт триггера для проверки группы
                                
                                if (current_log_mode == LOG_TSHARK) {
                                    print_tshark_log(get_timestamp_us(), src_ip, src_port, dst_ip, dst_port,
                                                    "TRIGGER", payload_len,
                                                    "Tact " + std::to_string(tick));
                                } else {
                                    std::cout << "\n";
                                    std::cout << "[" << get_timestamp_ms() << "] Tact " << tick << std::endl;
                                }
                                
                                if (!disable_send)
                                {
                                    if (trigger_delay_ms > 0)
                                        std::this_thread::sleep_for(std::chrono::milliseconds(trigger_delay_ms));
                                    send_request(response_sock >= 0 ? response_sock : trigger_sock, target_addr, response_size, counter, last_trigger_number);
                                    if (!disable_receive)
                                        pending_responses.push_back({counter, std::chrono::steady_clock::now(), timeout});
                                }
                            }
                        }
                    }
                }
            }
// <<<BLOCK_23>>> END

// <<<BLOCK_24>>> START
            else
            {
                struct sockaddr_in from_addr;
                struct in_addr to_addr;
                bool has_to_addr = false;
                ssize_t recvd = receive_udp_with_pktinfo(trigger_sock, trigger_buffer.data(), trigger_buffer.size(), MSG_DONTWAIT,
                                                         from_addr, to_addr, has_to_addr);
                if (recvd >= 0)
                {
                    char from_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
                    
                    std::string dst_ip_str;
                    if (has_to_addr)
                    {
                        char dst_ip[INET_ADDRSTRLEN];
                        inet_ntop(AF_INET, &to_addr, dst_ip, sizeof(dst_ip));
                        dst_ip_str = dst_ip;
                    }
                    else
                    {
                        dst_ip_str = get_any_local_ip();
                    }

                    unsigned short local_port_val = 0;
                    struct sockaddr_in temp_addr;
                    socklen_t temp_len = sizeof(temp_addr);
                    if (getsockname(trigger_sock, reinterpret_cast<struct sockaddr*>(&temp_addr), &temp_len) == 0)
                    {
                        local_port_val = ntohs(temp_addr.sin_port);
                    }
                    if (local_port_val == 0)
                    {
                        local_port_val = local_port;
                    }
                    
                    if (current_log_mode == LOG_VERBOSE) {
                        std::cout << "[" << get_timestamp_ms() << "] UDP: " << format_addr(from_ip, ntohs(from_addr.sin_port))
                                  << " -> " << format_addr(dst_ip_str, local_port_val) << " (" << recvd << " bytes)" << std::endl;
                    }
                    
                    if (std::string(from_ip) == trigger_ip && ntohs(from_addr.sin_port) == trigger_port)
                    {
                        if (recvd >= 4)
                        {
                            uint32_t tick = ntohl(*reinterpret_cast<const uint32_t*>(trigger_buffer.data()));
                            last_trigger_number = tick;
                            last_trigger_tact = tick;  // Сохраняем такт триггера для проверки группы
                            
                            if (current_log_mode == LOG_TSHARK) {
                                print_tshark_log(get_timestamp_us(), from_ip, ntohs(from_addr.sin_port), 
                                                dst_ip_str, local_port_val, "TRIGGER", recvd,
                                                "Tact " + std::to_string(tick));
                            } else {
                                std::cout << "\n";
                                std::cout << "[" << get_timestamp_ms() << "] Tact " << tick << std::endl;
                            }
                            
                            if (!disable_send)
                            {
                                if (trigger_delay_ms > 0)
                                    std::this_thread::sleep_for(std::chrono::milliseconds(trigger_delay_ms));
                                send_request(response_sock, target_addr, response_size, counter, last_trigger_number);
                                if (!disable_receive)
                                    pending_responses.push_back({counter, std::chrono::steady_clock::now(), timeout});
                            }
                        }
                    }
                }
            }
        }
// <<<BLOCK_24>>> END

// <<<BLOCK_25>>> START
        // Автоотправка по интервалу
        if (!disable_send && send_interval > 0.0)
        {
            auto now_time = std::chrono::steady_clock::now();
            if (std::chrono::duration<double>(now_time - last_send_time).count() >= send_interval)
            {
                send_request(response_sock, target_addr, response_size, counter, last_trigger_number);
                last_send_time = now_time;
                if (!disable_receive)
                    pending_responses.push_back({counter, std::chrono::steady_clock::now(), std::min(timeout, send_interval * 0.9)});
            }
        }
    }

    if (trigger_sock >= 0 && trigger_sock != raw_sock && trigger_sock != response_sock) close(trigger_sock);
    if (response_sock >= 0 && response_sock != raw_sock) close(response_sock);
    if (raw_sock >= 0) close(raw_sock);
    std::cout << "UDP oscilloscope stopped." << std::endl;
    return 0;
}
// <<<BLOCK_25>>> END
