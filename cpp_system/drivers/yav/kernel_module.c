// file: kernel_module.c
// yav: 240->100B->yavnr, auto->80B->230, 230->1432B->yavlr

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/net.h>        // kernel_recvmsg, kernel_sendmsg, kernel_sock_shutdown
#include <linux/in.h>         // struct sockaddr_in, INADDR_ANY
#include <linux/cdev.h>       // cdev_init, cdev_add, cdev_del, struct cdev
#include <linux/device.h>     // class_create, device_create, class_destroy, device_destroy
#include <linux/fs.h>         // struct file_operations, nonseekable_open
#include <linux/uaccess.h>    // copy_to_user, copy_from_user
#include <linux/wait.h>       // DECLARE_WAIT_QUEUE_HEAD, wait_event_interruptible, wake_up_interruptible
#include <linux/atomic.h>     // atomic_t, ATOMIC_INIT, atomic_read, atomic_set
#include <linux/kthread.h>    // kthread_run, kthread_stop, kthread_should_stop
#include <linux/jiffies.h>    // jiffies, time_after, HZ
#include <linux/string.h>     // memset
// <DEL> linux/ioctl.h заменён на sys/ioctl.h в yav_ioctl.h для совместимости с userspace </DEL>

#define KERNEL_MODULE_VERSION "2.4.3-stable"  // a1b2 — sys/ioctl.h в yav_ioctl.h для userspace-совместимости
#define DEV_NAME "yav"                  // имя устройства /dev/yav
#define DEV_CLASS_NAME "yav_class"      // имя класса устройств
#define HOST_240_IP 0xF011A8C0        // 192.168.17.240
#define HOST_230_IP 0xE611A8C0        // 192.168.17.230
#define PORT_100 100
#define PORT_101 101
#define PORT_200 200
#define RCV_BUF_100 100
#define SND_BUF_80 80
#define RCV_BUF_1432 1432

static struct socket *sock_100 = NULL;
static struct socket *sock_200 = NULL;
static struct task_struct *kthread = NULL;
static char yanp_to_yav_buf[RCV_BUF_100];
static char yav_to_yals_buf[SND_BUF_80];
static char yals_to_yav_buf[RCV_BUF_1432];
static struct class *yav_class = NULL;          // класс устройства yav
static struct device *yav_device = NULL;        // устройство /dev/yav
static dev_t yav_devt;                          // старший+младший номер устройства
static struct cdev yav_cdev;                    // структура символьного устройства
static DECLARE_WAIT_QUEUE_HEAD(yanp_to_yav_wq);
static DECLARE_WAIT_QUEUE_HEAD(yav_to_yals_wq);
static DECLARE_WAIT_QUEUE_HEAD(yals_to_yav_wq);
static atomic_t yav_to_yals_ready_atomic = ATOMIC_INIT(0);
static atomic_t yals_to_yav_ready_atomic = ATOMIC_INIT(0);
static atomic_t pkt_100_id = ATOMIC_INIT(-1);
static atomic_t awaiting_1432 = ATOMIC_INIT(0); // Счётчик ожидаемых ответов 1432B от 230
static int pkt_100_count = 0;                   // счётчик пакетов от 240 для логов раз в 5с

// ioctl-контракт: вынос макросов для userspace
#include "yav_ioctl.h"                                         // a1b2 — общие макросы _IOR/_IOW для каналов

