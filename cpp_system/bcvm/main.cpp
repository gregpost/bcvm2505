// file: main.cpp
// <<<BLOCK-a0>>> START
#include <algorithm>                      // std::max
#include <arpa/inet.h>                    // inet_ntop, inet_pton, ntohl, ntohs, htonl, htons
#include <chrono>                         // std::chrono::steady_clock, duration, time_point
#include <cmath>                          // std::abs
#include <csignal>                        // std::signal, SIGINT, SIGTERM
#include <cstdint>                        // uint8_t, uint32_t, uint16_t, int16_t
#include <cstdlib>                        // std::exit
#include <cstring>                        // std::memcpy, std::memset, std::strncpy, strerror
#include <ctime>                          // std::localtime_r, std::strftime
#include <getopt.h>                       // getopt_long, option, required_argument, no_argument
#include <iomanip>                        // std::setw, std::setfill, std::hex, std::dec
#include <iostream>                       // std::cout, std::cerr, std::endl
#include <ifaddrs.h>                      // getifaddrs, freeifaddrs, struct ifaddrs
#include <linux/if_packet.h>              // sockaddr_ll
#include <net/ethernet.h>                 // struct ether_header, ETHERTYPE_IP
#include <net/if.h>                       // struct ifreq, IFNAMSIZ, SIOCGIFADDR
#include <netinet/ip.h>                   // struct iphdr, IPPROTO_UDP
#include <netinet/udp.h>                  // struct udphdr
#include <sstream>                        // std::ostringstream
#include <string>                         // std::string
#include <sys/ioctl.h>                    // ioctl, SIOCGIFADDR
#include <sys/select.h>                   // fd_set, FD_ZERO, FD_SET, FD_ISSET, select
#include <sys/socket.h>                   // socket, bind, sendto, recvmsg, setsockopt, getsockname, close
#include <thread>                         // std::this_thread::sleep_for
#include <vector>                         // std::vector
#include <atomic>                         // std::atomic (ДОБАВИТЬ)
#include <array>                          // std::array (ДОБАВИТЬ)
#include <sys/time.h>                     // gettimeofday (ДОБАВИТЬ)
// <<<BLOCK-a0>>> END

// <<<BLOCK-a9>>> START
#define APP_VERSION "1.3.1"
#define APP_NAME "УУ"

void print_version() {
    std::cout << APP_NAME << " v" << APP_VERSION << std::endl;
    std::cout << "Устройство управления с тактовой синхронизацией" << std::endl;
    std::cout << "Принимает триггеры от 240 хоста, отправляет запросы на 230 хост" << std::endl;
    std::cout << "и валидирует соответствие тактов" << std::endl;
}
// <<<BLOCK-a9>>> END

