/**
 * kasu_log.h — логирование для клиента КАСУ
 */
#pragma once

#define KASU_LOG_INFO(fmt, ...) printf("[CLIENT] " fmt "\n", ##__VA_ARGS__)