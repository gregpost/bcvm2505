#ifndef YLS_PACKET_H
#define YLS_PACKET_H

#include <stdint.h>
#include <assert.h>

// ==================== Константы размеров (из протокола) ======================
#define SIZE_MESSAGE_YV          80      // Размер запроса ЯВ -> ЯЛС
#define SIZE_MESSAGE_YLS         8192    // Полный размер ответа ЯЛС -> ЯВ
#define SIZE_HEALTH_ABONENT      30      // Размер поля health_abonent

#define YLS_NUM_BLOCKS           12
#define YLS_NUM_PROC             3


enum YV_COMMANDS {
	YV_COMMAND_ = 0x00,			//обычная команда
	YV_COMMAND_TEST1 = 0x01,	// тест проверки работоспособности процессора 1
	YV_COMMAND_TEST2 = 0x02,	// тест проверки работоспособности процессора 2
	YV_COMMAND_FAST_ANSWER = 0x10,	//обычная (как 0) не используем 
	YV_COMMAND_SLOW_ANSWER = 0x20 	//не смотрим, не используем
};
// ==================== ПАКЕТ ЯВ -> ЯЛС (80 байт) ===============================
// Полностью соответствует структуре из protocol.h
typedef struct __attribute__((packed))
{
    uint8_t  yps_mask_BKHO_A;      // [0]      Маска пиросредств для БКХО-А
    uint8_t  yps_mask[12];         // [1-12]   Маски пиросредств для 12 блоков
    int16_t  ykp_angel[12][2];     // [13-60]  Углы для 12 блоков (12*2*2=48)
    int16_t  out_ykp_angel[8];     // [61-76]  Углы для 8 внешних приводов (8*2=16)
    uint8_t  command;              // [77]     
     // Резерв вычисляется автоматически до 80
} YVToYLSData;

typedef struct __attribute__((packed))
{
    YVToYLSData data;
    uint8_t    reserv[SIZE_MESSAGE_YV - sizeof(YVToYLSData)]; // [X-79] Резерв 
} YlsRequestPacket; // Итого 80 байт

// ==================== ПАКЕТ ЯЛС БКХО-А -> ЯВ (8192 байт) ======================
// Полностью соответствует структуре из protocol.h
typedef struct __attribute__((packed))
{
    uint8_t  health_abonent[SIZE_HEALTH_ABONENT]; // [0-29]
    uint8_t  yps_mask_BKHO_A[3];                  // [30-32]
    uint8_t  yps_mask[YLS_NUM_BLOCKS][3];         // [33-68]
    int16_t  ykp_angel[YLS_NUM_BLOCKS][3][2];     // [69-212]
    int16_t  out_ykp_angel[8];                    // [213-228]
    uint8_t  yaz_data[YLS_NUM_BLOCKS][3][24];     // [229-1092]
    uint8_t  yvp_data[2][3][16];                  // [1093-1188]   // 2*3*16 = 96 байт
    uint8_t  ylk32_3_data[100];                   // [1189-1288]   // 100 байт
    uint8_t  ylk96_data[YLS_NUM_BLOCKS][3][64];   // [1289-3496]   // 12*3*64 = 2304 байта
    // Резерв вычисляется автоматически до 8192, в реализации 10.07.2026 обрезается до 1432байт во измебажния фрагментации, через макрос
} YLSToYVData;

typedef struct __attribute__((packed))
{
    YLSToYVData data;
    uint8_t    reserv[SIZE_MESSAGE_YLS - sizeof(YLSToYVData)]; // [3497-8191] Резерв
} YlsResponsePacket; // Итого 8192 байта

// ==================== Статические проверки размеров ===========================
static_assert(sizeof(YlsRequestPacket) == SIZE_MESSAGE_YV, 
              "YlsRequestPacket size must be 80 bytes");
static_assert(sizeof(YlsResponsePacket) == SIZE_MESSAGE_YLS, 
              "YlsResponsePacket size must be 8192 bytes");

// ==================== Реальная текущая длина ответа ===========================
// Сейчас ЯЛС присылает усечённый пакет (первые 1432 байта).
// Используем этот макрос для указания реальной длины в дескрипторе КАСУ.
#define YLS_RESPONSE_CURRENT_SIZE 1432

// ==================== Функции для работы с запросом ===========================
#ifdef __cplusplus
extern "C" {
#endif

/**
 * Инициализирует структуру запроса нулями.
 */
void yls_init_request(YlsRequestPacket *req);

/**
 * Устанавливает маску пиросредств для БКХО-А или конкретного БКД.
 * @param req   Указатель на запрос
 * @param block -1 для БКХО-А, 0..11 для БКД
 * @param mask  Маска (8 бит)
 */
void yls_set_pyro_mask(YlsRequestPacket *req, int block, uint8_t mask);

/**
 * Устанавливает угол привода для указанного блока и оси.
 * @param req   Указатель на запрос
 * @param block 0..11 (индекс БКД)
 * @param axis  0 или 1 (ось)
 * @param value Угол в десятых долях градуса (int16_t)
 */
void yls_set_angle(YlsRequestPacket *req, int block, int axis, int16_t value);

/**
 * Устанавливает угол для внешнего привода.
 * @param req   Указатель на запрос
 * @param index 0..7 (индекс внешнего привода)
 * @param value Угол в десятых долях градуса (int16_t)
 */
void yls_set_out_angle(YlsRequestPacket *req, int index, int16_t value);

#ifdef __cplusplus
}
#endif

#endif // YLS_PACKET_H