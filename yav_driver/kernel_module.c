// file: kernel_module.c
// yav: 240->100B->yavnr, auto->80B->230, 230->1432B->yavlr
// GPIO: A23 — импульс после отправки 80B на 230
//       A25 — импульс после приёма 1432B от 230

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/net.h>
#include <linux/in.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/atomic.h>
#include <linux/kthread.h>
#include <linux/jiffies.h>
#include <linux/string.h>
#include <linux/ioctl.h>
#include <linux/io.h>         // ioremap, iowrite32, ioread32
#include <linux/delay.h>      // ndelay, udelay

#define KERNEL_MODULE_VERSION "2.8.0-yield-idle"  // a1be — отдача CPU в холостом цикле без потери реакции | 4fd0
#define DEV_NAME "yav"
#define DEV_CLASS_NAME "yav_class"
#define HOST_240_IP 0xF011A8C0
#define HOST_230_IP 0xE611A8C0
#define PORT_100 100
#define PORT_101 101
#define PORT_200 200
#define RCV_BUF_100 100
#define SND_BUF_80 80
#define RCV_BUF_1432 1432

// GPIO (из /proc/iomem: 38034000-38034fff)
#define GPIO_BASE_ADDR      0x38034000
#define GPIO_BLOCK_SIZE     0x1000

// Порт A
#define GPIO_SWPORTA_DR     0x00
#define GPIO_SWPORTA_DDR    0x04
#define GPIO_SWPORTA_CTL    0x08

// Найденные пины
#define PIN_A23_BIT         23      // Импульс после отправки 80B
#define PIN_A25_BIT         23      // Импульс после приёма 1432B

// Длительность импульса (в наносекундах, ~1 мкс)
#define PULSE_DURATION_NS   1000

static void __iomem *gpio_base = NULL;

static struct socket *sock_100 = NULL;
static struct socket *sock_200 = NULL;
static struct task_struct *kthread = NULL;
static char yanp_to_yav_buf[RCV_BUF_100];
static char yav_to_yals_buf[SND_BUF_80];
static char yals_to_yav_buf[RCV_BUF_1432];
static struct class *yav_class = NULL;
static struct device *yav_device = NULL;
static dev_t yav_devt;
static struct cdev yav_cdev;
static DECLARE_WAIT_QUEUE_HEAD(yanp_to_yav_wq);
static DECLARE_WAIT_QUEUE_HEAD(yav_to_yals_wq);
static DECLARE_WAIT_QUEUE_HEAD(yals_to_yav_wq);
static atomic_t yav_to_yals_ready_atomic = ATOMIC_INIT(0);
static atomic_t yals_to_yav_ready_atomic = ATOMIC_INIT(0);
static atomic_t pkt_100_id = ATOMIC_INIT(-1);
static atomic_t awaiting_1432 = ATOMIC_INIT(0);
static int pkt_100_count = 0;

#include "yav_ioctl.h"

// === GPIO функции ===

static int gpio_init_hw(void)
{
    gpio_base = ioremap(GPIO_BASE_ADDR, GPIO_BLOCK_SIZE);
    if (!gpio_base) {
        pr_err("yav: ioremap GPIO failed\n");
        return -ENOMEM;
    }
#ifdef YAV_DEBUG_LOG  // лог инициализации GPIO только при отладке | 4fd1
    pr_info("yav: GPIO mapped at 0x%08X\n", GPIO_BASE_ADDR);  // отладочный вывод маппинга | 4fd2
#endif
    return 0;
}

static void gpio_exit_hw(void)
{
    if (gpio_base) {
        iounmap(gpio_base);
        gpio_base = NULL;
    }
}

// Настройка пинов как GPIO выходов
static void gpio_setup_pins(void)
{
    uint32_t ctl, ddr;

    if (!gpio_base) return;

    ctl = ioread32(gpio_base + GPIO_SWPORTA_CTL);
    ddr = ioread32(gpio_base + GPIO_SWPORTA_DDR);

    // Оба пина в GPIO mode (ctl=0) и на выход (ddr=1)
    ctl &= ~((1 << PIN_A23_BIT) | (1 << PIN_A25_BIT));
    ddr |= (1 << PIN_A23_BIT) | (1 << PIN_A25_BIT);

    iowrite32(ctl, gpio_base + GPIO_SWPORTA_CTL);
    iowrite32(ddr, gpio_base + GPIO_SWPORTA_DDR);

#ifdef YAV_DEBUG_LOG  // лог настройки пинов только при отладке | 4fd3
    pr_info("yav: GPIO A%d, A%d configured as output\n", PIN_A23_BIT, PIN_A25_BIT);  // отладочный вывод | 4fd4
#endif
}