// <<<BLOCK-b0>>> START
// Режимы вывода логов
enum LogMode {
    LOG_VERBOSE,
    LOG_TSHARK,
    LOG_NONE      // Полное отключение логов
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
static uint32_t last_trigger_tact = 0;       // Последний такт от 240 хоста
static uint32_t last_req_tact = 0;           // Последний такт в пакете 152 байт к 230 хосту
static uint32_t last_resp_tact = 0;          // Последний такт из пакета 8192 байт от 230 хоста
static uint32_t prev_trigger_tact = 0;       // Предыдущий такт от 240 хоста (для проверки инкремента)
static uint32_t prev_resp_tact = 0;          // Предыдущий такт от 230 хоста (для проверки инкремента)
static bool has_prev_trigger = false;        // Был ли уже предыдущий такт от 240
static bool has_prev_resp = false;           // Был ли уже предыдущий такт от 230

// Флаги для накопления результатов валидации
static bool pending_validation = false;      // Есть ли ожидающая валидация

// Новые глобальные переменные для опций
static bool exit_on_tact_mismatch = false;  // Аварийное завершение при ошибке тактов
static bool test_error_mode = false;        // Режим генерации тестовой ошибки
static bool show_diagnostics = true;        // Показывать диагностику пакета 8192 байт (по умолчанию включено)
// <<<BLOCK-b0>>> END

// <<<BLOCK-b1>>> START
// Режимы получения времени для проверки свежести пакетов
enum TimestampMode {
    TIMESTAMP_KERNEL,    // Использовать SO_TIMESTAMP от ядра (наиболее точно)
    TIMESTAMP_USER,      // Замерять время в userspace после recvmsg
    TIMESTAMP_NONE,      // Не проверять возраст пакетов (все пропускать)
    TIMESTAMP_HW         // Аппаратные временные метки (PTP/PHC)
};

// Режимы работы приёмника
enum ReceiverMode {
    RECEIVER_UDP,        // Стандартный UDP сокет
    RECEIVER_RAW,        // RAW сокет (AF_PACKET) для обхода IP-стека
    RECEIVER_MMAP        // memory-mapped сокет (PACKET_MMAP) - минимальные задержки
};

// Режим отбрасывания старых пакетов
enum DropPolicy {
    DROP_BY_AGE,         // Отбрасывать пакеты старше max_age
    DROP_BY_SEQUENCE,    // Отбрасывать пакеты с нарушением порядка
    DROP_NONE            // Не отбрасывать пакеты
};

static TimestampMode current_timestamp_mode = TIMESTAMP_KERNEL;
static ReceiverMode current_receiver_mode = RECEIVER_UDP;
static DropPolicy current_drop_policy = DROP_BY_AGE;

// Настраиваемые параметры задержек (в миллисекундах)
static double g_max_packet_age_ms = 1.0;      // Максимальный возраст пакета (по умолчанию 1 мс)
static double g_select_timeout_ms = 10.0;     // Таймаут select() (по умолчанию 10 мс)
static double g_socket_timeout_us = 100.0;    // Таймаут сокета (по умолчанию 100 мкс)
static int g_socket_recv_buffer = 1024;       // Размер буфера приёма (байт)
static bool g_use_busy_loop = false;          // Режим busy-loop вместо select()
static bool g_use_ring_buffer = false;        // Использовать кольцевой буфер
static int g_ring_buffer_size = 2048;         // Размер кольцевого буфера (пакетов)
// <<<BLOCK-b1>>> END

// ==================== ПАКЕТ ЯВ>ЯЛС (152 байта) ==================================
// <<<BLOCK-b9>>> START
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
// <<<BLOCK-b9>>> END

// ==================== ПАКЕТ ЯЛС БКХО-А > ЯВ =====================================
// <<<BLOCK-c0>>> START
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
// <<<BLOCK-c0>>> END

// <<<BLOCK-c9>>> START
static_assert(sizeof(YVToYLSPacket) == 152, "YVToYLSPacket size must be 152");

constexpr int MIN_RESPONSE_SIZE_FOR_ANGLES = 189;
constexpr std::size_t BUFFER_SIZE = 65536;
constexpr int DEFAULT_LOCAL_PORT = 100;
constexpr int DEFAULT_TARGET_PORT = 101;
constexpr int DEFAULT_REQUEST_PORT = 200;
constexpr int DEFAULT_RESPONSE_SIZE = 8192;
constexpr double DEFAULT_SEND_INTERVAL = 0.0;
constexpr double DEFAULT_TRIGGER_TIMEOUT = 0.001;  // 1 мс для триггера от 240
constexpr double DEFAULT_YALS_TIMEOUT = 0.001;     // 1 мс для ответа от ЯЛС (230)
constexpr int DEFAULT_TRIGGER_DELAY_MS = 0;
constexpr const char* DEFAULT_TRIGGER_IP = "192.168.17.240";
constexpr int DEFAULT_TRIGGER_PORT = 200;
constexpr const char* DEFAULT_TARGET_IP = "192.168.17.230";

static volatile sig_atomic_t running = 1;
static uint32_t last_trigger_number = 0;  // Последний полученный номер триггера
// <<<BLOCK-c9>>> END

// <<<BLOCK-d0>>> START
// ===== MAC-АДРЕСА (для RAW-режима без ARP) =====
constexpr const char* DEFAULT_ASN_MAC = "2f:7e:91:89:a0:c0";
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
// <<<BLOCK-d0>>> END

// <<<BLOCK-d9>>> START
void signal_handler(int sig)
{
    (void)sig;
    running = 0;
}
// <<<BLOCK-d9>>> END

// <<<BLOCK-e0>>> START
std::string get_timestamp_ms()
{
    if (current_log_mode == LOG_NONE) return "";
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
// <<<BLOCK-e0>>> END

// <<<BLOCK-e9>>> START
std::string get_timestamp_us()
{
    if (current_log_mode == LOG_NONE) return "";
    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    auto micros = std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
    auto secs = micros / 1000000;
    auto us = micros % 1000000;
    
    std::ostringstream oss;
    oss << secs << "." << std::setw(6) << std::setfill('0') << us;
    return oss.str();
}

// Проверка свежести пакета по времени от ядра
bool is_packet_fresh_from_kernel(const struct timeval& kernel_timestamp, double max_age_ms) {
    if (kernel_timestamp.tv_sec == 0 && kernel_timestamp.tv_usec == 0) {
        return true;
    }
    
    struct timeval now;
    gettimeofday(&now, nullptr);
    
    long long kernel_us = (long long)kernel_timestamp.tv_sec * 1000000 + kernel_timestamp.tv_usec;
    long long now_us = (long long)now.tv_sec * 1000000 + now.tv_usec;
    double age_ms = (now_us - kernel_us) / 1000.0;
    
    return age_ms <= max_age_ms;
}

// Проверка свежести пакета по времени в userspace (после recvmsg)
bool is_packet_fresh_from_user(const std::chrono::steady_clock::time_point& receive_time, double max_age_ms) {
    auto now = std::chrono::steady_clock::now();
    auto age = std::chrono::duration<double, std::milli>(now - receive_time).count();
    return age <= max_age_ms;
}

// Проверка последовательности пакетов (для DROP_BY_SEQUENCE)
static uint32_t last_expected_sequence = 0;
static bool has_last_sequence = false;

bool is_packet_sequence_valid(uint32_t current_sequence) {
    if (!has_last_sequence) {
        last_expected_sequence = current_sequence + 1;
        has_last_sequence = true;
        return true;
    }
    
    bool valid = (current_sequence == last_expected_sequence);
    last_expected_sequence = current_sequence + 1;
    return valid;
}

// Обёртка для проверки свежести в зависимости от режима
bool is_packet_fresh(const struct timeval& kernel_timestamp, 
                     const std::chrono::steady_clock::time_point& user_time,
                     double max_age_ms, uint32_t sequence = 0) {
    
    switch (current_drop_policy) {
        case DROP_BY_AGE:
            switch (current_timestamp_mode) {
                case TIMESTAMP_KERNEL:
                    return is_packet_fresh_from_kernel(kernel_timestamp, max_age_ms);
                case TIMESTAMP_USER:
                    return is_packet_fresh_from_user(user_time, max_age_ms);
                case TIMESTAMP_NONE:
                default:
                    return true;
            }
        case DROP_BY_SEQUENCE:
            return is_packet_sequence_valid(sequence);
        case DROP_NONE:
        default:
            return true;
    }
}

double get_packet_age(const struct timeval& kernel_timestamp,
                      const std::chrono::steady_clock::time_point& user_time) {
    switch (current_timestamp_mode) {
        case TIMESTAMP_KERNEL: {
            if (kernel_timestamp.tv_sec == 0 && kernel_timestamp.tv_usec == 0) return 0.0;
            struct timeval now_tv;
            gettimeofday(&now_tv, nullptr);
            return (now_tv.tv_sec - kernel_timestamp.tv_sec) * 1000.0 + 
                   (now_tv.tv_usec - kernel_timestamp.tv_usec) / 1000.0;
        }
        case TIMESTAMP_USER: {
            auto now = std::chrono::steady_clock::now();
            return std::chrono::duration<double, std::milli>(now - user_time).count();
        }
        case TIMESTAMP_NONE:
        default:
            return 0.0;
    }
}
// <<<BLOCK-e9>>> END

// <<<BLOCK-f0>>> START
void print_tshark_log(const std::string& timestamp, const std::string& src_ip, int src_port,
                      const std::string& dst_ip, int dst_port, const std::string& protocol,
                      int length, const std::string& info)
{
    if (current_log_mode == LOG_NONE) return;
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
// <<<BLOCK-f0>>> END

// <<<BLOCK-f9>>> START
std::string to_hex_string(uint32_t value) {
    std::ostringstream oss;
    oss << std::hex << std::setw(8) << std::setfill('0') << value;
    return oss.str();
}
// <<<BLOCK-f9>>> END

// <<<BLOCK-g0>>> START
std::string to_bin_string(uint32_t value) {
    std::ostringstream oss;
    for (int i = 31; i >= 0; --i) {
        oss << ((value >> i) & 1);
        if (i % 8 == 0 && i != 0) oss << " ";
    }
    return oss.str();
}
// <<<BLOCK-g0>>> END

// <<<BLOCK-g9>>> START
uint32_t reverse_bytes_u32(uint32_t value) {
    return ((value & 0xFF) << 24) |
           ((value & 0xFF00) << 8) |
           ((value & 0xFF0000) >> 8) |
           ((value & 0xFF000000) >> 24);
}
// <<<BLOCK-g9>>> END

// <<<BLOCK-h0>>> START
void run_validation()
{
    if (!pending_validation) return;
    pending_validation = false;
    
    std::vector<std::string> errors;
    bool all_ok = true;
    
    // Проверка 1: такт от 240 равен такту в пакете 152 байт
    if (last_trigger_tact != 0 && last_req_tact != 0) {
        if (last_trigger_tact != last_req_tact) {
            errors.push_back("Такт 240 (" + std::to_string(last_trigger_tact) + ") != такт 152 (" + std::to_string(last_req_tact) + ")");
            all_ok = false;
        }
    }
    
    // Проверка 2: инкремент такта от 240
    if (has_prev_trigger && last_trigger_tact != 0) {
        if (last_trigger_tact != prev_trigger_tact + 1) {
            int32_t diff = static_cast<int32_t>(last_trigger_tact - prev_trigger_tact);
            errors.push_back("Такт 240 изменился некорректно: " + std::to_string(prev_trigger_tact) + " -> " + std::to_string(last_trigger_tact) + " (разница: " + std::to_string(diff) + ")");
            all_ok = false;
        }
    }
    
    // Проверка 3: инкремент такта от 230
    if (has_prev_resp && last_resp_tact != 0) {
        if (last_resp_tact != prev_resp_tact + 1) {
            int32_t diff = static_cast<int32_t>(last_resp_tact - prev_resp_tact);
            errors.push_back("Такт 230 изменился некорректно: " + std::to_string(prev_resp_tact) + " -> " + std::to_string(last_resp_tact) + " (разница: " + std::to_string(diff) + ")");
            all_ok = false;
        }
    }
    
    // Вывод результата (только если логи не отключены)
    if (current_log_mode != LOG_NONE) {
        if (all_ok && (last_trigger_tact != 0 || last_resp_tact != 0)) {
            std::cout << std::endl;
            std::cout << COLOR_GREEN << COLOR_BOLD;
            std::cout << "=== ВАЛИДАЦИЯ: OK ===" << std::endl;
            std::cout << COLOR_RESET;
            std::cout << std::endl;
        } else if (!errors.empty()) {
            std::cout << std::endl;
            std::cout << COLOR_RED << COLOR_BOLD;
            std::cout << "=== ВАЛИДАЦИЯ: ОШИБКИ ===" << std::endl;
            for (const auto& err : errors) {
                std::cout << "  " << err << std::endl;
            }
            std::cout << COLOR_RESET;
            std::cout << std::endl;
            
            if (exit_on_tact_mismatch) {
                std::cout << COLOR_RED << COLOR_BOLD
                          << "АВАРИЙНОЕ ЗАВЕРШЕНИЕ!"
                          << COLOR_RESET << std::endl;
                exit(1);
            }
        }
    }
    
    // Обновляем предыдущие значения
    if (last_trigger_tact != 0) {
        prev_trigger_tact = last_trigger_tact;
        has_prev_trigger = true;
    }
    if (last_resp_tact != 0) {
        prev_resp_tact = last_resp_tact;
        has_prev_resp = true;
    }
    
    // Сбрасываем для следующей группы
    last_trigger_tact = 0;
    last_req_tact = 0;
    last_resp_tact = 0;
}
// <<<BLOCK-h0>>> END

// <<<BLOCK-h9>>> START
std::string format_addr(const std::string& ip, unsigned short port)
{
    std::ostringstream oss;
    oss << ip << ":" << port;
    return oss.str();
}
// <<<BLOCK-h9>>> END

// <<<BLOCK-i0>>> START
void fill_angles(YVToYLSPacket& pkt, int tick)
{
    for (int block = 0; block < 12; ++block)
        for (int ang = 0; ang < 2; ++ang)
        {
            int value = -140 + ((tick + block * 10 + ang * 5) % 281);
            pkt.ykp_angel[block][ang] = static_cast<int16_t>(value);
        }
}
// <<<BLOCK-i0>>> END

// <<<BLOCK-i9>>> START
// Вспомогательная структура для хранения смещений и размеров полей
struct ResponseFieldOffsets {
    size_t offset_yls_index;
    size_t offset_command;
    size_t offset_counter;
    size_t offset_yps_mask_BKHO_A;
    size_t offset_yps_mask;
    size_t offset_ykp_angel;
    size_t offset_yaz_data;
    size_t offset_ylk_data;
    size_t offset_yvp_data;
    size_t offset_reserv;
    
    size_t size_yls_index;
    size_t size_command;
    size_t size_counter;
    size_t size_yps_mask_BKHO_A;
    size_t size_yps_mask;
    size_t size_ykp_angel;
    size_t size_yaz_data;
    size_t size_ylk_data;
    size_t size_yvp_data;
    size_t size_reserv;
};

ResponseFieldOffsets calculate_response_offsets(const YLSToYVPacket& pkt) {
    ResponseFieldOffsets offsets;
    offsets.offset_yls_index = offsetof(YLSToYVPacket, yls_index);
    offsets.offset_command = offsetof(YLSToYVPacket, command);
    offsets.offset_counter = offsetof(YLSToYVPacket, counter);
    offsets.offset_yps_mask_BKHO_A = offsetof(YLSToYVPacket, yps_mask_BKHO_A);
    offsets.offset_yps_mask = offsetof(YLSToYVPacket, yps_mask);
    offsets.offset_ykp_angel = offsetof(YLSToYVPacket, ykp_angel);
    offsets.offset_yaz_data = offsetof(YLSToYVPacket, yaz_data);
    offsets.offset_ylk_data = offsetof(YLSToYVPacket, ylk_data);
    offsets.offset_yvp_data = offsetof(YLSToYVPacket, yvp_data);
    offsets.offset_reserv = offsetof(YLSToYVPacket, reserv);
    
    offsets.size_yls_index = sizeof(pkt.yls_index);
    offsets.size_command = sizeof(pkt.command);
    offsets.size_counter = sizeof(pkt.counter);
    offsets.size_yps_mask_BKHO_A = sizeof(pkt.yps_mask_BKHO_A);
    offsets.size_yps_mask = sizeof(pkt.yps_mask);
    offsets.size_ykp_angel = sizeof(pkt.ykp_angel);
    offsets.size_yaz_data = sizeof(pkt.yaz_data);
    offsets.size_ylk_data = sizeof(pkt.ylk_data);
    offsets.size_yvp_data = sizeof(pkt.yvp_data);
    offsets.size_reserv = sizeof(pkt.reserv);
    
    return offsets;
}
// <<<BLOCK-i9>>> END

// <<<BLOCK-j0>>> START
struct ExtractedTacts {
    uint32_t tact_from_counter;
    uint32_t tact_from_reserv_21;
    uint32_t tact_from_ylk;
    uint32_t tact_from_yvp;
    uint32_t tact_at_59;
    uint32_t tact_at_189;
    uint32_t tact_at_381;
    uint32_t actual_tact;
};

ExtractedTacts extract_tacts_from_packet(const YLSToYVPacket& pkt, const uint8_t* raw, int response_size) {
    ExtractedTacts tacts;
    tacts.tact_from_counter = ntohl(pkt.counter);
    
    std::memcpy(&tacts.tact_from_reserv_21, &pkt.reserv[21], sizeof(tacts.tact_from_reserv_21));
    tacts.tact_from_reserv_21 = ntohl(tacts.tact_from_reserv_21);
    
    std::memcpy(&tacts.tact_from_ylk, &pkt.ylk_data[0][0], sizeof(tacts.tact_from_ylk));
    tacts.tact_from_ylk = ntohl(tacts.tact_from_ylk);
    
    std::memcpy(&tacts.tact_from_yvp, &pkt.yvp_data[0][0], sizeof(tacts.tact_from_yvp));
    tacts.tact_from_yvp = ntohl(tacts.tact_from_yvp);
    
    if (response_size > 63) {
        std::memcpy(&tacts.tact_at_59, raw + 59, sizeof(tacts.tact_at_59));
        tacts.tact_at_59 = ntohl(tacts.tact_at_59);
    } else {
        tacts.tact_at_59 = 0;
    }
    
    if (response_size > 193) {
        std::memcpy(&tacts.tact_at_189, raw + 189, sizeof(tacts.tact_at_189));
        tacts.tact_at_189 = ntohl(tacts.tact_at_189);
    } else {
        tacts.tact_at_189 = 0;
    }
    
    if (response_size > 385) {
        std::memcpy(&tacts.tact_at_381, raw + 381, sizeof(tacts.tact_at_381));
        tacts.tact_at_381 = ntohl(tacts.tact_at_381);
    } else {
        tacts.tact_at_381 = 0;
    }
    
    tacts.actual_tact = tacts.tact_from_counter;
    last_resp_tact = tacts.actual_tact;
    
    return tacts;
}
// <<<BLOCK-j0>>> END

// <<<BLOCK-j9>>> START
void print_tshark_response(const std::string& src_ip, int src_port,
                           const std::string& dst_ip, int dst_port,
                           int response_size, uint32_t actual_tact) {
    uint32_t tact_display = reverse_bytes_u32(actual_tact);
    std::ostringstream tact_info;
    tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
              << std::dec << " (" << tact_display << ")"
              << " [" << to_bin_string(actual_tact) << "]";
    
    print_tshark_log(get_timestamp_us(), src_ip, src_port, dst_ip, dst_port,
                     "YAV_RESP", response_size, tact_info.str());
}
// <<<BLOCK-j9>>> END

// <<<BLOCK-k0>>> START
void print_field_diagnostics(const YLSToYVPacket& pkt, const ResponseFieldOffsets& offsets) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << COLOR_YELLOW << COLOR_BOLD;
    std::cout << "=== ДИАГНОСТИКА СТРУКТУРЫ ПАКЕТА 8192 БАЙТ ===" << std::endl;
    
    std::cout << "Поля структуры YLSToYVPacket (размер: " << sizeof(YLSToYVPacket) << " байт):" << std::endl;
    std::cout << "  yls_index:        байты [" << offsets.offset_yls_index << "-" 
              << (offsets.offset_yls_index + offsets.size_yls_index - 1) 
              << "] размер=" << offsets.size_yls_index << " значение=" << static_cast<int>(pkt.yls_index) << std::endl;
    std::cout << "  command:          байты [" << offsets.offset_command << "-" 
              << (offsets.offset_command + offsets.size_command - 1) 
              << "] размер=" << offsets.size_command << " значение=" << static_cast<int>(pkt.command) << std::endl;
    std::cout << "  counter:          байты [" << offsets.offset_counter << "-" 
              << (offsets.offset_counter + offsets.size_counter - 1) 
              << "] размер=" << offsets.size_counter << " значение=0x" << std::hex << std::setw(8) << std::setfill('0') 
              << ntohl(pkt.counter) << std::dec << " (" << ntohl(pkt.counter) << ")" << std::endl;
    std::cout << "  yps_mask_BKHO_A:  байты [" << offsets.offset_yps_mask_BKHO_A << "-" 
              << (offsets.offset_yps_mask_BKHO_A + offsets.size_yps_mask_BKHO_A - 1) 
              << "] размер=" << offsets.size_yps_mask_BKHO_A << std::endl;
    std::cout << "  yps_mask[12][3]:  байты [" << offsets.offset_yps_mask << "-" 
              << (offsets.offset_yps_mask + offsets.size_yps_mask - 1) 
              << "] размер=" << offsets.size_yps_mask << std::endl;
    std::cout << "  ykp_angel[12][3][2]: байты [" << offsets.offset_ykp_angel << "-" 
              << (offsets.offset_ykp_angel + offsets.size_ykp_angel - 1) 
              << "] размер=" << offsets.size_ykp_angel << std::endl;
    std::cout << "  yaz_data[12][3][24]: байты [" << offsets.offset_yaz_data << "-" 
              << (offsets.offset_yaz_data + offsets.size_yaz_data - 1) 
              << "] размер=" << offsets.size_yaz_data << std::endl;
    std::cout << "  ylk_data[12][16]: байты [" << offsets.offset_ylk_data << "-" 
              << (offsets.offset_ylk_data + offsets.size_ylk_data - 1) 
              << "] размер=" << offsets.size_ylk_data << std::endl;
    std::cout << "  yvp_data[12][54]: байты [" << offsets.offset_yvp_data << "-" 
              << (offsets.offset_yvp_data + offsets.size_yvp_data - 1) 
              << "] размер=" << offsets.size_yvp_data << std::endl;
    std::cout << "  reserv:           байты [" << offsets.offset_reserv << "-" 
              << (offsets.offset_reserv + offsets.size_reserv - 1) 
              << "] размер=" << offsets.size_reserv << std::endl;
}
// <<<BLOCK-k0>>> END

// <<<BLOCK-k9>>> START
void print_tact_search_diagnostics(const YLSToYVPacket& pkt, const ResponseFieldOffsets& offsets,
                                   const ExtractedTacts& tacts, const uint8_t* raw) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << "\nПоиск такта в разных местах пакета:" << std::endl;
    std::cout << "  counter (байты " << offsets.offset_counter << "-" << (offsets.offset_counter + 3) << "): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_from_counter 
              << std::dec << " (" << tacts.tact_from_counter << ") [" << to_bin_string(tacts.tact_from_counter) << "]" << std::endl;
    std::cout << "  reserv[21] (байты " << (offsets.offset_reserv + 21) << "-" << (offsets.offset_reserv + 24) << "): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_from_reserv_21 
              << std::dec << " (" << tacts.tact_from_reserv_21 << ") [" << to_bin_string(tacts.tact_from_reserv_21) << "]" << std::endl;
    std::cout << "  ylk_data[0] (байты " << offsets.offset_ylk_data << "-" << (offsets.offset_ylk_data + 3) << "): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_from_ylk 
              << std::dec << " (" << tacts.tact_from_ylk << ") [" << to_bin_string(tacts.tact_from_ylk) << "]" << std::endl;
    std::cout << "  yvp_data[0] (байты " << offsets.offset_yvp_data << "-" << (offsets.offset_yvp_data + 3) << "): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_from_yvp 
              << std::dec << " (" << tacts.tact_from_yvp << ") [" << to_bin_string(tacts.tact_from_yvp) << "]" << std::endl;
    std::cout << "  смещение +59 (байты 59-62): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_at_59 
              << std::dec << " (" << tacts.tact_at_59 << ") [" << to_bin_string(tacts.tact_at_59) << "]" << std::endl;
    std::cout << "  смещение +189 (байты 189-192): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_at_189 
              << std::dec << " (" << tacts.tact_at_189 << ") [" << to_bin_string(tacts.tact_at_189) << "]" << std::endl;
    std::cout << "  смещение +381 (байты 381-384): 0x" 
              << std::hex << std::setw(8) << std::setfill('0') << tacts.tact_at_381 
              << std::dec << " (" << tacts.tact_at_381 << ") [" << to_bin_string(tacts.tact_at_381) << "]" << std::endl;
    
    std::cout << "\nПервые 64 байта пакета:" << std::endl;
    for (int i = 0; i < 64; i += 16) {
        std::cout << "  " << std::setw(4) << i << ": ";
        for (int j = 0; j < 16 && (i + j) < 64; ++j) {
            std::cout << std::hex << std::setw(2) << std::setfill('0') 
                      << static_cast<int>(raw[i + j]) << " ";
        }
        std::cout << std::dec << std::endl;
    }
    
    std::cout << "=========================================" << std::endl;
    std::cout << COLOR_RESET;
}
// <<<BLOCK-k9>>> END

// <<<BLOCK-l0>>> START
void print_verbose_response(const YLSToYVPacket& pkt, int response_size,
                            uint32_t tact_display, uint32_t actual_tact) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << "\n";
    std::cout << "=== Response packet (" << response_size << " bytes) ===" << std::endl;
    std::cout << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
              << std::dec << " (" << tact_display << ") [" << to_bin_string(actual_tact) << "]" << std::endl;
    std::cout << "yls_index: " << static_cast<int>(pkt.yls_index) << std::endl;
    std::cout << "command: " << static_cast<int>(pkt.command) << std::endl;
    std::cout << "counter: 0x" << std::hex << std::setw(8) << std::setfill('0') << ntohl(pkt.counter) 
              << std::dec << " (" << ntohl(pkt.counter) << ")" << std::endl;
    if (response_size >= 189) {
        std::cout << "yps_mask_BKHO_A: ";
        for (int i = 0; i < 3; ++i)
            std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(pkt.yps_mask_BKHO_A[i]) << " ";
        std::cout << std::dec << std::endl;
    }
    std::cout << "=============================" << std::endl;
}
// <<<BLOCK-l0>>> END