// Единый ioctl: различает каналы по команде
static long yav_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
    switch (cmd) {
    case YAV_IOCTL_READ_100:                                   // d4e5 — канал 100B от 240
        // <DEBUG>                                                     // b001 — отладка входа в ioctl READ_100
        pr_info("yav: ioctl READ_100 called\n");                       // b002 — лог вызова
        // </DEBUG>                                                    // b003 — конец отладки
        if (copy_to_user((void __user *)arg, yanp_to_yav_buf, RCV_BUF_100)) { // e5f6 — копия в userspace
            // <DEBUG>                                                     // b002 — отладка ошибки копии READ_100
            pr_err("yav: ioctl READ_100 copy_to_user failed\n");           // b003 — лог ошибки copy_to_user
            // </DEBUG>                                                    // b004 — конец отладки
            return -EFAULT;                                    // f6g7 — ошибка доступа
        }
        atomic_set(&pkt_100_id, -1);                           // g7h8 — сброс флага готовности
        // <DEBUG>                                                     // b003 — отладка успеха READ_100
        pr_info("yav: ioctl READ_100 done, [0]=%02x\n",                // b004 — лог успешного чтения
                yanp_to_yav_buf[0]);                                   // b005 — первый байт буфера
        // </DEBUG>                                                    // b006 — конец отладки
        break;
    case YAV_IOCTL_WRITE_80:                                   // h8i9 — канал 80B на 230
        // <DEBUG>                                                     // c001 — отладка входа в ioctl WRITE_80
        pr_info("yav: ioctl WRITE_80 called\n");                       // c002 — лог вызова
        // </DEBUG>                                                    // c003 — конец отладки
        if (copy_from_user(yav_to_yals_buf, (void __user *)arg, SND_BUF_80)) { // i9j0 — копия из userspace
            // <DEBUG>                                                     // c002 — отладка ошибки копии WRITE_80
            pr_err("yav: ioctl WRITE_80 copy_from_user failed\n");         // c003 — лог ошибки copy_from_user
            // </DEBUG>                                                    // c004 — конец отладки
            return -EFAULT;                                    // j0k1 — ошибка доступа
        }
        atomic_set(&yav_to_yals_ready_atomic, 1);              // k1l2 — флаг готовности
        wake_up_interruptible(&yav_to_yals_wq);                // l2m3 — пробуждение ожидающих
        // <DEBUG>                                                     // c003 — отладка успеха WRITE_80
        pr_info("yav: ioctl WRITE_80 done, [0]=%02x\n",                // c004 — лог успешной записи
                yav_to_yals_buf[0]);                                   // c005 — первый байт буфера
        // </DEBUG>                                                    // c006 — конец отладки
        break;
    case YAV_IOCTL_READ_1432:                                  // m3n4 — канал 1432B от 230
        // <DEBUG>                                              // d001 — отладка входа в ioctl READ_1432
        pr_info("yav: ioctl READ_1432 called\n");               // d002 — лог вызова
        // </DEBUG>                                             // d003 — конец отладки
        if (copy_to_user((void __user *)arg, yals_to_yav_buf, RCV_BUF_1432)) { // n4o5 — копия в userspace
            // <DEBUG>                                          // d004 — отладка ошибки копии READ_1432
            pr_err("yav: ioctl READ_1432 copy_to_user failed\n"); // d005 — лог ошибки
            // </DEBUG>                                         // d006 — конец отладки
            return -EFAULT;                                    // o5p6 — ошибка доступа
        }
        atomic_set(&yals_to_yav_ready_atomic, 0);              // p6q7 — сброс флага готовности
        // <DEBUG>                                              // d007 — отладка успеха READ_1432
        pr_info("yav: ioctl READ_1432 done, [0]=%02x\n",        // d008 — лог успешного чтения
                yals_to_yav_buf[0]);                            // d009 — первый байт буфера
        // </DEBUG>                                             // d00a — конец отладки
        break;
    default:                                                   // q7r8 — неизвестная команда
        // <DEBUG>                                              // e001 — отладка неизвестной ioctl-команды
        pr_err("yav: ioctl unknown cmd=%u\n", cmd);             // e002 — лог неизвестной команды
        // </DEBUG>                                             // e003 — конец отладки
        return -ENOTTY;                                        // r8s9 — «не ioctl»
    }
    return 0;                                                  // s9t0 — успех
}

// procfs file_operations для трёх файлов
// Единые file_operations: ioctl различает каналы по команде
static const struct file_operations yav_fops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = yav_ioctl,                               // a1b2 — единый ioctl для всех трёх каналов
};

