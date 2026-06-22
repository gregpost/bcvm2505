#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <errno.h>
#include <libgen.h>

#define TFTP_PORT    69
#define BUF_SIZE     516
#define DATA_SIZE    512

#define OP_RRQ   1
#define OP_WRQ   2
#define OP_DATA  3
#define OP_ACK   4
#define OP_ERROR 5

int main(int argc, char *argv[]) {
    static int sock;
    static struct sockaddr_in server_addr;
    static struct sockaddr_in client_addr;
    static struct sockaddr_in ack_addr;
    static socklen_t addr_len;
    static socklen_t ack_len;
    static unsigned char buf[BUF_SIZE];
    static unsigned char ack_buf[4];
    static int n;
    static int opcode;
    static int block;
    static int transfer_ok;
    static int opt;
    static struct timeval tv;
    static size_t bytes;
    static char *filename;
    static char *base_dir;
    static FILE *file;
    static int expected_block;
    static int ch;
    static char local_filename[256];  // Имя файла без пути
    static char *tmp_name;
    static char *last_slash;
    
    base_dir = argc > 1 ? argv[1] : ".";
    
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }
    
    opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(TFTP_PORT);
    server_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }
    
    printf("TFTP сервер на порту %d, папка: %s\n", TFTP_PORT, base_dir);
    chdir(base_dir);
    
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    
    while (1) {
        memset(buf, 0, BUF_SIZE);
        memset(&client_addr, 0, sizeof(client_addr));
        addr_len = sizeof(client_addr);
        
        printf("Ожидание запроса...\n");
        n = recvfrom(sock, buf, BUF_SIZE, 0, 
                    (struct sockaddr *)&client_addr, &addr_len);
        
        if (n < 4) {
            continue;
        }
        
        opcode = (buf[0] << 8) | buf[1];
        filename = (char *)(buf + 2);
        
        printf("Запрос: файл='%s', опкод=%d, от %s:%d\n", 
               filename, opcode,
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));
        
        // Извлекаем только имя файла без пути
        memset(local_filename, 0, sizeof(local_filename));
        last_slash = strrchr(filename, '/');
        if (last_slash != NULL) {
            strncpy(local_filename, last_slash + 1, sizeof(local_filename) - 1);
        } else {
            strncpy(local_filename, filename, sizeof(local_filename) - 1);
        }
        
        printf("Локальное имя файла: '%s'\n", local_filename);
        
        memset(&ack_addr, 0, sizeof(ack_addr));
        memcpy(&ack_addr, &client_addr, sizeof(client_addr));
        ack_len = addr_len;
        
        if (opcode == OP_RRQ) {
            // КЛИЕНТ ЧИТАЕТ - МЫ ОТПРАВЛЯЕМ ФАЙЛ
            file = fopen(local_filename, "rb");
            if (file == NULL) {
                printf("Файл не найден: %s\n", local_filename);
                
                memset(buf, 0, BUF_SIZE);
                buf[0] = 0;
                buf[1] = OP_ERROR;
                buf[2] = 0;
                buf[3] = 1;
                strcpy((char *)(buf + 4), "File not found");
                
                sendto(sock, buf, 4 + 14 + 1, 0,
                       (struct sockaddr *)&client_addr, addr_len);
                continue;
            }
            
            printf("Отправка файла '%s'...\n", local_filename);
            
            block = 0;
            transfer_ok = 1;
            
            while (transfer_ok) {
                memset(buf, 0, BUF_SIZE);
                
                bytes = fread(buf + 4, 1, DATA_SIZE, file);
                block++;
                
                buf[0] = 0;
                buf[1] = OP_DATA;
                buf[2] = (block >> 8) & 0xFF;
                buf[3] = block & 0xFF;
                
                n = sendto(sock, buf, bytes + 4, 0,
                          (struct sockaddr *)&ack_addr, ack_len);
                
                if (n < 0) {
                    perror("sendto");
                    transfer_ok = 0;
                    break;
                }
                
                printf("Отправлен блок %d (%zu байт)\n", block, bytes);
                
                memset(ack_buf, 0, 4);
                memset(&ack_addr, 0, sizeof(ack_addr));
                ack_len = sizeof(ack_addr);
                
                n = recvfrom(sock, ack_buf, 4, 0,
                            (struct sockaddr *)&ack_addr, &ack_len);
                
                if (n >= 4) {
                    opcode = (ack_buf[0] << 8) | ack_buf[1];
                    int ack_block = (ack_buf[2] << 8) | ack_buf[3];
                    
                    if (opcode == OP_ACK && ack_block == block) {
                        if (bytes < DATA_SIZE) {
                            printf("Файл отправлен!\n");
                            break;
                        }
                    }
                } else {
                    printf("ACK потерян (errno=%d)\n", errno);
                    transfer_ok = 0;
                }
            }
            
            fclose(file);
            
        } else if (opcode == OP_WRQ) {
            // КЛИЕНТ ПИШЕТ - МЫ ПРИНИМАЕМ ФАЙЛ
            file = fopen(local_filename, "wb");
            if (file == NULL) {
                printf("Не могу создать файл: %s\n", local_filename);
                
                memset(buf, 0, BUF_SIZE);
                buf[0] = 0;
                buf[1] = OP_ERROR;
                buf[2] = 0;
                buf[3] = 2;
                strcpy((char *)(buf + 4), "Access violation");
                
                sendto(sock, buf, 4 + 17 + 1, 0,
                       (struct sockaddr *)&client_addr, addr_len);
                continue;
            }
            
            printf("Приём файла '%s'...\n", local_filename);
            
            // Отправляем ACK с блоком 0
            memset(ack_buf, 0, 4);
            ack_buf[0] = 0;
            ack_buf[1] = OP_ACK;
            ack_buf[2] = 0;
            ack_buf[3] = 0;
            
            sendto(sock, ack_buf, 4, 0,
                   (struct sockaddr *)&ack_addr, ack_len);
            
            printf("Отправлен ACK для блока 0 (подтверждение WRQ)\n");
            
            expected_block = 1;
            transfer_ok = 1;
            
            while (transfer_ok) {
                memset(buf, 0, BUF_SIZE);
                memset(&ack_addr, 0, sizeof(ack_addr));
                ack_len = sizeof(ack_addr);
                
                n = recvfrom(sock, buf, BUF_SIZE, 0,
                            (struct sockaddr *)&ack_addr, &ack_len);
                
                if (n < 4) {
                    printf("Данные не получены (errno=%d)\n", errno);
                    transfer_ok = 0;
                    break;
                }
                
                opcode = (buf[0] << 8) | buf[1];
                block = (buf[2] << 8) | buf[3];
                
                if (opcode == OP_DATA) {
                    bytes = n - 4;
                    
                    printf("Принят блок %d (%zu байт)\n", block, bytes);
                    
                    if (block == expected_block) {
                        fwrite(buf + 4, 1, bytes, file);
                        expected_block++;
                        
                        // Отправляем ACK
                        memset(ack_buf, 0, 4);
                        ack_buf[0] = 0;
                        ack_buf[1] = OP_ACK;
                        ack_buf[2] = (block >> 8) & 0xFF;
                        ack_buf[3] = block & 0xFF;
                        
                        sendto(sock, ack_buf, 4, 0,
                               (struct sockaddr *)&ack_addr, ack_len);
                        
                        printf("ACK для блока %d\n", block);
                        
                        if (bytes < DATA_SIZE) {
                            printf("Файл '%s' принят успешно!\n", local_filename);
                            fclose(file);
                            
                            // ===== ВЫВОД СОДЕРЖИМОГО ФАЙЛА НА ЭКРАН =====
                            printf("\n========== СОДЕРЖИМОЕ ФАЙЛА '%s' ==========\n", local_filename);
                            
                            file = fopen(local_filename, "rb");
                            if (file != NULL) {
                                while ((ch = fgetc(file)) != EOF) {
                                    putchar(ch);
                                }
                                fclose(file);
                                printf("\n========== КОНЕЦ ФАЙЛА ==========\n\n");
                            } else {
                                printf("Ошибка открытия файла для чтения!\n");
                            }
                            // ===========================================
                            
                            break;
                        }
                    }
                } else if (opcode == OP_ERROR) {
                    printf("Ошибка от клиента: %s\n", buf + 4);
                    transfer_ok = 0;
                }
            }
            
            if (transfer_ok == 0) {
                fclose(file);
            }
            
        } else {
            printf("Неизвестный опкод: %d\n", opcode);
        }
        
        printf("----------------------------------------\n\n");
    }
    
    close(sock);
    return 0;
}