// <<<BLOCK-l9>>> START
void print_response(const YLSToYVPacket& pkt, int response_size,
                    const std::string& src_ip, int src_port, 
                    const std::string& dst_ip, int dst_port) {
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&pkt);
    
    ResponseFieldOffsets offsets = calculate_response_offsets(pkt);
    ExtractedTacts tacts = extract_tacts_from_packet(pkt, raw, response_size);
    
    uint32_t tact_display = reverse_bytes_u32(tacts.actual_tact);
    
    if (current_log_mode == LOG_TSHARK) {
        print_tshark_response(src_ip, src_port, dst_ip, dst_port, response_size, tacts.actual_tact);
    }
    
    if (show_diagnostics && current_log_mode != LOG_NONE) {
        print_field_diagnostics(pkt, offsets);
        print_tact_search_diagnostics(pkt, offsets, tacts, raw);
    }
    
    if (current_log_mode == LOG_TSHARK) {
        run_validation();
    } else if (current_log_mode != LOG_NONE) {
        print_verbose_response(pkt, response_size, tact_display, tacts.actual_tact);
    }
}
// <<<BLOCK-l9>>> END

// <<<BLOCK-m0>>> START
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
// <<<BLOCK-m0>>> END

// <<<BLOCK-m9>>> START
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
// <<<BLOCK-m9>>> END

// <<<BLOCK-n0>>> START
ssize_t receive_udp_with_pktinfo(int sock, void* buf, size_t len, int flags,
                                 struct sockaddr_in& from_addr, struct in_addr& to_addr,
                                 bool& has_to_addr, struct timeval& timestamp)
{
    has_to_addr = false;
    timestamp.tv_sec = 0;
    timestamp.tv_usec = 0;
    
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
            }
            else if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMP)
            {
                timestamp = *(struct timeval*)CMSG_DATA(cmsg);
            }
        }
    }
    return recvd;
}
// <<<BLOCK-n0>>> END

// <<<BLOCK-n1>>> START
// Кольцевой буфер для zero-copy приёма пакетов
template<typename T, size_t Size>
class RingBuffer {
private:
    std::array<T, Size> buffer;
    std::atomic<size_t> head{0};
    std::atomic<size_t> tail{0};
    std::atomic<bool> full{false};
    
public:
    bool push(const T& item) {
        size_t current_head = head.load(std::memory_order_relaxed);
        size_t next_head = (current_head + 1) % Size;
        
        if (next_head == tail.load(std::memory_order_acquire)) {
            full.store(true, std::memory_order_relaxed);
            return false;  // Буфер полон
        }
        
        buffer[current_head] = item;
        head.store(next_head, std::memory_order_release);
        return true;
    }
    
    bool pop(T& item) {
        size_t current_tail = tail.load(std::memory_order_relaxed);
        
        if (current_tail == head.load(std::memory_order_acquire)) {
            full.store(false, std::memory_order_relaxed);
            return false;  // Буфер пуст
        }
        
        item = buffer[current_tail];
        tail.store((current_tail + 1) % Size, std::memory_order_release);
        return true;
    }
    
