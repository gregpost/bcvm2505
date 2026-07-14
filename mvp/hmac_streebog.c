// ================ HMAC-Стрибог-256 (Р 50.1.113-2016 / RFC 7836) ================
// Реализация. См. hmac_streebog.h.
//
// В отличие от эталона на C++ (std::vector для склейки pad||msg), здесь
// используется потоковый интерфейс Стрибога: конкатенация хэшируется по
// частям, без выделения памяти — важно для бортового кода.
#include "hmac_streebog.h"
#include "streebog.h"
#include <string.h>

void hmac_streebog256(const uint8_t *key, size_t key_len,
                      const uint8_t *msg, size_t msg_len,
                      uint8_t out[32])
{
    enum { B = 64 };            // размер блока Стрибога в байтах
    uint8_t k0[B];              // K0: ключ, усечённый/дополненный до блока
    uint8_t pad[B];
    uint8_t inner_hash[32];
    StreebogCtx c;
    size_t i;

    memset(k0, 0, sizeof(k0));
    if (key_len > B) {
        streebog256(key, key_len, k0);      // длинный ключ сначала хэшируется
    } else {
        memcpy(k0, key, key_len);
    }

    // inner = H( (K0 ^ ipad) || msg )
    for (i = 0; i < B; i++) pad[i] = (uint8_t)(k0[i] ^ 0x36);
    streebog_init(&c, 1);
    streebog_update(&c, pad, B);
    streebog_update(&c, msg, msg_len);
    streebog_final(&c, inner_hash);

    // outer = H( (K0 ^ opad) || inner )
    for (i = 0; i < B; i++) pad[i] = (uint8_t)(k0[i] ^ 0x5C);
    streebog_init(&c, 1);
    streebog_update(&c, pad, B);
    streebog_update(&c, inner_hash, sizeof(inner_hash));
    streebog_final(&c, out);
}