static int net_thread(void *data)
{
    struct sockaddr_in addr_100, addr_200_src, addr_230;
    struct kvec iov;
    struct msghdr msg;
    unsigned long last_log_100, last_log_80, last_log_1432; // метки логов
    int ret;

    last_log_80 = 0;                          // метка последнего лога отправки 80B
    last_log_1432 = 0;                        // метка последнего лога приёма 1432B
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
            pkt_100_count++; // инкремент счётчика пакетов от 240
            if (pkt_100_count >= 500) { // 500 пакетов * 10мс = 5 секунд
                pr_info("yav: rcvd 100B from 240, id=%d, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                    id, yanp_to_yav_buf[0], yanp_to_yav_buf[1], yanp_to_yav_buf[2], yanp_to_yav_buf[3]);
                pkt_100_count = 0; // сброс счётчика
            }
            atomic_set(&pkt_100_id, id);
            wake_up_interruptible(&yanp_to_yav_wq);

            // Сразу отправляем 80 байт на 230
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
            if (time_after(jiffies, last_log_80 + 5 * HZ)) { // лог раз в 5 секунд
                pr_info("yav: sent 80B to 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                    yav_to_yals_buf[0], yav_to_yals_buf[1], yav_to_yals_buf[2], yav_to_yals_buf[3]);
                last_log_80 = jiffies;
            }
            atomic_inc(&awaiting_1432); // Увеличили счётчик ожидаемых ответов
        }

        // Приём 1432 байт от 230 (неблокирующий), пока есть ожидаемые ответы
        if (atomic_read(&awaiting_1432) > 0) {
            memset(&msg, 0, sizeof(msg));
            iov.iov_base = yals_to_yav_buf;
            iov.iov_len = RCV_BUF_1432;
            ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_1432, MSG_DONTWAIT);
            if (ret >= RCV_BUF_1432) {
                if (time_after(jiffies, last_log_1432 + 5 * HZ)) { // лог раз в 5 секунд
                    pr_info("yav: rcvd full 1432B from 230, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                        yals_to_yav_buf[0], yals_to_yav_buf[1], yals_to_yav_buf[2], yals_to_yav_buf[3]);
                    last_log_1432 = jiffies;
                }
                atomic_set(&yals_to_yav_ready_atomic, 1);
                wake_up_interruptible(&yals_to_yav_wq);
                atomic_dec(&awaiting_1432);
            }
        }
    }

out:
    if (sock_100) { kernel_sock_shutdown(sock_100, SHUT_RDWR); sock_release(sock_100); sock_100 = NULL; }
    if (sock_200) { kernel_sock_shutdown(sock_200, SHUT_RDWR); sock_release(sock_200); sock_200 = NULL; }
    return 0;
}