    size_t size() const {
        size_t current_head = head.load(std::memory_order_acquire);
        size_t current_tail = tail.load(std::memory_order_acquire);
        if (current_head >= current_tail) {
            return current_head - current_tail;
        }
        return Size - current_tail + current_head;
    }
    
    bool is_full() const {
        return full.load(std::memory_order_acquire);
    }
    
    bool is_empty() const {
        return head.load(std::memory_order_acquire) == tail.load(std::memory_order_acquire);
    }
};

// Структура пакета с временной меткой для кольцевого буфера
struct TimestampedPacket {
    std::vector<uint8_t> data;
    struct timeval kernel_timestamp;
    std::chrono::steady_clock::time_point user_timestamp;
    uint32_t sequence_number;
    size_t size;
};

static RingBuffer<TimestampedPacket, 2048> g_packet_ring_buffer;
static std::atomic<uint32_t> g_packet_counter{0};

// Функция для добавления временной метки в UDP-пакет перед отправкой
void add_timestamp_to_packet(uint8_t* packet_data, size_t packet_size, 
                              uint32_t sequence_num, uint64_t timestamp_ns) {
    // Сохраняем временную метку в конец пакета (если есть место)
    if (packet_size >= 12) {
        uint64_t* ts_ptr = reinterpret_cast<uint64_t*>(packet_data + packet_size - 8);
        *ts_ptr = timestamp_ns;
        
        uint32_t* seq_ptr = reinterpret_cast<uint32_t*>(packet_data + packet_size - 12);
        *seq_ptr = sequence_num;
    }
}

// Структура для PACKET_MMAP (zero-copy приём)
struct MMapRing {
    void* ring_buffer;
    unsigned int block_size;
    unsigned int block_num;
    unsigned int frame_size;
    unsigned int frame_num;
    int version;
};

int create_mmap_socket(int port) {
    int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (sock < 0) {
        std::perror("mmap socket");
        return -1;
    }
    
    // Настройка PACKET_MMAP для минимальных задержек
    int version = TPACKET_V3;
    if (setsockopt(sock, SOL_PACKET, PACKET_VERSION, &version, sizeof(version)) < 0) {
        std::perror("PACKET_VERSION");
    }
    
    // Установка минимального буфера
    int recv_buf_size = g_socket_recv_buffer;
    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &recv_buf_size, sizeof(recv_buf_size));
    
    // Настройка PACKET_RX_RING для кольцевого буфера в ядре
    struct tpacket_req3 req;
    memset(&req, 0, sizeof(req));
    req.tp_block_size = getpagesize() * 64;  // 256KB блоки
    req.tp_block_nr = 8;                      // 8 блоков = 2MB
    req.tp_frame_size = 2048;                 // 2KB на фрейм
    req.tp_frame_nr = req.tp_block_size * req.tp_block_nr / req.tp_frame_size;
    req.tp_retire_blk_tov = 1;                // 1 мс таймаут блока
    
    if (setsockopt(sock, SOL_PACKET, PACKET_RX_RING, &req, sizeof(req)) < 0) {
        std::perror("PACKET_RX_RING");
    }
    
    // Включаем временные метки
    int timestamp_enable = 1;
    setsockopt(sock, SOL_SOCKET, SO_TIMESTAMP, &timestamp_enable, sizeof(timestamp_enable));
    
    return sock;
}

// Приём через PACKET_MMAP (нужны права root)
ssize_t receive_mmap(int sock, void* buf, size_t len, struct sockaddr_ll& from_addr,
                     struct timeval& timestamp) {
    struct msghdr msg;
    struct iovec iov[1];
    char control_buf[512];
    
    std::memset(&msg, 0, sizeof(msg));
    iov[0].iov_base = buf;
    iov[0].iov_len = len;
    msg.msg_iov = iov;
    msg.msg_iovlen = 1;
    msg.msg_name = &from_addr;
    msg.msg_namelen = sizeof(from_addr);
    msg.msg_control = control_buf;
    msg.msg_controllen = sizeof(control_buf);
    
    ssize_t recvd = recvmsg(sock, &msg, MSG_DONTWAIT);
    if (recvd >= 0) {
        struct cmsghdr* cmsg;
        for (cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
            if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMP) {
                timestamp = *(struct timeval*)CMSG_DATA(cmsg);
            }
        }
    }
    return recvd;
}

// Функция для сброса кольцевого буфера при переполнении
void reset_ring_buffer_if_full() {
    if (g_packet_ring_buffer.is_full()) {
        TimestampedPacket dummy;
        while (g_packet_ring_buffer.pop(dummy)) {
            // Просто очищаем буфер
        }
        std::cout << COLOR_YELLOW << "[RING] Буфер был переполнен, сброшен" << COLOR_RESET << std::endl;
    }
}
// <<<BLOCK-n1>>> END

// <<<BLOCK-n9>>> START
void init_request_packet(YVToYLSPacket& pkt, int& counter, uint8_t yps_mask_bkho_a_value) {
    std::memset(&pkt, 0, sizeof(pkt));
    pkt.yls_index = 0;
    pkt.command = 1;
    pkt.counter = htonl(++counter);
    pkt.yps_mask_BKHO_A = yps_mask_bkho_a_value;
    std::memset(pkt.yps_mask, 0xFF, sizeof(pkt.yps_mask));
    fill_angles(pkt, counter);
}
// <<<BLOCK-n9>>> END

// <<<BLOCK-o0>>> START
// Расчет такта для отправки с учетом тестового режима
uint32_t calculate_tact_to_send(uint32_t trigger_number, bool& is_test_error) {
    uint32_t tact_to_send = trigger_number;
    is_test_error = false;
    
    if (test_error_mode) {
        tact_to_send = trigger_number + 1;
        is_test_error = true;
        if (current_log_mode == LOG_VERBOSE) {
            std::cout << COLOR_YELLOW << "[ТЕСТОВАЯ ОШИБКА] Отправляем такт " << tact_to_send 
                      << " вместо " << trigger_number << COLOR_RESET << std::endl;
        }
    }
    return tact_to_send;
}
// <<<BLOCK-o0>>> END

// <<<BLOCK-o9>>> START
// Установка такта и размера ответа в пакет
void set_tact_and_response_size(YVToYLSPacket& pkt, uint32_t tact_to_send, int response_size) {
    pkt.trigger_number = htonl(tact_to_send);
    
    int32_t resp_size_net = htonl(response_size);
    std::memcpy(&pkt.reserv[21], &resp_size_net, sizeof(resp_size_net));
}
// <<<BLOCK-o9>>> END

// <<<BLOCK-p0>>> START
// Получение локального IP и порта сокета
struct LocalEndpointInfo {
    std::string ip;
    unsigned short port;
};

LocalEndpointInfo get_local_endpoint_info(int sock) {
    LocalEndpointInfo info;
    info.ip = get_any_local_ip();
    info.port = 0;
    
    struct sockaddr_in local_addr;
    socklen_t local_len = sizeof(local_addr);
    if (getsockname(sock, reinterpret_cast<struct sockaddr*>(&local_addr), &local_len) == 0) {
        info.port = ntohs(local_addr.sin_port);
    }
    return info;
}
// <<<BLOCK-p0>>> END

// <<<BLOCK-p9>>> START
// Отправка пакета через сокет
bool send_packet(int sock, const YVToYLSPacket& pkt, const struct sockaddr_in& target_addr) {
    ssize_t sent = sendto(sock, &pkt, sizeof(pkt), 0,
                          reinterpret_cast<const struct sockaddr*>(&target_addr), sizeof(target_addr));
    if (sent != sizeof(pkt)) {
        std::perror("sendto request");
        return false;
    }
    return true;
}
// <<<BLOCK-p9>>> END

// <<<BLOCK-q0>>> START
// Получение информации о цели
struct TargetInfo {
    std::string ip;
    int port;
};

TargetInfo get_target_info(const struct sockaddr_in& target_addr) {
    TargetInfo info;
    char ip_buf[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &target_addr.sin_addr, ip_buf, sizeof(ip_buf));
    info.ip = ip_buf;
    info.port = ntohs(target_addr.sin_port);
    return info;
}
// <<<BLOCK-q0>>> END

// <<<BLOCK-q9>>> START
// Форматирование такта для отображения
struct FormattedTact {
    uint32_t sent;
    uint32_t display;
    std::string string;
};

FormattedTact format_tact_for_log(uint32_t tact_sent) {
    FormattedTact result;
    result.sent = tact_sent;
    result.display = reverse_bytes_u32(tact_sent);
    
    std::ostringstream oss;
    oss << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << result.display 
        << std::dec << " (" << result.display << ")"
        << " [" << to_bin_string(tact_sent) << "]";
    result.string = oss.str();
    
    return result;
}
// <<<BLOCK-q9>>> END

// <<<BLOCK-r0>>> START
// Логирование в TSHARK формате
void log_request_tshark(const LocalEndpointInfo& local, const TargetInfo& target,
                        int packet_size, const FormattedTact& tact) {
    print_tshark_log(get_timestamp_us(), local.ip, local.port, 
                     target.ip, target.port,
                     "YAV_REQ", packet_size, tact.string);
}
// <<<BLOCK-r0>>> END

// <<<BLOCK-r9>>> START
// Логирование в VERBOSE формате
void log_request_verbose(int counter, const LocalEndpointInfo& local, 
                         const TargetInfo& target, int packet_size,
                         const FormattedTact& tact) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << "\n";
    std::cout << "[" << get_timestamp_ms() << "] Request #" << counter 
              << " (" << tact.string << ")"
              << " sent " << format_addr(local.ip, local.port)
              << " -> " << format_addr(target.ip, target.port)
              << " (" << packet_size << " bytes)" << std::endl;
}
// <<<BLOCK-r9>>> END

// <<<BLOCK-s0>>> START
void send_request(int udp_sock, const struct sockaddr_in& target_addr, 
                  int response_size, int& counter, uint32_t trigger_number,
                  uint8_t yps_mask_bkho_a_value) {
    YVToYLSPacket request_pkt;
    init_request_packet(request_pkt, counter, yps_mask_bkho_a_value);
    
    bool is_test_error = false;
    uint32_t tact_to_send = calculate_tact_to_send(trigger_number, is_test_error);
    set_tact_and_response_size(request_pkt, tact_to_send, response_size);
    
    LocalEndpointInfo local = get_local_endpoint_info(udp_sock);
    TargetInfo target = get_target_info(target_addr);
    
    if (!send_packet(udp_sock, request_pkt, target_addr)) {
        return;
    }
    
    uint32_t tact_sent = is_test_error ? (trigger_number + 1) : trigger_number;
    last_req_tact = tact_sent;
    
    FormattedTact tact = format_tact_for_log(tact_sent);
    
    if (current_log_mode == LOG_TSHARK) {
        log_request_tshark(local, target, sizeof(request_pkt), tact);
    } else {
        log_request_verbose(counter, local, target, sizeof(request_pkt), tact);
    }
}
// <<<BLOCK-s0>>> END

