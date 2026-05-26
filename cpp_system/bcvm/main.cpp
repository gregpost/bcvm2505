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
static uint32_t last_trigger_tact = 0;       // Последний такт от 240 хоста
static uint32_t last_req_tact = 0;           // Последний такт в пакете 152 байт к 230 хосту
static uint32_t last_resp_tact = 0;          // Последний такт из пакета 8192 байт от 230 хоста
static uint32_t prev_trigger_tact = 0;       // Предыдущий такт от 240 хоста (для проверки инкремента)
static uint32_t prev_resp_tact = 0;          // Предыдущий такт от 230 хоста (для проверки инкремента)
static bool has_prev_trigger = false;        // Был ли уже предыдущий такт от 240
static bool has_prev_resp = false;           // Был ли уже предыдущий такт от 230

// Новые глобальные переменные для опций
static bool exit_on_tact_mismatch = false;  // Аварийное завершение при ошибке тактов
static bool test_error_mode = false;        // Режим генерации тестовой ошибки
static bool show_diagnostics = true;        // Показывать диагностику пакета 8192 байт (по умолчанию включено)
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
constexpr double DEFAULT_TRIGGER_TIMEOUT = 0.001;  // 1 мс для триггера от 240
constexpr double DEFAULT_YALS_TIMEOUT = 0.001;     // 1 мс для ответа от ЯЛС (230)
constexpr int DEFAULT_TRIGGER_DELAY_MS = 0;
constexpr const char* DEFAULT_TRIGGER_IP = "192.168.17.240";
constexpr int DEFAULT_TRIGGER_PORT = 200;
constexpr const char* DEFAULT_TARGET_IP = "192.168.17.230";

static volatile sig_atomic_t running = 1;
static uint32_t last_trigger_number = 0;  // Последний полученный номер триггера
// <<<BLOCK_4>>> END

// <<<BLOCK_4_1>>> START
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
// <<<BLOCK_4_1>>> END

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
// Вспомогательная функция для конвертации uint32_t в hex строку
std::string to_hex_string(uint32_t value) {
    std::ostringstream oss;
    oss << std::hex << std::setw(8) << std::setfill('0') << value;
    return oss.str();
}

// Вспомогательная функция для конвертации uint32_t в двоичную строку (32 бита с пробелами для читаемости)
std::string to_bin_string(uint32_t value) {
    std::ostringstream oss;
    for (int i = 31; i >= 0; --i) {
        oss << ((value >> i) & 1);
        if (i % 8 == 0 && i != 0) oss << " ";
    }
    return oss.str();
}

// Реверсирование байтов в 32-битном слове (0x01020304 -> 0x04030201)
// Порядок битов внутри каждого байта сохраняется
uint32_t reverse_bytes_u32(uint32_t value) {
    return ((value & 0xFF) << 24) |
           ((value & 0xFF00) << 8) |
           ((value & 0xFF0000) >> 8) |
           ((value & 0xFF000000) >> 24);
}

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

void print_ok_message(const std::string& message)
{
    std::cout << std::endl;
    std::cout << COLOR_GREEN << COLOR_BOLD;
    std::cout << "========================================" << std::endl;
    std::cout << "OK: " << message << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << COLOR_RESET;
    std::cout << std::endl;
}

// Проверка 1: такт от 240 равен такту в пакете 152 байт
void check_trigger_vs_req(uint32_t trigger_tact, uint32_t req_tact)
{
    if (trigger_tact == req_tact) {
        print_ok_message("Такт 240 (" + std::to_string(trigger_tact) + ") == такт 152 (" + std::to_string(req_tact) + ")");
    } else {
        print_problem_message("Такт 240 (" + std::to_string(trigger_tact) + ") != такт 152 (" + std::to_string(req_tact) + ")");
        if (exit_on_tact_mismatch) {
            std::cout << COLOR_RED << COLOR_BOLD
                      << "АВАРИЙНОЕ ЗАВЕРШЕНИЕ: обнаружено несовпадение тактов!"
                      << COLOR_RESET << std::endl;
            exit(1);
        }
    }
}

