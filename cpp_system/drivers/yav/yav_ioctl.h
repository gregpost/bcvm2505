// file: yav_ioctl.h
// Общий ioctl-контракт между kernel_module и user_sender

#ifndef YAV_IOCTL_H
#define YAV_IOCTL_H

#include <sys/ioctl.h>                                         // a1b2 — _IOR, _IOW для userspace и ядра

#define RCV_BUF_100  100                                       // b2c3 — размер буфера от 240
#define SND_BUF_80   80                                        // c3d4 — размер буфера на 230
#define RCV_BUF_1432 1432                                      // d4e5 — размер буфера от 230

#define YAV_IOCTL_READ_100  _IOR('y', 1, char[RCV_BUF_100])   // e5f6 — чтение 100B от 240
#define YAV_IOCTL_WRITE_80  _IOW('y', 2, char[SND_BUF_80])    // f6g7 — запись 80B на 230
#define YAV_IOCTL_READ_1432 _IOR('y', 3, char[RCV_BUF_1432])  // g7h8 — чтение 1432B от 230

#endif /* YAV_IOCTL_H */