// <<<BLOCK-s9>>> START
// Модифицированная структура для хранения информации об ожидающем ответе
struct PendingRequest {
    int counter;
    std::chrono::steady_clock::time_point send_time;
    double timeout;
    std::string target_ip;   // добавлено: IP адрес, от которого ожидается ответ
    int target_port;         // добавлено: порт, от которого ожидается ответ
};
// <<<BLOCK-s9>>> END

// <<<BLOCK-t0>>> START
struct ProgramConfig {
    int local_port = DEFAULT_LOCAL_PORT;
    int target_port = DEFAULT_TARGET_PORT;
    int request_port = DEFAULT_REQUEST_PORT;
    int response_size = DEFAULT_RESPONSE_SIZE;
    double send_interval = DEFAULT_SEND_INTERVAL;
    double trigger_timeout = DEFAULT_TRIGGER_TIMEOUT;
    double yals_timeout = DEFAULT_YALS_TIMEOUT;
    int trigger_delay_ms = DEFAULT_TRIGGER_DELAY_MS;
    std::string target_ip = DEFAULT_TARGET_IP;
    std::string trigger_ip = DEFAULT_TRIGGER_IP;
    int trigger_port = DEFAULT_TRIGGER_PORT;
    bool disable_send = false;
    bool disable_receive = false;
    bool disable_listen_trigger = false;
    std::string trigger_mac = DEFAULT_ASN_MAC;
    std::string target_mac = DEFAULT_YALS_MAC;
    std::string local_mac = DEFAULT_BCVM_MAC;
    bool use_mac_for_trigger = false;
    bool use_mac_for_response = false;
    bool use_raw_for_trigger = false;
    bool use_raw_for_response = false;
    uint8_t yps_mask_bkho_a_value = 5;
};
// <<<BLOCK-t0>>> END

// <<<BLOCK-t9>>> START
void print_help(const char* prog_name) {
    std::cout << "Usage: " << prog_name << " [OPTIONS]\n"
              << "Options:\n"
              << "  -v, --version          Show version information\n"
              << "  --tshark-log           Enable tshark-style compact logging\n"
              << "  --no-log               Disable all logging (no UART output)\n"
              << "  --exit-on-error        Exit immediately when tact mismatch detected\n"
              << "  --test-error           Generate test error\n"
              << "  --no-diag              Hide diagnostics\n"
              << "  -p, --local-port       Local UDP port for trigger\n"
              << "  -r, --response-size    Expected response size\n"
              << "  -t, --target-ip        Target IP for request\n"
              << "  -d, --target-port      Target UDP port\n"
              << "  -l, --request-port     Local port for requests\n"
              << "  -s, --trigger-ip       Trigger source IP\n"
              << "  -q, --trigger-port     Trigger source port\n"
              << "  -i, --interval         Send interval in seconds\n"
              << "  -w, --trigger-timeout  Timeout for trigger (seconds)\n"
              << "  -W, --yals-timeout     Timeout for YALS response (seconds)\n"
              << "  -D, --trigger-delay    Delay after trigger in ms\n"
              << "  --yps-mask-bkho-a      Set yps_mask_BKHO_A byte value (default: 5)\n"
              << "  --raw-trigger          Use RAW socket for trigger\n"
              << "  --raw-response         Use RAW socket for response\n"
              << "  --use-mac              Send directly to MAC\n"
              << "  -M, --trigger-mac      MAC of trigger source\n"
              << "  -N, --target-mac       MAC of target device\n"
              << "  -L, --local-mac        MAC of local interface\n"
              << "  --raw-both             Use RAW for both\n"
              << "  --udp-both             Use UDP for both\n"
              << "  -S, --no-send          Disable sending\n"
              << "  -R, --no-receive       Disable receiving\n"
              << "  -T, --no-listen-trigger Disable trigger listening\n"
              << "  -h, --help             Show this help\n"
              << "\nРасширенные опции отладки временных меток:\n"
              << "  --timestamp-kernel     Use SO_TIMESTAMP from kernel (default)\n"
              << "  --timestamp-user       Measure time in userspace after recvmsg\n"
              << "  --timestamp-none       Disable packet age checking\n"
              << "  --timestamp-hw         Use hardware timestamps (PTP/PHC)\n"
              << "  --timestamp-rx         Timestamp on RX path only\n"
              << "  --timestamp-tx         Timestamp on TX path only\n"
              << "  --timestamp-rxtx       Timestamp on both RX and TX paths\n"
              << "  --max-packet-age <ms>  Max packet age in ms (default: 1.0)\n"
              << "  --select-timeout <ms>  Select timeout in ms (default: 10.0)\n"
              << "  --socket-timeout-us <us> Socket timeout in microseconds (default: 100.0)\n"
              << "  --recv-buffer <bytes>  Receive buffer size (default: 1024)\n"
              << "  --busy-loop            Enable busy-loop mode\n"
              << "  --receiver-udp         Use standard UDP socket (default)\n"
              << "  --receiver-raw         Use RAW socket (AF_PACKET)\n"
              << "  --receiver-mmap        Use PACKET_MMAP (zero-copy, needs root)\n"
              << "  --show-timestamps      Show detailed timestamp info\n"
              << "  --no-kernel-ts-opt     Disable SO_TIMESTAMP socket option\n"
              << "  --cmsg-debug           Debug CMSG/ancillary data parsing\n"
              << "  --ts-stats             Show timestamp statistics\n";
}
// <<<BLOCK-t9>>> END

// <<<BLOCK-u3>>> START
bool parse_arguments(int argc, char* argv[], ProgramConfig& cfg) {
    static struct option long_options[] = {
        {"version", no_argument, 0, 'v'},
        {"local-port", required_argument, 0, 'p'},
        {"response-size", required_argument, 0, 'r'},
        {"target-ip", required_argument, 0, 't'},
        {"target-port", required_argument, 0, 'd'},
        {"request-port", required_argument, 0, 'l'},
        {"trigger-ip", required_argument, 0, 's'},
        {"trigger-port", required_argument, 0, 'q'},
        {"interval", required_argument, 0, 'i'},
        {"trigger-timeout", required_argument, 0, 'w'},
        {"yals-timeout", required_argument, 0, 'W'},
        {"trigger-delay", required_argument, 0, 'D'},
        {"raw-trigger", no_argument, 0, 1000},
        {"raw-response", no_argument, 0, 1001},
        {"trigger-mac", required_argument, 0, 'M'},
        {"target-mac", required_argument, 0, 'N'},
        {"local-mac", required_argument, 0, 'L'},
        {"use-mac", no_argument, 0, 1004},
        {"raw-both", no_argument, 0, 1002},
        {"udp-both", no_argument, 0, 1003},
        {"no-send", no_argument, 0, 'S'},
        {"no-receive", no_argument, 0, 'R'},
        {"no-listen-trigger", no_argument, 0, 'T'},
        {"tshark-log", no_argument, 0, 1005},
        {"exit-on-error", no_argument, 0, 1006},
        {"test-error", no_argument, 0, 1007},
        {"no-diag", no_argument, 0, 1008},
        {"no-log", no_argument, 0, 1040},
        {"yps-mask-bkho-a", required_argument, 0, 1041},
        {"help", no_argument, 0, 'h'},
        {"timestamp-kernel", no_argument, 0, 1010},
        {"timestamp-user", no_argument, 0, 1011},
        {"timestamp-none", no_argument, 0, 1012},
        {"timestamp-hw", no_argument, 0, 1021},
        {"max-packet-age", required_argument, 0, 1013},
        {"select-timeout", required_argument, 0, 1014},
        {"socket-timeout-us", required_argument, 0, 1015},
        {"recv-buffer", required_argument, 0, 1016},
        {"busy-loop", no_argument, 0, 1017},
        {"receiver-udp", no_argument, 0, 1018},
        {"receiver-raw", no_argument, 0, 1019},
        {"receiver-mmap", no_argument, 0, 1020},
        {"drop-by-age", no_argument, 0, 1030},
        {"drop-by-seq", no_argument, 0, 1031},
        {"drop-none", no_argument, 0, 1032},
        {"ring-buffer", required_argument, 0, 1033},
        {"use-ring-buffer", no_argument, 0, 1034},
        {0, 0, 0, 0}
    };
    
    int opt;
    while ((opt = getopt_long(argc, argv, "vp:r:t:d:l:s:q:i:w:W:D:M:N:L:SRTh", 
                               long_options, nullptr)) != -1) {
        
        switch (opt) {
            case 'v': print_version(); return false;
            case 'p': cfg.local_port = std::stoi(optarg); break;
            case 'r': cfg.response_size = std::stoi(optarg); break;
            case 't': cfg.target_ip = optarg; break;
            case 'd': cfg.target_port = std::stoi(optarg); break;
            case 'l': cfg.request_port = std::stoi(optarg); break;
            case 's': cfg.trigger_ip = optarg; break;
            case 'q': cfg.trigger_port = std::stoi(optarg); break;
            case 'i': cfg.send_interval = std::stod(optarg); break;
            case 'w': cfg.trigger_timeout = std::stod(optarg); break;
            case 'W': cfg.yals_timeout = std::stod(optarg); break;
            case 'D': cfg.trigger_delay_ms = std::stoi(optarg); break;
            case 1000: cfg.use_raw_for_trigger = true; break;
            case 1001: cfg.use_raw_for_response = true; break;
            case 1002: cfg.use_raw_for_trigger = true; cfg.use_raw_for_response = true; break;
            case 1003: cfg.use_raw_for_trigger = false; cfg.use_raw_for_response = false; break;
            case 1004: cfg.use_mac_for_trigger = true; cfg.use_mac_for_response = true; break;
            case 'M': cfg.trigger_mac = optarg; break;
            case 'N': cfg.target_mac = optarg; break;
            case 'L': cfg.local_mac = optarg; break;
            case 'S': cfg.disable_send = true; break;
            case 'R': cfg.disable_receive = true; break;
            case 'T': cfg.disable_listen_trigger = true; break;
            case 1005: current_log_mode = LOG_TSHARK; break;
            case 1006: exit_on_tact_mismatch = true; break;
            case 1007: test_error_mode = true; break;
            case 1008: show_diagnostics = false; break;
            case 1040: current_log_mode = LOG_NONE; break;
            case 1041: cfg.yps_mask_bkho_a_value = static_cast<uint8_t>(std::stoi(optarg)); break;
            case 'h': print_help(argv[0]); return false;
            case 1010: current_timestamp_mode = TIMESTAMP_KERNEL; break;
            case 1011: current_timestamp_mode = TIMESTAMP_USER; break;
            case 1012: current_timestamp_mode = TIMESTAMP_NONE; break;
            case 1021: current_timestamp_mode = TIMESTAMP_HW; break;
            case 1013: g_max_packet_age_ms = std::stod(optarg); break;
            case 1014: g_select_timeout_ms = std::stod(optarg); break;
            case 1015: g_socket_timeout_us = std::stod(optarg); break;
            case 1016: g_socket_recv_buffer = std::stoi(optarg); break;
            case 1017: g_use_busy_loop = true; break;
            case 1018: current_receiver_mode = RECEIVER_UDP; break;
            case 1019: current_receiver_mode = RECEIVER_RAW; break;
            case 1020: current_receiver_mode = RECEIVER_MMAP; break;
            case 1030: current_drop_policy = DROP_BY_AGE; break;
            case 1031: current_drop_policy = DROP_BY_SEQUENCE; break;
            case 1032: current_drop_policy = DROP_NONE; break;
            case 1033: g_ring_buffer_size = std::stoi(optarg); break;
            case 1034: g_use_ring_buffer = true; break;
            default: 
                std::cerr << "Unknown option. Use -h for help." << std::endl; 
                return false;
        }
    }
    return true;
}
// <<<BLOCK-u3>>> END

