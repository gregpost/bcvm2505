#ifndef BCVM_HMAC_STREEBOG_H
#define BCVM_HMAC_STREEBOG_H

// ================ HMAC-Стрибог-256 (Р 50.1.113-2016 / RFC 7836) ================
// HMAC_GOSTR3411_2012_256: стандартный HMAC (RFC 2104) с H = Стрибог-256
// и размером блока B = 64 байта. ipad = 0x36, opad = 0x5C.
//
// Порт эталонной C++-реализации КАСУ (kasu_mvp/core/hmac_streebog.cpp);
// сверен с ней побайтово тестами порта. Чистый C11, без динамической памяти.

#include <stdint.h>
#include <stddef.h>

/**
 * HMAC-Стрибог-256: 32-байтная имитовставка.
 *
 * @param key      ключ (произвольной длины; длиннее 64 байт — хэшируется)
 * @param key_len  длина ключа в байтах
 * @param msg      сообщение
 * @param msg_len  длина сообщения в байтах
 * @param out      выход: 32 байта имитовставки
 */
void hmac_streebog256(const uint8_t *key, size_t key_len,
                      const uint8_t *msg, size_t msg_len,
                      uint8_t out[32]);

#endif // BCVM_HMAC_STREEBOG_H
