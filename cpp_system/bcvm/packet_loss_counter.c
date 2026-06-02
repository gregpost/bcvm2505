/**
 * cnt.c - Packet loss counter from log files
 */
#include <stdio.h>      // printf, fopen, fgets, sscanf
#include <string.h>     // strncmp

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <logfile>\n", argv[0]);
        return 1;
    }

    FILE *f = fopen(argv[1], "r");
    if (!f) { return 1; }

    char line[256];
    int valid = 0, lost = 0;
    int pending_id[4] = {0};
    int has_pending = 0;
    float elapsed = 0;

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "0100:", 5) == 0) { continue; }

        if (strncmp(line, "0152:", 5) == 0) {
            int id[4];
            if (sscanf(line, "0152: %d %d %d %d %d %d %d %d %d %d",
                       &id[0], &id[1], &id[2], &id[3],
                       &id[0], &id[0], &id[0], &id[0], &id[0], &id[0]) >= 4) {
                if (has_pending) { lost++; }
                memcpy(pending_id, id + 2, 4 * sizeof(int));
                has_pending = 1;
            }
            continue;
        }

        if (strncmp(line, "8192:", 5) == 0) {
            int id[4];
            if (sscanf(line, "8192: %d %d %d %d %d %d %d %d %d %d",
                       &id[0], &id[1], &id[2], &id[3],
                       &id[0], &id[0], &id[0], &id[0], &id[0], &id[0]) >= 4) {
                if (has_pending &&
                    id[2] == pending_id[0] && id[3] == pending_id[1]) {
                    valid++;
                }
                has_pending = 0;
            }
            continue;
        }

        if (strncmp(line, "Listening for triggers", 22) == 0) {
            elapsed += 17.5;
        }
    }

    fclose(f);

    if (elapsed < 1.0) { elapsed = 17.5; }

    printf("Valid 8192 packets: %d\n", valid);
    printf("Lost packets: %d\n", lost);
    printf("Success rate: %.2f%%\n", 
           (valid + lost) > 0 ? (100.0 * valid / (valid + lost)) : 0.0);
    printf("Valid packets/sec: %.2f\n", valid / elapsed);
    printf("Lost packets/sec: %.2f\n", lost / elapsed);

    return 0;
}