// <<<BLOCK-u4>>> START
void print_extended_configuration() {
    std::cout << "\n=== НАСТРОЙКИ ЗАДЕРЖЕК ===" << std::endl;
    
    std::string timestamp_mode_str;
    switch (current_timestamp_mode) {
        case TIMESTAMP_KERNEL: timestamp_mode_str = "KERNEL (SO_TIMESTAMP)"; break;
        case TIMESTAMP_USER: timestamp_mode_str = "USER (userspace)"; break;
        case TIMESTAMP_NONE: timestamp_mode_str = "NONE (отключена)"; break;
        case TIMESTAMP_HW: timestamp_mode_str = "HARDWARE (PTP/PHC)"; break;
    }
    std::cout << "  Режим временных меток: " << timestamp_mode_str << std::endl;
    
    std::string receiver_mode_str;
    switch (current_receiver_mode) {
        case RECEIVER_UDP: receiver_mode_str = "UDP"; break;
        case RECEIVER_RAW: receiver_mode_str = "RAW (AF_PACKET)"; break;
        case RECEIVER_MMAP: receiver_mode_str = "MMAP (PACKET_MMAP)"; break;
    }
    std::cout << "  Режим приёмника: " << receiver_mode_str << std::endl;
    
    std::string drop_policy_str;
    switch (current_drop_policy) {
        case DROP_BY_AGE: drop_policy_str = "BY_AGE (старые пакеты)"; break;
        case DROP_BY_SEQUENCE: drop_policy_str = "BY_SEQUENCE (нарушение порядка)"; break;
        case DROP_NONE: drop_policy_str = "NONE (не отбрасывать)"; break;
    }
    std::cout << "  Политика отбрасывания: " << drop_policy_str << std::endl;
    
    std::cout << "  Макс. возраст пакета: " << g_max_packet_age_ms << " мс" << std::endl;
    std::cout << "  Таймаут select(): " << g_select_timeout_ms << " мс" << std::endl;
    std::cout << "  Таймаут сокета: " << g_socket_timeout_us << " мкс" << std::endl;
    std::cout << "  Буфер приёма: " << g_socket_recv_buffer << " байт" << std::endl;
    std::cout << "  Busy-loop режим: " << (g_use_busy_loop ? "ВКЛ" : "ВЫКЛ") << std::endl;
    std::cout << "  Кольцевой буфер: " << (g_use_ring_buffer ? "ВКЛ" : "ВЫКЛ") 
              << " (размер: " << g_ring_buffer_size << " пакетов)" << std::endl;
    std::cout << "===========================" << std::endl;
}
// <<<BLOCK-u4>>> END

// <<<BLOCK-u5>>> START
void print_help_extended(const char* prog_name) {
    print_help(prog_name);
    std::cout << "\nДополнительные режимы временных меток:\n"
              << "  --timestamp-hw           Использовать аппаратные метки (PTP/PHC, требует поддержки NIC)\n"
              << "  --timestamp-rx           Запрос меток только на приём (SOF_TIMESTAMPING_RX_SOFTWARE)\n"
              << "  --timestamp-tx           Запрос меток только на передачу (SOF_TIMESTAMPING_TX_SOFTWARE)\n"
              << "  --timestamp-rxtx         Запрос меток на приём и передачу\n"
              << "  --show-timestamps        Показывать детальную информацию о временных метках\n"
              << "  --no-kernel-ts-opt       Отключить установку SO_TIMESTAMP (для отладки)\n"
              << "  --cmsg-debug             Отладка парсинга CMSG/ancillary данных\n"
              << "  --ts-stats               Показывать статистику временных меток\n";
}
// <<<BLOCK-u5>>> END

// <<<BLOCK-u9>>> START
int create_trigger_socket(const ProgramConfig& cfg, int& raw_sock) {
    if (cfg.disable_listen_trigger) return -1;
    
    if (cfg.use_raw_for_trigger) {
        raw_sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
        if (raw_sock < 0) { std::perror("raw socket for trigger"); return -1; }
        return raw_sock;
    }
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { std::perror("udp socket for trigger"); return -1; }
    
    // Включаем получение временных меток от ядра
    int timestamp_enable = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_TIMESTAMP, &timestamp_enable, sizeof(timestamp_enable)) < 0) {
        std::perror("setsockopt SO_TIMESTAMP");
    }
    
    // Минимизируем буфер сокета
    int recv_buf_size = 1024;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &recv_buf_size, sizeof(recv_buf_size)) < 0) {
        std::perror("setsockopt SO_RCVBUF");
    }
    
    int opt = 1;
    setsockopt(sock, IPPROTO_IP, IP_PKTINFO, &opt, sizeof(opt));
    
    struct sockaddr_in trigger_addr {};
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(cfg.local_port);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock, reinterpret_cast<struct sockaddr*>(&trigger_addr), sizeof(trigger_addr)) < 0) {
        std::perror("bind trigger socket");
        close(sock);
        return -1;
    }
    return sock;
}
// <<<BLOCK-u9>>> END

// <<<BLOCK-v0>>> START
int create_response_socket(const ProgramConfig& cfg, int raw_sock) {
    if (cfg.disable_send && cfg.disable_receive) return -1;
    
    if (cfg.use_raw_for_response && !cfg.disable_receive) {
        if (raw_sock >= 0) return raw_sock;
        int sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
        if (sock < 0) { std::perror("raw socket for response"); return -1; }
        return sock;
    }
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { std::perror("udp socket for response"); return -1; }
    
    // Включаем получение временных меток от ядра
    int timestamp_enable = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_TIMESTAMP, &timestamp_enable, sizeof(timestamp_enable)) < 0) {
        std::perror("setsockopt SO_TIMESTAMP");
    }
    
    // Минимизируем буфер сокета
    int recv_buf_size = 1024;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &recv_buf_size, sizeof(recv_buf_size)) < 0) {
        std::perror("setsockopt SO_RCVBUF");
    }
    
    int opt = 1;
    setsockopt(sock, IPPROTO_IP, IP_PKTINFO, &opt, sizeof(opt));
    
    struct sockaddr_in resp_addr {};
    resp_addr.sin_family = AF_INET;
    resp_addr.sin_port = htons(cfg.request_port);
    resp_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock, reinterpret_cast<struct sockaddr*>(&resp_addr), sizeof(resp_addr)) < 0) {
        std::perror("bind response socket");
        close(sock);
        return -1;
    }
    return sock;
}
// <<<BLOCK-v0>>> END

// <<<BLOCK-v9>>> START
void print_configuration(const ProgramConfig& cfg) {
    print_version();
    std::cout << std::endl;
    std::cout << APP_NAME << " запущено..." << std::endl;
    std::cout << "  Триггер (" << (cfg.use_raw_for_trigger ? "RAW" : "UDP") << "): " 
              << cfg.trigger_ip << ":" << cfg.trigger_port << " -> :" << cfg.local_port 
              << " (таймаут: " << (cfg.trigger_timeout * 1000) << " мс)" << std::endl;
    std::cout << "  Отправка: " << (!cfg.disable_send ? "ДА" : "НЕТ") << " (:" << cfg.request_port 
              << " -> " << cfg.target_ip << ":" << cfg.target_port << ")" << std::endl;
    std::cout << "  Приём (" << (cfg.use_raw_for_response ? "RAW" : "UDP") << "): " 
              << (!cfg.disable_receive ? "ДА" : "НЕТ") << " (размер: " << cfg.response_size 
              << " байт, таймаут: " << (cfg.yals_timeout * 1000) << " мс)" << std::endl << std::endl;
    
    if (cfg.use_mac_for_trigger || cfg.use_mac_for_response) {
        std::cout << "  MAC режим: ВКЛЮЧЁН (без ARP)" << std::endl;
        std::cout << "    MAC триггера: " << cfg.trigger_mac << std::endl;
        std::cout << "    MAC цели: " << cfg.target_mac << std::endl;
        std::cout << "    Локальный MAC: " << cfg.local_mac << std::endl;
    }
}
// <<<BLOCK-v9>>> END

// <<<BLOCK-w0>>> START
void setup_fd_set(fd_set& readfds, int trigger_sock, int response_sock, 
                  bool disable_listen_trigger, bool disable_receive, int& maxfd) {
    FD_ZERO(&readfds);
    maxfd = -1;
    
    if (trigger_sock >= 0 && !disable_listen_trigger) {
        FD_SET(trigger_sock, &readfds);
        maxfd = std::max(maxfd, trigger_sock);
    }
    if (response_sock >= 0 && !disable_receive) {
        FD_SET(response_sock, &readfds);
        maxfd = std::max(maxfd, response_sock);
    }
}
// <<<BLOCK-w0>>> END

// <<<BLOCK-w9>>> START
// Проверка таймаутов ожидающих ответов (вызывается после select)
void check_pending_timeouts(std::vector<PendingRequest>& pending_responses, 
                            const ProgramConfig& cfg) {
    if (current_log_mode == LOG_NONE) {
        // В режиме без логов просто удаляем просроченные запросы без вывода
        auto now = std::chrono::steady_clock::now();
        for (auto it = pending_responses.begin(); it != pending_responses.end(); ) {
            double elapsed = std::chrono::duration<double>(now - it->send_time).count();
            if (elapsed >= it->timeout) {
                it = pending_responses.erase(it);
            } else {
                ++it;
            }
        }
        return;
    }
    
    auto now = std::chrono::steady_clock::now();
    
    for (auto it = pending_responses.begin(); it != pending_responses.end(); ) {
        double elapsed = std::chrono::duration<double>(now - it->send_time).count();
        if (elapsed >= it->timeout) {
            std::cout << "[" << get_timestamp_ms() << "] ТАЙМАУТ: ожидание ответа от "
                      << it->target_ip << ":" << it->target_port
                      << " (запрос #" << it->counter << ") - "
                      << std::fixed << std::setprecision(3) << elapsed * 1000 << " мс" << std::endl;
            it = pending_responses.erase(it);
        } else {
            ++it;
        }
    }
}
// <<<BLOCK-w9>>> END