// Импульс на пине (HIGH -> задержка -> LOW)
static void gpio_pulse(int bit)
{
    uint32_t dr;

    if (!gpio_base) return;

    dr = ioread32(gpio_base + GPIO_SWPORTA_DR);

    // HIGH
    dr |= (1 << bit);
    iowrite32(dr, gpio_base + GPIO_SWPORTA_DR);

    // Задержка 1 мкс
    ndelay(PULSE_DURATION_NS);

    // LOW
    dr &= ~(1 << bit);
    iowrite32(dr, gpio_base + GPIO_SWPORTA_DR);
}

// === IOCTL ===

static long yav_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
    switch (cmd) {
    case YAV_IOCTL_READ_100:
#ifdef YAV_DEBUG_LOG  // логирование ioctl только при активированном макросе | 3ec1
        pr_info("yav: ioctl READ_100 called\n");  // отладочный вызов ioctl | 3ec2
#endif
        if (copy_to_user((void __user *)arg, yanp_to_yav_buf, RCV_BUF_100)) {
            pr_err("yav: ioctl READ_100 copy_to_user failed\n");  // ошибки всегда видны | 3ec3
            return -EFAULT;
        }
        atomic_set(&pkt_100_id, -1);
#ifdef YAV_DEBUG_LOG  // логирование результата при активном макросе | 3ec4
        pr_info("yav: ioctl READ_100 done, [0]=%02x\n", yanp_to_yav_buf[0]);  // отладочный вывод | 3ec5
#endif
        break;
    case YAV_IOCTL_WRITE_80:
#ifdef YAV_DEBUG_LOG  // логирование ioctl только при активированном макросе | 3ec6
        pr_info("yav: ioctl WRITE_80 called\n");  // отладочный вызов ioctl | 3ec7
#endif
        if (copy_from_user(yav_to_yals_buf, (void __user *)arg, SND_BUF_80)) {
            pr_err("yav: ioctl WRITE_80 copy_from_user failed\n");  // ошибки всегда видны | 3ec8
            return -EFAULT;
        }
        atomic_set(&yav_to_yals_ready_atomic, 1);
        wake_up_interruptible(&yav_to_yals_wq);
#ifdef YAV_DEBUG_LOG  // логирование результата при активном макросе | 3ec9
        pr_info("yav: ioctl WRITE_80 done, [0]=%02x\n", yav_to_yals_buf[0]);  // отладочный вывод | 3eca
#endif
        break;
    case YAV_IOCTL_READ_1432:
#ifdef YAV_DEBUG_LOG  // логирование ioctl только при активированном макросе | 3ecb
        pr_info("yav: ioctl READ_1432 called\n");  // отладочный вызов ioctl | 3ecc
#endif
        if (copy_to_user((void __user *)arg, yals_to_yav_buf, RCV_BUF_1432)) {
            pr_err("yav: ioctl READ_1432 copy_to_user failed\n");  // ошибки всегда видны | 3ecd
            return -EFAULT;
        }
        atomic_set(&yals_to_yav_ready_atomic, 0);
#ifdef YAV_DEBUG_LOG  // логирование результата при активном макросе | 3ece
        pr_info("yav: ioctl READ_1432 done, [0]=%02x\n", yals_to_yav_buf[0]);  // отладочный вывод | 3ecf
#endif
        break;
    default:
        pr_err("yav: ioctl unknown cmd=%u\n", cmd);
        return -ENOTTY;
    }
    return 0;
}

static const struct file_operations yav_fops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = yav_ioctl,
};

// === Сетевой поток ===

