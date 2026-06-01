// packet_loss_counter.c - Counts lost packets by validating sequences in three-line groups

#include <stdio.h>   // fopen, fgets, printf, FILE
#include <string.h>  // strncmp

#define MAX_PACKETS 100000

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <filename>\n", argv[0]);
        return 1;
    }

    FILE *file = fopen(argv[1], "r");
    if (!file) {
        printf("Cannot open file\n");
        return 1;
    }

    char line[256];
    int ids[MAX_PACKETS];
    int valid[MAX_PACKETS] = {0};
    int count = 0;

    while (fgets(line, sizeof(line), file) && count < MAX_PACKETS) {
        if (line[0] == '\n') continue;

        if (strncmp(line, "0100:", 5) == 0) {
            int id0, id1, id2, id3;
            sscanf(line, "0100: %d %d %d %d", &id0, &id1, &id2, &id3);
            ids[count] = (id0 << 24) | (id1 << 16) | (id2 << 8) | id3;
            count++;
        }
    }

    rewind(file);
    int valid_packets = 0;
    
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, "8192:", 5) == 0) {
            int id0, id1, id2, id3;
            sscanf(line, "8192: %*d %*d %d %d %d %d", &id0, &id1, &id2, &id3);
            int packet_id = (id0 << 24) | (id1 << 16) | (id2 << 8) | id3;
            for (int i = 0; i < count; i++) {
                if (ids[i] == packet_id && !valid[i]) {
                    valid[i] = 1;
                    valid_packets++;
                    break;
                }
            }
        }
    }

    fclose(file);
    
    int lost_packets = count - valid_packets;
    float duration_sec = (count - 1) * 0.01f;
    if (duration_sec <= 0) duration_sec = 1;
    float success_rate = (count > 0) ? (valid_packets * 100.0f / count) : 0;
    float valid_per_sec = valid_packets / duration_sec;
    float lost_per_sec = lost_packets / duration_sec;
    
    printf("Valid packets: %d\n", valid_packets);
    printf("Lost packets: %d\n", lost_packets);
    printf("Success rate: %.2f%%\n", success_rate);
    printf("Valid packets/sec: %.2f\n", valid_per_sec);
    printf("Lost packets/sec: %.2f\n", lost_per_sec);
    
    return 0;
}