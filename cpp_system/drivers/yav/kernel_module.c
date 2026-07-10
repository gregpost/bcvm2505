// file: kernel_module.c
// yav: 240->100B->yavnr, auto->80B->230, 230->1432B->yavlr

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/net.h>        // kernel_recvmsg, kernel_sendmsg, kernel_sock_shutdown
#include <linux/in.h>         // struct sockaddr_in, INADDR_ANY
#include <linux/fs.h>         // struct file_operations, register_chrdev, unregister_chrdev
#include <linux/mm.h>         // remap_pfn_range, PAGE_SHIFT
#include <linux/slab.h>       // kmalloc, kfree
#include <linux/atomic.h>     // atomic_t, ATOMIC_INIT, atomic_read, atomic_set
#include <linux/kthread.h>    // kthread_run, kthread_stop, kthread_should_stop

#define KERNEL_MODULE_VERSION "4.0.3"
#define DEVICE_NAME "yavshm" // Единое устройство shared memory
#define SHM_SIZE 4096        // Общий размер: 100B + 80B + 1432B + флаги
#define SHM_OFF_100B 0       // Смещение буфера 100B
#define SHM_OFF_80B 128      // Смещение буфера 80B (выравнивание)
#define SHM_OFF_1432B 256    // Смещение буфера 1432B
#define SHM_OFF_FLAGS 1792   // Смещение atomic-флагов
#define FLAG_100_RDY 0       // Ядро выставило: 100B готовы
#define FLAG_100_DONE 4      // Userspace сбросил: 100B обработаны
#define FLAG_80_RDY 8        // Userspace выставил: 80B готовы
#define FLAG_80_DONE 12      // Ядро сбросило: 80B отправлены
#define FLAG_1432_RDY 16     // Ядро выставило: 1432B готовы
#define FLAG_1432_DONE 20    // Userspace сбросил: 1432B обработаны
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
static char *shm_buf = NULL; // Указатель на shared memory
static atomic_t awaiting_1432 = ATOMIC_INIT(0); // Счётчик ожидаемых ответов 1432B от 230

// Единый mmap для устройства
static int yav_mmap(struct file *f, struct vm_area_struct *vma)
{
    // Используем page-based mapping вместо virt_to_phys для kmalloc-памяти
    struct page *page = virt_to_page(shm_buf);
    return remap_pfn_range(vma, vma->vm_start, page_to_pfn(page),
                           vma->vm_end - vma->vm_start, vma->vm_page_prot);
}

static struct file_operations yav_fops = {
    .owner = THIS_MODULE,
    .mmap = yav_mmap,
};

static int net_thread(void *data)
{
    struct sockaddr_in addr_100, addr_200_src, addr_230;
    struct kvec iov;
    struct msghdr msg;
    int ret;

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

    pr_info("yav: net_thread started, waiting for packets\n");
    while (!kthread_should_stop()) {
        char rcv_100_buf[RCV_BUF_100]; // Временный буфер для приёма 100B
        // Приём 100 байт от 240 (неблокирующий)
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = rcv_100_buf;
        iov.iov_len = RCV_BUF_100;
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, MSG_DONTWAIT);
        if (ret >= RCV_BUF_100) {
            pr_info("yav: rcvd 100B from 240\n");
            // Копируем 100B в shm и выставляем флаг готовности
            memcpy(shm_buf + SHM_OFF_100B, rcv_100_buf, RCV_BUF_100);
            *(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_100_RDY) = 1;

            // Ждём пока userspace подготовит 80B (выставит FLAG_80_RDY)
            while (!*(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_80_RDY)) {
                if (kthread_should_stop()) goto out;
            }
            *(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_80_RDY) = 0; // Сбрасываем флаг готовности

            // Отправляем 80 байт на 230
            memset(&addr_230, 0, sizeof(addr_230));
            addr_230.sin_family = AF_INET;
            addr_230.sin_port = htons(PORT_101);
            addr_230.sin_addr.s_addr = HOST_230_IP;
            memset(&msg, 0, sizeof(msg));
            msg.msg_name = &addr_230;
            msg.msg_namelen = sizeof(addr_230);
            iov.iov_base = shm_buf + SHM_OFF_80B;
            iov.iov_len = SND_BUF_80;
            kernel_sendmsg(sock_200, &msg, &iov, 1, SND_BUF_80);
            pr_info("yav: sent 80B to 230\n");
            *(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_80_DONE) = 1; // Сигнал: 80B отправлены
            atomic_inc(&awaiting_1432);
        }

        // Приём 1432 байт от 230 (неблокирующий), пока есть ожидаемые ответы
        if (atomic_read(&awaiting_1432) > 0) {
            char rcv_1432_buf[RCV_BUF_1432]; // Временный буфер для приёма 1432B
            memset(&msg, 0, sizeof(msg));
            iov.iov_base = rcv_1432_buf;
            iov.iov_len = RCV_BUF_1432;
            ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_1432, MSG_DONTWAIT);
            if (ret >= RCV_BUF_1432) {
                pr_info("yav: rcvd 1432B from 230\n");
                // Копируем 1432B в shm и выставляем флаг готовности
                memcpy(shm_buf + SHM_OFF_1432B, rcv_1432_buf, RCV_BUF_1432);
                *(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_1432_RDY) = 1;

                // Ждём пока userspace обработает (сбросит FLAG_1432_RDY)
                while (*(int *)(shm_buf + SHM_OFF_FLAGS + FLAG_1432_RDY)) {
                    if (kthread_should_stop()) goto out;
                }
                atomic_dec(&awaiting_1432);
            }
        }
        // Уступаем процессор, чтобы не грузить ядро в холостую
        if (ret < 0) schedule();
    }

out:
    if (sock_100) { kernel_sock_shutdown(sock_100, SHUT_RDWR); sock_release(sock_100); sock_100 = NULL; }
    if (sock_200) { kernel_sock_shutdown(sock_200, SHUT_RDWR); sock_release(sock_200); sock_200 = NULL; }
    return 0;
}

static int __init yav_init(void)
{
    pr_info("yav v%s\n", KERNEL_MODULE_VERSION);
    shm_buf = kmalloc(SHM_SIZE, GFP_KERNEL); // Выделяем shared memory
    if (!shm_buf) return -ENOMEM;
    memset(shm_buf, 0, SHM_SIZE); // Обнуляем буфер и флаги
    register_chrdev(0, DEVICE_NAME, &yav_fops); // Регистрируем одно устройство
    pr_info("yav: device registered\n");
    kthread = kthread_run(net_thread, NULL, "yav_thread");
    if (IS_ERR(kthread)) {
        pr_err("yav: kthread_run failed\n");
        unregister_chrdev(0, DEVICE_NAME);
        kfree(shm_buf);
        return PTR_ERR(kthread);
    }
    pr_info("yav: thread started\n");
    return 0;
}

static void __exit yav_exit(void)
{
    if (kthread) kthread_stop(kthread);
    unregister_chrdev(0, DEVICE_NAME);
    if (shm_buf) { kfree(shm_buf); shm_buf = NULL; }
    pr_info("yav unloaded\n");
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");