static int net_thread(void *data)
{
    struct sockaddr_in addr_100, addr_200_src, addr_230;
    struct kvec iov;
    struct msghdr msg;
    unsigned long last_log_80, last_log_1432;
    int ret;

    last_log_80 = 0;
    last_log_1432 = 0;

    ret = sock_create(AF_INET, SOCK_DGRAM, IPPROTO_UDP, &sock_100);
    if (ret < 0) { pr_err("sock_create 100 failed\n"); return ret; }

    memset(&addr_100, 0, sizeof(addr_100));
    addr_100.sin_family = AF_INET;
    addr_100.sin_port = htons(PORT_100);
    addr_100.sin_addr.s_addr = INADDR_ANY;
    ret = sock_100->ops->bind(sock_100, (struct sockaddr *)&addr_100, sizeof(addr_100));
    if (ret < 0) { pr_err("bind 100 failed\n"); goto out; }

    ret = sock_create(AF_INET, SOCK_DGRAM, IPPROTO_UDP, &sock_200);
    if (ret < 0) { pr_err("sock_create 200 failed\n"); goto out; }

    memset(&addr_200_src, 0, sizeof(addr_200_src));
    addr_200_src.sin_family = AF_INET;
    addr_200_src.sin_port = htons(PORT_200);
    addr_200_src.sin_addr.s_addr = INADDR_ANY;
    ret = sock_200->ops->bind(sock_200, (struct sockaddr *)&addr_200_src, sizeof(addr_200_src));
    if (ret < 0) { pr_err("bind 200 failed\n"); goto out; }

    while (!kthread_should_stop()) {
        // Приём 100 байт от 240 (неблокирующий)
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = yanp_to_yav_buf;
        iov.iov_len = RCV_BUF_100;
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, MSG_DONTWAIT);
        if (ret >= RCV_BUF_100) {
            int id = yanp_to_yav_buf[0] | (yanp_to_yav_buf[1] << 8) |
                     (yanp_to_yav_buf[2] << 16) | (yanp_to_yav_buf[3] << 24);
            pkt_100_count++;
#ifdef YAV_DEBUG_LOG  // условная компиляция: логирование включается только при -DYAV_DEBUG_LOG
            if (pkt_100_count >= 500) {
                pr_info("yav: rcvd 100B from 240, id=%d, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                    id, yanp_to_yav_buf[0], yanp_to_yav_buf[1], yanp_to_yav_buf[2], yanp_to_yav_buf[3]);
                pkt_100_count = 0;
            }
#endif
            atomic_set(&pkt_100_id, id);
            wake_up_interruptible(&yanp_to_yav_wq);

            // Сбрасываем устаревшие ожидания 1432B — актуален только свежий ответ
            atomic_set(&awaiting_1432, 0); // новый 100B отменяет старые 1432B | a1bd

            // Отправка 80 байт на 230
            memset(&addr_230, 0, sizeof(addr_230));
            addr_230.sin_family = AF_INET;
            addr_230.sin_port = htons(PORT_101);
            addr_230.sin_addr.s_addr = HOST_230_IP;
            memset(&msg, 0, sizeof(msg));
            msg.msg_name = &addr_230;
            msg.msg_namelen = sizeof(addr_230);
            iov.iov_base = yav_to_yals_buf;
            iov.iov_len = SND_BUF_80;
            kernel_sendmsg(sock_200, &msg, &iov, 1, SND_BUF_80);

            // === ИМПУЛЬС НА A23 ПОСЛЕ ОТПРАВКИ 80 БАЙТ ===
            gpio_pulse(PIN_A23_BIT);
            atomic_inc(&awaiting_1432); // увеличиваем счётчик ожидаемых ответов 1432B | a1bb

#ifdef YAV_DEBUG_LOG  // логирование отправки 80Б только при включённом флаге
            if (time_after(jiffies, last_log_80 + 5 * HZ)) {
                pr_info("yav: sent 80B to 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                    yav_to_yals_buf[0], yav_to_yals_buf[1], yav_to_yals_buf[2], yav_to_yals_buf[3]);
                last_log_80 = jiffies;
            }
#endif
        }

        // Приём 1432 байт от 230 (неблокирующий — забираем если уже пришёл)
        if (atomic_read(&awaiting_1432) > 0) {
            memset(&msg, 0, sizeof(msg));
            iov.iov_base = yals_to_yav_buf;
            iov.iov_len = RCV_BUF_1432;
            ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_1432, MSG_DONTWAIT); // неблокирующий | a1ba
            if (ret >= RCV_BUF_1432) {
#ifdef YAV_DEBUG_LOG  // логирование приёма 1432Б только при включённом флаге
                if (time_after(jiffies, last_log_1432 + 5 * HZ)) {
                    pr_info("yav: rcvd full 1432B from 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                        yals_to_yav_buf[0], yals_to_yav_buf[1], yals_to_yav_buf[2], yals_to_yav_buf[3]);
                    last_log_1432 = jiffies;
                }
#endif
                atomic_set(&yals_to_yav_ready_atomic, 1);
                wake_up_interruptible(&yals_to_yav_wq);
                atomic_dec(&awaiting_1432);

                // === ИМПУЛЬС НА A25 ПОСЛЕ ПРИЁМА 1432 БАЙТ ===
                gpio_pulse(PIN_A25_BIT);
            }
        }

        // Отдаём CPU если нечего обрабатывать — не блокирует приём пакетов
        if (atomic_read(&awaiting_1432) == 0) {
            schedule(); // добровольная отдача процессора, пробуждение по прерыванию сети | a1bf
        }
    }

out:
    if (sock_100) { kernel_sock_shutdown(sock_100, SHUT_RDWR); sock_release(sock_100); sock_100 = NULL; }
    if (sock_200) { kernel_sock_shutdown(sock_200, SHUT_RDWR); sock_release(sock_200); sock_200 = NULL; }
    return 0;
}

// === Инициализация и выход ===

static int __init yav_init(void)
{
    int ret;

#ifdef YAV_DEBUG_LOG  // версия модуля выводится только при отладке | 4fd5
    pr_info("yav v%s\n", KERNEL_MODULE_VERSION);  // отладочный вывод версии | 4fd6
#endif

    // Инициализация GPIO
    ret = gpio_init_hw();
    if (ret < 0) {
        pr_err("yav: GPIO init failed\n");  // критическая ошибка всегда выводится | 4fd7
        return ret;
    }
    gpio_setup_pins();

    // Выделение devt
    if (alloc_chrdev_region(&yav_devt, 0, 1, DEV_NAME) < 0) {
        pr_err("alloc_chrdev_region failed\n");  // критическая ошибка всегда выводится | 4fd8
        gpio_exit_hw();
        return -ENOMEM;
    }
#ifdef YAV_DEBUG_LOG  // лог выделения региона только при отладке | 4fd9
    pr_info("yav: chrdev region allocated, major=%d\n", MAJOR(yav_devt));  // отладочный вывод major | 4fda
#endif

    // Инициализация cdev
    cdev_init(&yav_cdev, &yav_fops);
    yav_cdev.owner = THIS_MODULE;
    if (cdev_add(&yav_cdev, yav_devt, 1) < 0) {
        pr_err("cdev_add failed\n");  // критическая ошибка всегда выводится | 4fdb
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return -ENOMEM;
    }
#ifdef YAV_DEBUG_LOG  // лог добавления cdev только при отладке | 4fdc
    pr_info("yav: cdev added\n");  // отладочный вывод | 4fdd
#endif

    // Создание класса
    yav_class = class_create(THIS_MODULE, DEV_CLASS_NAME);
    if (IS_ERR(yav_class)) {
        pr_err("class_create failed\n");  // критическая ошибка всегда выводится | 4fde
        cdev_del(&yav_cdev);
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return PTR_ERR(yav_class);
    }

    // Создание устройства
    yav_device = device_create(yav_class, NULL, yav_devt, NULL, DEV_NAME);
    if (IS_ERR(yav_device)) {
        pr_err("device_create failed\n");  // критическая ошибка всегда выводится | 4fdf
        class_destroy(yav_class);
        cdev_del(&yav_cdev);
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return PTR_ERR(yav_device);
    }
#ifdef YAV_DEBUG_LOG  // лог создания устройства только при отладке | 4fe0
    pr_info("yav: device /dev/%s created\n", DEV_NAME);  // отладочный вывод имени устройства | 4fe1
#endif

    kthread = kthread_run(net_thread, NULL, "yav_thread");
    return 0;
}

static void __exit yav_exit(void)
{
    if (kthread) kthread_stop(kthread);

    if (yav_device) device_destroy(yav_class, yav_devt);
    if (yav_class) class_destroy(yav_class);
    cdev_del(&yav_cdev);
    unregister_chrdev_region(yav_devt, 1);

    gpio_exit_hw();

#ifdef YAV_DEBUG_LOG  // лог выгрузки модуля только при отладке | 4fe2
    pr_info("yav unloaded\n");  // отладочный вывод | 4fe3
#endif
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");