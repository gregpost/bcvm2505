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

#define KERNEL_MODULE_VERSION "2.8.0-zeroinit"  // a1b5 — инициализация 80B буфера нулями при старте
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
static DECLARE_WAIT_QUEUE_HEAD(yanp_to_yav_wq);  // ожидание приёма 100B от 240 | file-kernel_module-32
static DECLARE_WAIT_QUEUE_HEAD(yals_to_yav_wq);  // ожидание приёма 1432B от 230 | file-kernel_module-33
static atomic_t yals_to_yav_ready_atomic = ATOMIC_INIT(0); // флаг готовности 1432B для userspace | file-kernel_module-01
static atomic_t pkt_100_id = ATOMIC_INIT(-1);               // ID последнего принятого 100B пакета | file-kernel_module-02
static int pkt_100_count = 0;                               // счётчик для периодического лога | file-kernel_module-03

#include "yav_ioctl.h"

// === GPIO функции ===

static int gpio_init_hw(void)
{
    gpio_base = ioremap(GPIO_BASE_ADDR, GPIO_BLOCK_SIZE);
    if (!gpio_base) {
        pr_err("yav: ioremap GPIO failed\n");
        return -ENOMEM;
    }
    pr_info("yav: GPIO mapped at 0x%08X\n", GPIO_BASE_ADDR);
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

    pr_info("yav: GPIO A%d, A%d configured as output\n", PIN_A23_BIT, PIN_A25_BIT);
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
        pr_info("yav: ioctl READ_100 called\n");
        if (copy_to_user((void __user *)arg, yanp_to_yav_buf, RCV_BUF_100)) {
            pr_err("yav: ioctl READ_100 copy_to_user failed\n");
            return -EFAULT;
        }
        atomic_set(&pkt_100_id, -1);
        pr_info("yav: ioctl READ_100 done, [0]=%02x\n", yanp_to_yav_buf[0]);
        break;
    case YAV_IOCTL_WRITE_80:
        pr_info("yav: ioctl WRITE_80 called\n");                    // логирование вызова ioctl | file-kernel_module-34
        if (copy_from_user(yav_to_yals_buf, (void __user *)arg, SND_BUF_80)) { // копирование 80B из userspace | file-kernel_module-35
            pr_err("yav: ioctl WRITE_80 copy_from_user failed\n");  // ошибка копирования | file-kernel_module-36
            return -EFAULT;                                         // возврат ошибки | file-kernel_module-37
        }
        pr_info("yav: ioctl WRITE_80 done, [0]=%02x\n", yav_to_yals_buf[0]); // успешное завершение | file-kernel_module-38
        break;
    case YAV_IOCTL_READ_1432:
        pr_info("yav: ioctl READ_1432 called\n");
        if (copy_to_user((void __user *)arg, yals_to_yav_buf, RCV_BUF_1432)) {
            pr_err("yav: ioctl READ_1432 copy_to_user failed\n");
            return -EFAULT;
        }
        atomic_set(&yals_to_yav_ready_atomic, 0);
        pr_info("yav: ioctl READ_1432 done, [0]=%02x\n", yals_to_yav_buf[0]);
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
        // Приём 100 байт от 240 (неблокирующий) | file-kernel_module-04
        memset(&msg, 0, sizeof(msg));                               // очистка заголовка сообщения | file-kernel_module-05
        iov.iov_base = yanp_to_yav_buf;                             // буфер для приёма 100B | file-kernel_module-06
        iov.iov_len = RCV_BUF_100;                                  // размер буфера 100 байт | file-kernel_module-07
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, MSG_DONTWAIT); // неблокирующий приём | file-kernel_module-08
        if (ret >= RCV_BUF_100) {                                   // если принят полный пакет 100B | file-kernel_module-09
            int id = yanp_to_yav_buf[0] | (yanp_to_yav_buf[1] << 8) | // сбор ID из первых 4 байт | file-kernel_module-0A
                     (yanp_to_yav_buf[2] << 16) | (yanp_to_yav_buf[3] << 24); // little-endian порядок | file-kernel_module-0B
            pkt_100_count++;                                        // инкремент счётчика пакетов | file-kernel_module-0C
            if (pkt_100_count >= 500) {                             // логирование каждые 500 пакетов | file-kernel_module-0D
                pr_info("yav: rcvd 100B from 240, id=%d, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n", // лог приёма | file-kernel_module-0E
                    id, yanp_to_yav_buf[0], yanp_to_yav_buf[1], yanp_to_yav_buf[2], yanp_to_yav_buf[3]); // содержимое буфера | file-kernel_module-0F
                pkt_100_count = 0;                                  // сброс счётчика | file-kernel_module-10
            }
            atomic_set(&pkt_100_id, id);                            // сохранение ID для userspace | file-kernel_module-11
            wake_up_interruptible(&yanp_to_yav_wq);                 // пробуждение ожидающих readers | file-kernel_module-12

            // Отправка 80 байт на 230 немедленно | file-kernel_module-13
            memset(&addr_230, 0, sizeof(addr_230));                 // очистка адреса назначения | file-kernel_module-14
            addr_230.sin_family = AF_INET;                          // IPv4 | file-kernel_module-15
            addr_230.sin_port = htons(PORT_101);                    // порт 101 для хоста 230 | file-kernel_module-16
            addr_230.sin_addr.s_addr = HOST_230_IP;                 // IP-адрес хоста 230 | file-kernel_module-17
            memset(&msg, 0, sizeof(msg));                           // очистка заголовка для отправки | file-kernel_module-18
            msg.msg_name = &addr_230;                               // адрес получателя | file-kernel_module-19
            msg.msg_namelen = sizeof(addr_230);                     // длина адресной структуры | file-kernel_module-1A
            iov.iov_base = yav_to_yals_buf;                         // буфер с 80 байтами для отправки | file-kernel_module-1B
            iov.iov_len = SND_BUF_80;                               // размер отправляемых данных | file-kernel_module-1C
            kernel_sendmsg(sock_200, &msg, &iov, 1, SND_BUF_80);   // немедленная отправка 80B на 230 | file-kernel_module-1D

            // === ИМПУЛЬС НА A23 ПОСЛЕ ОТПРАВКИ 80 БАЙТ === | file-kernel_module-1E
            gpio_pulse(PIN_A23_BIT);                                // генерация импульса на A23 | file-kernel_module-1F

            if (time_after(jiffies, last_log_80 + 5 * HZ)) {       // логирование не чаще раза в 5 сек | file-kernel_module-20
                pr_info("yav: sent 80B to 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n", // лог отправки | file-kernel_module-21
                    yav_to_yals_buf[0], yav_to_yals_buf[1], yav_to_yals_buf[2], yav_to_yals_buf[3]); // содержимое | file-kernel_module-22
                last_log_80 = jiffies;                              // обновление времени последнего лога | file-kernel_module-23
            }
        }

        // Приём 1432 байт от 230 (неблокирующий, без ожидания флага) | file-kernel_module-24
        memset(&msg, 0, sizeof(msg));                               // очистка заголовка для приёма | file-kernel_module-25
        iov.iov_base = yals_to_yav_buf;                             // буфер для 1432B | file-kernel_module-26
        iov.iov_len = RCV_BUF_1432;                                 // размер буфера 1432 байта | file-kernel_module-27
        ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_1432, MSG_DONTWAIT); // приём без блокировки | file-kernel_module-28
        if (ret >= RCV_BUF_1432) {                                  // если получен полный пакет | file-kernel_module-29
            if (time_after(jiffies, last_log_1432 + 5 * HZ)) {     // логирование раз в 5 секунд | file-kernel_module-2A
                pr_info("yav: rcvd full 1432B from 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n", // лог приёма | file-kernel_module-2B
                    yals_to_yav_buf[0], yals_to_yav_buf[1], yals_to_yav_buf[2], yals_to_yav_buf[3]); // содержимое | file-kernel_module-2C
                last_log_1432 = jiffies;                            // обновление времени лога | file-kernel_module-2D
            }
            atomic_set(&yals_to_yav_ready_atomic, 1);               // флаг: данные готовы для userspace | file-kernel_module-2E
            wake_up_interruptible(&yals_to_yav_wq);                 // пробуждение readers | file-kernel_module-2F

            // === ИМПУЛЬС НА A25 ПОСЛЕ ПРИЁМА 1432 БАЙТ === | file-kernel_module-30
            gpio_pulse(PIN_A25_BIT);                                // генерация импульса на A25 | file-kernel_module-31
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

    pr_info("yav v%s\n", KERNEL_MODULE_VERSION);

    // Инициализация буфера 80B нулями, чтобы отправка работала без userspace | file-kernel_module-39
    memset(yav_to_yals_buf, 0, SND_BUF_80);                         // заполнение нулями всего буфера 80B | file-kernel_module-3A

    // Инициализация GPIO
    ret = gpio_init_hw();
    if (ret < 0) {
        pr_err("yav: GPIO init failed\n");
        return ret;
    }
    gpio_setup_pins();

    // Выделение devt
    if (alloc_chrdev_region(&yav_devt, 0, 1, DEV_NAME) < 0) {
        pr_err("alloc_chrdev_region failed\n");
        gpio_exit_hw();
        return -ENOMEM;
    }
    pr_info("yav: chrdev region allocated, major=%d\n", MAJOR(yav_devt));

    // Инициализация cdev
    cdev_init(&yav_cdev, &yav_fops);
    yav_cdev.owner = THIS_MODULE;
    if (cdev_add(&yav_cdev, yav_devt, 1) < 0) {
        pr_err("cdev_add failed\n");
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return -ENOMEM;
    }
    pr_info("yav: cdev added\n");

    // Создание класса
    yav_class = class_create(THIS_MODULE, DEV_CLASS_NAME);
    if (IS_ERR(yav_class)) {
        pr_err("class_create failed\n");
        cdev_del(&yav_cdev);
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return PTR_ERR(yav_class);
    }

    // Создание устройства
    yav_device = device_create(yav_class, NULL, yav_devt, NULL, DEV_NAME);
    if (IS_ERR(yav_device)) {
        pr_err("device_create failed\n");
        class_destroy(yav_class);
        cdev_del(&yav_cdev);
        unregister_chrdev_region(yav_devt, 1);
        gpio_exit_hw();
        return PTR_ERR(yav_device);
    }
    pr_info("yav: device /dev/%s created\n", DEV_NAME);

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

    pr_info("yav unloaded\n");
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");