static int __init yav_init(void)
{
    pr_info("yav v%s\n", KERNEL_MODULE_VERSION);
    // Выделение одного minor под /dev/yav
    // <DEBUG>                                                   // f001 — отладка alloc_chrdev_region
    pr_info("yav: allocating chrdev region...\n");               // f002 — лог перед выделением
    // </DEBUG>                                                  // f003 — конец отладки
    if (alloc_chrdev_region(&yav_devt, 0, 1, DEV_NAME) < 0) {  // a1b2 — динамическое выделение devt
        pr_err("alloc_chrdev_region failed\n");                 // b2c3 — ошибка выделения
        return -ENOMEM;                                         // c3d4 — выход без очистки
    }
    // <DEBUG>                                                   // f004 — отладка успеха alloc_chrdev_region
    pr_info("yav: chrdev region allocated, major=%d\n",          // f005 — лог старшего номера
            MAJOR(yav_devt));                                    // f006 — макрос MAJOR
    // </DEBUG>                                                  // f007 — конец отладки

    // Инициализация cdev с общими file_operations
    // <DEBUG>                                                   // g001 — отладка cdev_init
    pr_info("yav: initializing cdev...\n");                      // g002 — лог перед cdev_init
    // </DEBUG>                                                  // g003 — конец отладки
    cdev_init(&yav_cdev, &yav_fops);                            // d4e5 — привязка fops к cdev
    yav_cdev.owner = THIS_MODULE;                               // e5f6 — владелец модуля
    // <DEBUG>                                                   // g004 — отладка успеха cdev_init
    pr_info("yav: cdev initialized\n");                          // g005 — лог успеха
    // </DEBUG>                                                  // g006 — конец отладки

    // <DEBUG>                                                   // h001 — отладка cdev_add
    pr_info("yav: adding cdev to kernel...\n");                  // h002 — лог перед cdev_add
    // </DEBUG>                                                  // h003 — конец отладки
    if (cdev_add(&yav_cdev, yav_devt, 1) < 0) {                // f6g7 — регистрация cdev в ядре
        pr_err("cdev_add failed\n");                            // g7h8 — ошибка добавления
        unregister_chrdev_region(yav_devt, 1);                  // h8i9 — откат devt
        return -ENOMEM;                                         // i9j0 — выход с ошибкой
    }
    // <DEBUG>                                                   // h004 — отладка успеха cdev_add
    pr_info("yav: cdev added to kernel\n");                      // h005 — лог успеха
    // </DEBUG>                                                  // h006 — конец отладки

    // Создание класса и устройства в /dev
    // <DEBUG>                                                   // i001 — отладка class_create
    pr_info("yav: creating device class...\n");                  // i002 — лог перед class_create
    // </DEBUG>                                                  // i003 — конец отладки
    yav_class = class_create(THIS_MODULE, DEV_CLASS_NAME);      // j0k1 — класс /sys/class/yav_class
    if (IS_ERR(yav_class)) {                                    // k1l2 — проверка ошибки
        pr_err("class_create failed\n");                        // l2m3 — лог ошибки
        cdev_del(&yav_cdev);                                    // m3n4 — откат cdev
        unregister_chrdev_region(yav_devt, 1);                  // n4o5 — откат devt
        return PTR_ERR(yav_class);                              // o5p6 — возврат кода ошибки
    }
    // <DEBUG>                                                   // i004 — отладка успеха class_create
    pr_info("yav: device class created\n");                      // i005 — лог успеха
    // </DEBUG>                                                  // i006 — конец отладки

    // <DEBUG>                                                   // j001 — отладка device_create
    pr_info("yav: creating device /dev/%s...\n", DEV_NAME);      // j002 — лог перед device_create
    // </DEBUG>                                                  // j003 — конец отладки
    yav_device = device_create(yav_class, NULL, yav_devt,       // p6q7 — создание /dev/yav
                               NULL, DEV_NAME);                 // q7r8 — имя устройства
    if (IS_ERR(yav_device)) {                                   // r8s9 — проверка ошибки
        pr_err("device_create failed\n");                       // s9t0 — лог ошибки
        class_destroy(yav_class);                               // t0u1 — откат класса
        cdev_del(&yav_cdev);                                    // u1v2 — откат cdev
        unregister_chrdev_region(yav_devt, 1);                  // v2w3 — откат devt
        return PTR_ERR(yav_device);                             // w3x4 — возврат кода ошибки
    }
    // <DEBUG>                                                   // j004 — отладка успеха device_create
    pr_info("yav: device /dev/%s created\n", DEV_NAME);          // j005 — лог успеха
    // </DEBUG>                                                  // j006 — конец отладки
    kthread = kthread_run(net_thread, NULL, "yav_thread");
    return 0;
}

static void __exit yav_exit(void)
{
    if (kthread) kthread_stop(kthread);
    // <DEBUG>                                                   // k001 — отладка выгрузки
    pr_info("yav: unloading module...\n");                       // k002 — лог начала выгрузки
    // </DEBUG>                                                  // k003 — конец отладки
    if (yav_device) device_destroy(yav_class, yav_devt);       // a1b2 — удаление /dev/yav
    // <DEBUG>                                                   // k004 — отладка после device_destroy
    pr_info("yav: device destroyed\n");                          // k005 — лог успеха
    // </DEBUG>                                                  // k006 — конец отладки
    if (yav_class) class_destroy(yav_class);                   // b2c3 — удаление класса
    // <DEBUG>                                                   // k007 — отладка после class_destroy
    pr_info("yav: class destroyed\n");                           // k008 — лог успеха
    // </DEBUG>                                                  // k009 — конец отладки
    cdev_del(&yav_cdev);                                       // c3d4 — удаление cdev
    // <DEBUG>                                                   // k00a — отладка после cdev_del
    pr_info("yav: cdev deleted\n");                              // k00b — лог успеха
    // </DEBUG>                                                  // k00c — конец отладки
    unregister_chrdev_region(yav_devt, 1);                     // d4e5 — освобождение devt
    // <DEBUG>                                                   // k00d — отладка после unregister
    pr_info("yav: chrdev region unregistered\n");                // k00e — лог успеха
    // </DEBUG>                                                  // k00f — конец отладки
    pr_info("yav unloaded\n");
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");