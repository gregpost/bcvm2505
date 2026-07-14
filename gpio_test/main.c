#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdint.h>
#include <signal.h>

#define GPIO_BASE_ADDR      0x38034000
#define GPIO_BLOCK_SIZE     0x1000

// Порт A
#define GPIO_SWPORTA_DR     0x00
#define GPIO_SWPORTA_DDR    0x04
#define GPIO_SWPORTA_CTL    0x08

// Найденные пины
#define PIN_A_PORT_DR       GPIO_SWPORTA_DR
#define PIN_A_BIT           23      // Первая ножка (бывшая C8)
#define PIN_B_BIT           25      // Вторая ножка (бывшая D8)

// Настройки импульсов
#define SHORT_PULSE_US      100     // Короткий импульс: 100 мкс
#define LONG_PULSE_US       500     // Длинный импульс: 500 мкс
#define PAUSE_BETWEEN_US    200     // Пауза между импульсами: 200 мкс
#define CYCLE_PAUSE_US      1000    // Пауза между циклами: 1 мс

volatile uint32_t *gpio_base;
volatile int keep_running = 1;

void signal_handler(int sig) {
    (void)sig;
    keep_running = 0;
}

int gpio_init() {
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { perror("open"); return -1; }
    
    gpio_base = mmap(NULL, GPIO_BLOCK_SIZE,
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, GPIO_BASE_ADDR);
    close(fd);
    
    if (gpio_base == MAP_FAILED) { perror("mmap"); return -1; }
    return 0;
}

void setup_pins_output() {
    uint32_t ctl = gpio_base[GPIO_SWPORTA_CTL / 4];
    uint32_t ddr = gpio_base[GPIO_SWPORTA_DDR / 4];
    
    // Оба пина в GPIO mode
    ctl &= ~((1 << PIN_A_BIT) | (1 << PIN_B_BIT));
    // Оба пина на выход
    ddr |= (1 << PIN_A_BIT) | (1 << PIN_B_BIT);
    
    gpio_base[GPIO_SWPORTA_CTL / 4] = ctl;
    gpio_base[GPIO_SWPORTA_DDR / 4] = ddr;
    
    printf("A%d и A%d настроены как GPIO выходы\n", PIN_A_BIT, PIN_B_BIT);
}

void set_pins(int a, int b) {
    uint32_t dr = gpio_base[GPIO_SWPORTA_DR / 4];
    
    if (a) dr |= (1 << PIN_A_BIT);  else dr &= ~(1 << PIN_A_BIT);
    if (b) dr |= (1 << PIN_B_BIT);  else dr &= ~(1 << PIN_B_BIT);
    
    gpio_base[GPIO_SWPORTA_DR / 4] = dr;
}

// Цикл со сдвигом фазы: пока A23 выдаёт импульсы, A25 ждёт, и наоборот
void one_cycle_alternating() {
    // === Фаза 1: A23 активен, A25 молчит ===
    
    // A23: 2 коротких импульса
    printf("Фаза 1: A%d — 2 коротких\n", PIN_A_BIT);
    set_pins(1, 0); usleep(SHORT_PULSE_US);   // A23 HIGH, A25 LOW
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    set_pins(1, 0); usleep(SHORT_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    // A23: 2 длинных импульса
    printf("Фаза 1: A%d — 2 длинных\n", PIN_A_BIT);
    set_pins(1, 0); usleep(LONG_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    set_pins(1, 0); usleep(LONG_PULSE_US);
    set_pins(0, 0); usleep(CYCLE_PAUSE_US);
    
    // === Фаза 2: A25 активен, A23 молчит ===
    
    // A25: 2 коротких импульса
    printf("Фаза 2: A%d — 2 коротких\n", PIN_B_BIT);
    set_pins(0, 1); usleep(SHORT_PULSE_US);   // A23 LOW, A25 HIGH
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    set_pins(0, 1); usleep(SHORT_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    // A25: 2 длинных импульса
    printf("Фаза 2: A%d — 2 длинных\n", PIN_B_BIT);
    set_pins(0, 1); usleep(LONG_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    set_pins(0, 1); usleep(LONG_PULSE_US);
    set_pins(0, 0);
    
    printf("Цикл завершён, пауза %d мкс...\n\n", CYCLE_PAUSE_US);
    usleep(CYCLE_PAUSE_US);
}

// Альтернативный режим: импульсы в противофазе
void one_cycle_antiphase() {
    // 2 коротких: A23 HIGH — A25 LOW, затем наоборот
    printf("Противофаза: короткий 1\n");
    set_pins(1, 0); usleep(SHORT_PULSE_US);
    set_pins(0, 1); usleep(SHORT_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    printf("Противофаза: короткий 2\n");
    set_pins(1, 0); usleep(SHORT_PULSE_US);
    set_pins(0, 1); usleep(SHORT_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    // 2 длинных в противофазе
    printf("Противофаза: длинный 1\n");
    set_pins(1, 0); usleep(LONG_PULSE_US);
    set_pins(0, 1); usleep(LONG_PULSE_US);
    set_pins(0, 0); usleep(PAUSE_BETWEEN_US);
    
    printf("Противофаза: длинный 2\n");
    set_pins(1, 0); usleep(LONG_PULSE_US);
    set_pins(0, 1); usleep(LONG_PULSE_US);
    set_pins(0, 0);
    
    printf("Цикл завершён, пауза %d мкс...\n\n", CYCLE_PAUSE_US);
    usleep(CYCLE_PAUSE_US);
}

int main() {
    signal(SIGINT, signal_handler);
    
    if (gpio_init() < 0) return -1;
    
    printf("\n=== Генератор импульсов A%d и A%d ===\n", PIN_A_BIT, PIN_B_BIT);
    printf("Режим: поочерёдная работа с разной фазой\n");
    printf("  2 коротких (%d мкс) + 2 длинных (%d мкс) на каждом\n", 
           SHORT_PULSE_US, LONG_PULSE_US);
    printf("  Сначала A%d, потом A%d\n", PIN_A_BIT, PIN_B_BIT);
    printf("Пауза между импульсами: %d мкс\n", PAUSE_BETWEEN_US);
    printf("Пауза между циклами: %d мкс\n", CYCLE_PAUSE_US);
    printf("Нажмите Ctrl+C для остановки\n\n");
    
    setup_pins_output();
    
    int cycle = 0;
    while (keep_running) {
        cycle++;
        printf("=== Цикл %d ===\n", cycle);
        one_cycle_alternating();   // Поочерёдный режим
        // one_cycle_antiphase();  // Раскомментируйте для противофазы
    }
    
    printf("\nЗавершение. Выполнено циклов: %d\n", cycle);
    set_pins(0, 0);
    
    munmap((void*)gpio_base, GPIO_BLOCK_SIZE);
    return 0;
}