// <<<BLOCK-x1>>> START
double calculate_packet_age(const struct timeval& kernel_timestamp) {
    if (kernel_timestamp.tv_sec == 0 && kernel_timestamp.tv_usec == 0) {
        return 0.0;
    }
    struct timeval now_tv;
    gettimeofday(&now_tv, nullptr);
    return (now_tv.tv_sec - kernel_timestamp.tv_sec) * 1000.0 + 
           (now_tv.tv_usec - kernel_timestamp.tv_usec) / 1000.0;
}

void log_received_packet(const char* from_ip, int from_port, ssize_t size, double age) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << COLOR_CYAN << "[RECV] от " << from_ip << ":" << from_port
              << " размер=" << size << " байт, возраст=" << std::fixed << std::setprecision(3) 
              << age << " мс" << COLOR_RESET << std::endl;
}

void log_dropped_packet(double age) {
    if (current_log_mode == LOG_NONE) return;
    std::cout << COLOR_YELLOW << "[DROPPED] Response packet too old (" 
              << std::fixed << std::setprecision(2) << age << " ms), ignoring..." 
              << COLOR_RESET << std::endl;
}

std::string get_destination_ip(bool has_to_addr, const struct in_addr& to_addr) {
    if (has_to_addr) {
        char dst_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &to_addr, dst_ip, sizeof(dst_ip));
        return std::string(dst_ip);
    }
    return get_any_local_ip();
}

void log_udp_packet(const char* from_ip, int from_port, const std::string& dst_ip, 
                    int dst_port, ssize_t size) {
    if (current_log_mode == LOG_VERBOSE) {
        std::cout << "[" << get_timestamp_ms() << "] UDP: " 
                  << format_addr(from_ip, from_port)
                  << " -> " << format_addr(dst_ip, dst_port) 
                  << " (" << size << " bytes)" << std::endl;
    }
}
// <<<BLOCK-x1>>> END

// <<<BLOCK-x2>>> START
void handle_pending_response(std::vector<PendingRequest>& pending_responses,
                             const std::chrono::steady_clock::time_point& now) {
    if (!pending_responses.empty()) {
        auto req = pending_responses.front();
        double rtt = std::chrono::duration<double>(now - req.send_time).count() * 1000;
        if (current_log_mode == LOG_VERBOSE) {
            std::cout << "  [RTT: " << std::fixed << std::setprecision(1) << rtt << " ms]" << std::endl;
        }
        pending_responses.erase(pending_responses.begin());
    } else if (current_log_mode != LOG_VERBOSE) {
        if (!pending_responses.empty()) {
            pending_responses.erase(pending_responses.begin());
        }
    }
}

void log_packet_bytes(const std::vector<unsigned char>& buffer, ssize_t size) {
    if (current_log_mode == LOG_VERBOSE && size >= 2) {
        uint8_t b0 = buffer[0], b1 = buffer[1];
        std::cout << "  Byte[0]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b0 << std::dec
                  << " (" << (int)b0 << ")  Byte[1]: 0x" << std::hex << std::setw(2) << std::setfill('0') << (int)b1 << std::dec
                  << " (" << (int)b1 << ")  Combined: " << ((static_cast<int16_t>(b0) << 8) | b1) << std::endl;
    }
}
// <<<BLOCK-x2>>> END


// <<<BLOCK-x4>>> START
void log_received_trigger(const char* from_ip, int from_port, ssize_t size, double age) {
    std::cout << COLOR_CYAN << "[RECV TRIGGER] от " << from_ip << ":" << from_port
              << " размер=" << size << " байт, возраст=" << std::fixed << std::setprecision(3) 
              << age << " мс" << COLOR_RESET << std::endl;
}

void log_dropped_trigger(double age) {
    std::cout << COLOR_YELLOW << "[DROPPED] Trigger packet too old (" 
              << std::fixed << std::setprecision(2) << age << " ms), ignoring..." 
              << COLOR_RESET << std::endl;
}

void log_udp_trigger(const char* from_ip, int from_port, const std::string& dst_ip,
                     int dst_port, ssize_t size) {
    if (current_log_mode == LOG_VERBOSE) {
        std::cout << "[" << get_timestamp_ms() << "] UDP: " 
                  << format_addr(from_ip, from_port)
                  << " -> " << format_addr(dst_ip, dst_port) 
                  << " (" << size << " bytes)" << std::endl;
    }
}

bool is_valid_trigger(const char* from_ip, int from_port, const ProgramConfig& cfg, ssize_t size) {
    return (std::string(from_ip) == cfg.trigger_ip && 
            from_port == cfg.trigger_port && 
            size >= 4);
}
// <<<BLOCK-x4>>> END

// <<<BLOCK-x6>>> START
void log_trigger_tact(uint32_t tick_display, uint32_t tick_network,
                      const char* from_ip, int from_port,
                      const std::string& dst_ip_str, int local_port, ssize_t size) {
    if (current_log_mode == LOG_TSHARK) {
        std::ostringstream tact_info;
        tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                  << std::dec << " (" << tick_display << ")"
                  << " [" << to_bin_string(tick_network) << "]";
        print_tshark_log(get_timestamp_us(), from_ip, from_port, 
                        dst_ip_str, local_port, "TRIGGER", size, tact_info.str());
    } else {
        std::cout << "\n";
        std::cout << "[" << get_timestamp_ms() << "] Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                  << std::dec << " (" << tick_display << ")"
                  << " [" << to_bin_string(tick_network) << "]" << std::endl;
    }
}
// <<<BLOCK-x6>>> END

// <<<BLOCK-x5>>> START
void process_valid_trigger(const std::vector<unsigned char>& trigger_buffer,
                           const ProgramConfig& cfg, int response_sock,
                           struct sockaddr_in& target_addr, int& counter,
                           std::vector<PendingRequest>& pending_responses,
                           uint32_t& last_trigger_number, uint32_t& last_trigger_tact,
                           bool& pending_validation, const char* from_ip, int from_port,
                           const std::string& dst_ip_str, int local_port) {
    uint32_t tick_raw = *reinterpret_cast<const uint32_t*>(trigger_buffer.data());
    uint32_t tick_network = ntohl(tick_raw);
    
    last_trigger_number = tick_network;
    last_trigger_tact = tick_network;
    pending_validation = true;
    
    uint32_t tick_display = reverse_bytes_u32(tick_network);
    
    log_trigger_tact(tick_display, tick_network, from_ip, from_port, 
                     dst_ip_str, local_port, trigger_buffer.size());
    
    if (!cfg.disable_send) {
        if (cfg.trigger_delay_ms > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(cfg.trigger_delay_ms));
        send_request(response_sock, target_addr, cfg.response_size, counter, last_trigger_number, cfg.yps_mask_bkho_a_value);
        if (!cfg.disable_receive) {
            TargetInfo target = get_target_info(target_addr);
            pending_responses.push_back({
                counter,
                std::chrono::steady_clock::now(),
                cfg.yals_timeout,
                target.ip,
                target.port
            });
        }
    }
}
// <<<BLOCK-x5>>> END

// <<<BLOCK-x0>>> START
void process_response_udp(int response_sock, const ProgramConfig& cfg, 
                          std::vector<PendingRequest>& pending_responses,
                          const std::chrono::steady_clock::time_point& now) {
    struct sockaddr_in from_addr;
    struct in_addr to_addr;
    bool has_to_addr = false;
    struct timeval kernel_timestamp;
    auto user_receive_time = std::chrono::steady_clock::now();
    std::vector<unsigned char> response_buffer(BUFFER_SIZE);
    
    ssize_t recvd = receive_udp_with_pktinfo(response_sock, response_buffer.data(), 
                      response_buffer.size(), MSG_DONTWAIT, from_addr, to_addr, 
                      has_to_addr, kernel_timestamp);
    if (recvd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            std::cerr << "recvmsg error: " << strerror(errno) << std::endl;
        }
        return;
    }
    
    char from_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
    
    // Извлекаем номер последовательности из пакета (если есть)
    uint32_t sequence_num = 0;
    if (recvd >= 12) {
        const uint32_t* seq_ptr = reinterpret_cast<const uint32_t*>(response_buffer.data() + recvd - 12);
        sequence_num = ntohl(*seq_ptr);
        
        // Извлекаем временную метку из пакета
        const uint64_t* ts_ptr = reinterpret_cast<const uint64_t*>(response_buffer.data() + recvd - 8);
        uint64_t packet_timestamp_ns = *ts_ptr;
        
        if (current_log_mode == LOG_VERBOSE && packet_timestamp_ns > 0) {
            auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            double latency_ns = static_cast<double>(now_ns - packet_timestamp_ns);
            std::cout << COLOR_CYAN << "  [TIMESTAMP] Packet seq=" << sequence_num 
                      << " wire_time=" << packet_timestamp_ns << " ns"
                      << " latency=" << std::fixed << std::setprecision(2) 
                      << latency_ns / 1000.0 << " us" << COLOR_RESET << std::endl;
        }
    }
    
    double age = get_packet_age(kernel_timestamp, user_receive_time);
    log_received_packet(from_ip, ntohs(from_addr.sin_port), recvd, age);
    
    // Проверяем свежесть пакета с учётом последовательности
    if (!is_packet_fresh(kernel_timestamp, user_receive_time, g_max_packet_age_ms, sequence_num)) {
        if (current_drop_policy == DROP_BY_AGE) {
            log_dropped_packet(age);
        } else if (current_drop_policy == DROP_BY_SEQUENCE) {
            std::cout << COLOR_YELLOW << "[DROPPED] Packet out of sequence (expected " 
                      << (last_expected_sequence - 1) << ", got " << sequence_num << ")" 
                      << COLOR_RESET << std::endl;
        }
        return;
    }
    
    // Если используем кольцевой буфер, сохраняем пакет
    if (g_use_ring_buffer) {
        TimestampedPacket ts_packet;
        ts_packet.data.assign(response_buffer.begin(), response_buffer.begin() + recvd);
        ts_packet.kernel_timestamp = kernel_timestamp;
        ts_packet.user_timestamp = user_receive_time;
        ts_packet.sequence_number = sequence_num;
        ts_packet.size = recvd;
        
        if (!g_packet_ring_buffer.push(ts_packet)) {
            reset_ring_buffer_if_full();
            g_packet_ring_buffer.push(ts_packet);
        }
        
        if (current_log_mode == LOG_VERBOSE) {
            std::cout << COLOR_CYAN << "  [RING] Буфер: " << g_packet_ring_buffer.size() 
                      << "/" << g_ring_buffer_size << " пакетов" << COLOR_RESET << std::endl;
        }
    }
    
    std::string dst_ip_str = get_destination_ip(has_to_addr, to_addr);
    log_udp_packet(from_ip, ntohs(from_addr.sin_port), dst_ip_str, cfg.request_port, recvd);
    
    handle_pending_response(pending_responses, now);
    log_packet_bytes(response_buffer, recvd);
    
    if (recvd >= MIN_RESPONSE_SIZE_FOR_ANGLES) {
        const YLSToYVPacket* rpkt = reinterpret_cast<const YLSToYVPacket*>(response_buffer.data());
        print_response(*rpkt, recvd, from_ip, ntohs(from_addr.sin_port), dst_ip_str, cfg.request_port);
    }
}
// <<<BLOCK-x0>>> END