// Проверка 2: такт от 240 увеличился на 1 по сравнению с предыдущим
void check_trigger_increment(uint32_t current_tact, uint32_t prev_tact, bool has_prev)
{
    if (!has_prev) return;  // Первый такт — не с чем сравнивать
    
    if (current_tact == prev_tact + 1) {
        print_ok_message("Такт 240 увеличился: " + std::to_string(prev_tact) + " -> " + std::to_string(current_tact) + " (+1)");
    } else {
        int32_t diff = static_cast<int32_t>(current_tact - prev_tact);
        print_problem_message("Такт 240 изменился некорректно: " + std::to_string(prev_tact) + " -> " + std::to_string(current_tact) + " (разница: " + std::to_string(diff) + ")");
        if (exit_on_tact_mismatch) {
            std::cout << COLOR_RED << COLOR_BOLD
                      << "АВАРИЙНОЕ ЗАВЕРШЕНИЕ: некорректный инкремент такта 240!"
                      << COLOR_RESET << std::endl;
            exit(1);
        }
    }
}

// Проверка 3: такт от 230 увеличился на 1 по сравнению с предыдущим
void check_resp_increment(uint32_t current_tact, uint32_t prev_tact, bool has_prev)
{
    if (!has_prev) return;  // Первый такт — не с чем сравнивать
    
    if (current_tact == prev_tact + 1) {
        print_ok_message("Такт 230 увеличился: " + std::to_string(prev_tact) + " -> " + std::to_string(current_tact) + " (+1)");
    } else {
        int32_t diff = static_cast<int32_t>(current_tact - prev_tact);
        print_problem_message("Такт 230 изменился некорректно: " + std::to_string(prev_tact) + " -> " + std::to_string(current_tact) + " (разница: " + std::to_string(diff) + ")");
        if (exit_on_tact_mismatch) {
            std::cout << COLOR_RED << COLOR_BOLD
                      << "АВАРИЙНОЕ ЗАВЕРШЕНИЕ: некорректный инкремент такта 230!"
                      << COLOR_RESET << std::endl;
            exit(1);
        }
    }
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

// <<<BLOCK_7_1>>> START
void print_response(const YLSToYVPacket& pkt, int response_size,
                    const std::string& src_ip, int src_port, const std::string& dst_ip, int dst_port)
{
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&pkt);
    
    // Вычисляем смещения полей в структуре
    size_t offset_yls_index = offsetof(YLSToYVPacket, yls_index);
    size_t offset_command = offsetof(YLSToYVPacket, command);
    size_t offset_counter = offsetof(YLSToYVPacket, counter);
    size_t offset_yps_mask_BKHO_A = offsetof(YLSToYVPacket, yps_mask_BKHO_A);
    size_t offset_yps_mask = offsetof(YLSToYVPacket, yps_mask);
    size_t offset_ykp_angel = offsetof(YLSToYVPacket, ykp_angel);
    size_t offset_yaz_data = offsetof(YLSToYVPacket, yaz_data);
    size_t offset_ylk_data = offsetof(YLSToYVPacket, ylk_data);
    size_t offset_yvp_data = offsetof(YLSToYVPacket, yvp_data);
    size_t offset_reserv = offsetof(YLSToYVPacket, reserv);
    
    // Размеры полей
    size_t size_yls_index = sizeof(pkt.yls_index);
    size_t size_command = sizeof(pkt.command);
    size_t size_counter = sizeof(pkt.counter);
    size_t size_yps_mask_BKHO_A = sizeof(pkt.yps_mask_BKHO_A);
    size_t size_yps_mask = sizeof(pkt.yps_mask);
    size_t size_ykp_angel = sizeof(pkt.ykp_angel);
    size_t size_yaz_data = sizeof(pkt.yaz_data);
    size_t size_ylk_data = sizeof(pkt.ylk_data);
    size_t size_yvp_data = sizeof(pkt.yvp_data);
    size_t size_reserv = sizeof(pkt.reserv);
// <<<BLOCK_7_1>>> END

// <<<BLOCK_7_2>>> START
    // Извлекаем такт из разных мест пакета
    uint32_t actual_tact = 0;
    
    // Варианты поиска такта
    uint32_t tact_from_counter = ntohl(pkt.counter);
    
    // Такт может быть в reserv по смещению 21 (как в запросе)
    uint32_t tact_from_reserv_21;
    std::memcpy(&tact_from_reserv_21, &pkt.reserv[21], sizeof(tact_from_reserv_21));
    tact_from_reserv_21 = ntohl(tact_from_reserv_21);
    
    // Такт может быть в начале yvp_data или ylk_data
    uint32_t tact_from_ylk;
    std::memcpy(&tact_from_ylk, &pkt.ylk_data[0][0], sizeof(tact_from_ylk));
    tact_from_ylk = ntohl(tact_from_ylk);
    
    uint32_t tact_from_yvp;
    std::memcpy(&tact_from_yvp, &pkt.yvp_data[0][0], sizeof(tact_from_yvp));
    tact_from_yvp = ntohl(tact_from_yvp);
    
    // Пытаемся прочитать как uint32_t по разным смещениям от начала
    uint32_t tact_at_59, tact_at_189, tact_at_381;
    if (response_size > 63) {
        std::memcpy(&tact_at_59, raw + 59, sizeof(tact_at_59));
        tact_at_59 = ntohl(tact_at_59);
    } else {
        tact_at_59 = 0;
    }
    if (response_size > 193) {
        std::memcpy(&tact_at_189, raw + 189, sizeof(tact_at_189));
        tact_at_189 = ntohl(tact_at_189);
    } else {
        tact_at_189 = 0;
    }
    if (response_size > 385) {
        std::memcpy(&tact_at_381, raw + 381, sizeof(tact_at_381));
        tact_at_381 = ntohl(tact_at_381);
    } else {
        tact_at_381 = 0;
    }
    
    // Пока используем tact_from_counter как заглушку
    actual_tact = tact_from_counter;
    last_resp_tact = actual_tact;
// <<<BLOCK_7_2>>> END

// <<<BLOCK_7_3>>> START
    // Для отображения: реверсируем байты (слева-направо), биты внутри байтов не трогаем
    uint32_t tact_display = reverse_bytes_u32(actual_tact);
    
    // Форматируем такт в 16-ричном, 10-чном и 2-чном виде
    // hex/dec с перевёрнутыми байтами, биты как в посылке (actual_tact)
    std::ostringstream tact_info;
    tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
              << std::dec << " (" << tact_display << ")"
              << " [" << to_bin_string(actual_tact) << "]";
    
    // Сначала выводим строку TSHARK
    if (current_log_mode == LOG_TSHARK) {
        print_tshark_log(get_timestamp_us(), src_ip, src_port, dst_ip, dst_port,
                         "YAV_RESP", response_size,
                         tact_info.str());
    }
    
    // Диагностический вывод ПОСЛЕ строки TSHARK (только если включен)
    if (show_diagnostics) {
        std::cout << COLOR_YELLOW << COLOR_BOLD;
        std::cout << "=== ДИАГНОСТИКА СТРУКТУРЫ ПАКЕТА 8192 БАЙТ ===" << std::endl;
        
        // Выводим смещения и размеры всех полей
        std::cout << "Поля структуры YLSToYVPacket (размер: " << sizeof(YLSToYVPacket) << " байт):" << std::endl;
        std::cout << "  yls_index:        байты [" << offset_yls_index << "-" << (offset_yls_index + size_yls_index - 1) 
                  << "] размер=" << size_yls_index << " значение=" << static_cast<int>(pkt.yls_index) << std::endl;
        std::cout << "  command:          байты [" << offset_command << "-" << (offset_command + size_command - 1) 
                  << "] размер=" << size_command << " значение=" << static_cast<int>(pkt.command) << std::endl;
        std::cout << "  counter:          байты [" << offset_counter << "-" << (offset_counter + size_counter - 1) 
                  << "] размер=" << size_counter << " значение=0x" << std::hex << std::setw(8) << std::setfill('0') << ntohl(pkt.counter) 
                  << std::dec << " (" << ntohl(pkt.counter) << ")" << std::endl;
        std::cout << "  yps_mask_BKHO_A:  байты [" << offset_yps_mask_BKHO_A << "-" << (offset_yps_mask_BKHO_A + size_yps_mask_BKHO_A - 1) 
                  << "] размер=" << size_yps_mask_BKHO_A << std::endl;
        std::cout << "  yps_mask[12][3]:  байты [" << offset_yps_mask << "-" << (offset_yps_mask + size_yps_mask - 1) 
                  << "] размер=" << size_yps_mask << std::endl;
        std::cout << "  ykp_angel[12][3][2]: байты [" << offset_ykp_angel << "-" << (offset_ykp_angel + size_ykp_angel - 1) 
                  << "] размер=" << size_ykp_angel << std::endl;
        std::cout << "  yaz_data[12][3][24]: байты [" << offset_yaz_data << "-" << (offset_yaz_data + size_yaz_data - 1) 
                  << "] размер=" << size_yaz_data << std::endl;
        std::cout << "  ylk_data[12][16]: байты [" << offset_ylk_data << "-" << (offset_ylk_data + size_ylk_data - 1) 
                  << "] размер=" << size_ylk_data << std::endl;
        std::cout << "  yvp_data[12][54]: байты [" << offset_yvp_data << "-" << (offset_yvp_data + size_yvp_data - 1) 
                  << "] размер=" << size_yvp_data << std::endl;
        std::cout << "  reserv:           байты [" << offset_reserv << "-" << (offset_reserv + size_reserv - 1) 
                  << "] размер=" << size_reserv << std::endl;
    }
// <<<BLOCK_7_3>>> END

// <<<BLOCK_7_4>>> START
    if (show_diagnostics) {
        std::cout << "\nПоиск такта в разных местах пакета:" << std::endl;
        std::cout << "  counter (байты " << offset_counter << "-" << (offset_counter + 3) << "): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_from_counter 
                  << std::dec << " (" << tact_from_counter << ") [" << to_bin_string(tact_from_counter) << "]" << std::endl;
        std::cout << "  reserv[21] (байты " << (offset_reserv + 21) << "-" << (offset_reserv + 24) << "): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_from_reserv_21 
                  << std::dec << " (" << tact_from_reserv_21 << ") [" << to_bin_string(tact_from_reserv_21) << "]" << std::endl;
        std::cout << "  ylk_data[0] (байты " << offset_ylk_data << "-" << (offset_ylk_data + 3) << "): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_from_ylk 
                  << std::dec << " (" << tact_from_ylk << ") [" << to_bin_string(tact_from_ylk) << "]" << std::endl;
        std::cout << "  yvp_data[0] (байты " << offset_yvp_data << "-" << (offset_yvp_data + 3) << "): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_from_yvp 
                  << std::dec << " (" << tact_from_yvp << ") [" << to_bin_string(tact_from_yvp) << "]" << std::endl;
        std::cout << "  смещение +59 (байты 59-62): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_at_59 
                  << std::dec << " (" << tact_at_59 << ") [" << to_bin_string(tact_at_59) << "]" << std::endl;
        std::cout << "  смещение +189 (байты 189-192): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_at_189 
                  << std::dec << " (" << tact_at_189 << ") [" << to_bin_string(tact_at_189) << "]" << std::endl;
        std::cout << "  смещение +381 (байты 381-384): 0x" 
                  << std::hex << std::setw(8) << std::setfill('0') << tact_at_381 
                  << std::dec << " (" << tact_at_381 << ") [" << to_bin_string(tact_at_381) << "]" << std::endl;
        
        // Покажем первые 64 байта пакета для анализа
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
// <<<BLOCK_7_4>>> END

// <<<BLOCK_7_5>>> START
    // Проверяем совпадение тактов и инкременты
    if (current_log_mode == LOG_TSHARK) {
        // Проверка 3: инкремент такта от 230 хоста
        check_resp_increment(last_resp_tact, prev_resp_tact, has_prev_resp);
        
        // Сохраняем как предыдущий для следующей проверки
        prev_resp_tact = last_resp_tact;
        has_prev_resp = true;
    } else {
        // VERBOSE режим
        std::cout << "\n";
        std::cout << "=== Response packet (" << response_size << " bytes) ===" << std::endl;
        std::cout << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
                  << std::dec << " (" << tact_display << ") [" << to_bin_string(actual_tact) << "]" << std::endl;
        std::cout << "yls_index: " << static_cast<int>(pkt.yls_index) << std::endl;
        std::cout << "command: " << static_cast<int>(pkt.command) << std::endl;
        std::cout << "counter: 0x" << std::hex << std::setw(8) << std::setfill('0') << ntohl(pkt.counter) 
                  << std::dec << " (" << ntohl(pkt.counter) << ")" << std::endl;
        if (response_size >= 189)
        {
            std::cout << "yps_mask_BKHO_A: ";
            for (int i = 0; i < 3; ++i)
                std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(pkt.yps_mask_BKHO_A[i]) << " ";
            std::cout << std::dec << std::endl;
        }
        std::cout << "=============================" << std::endl;
    }
}
// <<<BLOCK_7_5>>> END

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
    // Сохраняем такт БЕЗ ПРЕОБРАЗОВАНИЙ (бит в бит) в сетевом порядке
    request_pkt.trigger_number = htonl(tact_to_send);
    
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
    
    // Для отображения: реверсируем байты (слева-направо), биты внутри байтов не трогаем
    uint32_t tact_display = reverse_bytes_u32(tact_sent);
    
    // Форматируем такт в 16-ричном, 10-чном и 2-чном виде (с реверсированием байтов для hex/dec, биты из посылки)
    std::ostringstream tact_info;
    tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
              << std::dec << " (" << tact_display << ")"
              << " [" << to_bin_string(tact_sent) << "]";
    
    if (current_log_mode == LOG_TSHARK) {
        print_tshark_log(get_timestamp_us(), local_ip, local_port, target_ip, ntohs(target_addr.sin_port),
                        "YAV_REQ", sizeof(request_pkt), 
                        tact_info.str());
        
        // Проверка 1: такт от 240 равен такту в пакете 152 байт
        if (last_trigger_tact != 0) {
            check_trigger_vs_req(last_trigger_tact, last_req_tact);
        }
    } else {
        std::cout << "\n";  // Пустая строка между пакетами
        std::cout << "[" << get_timestamp_ms() << "] Request #" << counter 
                << " (Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tact_display 
                << std::dec << " (" << tact_display << ")"
                << " [" << to_bin_string(tact_sent) << "])"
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
    double trigger_timeout = DEFAULT_TRIGGER_TIMEOUT;  // Таймаут для триггера от 240
    double yals_timeout = DEFAULT_YALS_TIMEOUT;        // Таймаут для ответа от ЯЛС (230)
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
        {"trigger-timeout", required_argument, 0, 'w'},     // Таймаут для триггера от 240
        {"yals-timeout", required_argument, 0, 'W'},        // Таймаут для ответа от ЯЛС (230)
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
        {"no-diag", no_argument, 0, 1008},            // Новая опция: скрыть диагностику пакета 8192 байт
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "p:r:t:d:l:s:q:i:w:W:D:M:N:L:SRTh", long_options, nullptr)) != -1)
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
            case 'w': trigger_timeout = std::stod(optarg); break;    // Таймаут для триггера
            case 'W': yals_timeout = std::stod(optarg); break;       // Таймаут для ЯЛС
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
            case 1008:
                show_diagnostics = false;
                break;
            case 'h':
                std::cout << "Usage: " << argv[0] << " [OPTIONS]\n"
                          << "Options:\n"
                          << "  --tshark-log        Enable tshark-style compact logging (one line per packet, max 80 chars)\n"
                          << "  --exit-on-error     Exit immediately when tact mismatch is detected\n"
                          << "  --test-error        Generate test error: send tact+1 in YAV_REQ packet\n"
                          << "  --no-diag           Hide diagnostics of 8192 byte packet structure\n"
                          << "  -p, --local-port       Local UDP port for trigger (default: " << DEFAULT_LOCAL_PORT << ")\n"
                          << "  -r, --response-size    Expected response size (default: " << DEFAULT_RESPONSE_SIZE << ")\n"
                          << "  -t, --target-ip        Target IP for request (default: " << DEFAULT_TARGET_IP << ")\n"
                          << "  -d, --target-port      Target UDP port (default: " << DEFAULT_TARGET_PORT << ")\n"
                          << "  -l, --request-port     Local port for requests (default: " << DEFAULT_REQUEST_PORT << ")\n"
                          << "  -s, --trigger-ip       Trigger source IP (default: " << DEFAULT_TRIGGER_IP << ")\n"
                          << "  -q, --trigger-port     Trigger source port (default: " << DEFAULT_TRIGGER_PORT << ")\n"
                          << "  -i, --interval         Send interval in seconds (default: " << DEFAULT_SEND_INTERVAL << ")\n"
                          << "  -w, --trigger-timeout  Timeout for trigger from 240 host in seconds (default: " << DEFAULT_TRIGGER_TIMEOUT << ")\n"
                          << "  -W, --yals-timeout     Timeout for response from YALS (230) in seconds (default: " << DEFAULT_YALS_TIMEOUT << ")\n"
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
              << trigger_ip << ":" << trigger_port << " -> :" << local_port 
              << " (timeout: " << (trigger_timeout * 1000) << " ms)" << std::endl;
    std::cout << "  Send: " << (!disable_send ? "YES" : "NO") << " (:" << request_port 
              << " -> " << target_ip << ":" << target_port << ")" << std::endl;
    std::cout << "  Receive (" << (use_raw_for_response ? "RAW" : "UDP") << "): " 
              << (!disable_receive ? "YES" : "NO") << " (size: " << response_size 
              << " bytes, timeout: " << (yals_timeout * 1000) << " ms)" << std::endl << std::endl;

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

        // Устанавливаем таймаут 1 мс для select
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 1000;  // 1 мс

        auto now = std::chrono::steady_clock::now();
        
        // Проверяем таймауты для ожидающих ответов от ЯЛС
        for (auto it = pending_responses.begin(); it != pending_responses.end(); )
        {
            double elapsed = std::chrono::duration<double>(now - it->send_time).count();
            if (elapsed >= yals_timeout)  // Используем таймаут для ЯЛС
            {
                std::cout << "[" << get_timestamp_ms() << "] Request #" << it->counter 
                          << " timed out (" << std::fixed << std::setprecision(3) << elapsed * 1000 << " ms)" << std::endl;
                it = pending_responses.erase(it);
            }
            else
            {
                double remaining = yals_timeout - elapsed;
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
                        // Больше не передаём last_trigger_number, функция сама извлечёт такт из пакета
                        print_response(*rpkt, recvd, from_ip, ntohs(from_addr.sin_port), dst_ip_str, local_port_val);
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
                                // Читаем такт как есть (сетевой порядок байтов от 240-го хоста)
                                uint32_t tick_raw = *reinterpret_cast<const uint32_t*>(payload);
                                uint32_t tick_network = ntohl(tick_raw);  // Преобразуем из сетевого порядка
                                
                                // Проверка 2: инкремент такта от 240 (ДО сохранения нового значения)
                                if (current_log_mode == LOG_TSHARK) {
                                    check_trigger_increment(tick_network, prev_trigger_tact, has_prev_trigger);
                                }
                                
                                // Сохраняем как предыдущий для следующей проверки
                                prev_trigger_tact = tick_network;
                                has_prev_trigger = true;
                                
                                last_trigger_number = tick_network;  // Сохраняем в хостовом порядке
                                last_trigger_tact = tick_network;    // Сохраняем такт триггера для проверки группы
                                
                                // Для отображения: реверсируем байты (слева-направо), биты внутри байтов не трогаем
                                uint32_t tick_display = reverse_bytes_u32(tick_network);
                                
                                // Форматируем такт: hex/dec с перевёрнутыми байтами, биты как в посылке (tick_network)
                                std::ostringstream tact_info;
                                tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                                          << std::dec << " (" << tick_display << ")"
                                          << " [" << to_bin_string(tick_network) << "]";
                                
                                if (current_log_mode == LOG_TSHARK) {
                                    print_tshark_log(get_timestamp_us(), src_ip, src_port, dst_ip, dst_port,
                                                    "TRIGGER", payload_len,
                                                    tact_info.str());
                                } else {
                                    std::cout << "\n";
                                    std::cout << "[" << get_timestamp_ms() << "] Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                                              << std::dec << " (" << tick_display << ")"
                                              << " [" << to_bin_string(tick_network) << "]" << std::endl;
                                }
                                
                                if (!disable_send)
                                {
                                    if (trigger_delay_ms > 0)
                                        std::this_thread::sleep_for(std::chrono::milliseconds(trigger_delay_ms));
                                    send_request(response_sock >= 0 ? response_sock : trigger_sock, target_addr, response_size, counter, last_trigger_number);
                                    if (!disable_receive)
                                        pending_responses.push_back({counter, std::chrono::steady_clock::now(), yals_timeout});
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
                            // Читаем такт как есть (сетевой порядок байтов от 240-го хоста)
                            uint32_t tick_raw = *reinterpret_cast<const uint32_t*>(trigger_buffer.data());
                            uint32_t tick_network = ntohl(tick_raw);  // Преобразуем из сетевого порядка
                            
                            // Проверка 2: инкремент такта от 240 (ДО сохранения нового значения)
                            if (current_log_mode == LOG_TSHARK) {
                                check_trigger_increment(tick_network, prev_trigger_tact, has_prev_trigger);
                            }
                            
                            // Сохраняем как предыдущий для следующей проверки
                            prev_trigger_tact = tick_network;
                            has_prev_trigger = true;
                            
                            last_trigger_number = tick_network;  // Сохраняем в хостовом порядке
                            last_trigger_tact = tick_network;    // Сохраняем такт триггера для проверки группы
                            
                            // Для отображения: реверсируем байты (слева-направо), биты внутри байтов не трогаем
                            uint32_t tick_display = reverse_bytes_u32(tick_network);
                            
                            if (current_log_mode == LOG_TSHARK) {
                                std::ostringstream tact_info;
                                tact_info << "Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                                          << std::dec << " (" << tick_display << ")"
                                          << " [" << to_bin_string(tick_network) << "]";
                                print_tshark_log(get_timestamp_us(), from_ip, ntohs(from_addr.sin_port), 
                                                dst_ip_str, local_port_val, "TRIGGER", recvd,
                                                tact_info.str());
                            } else {
                                std::cout << "\n";
                                std::cout << "[" << get_timestamp_ms() << "] Tact 0x" << std::hex << std::setw(8) << std::setfill('0') << tick_display 
                                          << std::dec << " (" << tick_display << ")"
                                          << " [" << to_bin_string(tick_network) << "]" << std::endl;
                            }
                            
                            if (!disable_send)
                            {
                                if (trigger_delay_ms > 0)
                                    std::this_thread::sleep_for(std::chrono::milliseconds(trigger_delay_ms));
                                send_request(response_sock, target_addr, response_size, counter, last_trigger_number);
                                if (!disable_receive)
                                    pending_responses.push_back({counter, std::chrono::steady_clock::now(), yals_timeout});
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
                    pending_responses.push_back({counter, std::chrono::steady_clock::now(), std::min(yals_timeout, send_interval * 0.9)});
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
