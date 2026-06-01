// packet_loss_counter.c - Counts lost packets by validating sequences in three-line groups

#include <stdio.h>   // fopen, fgets, printf, FILE
#include <string.h>  // strncmp, strtok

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
    int expected_id[4] = {0};
    int has_expected = 0;
    int step = 0;
    int valid_packets = 0;
    int lost_packets = 0;
    int total_0100 = 0;

    while (fgets(line, sizeof(line), file)) {
        if (line[0] == '\n') continue;

        if (strncmp(line, "0100:", 5) == 0) {
            total_0100++;
            if (step != 0) {
                lost_packets++;
                step = 0;
                has_expected = 0;
            }
            int nums[11];
            sscanf(line, "0100: %d %d %d %d %d %d %d %d %d %d %d",
                   &nums[0], &nums[1], &nums[2], &nums[3], &nums[4],
                   &nums[5], &nums[6], &nums[7], &nums[8], &nums[9], &nums[10]);
            expected_id[0] = nums[0];
            expected_id[1] = nums[1];
            expected_id[2] = nums[2];
            expected_id[3] = nums[3];
            has_expected = 1;
            step = 1;
        }
        else if (strncmp(line, "0152:", 5) == 0 && step == 1 && has_expected) {
            int nums[11];
            sscanf(line, "0152: %d %d %d %d %d %d %d %d %d %d %d",
                   &nums[0], &nums[1], &nums[2], &nums[3], &nums[4],
                   &nums[5], &nums[6], &nums[7], &nums[8], &nums[9], &nums[10]);
            if (nums[2] == expected_id[0] && nums[3] == expected_id[1] &&
                nums[4] == expected_id[2] && nums[5] == expected_id[3]) {
                step = 2;
            } else {
                lost_packets++;
                step = 0;
                has_expected = 0;
            }
        }
        else if (strncmp(line, "8192:", 5) == 0 && step == 2 && has_expected) {
            int nums[11];
            sscanf(line, "8192: %d %d %d %d %d %d %d %d %d %d %d",
                   &nums[0], &nums[1], &nums[2], &nums[3], &nums[4],
                   &nums[5], &nums[6], &nums[7], &nums[8], &nums[9], &nums[10]);
            if (nums[2] == expected_id[0] && nums[3] == expected_id[1] &&
                nums[4] == expected_id[2] && nums[5] == expected_id[3]) {
                valid_packets++;
            } else {
                lost_packets++;
            }
            step = 0;
            has_expected = 0;
        }
        else if (step != 0) {
            lost_packets++;
            step = 0;
            has_expected = 0;
        }
    }

    fclose(file);
    
    float duration_sec = (total_0100 - 1) * 0.01f;
    if (duration_sec <= 0) duration_sec = 1;
    
    int total_packets = valid_packets + lost_packets;
    float success_rate = (total_packets > 0) ? (valid_packets * 100.0f / total_packets) : 0;
    float valid_per_sec = valid_packets / duration_sec;
    float lost_per_sec = lost_packets / duration_sec;
    
    printf("Valid 8192 packets: %d\n", valid_packets);
    printf("Lost packets: %d\n", lost_packets);
    printf("Success rate: %.2f%%\n", success_rate);
    printf("Valid packets/sec: %.2f\n", valid_per_sec);
    printf("Lost packets/sec: %.2f\n", lost_per_sec);
    
    return 0;
}