// <<<BLOCK-x3>>> START
void process_trigger_udp(int trigger_sock, const ProgramConfig& cfg, int response_sock,
                         struct sockaddr_in& target_addr, int& counter,
                         std::vector<PendingRequest>& pending_responses,
                         uint32_t& last_trigger_number, uint32_t& last_trigger_tact,
                         bool& pending_validation) {
    struct sockaddr_in from_addr;
    struct in_addr to_addr;
    bool has_to_addr = false;
    struct timeval kernel_timestamp;
    auto user_receive_time = std::chrono::steady_clock::now();
    std::vector<unsigned char> trigger_buffer(BUFFER_SIZE);
    
    ssize_t recvd = receive_udp_with_pktinfo(trigger_sock, trigger_buffer.data(), 
                      trigger_buffer.size(), MSG_DONTWAIT, from_addr, to_addr, 
                      has_to_addr, kernel_timestamp);
    if (recvd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            std::cerr << "recvmsg trigger error: " << strerror(errno) << std::endl;
        }
        return;
    }
    
    char from_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
    
    double age = get_packet_age(kernel_timestamp, user_receive_time);
    log_received_trigger(from_ip, ntohs(from_addr.sin_port), recvd, age);
    
    if (!is_packet_fresh(kernel_timestamp, user_receive_time, g_max_packet_age_ms)) {
        log_dropped_trigger(age);
        return;
    }
    
    std::string dst_ip_str = get_destination_ip(has_to_addr, to_addr);
    log_udp_trigger(from_ip, ntohs(from_addr.sin_port), dst_ip_str, cfg.local_port, recvd);
    
    if (is_valid_trigger(from_ip, ntohs(from_addr.sin_port), cfg, recvd)) {
        process_valid_trigger(trigger_buffer, cfg, response_sock, target_addr, counter,
                              pending_responses, last_trigger_number, last_trigger_tact,
                              pending_validation, from_ip, ntohs(from_addr.sin_port), 
                              dst_ip_str, cfg.local_port);
    }
}
// <<<BLOCK-x3>>> END

// <<<BLOCK-y0>>> START
void handle_autosend(int response_sock, struct sockaddr_in& target_addr,
                     const ProgramConfig& cfg, int& counter, uint32_t last_trigger_number,
                     std::vector<PendingRequest>& pending_responses,
                     std::chrono::steady_clock::time_point& last_send_time) {
    if (cfg.disable_send || cfg.send_interval <= 0.0) return;
    
    auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - last_send_time).count() >= cfg.send_interval) {
        send_request(response_sock, target_addr, cfg.response_size, counter, last_trigger_number, cfg.yps_mask_bkho_a_value);
        last_send_time = now;
        if (!cfg.disable_receive) {
            TargetInfo target = get_target_info(target_addr);
            pending_responses.push_back({
                counter,
                std::chrono::steady_clock::now(),
                std::min(cfg.yals_timeout, cfg.send_interval * 0.9),
                target.ip,
                target.port
            });
        }
    }
}
// <<<BLOCK-y0>>> END

// <<<BLOCK-y9>>> START
void cleanup_sockets(int trigger_sock, int response_sock, int raw_sock) {
    if (trigger_sock >= 0 && trigger_sock != raw_sock && trigger_sock != response_sock) {
        close(trigger_sock);
    }
    if (response_sock >= 0 && response_sock != raw_sock) {
        close(response_sock);
    }
    if (raw_sock >= 0) {
        close(raw_sock);
    }
}
// <<<BLOCK-y9>>> END

// <<<BLOCK-z0>>> START
void limit_timeouts(ProgramConfig& cfg) {
    constexpr double MAX_TIMEOUT = 0.001;
    if (cfg.trigger_timeout > MAX_TIMEOUT) {
        std::cerr << "Предупреждение: trigger_timeout ограничен до 1 мс (было " 
                  << cfg.trigger_timeout * 1000 << " мс)" << std::endl;
        cfg.trigger_timeout = MAX_TIMEOUT;
    }
    if (cfg.yals_timeout > MAX_TIMEOUT) {
        std::cerr << "Предупреждение: yals_timeout ограничен до 1 мс (было " 
                  << cfg.yals_timeout * 1000 << " мс)" << std::endl;
        cfg.yals_timeout = MAX_TIMEOUT;
    }
    
    // Принудительно уменьшаем select timeout для busy-loop режима
    if (g_use_busy_loop && g_select_timeout_ms > 0.1) {
        std::cerr << "Предупреждение: для busy-loop режима select_timeout уменьшен до 0.1 мс" << std::endl;
        g_select_timeout_ms = 0.1;
    }
    
    // Для PACKET_MMAP минимальный буфер
    if (current_receiver_mode == RECEIVER_MMAP && g_socket_recv_buffer < 4096) {
        std::cerr << "Предупреждение: для MMAP режима recv_buffer увеличен до 4096 байт" << std::endl;
        g_socket_recv_buffer = 4096;
    }
}
// <<<BLOCK-z0>>> END

// <<<BLOCK-z9>>> START
struct sockaddr_in create_target_addr(const ProgramConfig& cfg) {
    struct sockaddr_in target_addr {};
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(cfg.target_port);
    if (inet_pton(AF_INET, cfg.target_ip.c_str(), &target_addr.sin_addr) != 1) {
        std::cerr << "Неверный IP-адрес цели: " << cfg.target_ip << std::endl;
        return target_addr;  // sin_addr.s_addr будет INADDR_NONE
    }
    return target_addr;
}
// <<<BLOCK-z9>>> END

// <<<BLOCK-A0>>> START
void run_main_loop(const ProgramConfig& cfg, int trigger_sock, int response_sock,
                   const struct sockaddr_in& target_addr) {
    int counter = 0;
    auto last_send_time = std::chrono::steady_clock::now();
    std::vector<PendingRequest> pending_responses;
    
    while (running) {
        fd_set readfds;
        int maxfd;
        setup_fd_set(readfds, trigger_sock, response_sock, 
                     cfg.disable_listen_trigger, cfg.disable_receive, maxfd);
        
        if (g_use_busy_loop) {
            // Busy-loop режим: минимальная задержка, но высокое потребление CPU
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 100;  // 100 мкс - минимальный таймаут
            
            int ready = select(maxfd + 1, &readfds, nullptr, nullptr, &tv);
            if (ready < 0) {
                if (errno == EINTR) continue;
                std::perror("select");
                break;
            }
            
            check_pending_timeouts(pending_responses, cfg);
            
            if (response_sock >= 0 && FD_ISSET(response_sock, &readfds)) {
                auto now = std::chrono::steady_clock::now();
                if (cfg.use_raw_for_response) {
                    // TODO: Обработка RAW ответов
                } else {
                    process_response_udp(response_sock, cfg, pending_responses, now);
                }
            }
            
            if (trigger_sock >= 0 && FD_ISSET(trigger_sock, &readfds)) {
                if (cfg.use_raw_for_trigger) {
                    // TODO: Обработка RAW триггеров
                } else {
                    process_trigger_udp(trigger_sock, cfg, response_sock, 
                        const_cast<struct sockaddr_in&>(target_addr), counter,
                        pending_responses, last_trigger_number, last_trigger_tact, 
                        pending_validation);
                }
            }
            
            handle_autosend(response_sock, const_cast<struct sockaddr_in&>(target_addr), 
                           cfg, counter, last_trigger_number,
                           pending_responses, last_send_time);
        } else {
            // Стандартный режим с таймаутом select()
            struct timeval tv;
            tv.tv_sec = static_cast<long>(g_select_timeout_ms / 1000.0);
            tv.tv_usec = static_cast<long>(fmod(g_select_timeout_ms, 1000.0) * 1000);
            if (tv.tv_sec == 0 && tv.tv_usec == 0) {
                tv.tv_usec = 10000;  // 10 мс по умолчанию
            }
            
            int ready = select(maxfd + 1, &readfds, nullptr, nullptr, &tv);
            if (ready < 0) {
                if (errno == EINTR) continue;
                std::perror("select");
                break;
            }
            
            check_pending_timeouts(pending_responses, cfg);
            
            if (ready > 0 && response_sock >= 0 && FD_ISSET(response_sock, &readfds)) {
                auto now = std::chrono::steady_clock::now();
                if (cfg.use_raw_for_response) {
                    // TODO: Обработка RAW ответов
                } else {
                    process_response_udp(response_sock, cfg, pending_responses, now);
                }
            }
            
            if (ready > 0 && trigger_sock >= 0 && FD_ISSET(trigger_sock, &readfds)) {
                if (cfg.use_raw_for_trigger) {
                    // TODO: Обработка RAW триггеров
                } else {
                    process_trigger_udp(trigger_sock, cfg, response_sock, 
                        const_cast<struct sockaddr_in&>(target_addr), counter,
                        pending_responses, last_trigger_number, last_trigger_tact, 
                        pending_validation);
                }
            }
            
            handle_autosend(response_sock, const_cast<struct sockaddr_in&>(target_addr), 
                           cfg, counter, last_trigger_number,
                           pending_responses, last_send_time);
        }
    }
}
// <<<BLOCK-A0>>> END

// <<<BLOCK-A9>>> START
int main(int argc, char* argv[]) {
    ProgramConfig cfg;
    if (!parse_arguments(argc, argv, cfg)) {
        return 1;
    }
    
    limit_timeouts(cfg);
    
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
    
    int raw_sock = -1;
    int trigger_sock = create_trigger_socket(cfg, raw_sock);
    if (trigger_sock == -1 && !cfg.disable_listen_trigger) return 1;
    
    int response_sock = create_response_socket(cfg, raw_sock);
    if (response_sock == -1 && (!cfg.disable_send || !cfg.disable_receive)) return 1;
    
    if (!cfg.disable_send && response_sock < 0) {
        std::cerr << "ОШИБКА: Невозможно отправить запросы - нет валидного сокета" << std::endl;
        return 1;
    }
    
    struct sockaddr_in target_addr = create_target_addr(cfg);
    if (target_addr.sin_addr.s_addr == INADDR_NONE) {
        return 1;
    }
    
    // Выводим конфигурацию только если логи не отключены
    if (current_log_mode != LOG_NONE) {
        print_configuration(cfg);
        print_extended_configuration();
    }
    
    run_main_loop(cfg, trigger_sock, response_sock, target_addr);
    
    cleanup_sockets(trigger_sock, response_sock, raw_sock);
    if (current_log_mode != LOG_NONE) {
        std::cout << APP_NAME << " остановлено." << std::endl;
    }
    return 0;
}
// <<<BLOCK-A9>>> END