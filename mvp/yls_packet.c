#include "yls_packet.h"
#include <string.h>

void yls_init_request(YlsRequestPacket *req) {
    memset(req, 0, sizeof(YlsRequestPacket));
}

void yls_set_pyro_mask(YlsRequestPacket *req, int block, uint8_t mask) {
    if (!req) return;
    if (block == -1) {
        req->data.yps_mask_BKHO_A = mask;
    } else if (block >= 0 && block < YLS_NUM_BLOCKS) {
        req->data.yps_mask[block] = mask;
    }
}

void yls_set_angle(YlsRequestPacket *req, int block, int axis, int16_t value) {
    if (!req) return;
    if (block >= 0 && block < YLS_NUM_BLOCKS && axis >= 0 && axis < 2) {
        req->data.ykp_angel[block][axis] = value;
    }
}

void yls_set_out_angle(YlsRequestPacket *req, int index, int16_t value) {
    if (!req) return;
    if (index >= 0 && index < 8) {
        req->data.out_ykp_angel[index] = value;
    }
}