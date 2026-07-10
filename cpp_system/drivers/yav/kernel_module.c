// file: kernel_module.c
// yav: 240->100B->yavnr, auto->80B->230, 230->1432B->yavlr

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/net.h>        // kernel_recvmsg, kernel_sendmsg, kernel_sock_shutdown
#include <linux/in.h>         // struct sockaddr_in, INADDR_ANY
#include <linux/fs.h>         // struct file_operations, register_chrdev, unregister_chrdev, nonseekable_open
#include <linux/uaccess.h>    // copy_to_user, copy_from_user
#include <linux/poll.h>       // poll_table, poll_wait, EPOLLIN, EPOLLOUT
#include <linux/wait.h>       // DECLARE_WAIT_QUEUE_HEAD, wait_event_interruptible, wake_up_interruptible
#include <linux/atomic.h>     // atomic_t, ATOMIC_INIT, atomic_read, atomic_set
#include <linux/kthread.h>    // kthread_run, kthread_stop, kthread_should_stop
#include <linux/jiffies.h>    // jiffies, time_after, HZ

#define KERNEL_MODULE_VERSION "2.1.6"
#define DEVICE_NAME_YANP_TO_YAV "yavnr"
#define DEVICE_NAME_YAV_TO_YALS "yavlw"
#define DEVICE_NAME_YALS_TO_YAV "yavlr"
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
static DECLARE_WAIT_QUEUE_HEAD(yanp_to_yav_wq);
static DECLARE_WAIT_QUEUE_HEAD(yav_to_yals_wq);
static DECLARE_WAIT_QUEUE_HEAD(yals_to_yav_wq);
static atomic_t yav_to_yals_ready_atomic = ATOMIC_INIT(0);
static atomic_t yals_to_yav_ready_atomic = ATOMIC_INIT(0);
static atomic_t pkt_100_id = ATOMIC_INIT(-1);
static atomic_t awaiting_1432 = ATOMIC_INIT(0); // Счётчик ожидаемых ответов 1432B от 230

static int yanp_to_yav_open(struct inode *i, struct file *f) { return nonseekable_open(i, f); }
static int yanp_to_yav_release(struct inode *i, struct file *f) { return 0; }

static unsigned int yanp_to_yav_poll(struct file *f, poll_table *wait)
{
    poll_wait(f, &yanp_to_yav_wq, wait);
    return atomic_read(&pkt_100_id) >= 0 ? POLLIN | POLLRDNORM : 0;
}

static ssize_t yanp_to_yav_read(struct file *f, char __user *buf, size_t len, loff_t *off)
{
    if (len > RCV_BUF_100) len = RCV_BUF_100;
    pr_info("yav: user read %zu bytes from yavnr, data[0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
        len, yanp_to_yav_buf[0], yanp_to_yav_buf[1], yanp_to_yav_buf[2], yanp_to_yav_buf[3]);
    if (copy_to_user(buf, yanp_to_yav_buf, len)) return -EFAULT;
    atomic_set(&pkt_100_id, -1);
    return len;
}

static int yav_to_yals_open(struct inode *i, struct file *f) { return nonseekable_open(i, f); }
static int yav_to_yals_release(struct inode *i, struct file *f) { return 0; }

static unsigned int yav_to_yals_poll(struct file *f, poll_table *wait)
{
    poll_wait(f, &yav_to_yals_wq, wait);
    return !atomic_read(&yav_to_yals_ready_atomic) ? POLLOUT | POLLWRNORM : 0;
}

static ssize_t yav_to_yals_write(struct file *f, const char __user *buf, size_t len, loff_t *off)
{
    if (len > SND_BUF_80) len = SND_BUF_80;
    if (copy_from_user(yav_to_yals_buf, buf, len)) return -EFAULT;
    pr_info("yav: user wrote %zu bytes to yavlw, data[0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
        len, yav_to_yals_buf[0], yav_to_yals_buf[1], yav_to_yals_buf[2], yav_to_yals_buf[3]);
    atomic_set(&yav_to_yals_ready_atomic, 1);
    wake_up_interruptible(&yav_to_yals_wq);
    return len;
}

static int yals_to_yav_open(struct inode *i, struct file *f) { return nonseekable_open(i, f); }
static int yals_to_yav_release(struct inode *i, struct file *f) { return 0; }

static unsigned int yals_to_yav_poll(struct file *f, poll_table *wait)
{
    poll_wait(f, &yals_to_yav_wq, wait);
    return atomic_read(&yals_to_yav_ready_atomic) ? POLLIN | POLLRDNORM : 0;
}

static ssize_t yals_to_yav_read(struct file *f, char __user *buf, size_t len, loff_t *off)
{
    if (len > RCV_BUF_1432) len = RCV_BUF_1432;
    pr_info("yav: user read %zu bytes from yavlr, data[0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
        len, yals_to_yav_buf[0], yals_to_yav_buf[1], yals_to_yav_buf[2], yals_to_yav_buf[3]);
    if (copy_to_user(buf, yals_to_yav_buf, len)) return -EFAULT;
    atomic_set(&yals_to_yav_ready_atomic, 0);
    return len;
}

static struct file_operations yanp_to_yav_fops = {
    .owner = THIS_MODULE,
    .open = yanp_to_yav_open,
    .release = yanp_to_yav_release,
    .read = yanp_to_yav_read,
    .poll = yanp_to_yav_poll,
};

static struct file_operations yav_to_yals_fops = {
    .owner = THIS_MODULE,
    .open = yav_to_yals_open,
    .release = yav_to_yals_release,
    .write = yav_to_yals_write,
    .poll = yav_to_yals_poll,
};

static struct file_operations yals_to_yav_fops = {
    .owner = THIS_MODULE,
    .open = yals_to_yav_open,
    .release = yals_to_yav_release,
    .read = yals_to_yav_read,
    .poll = yals_to_yav_poll,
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

    unsigned long last_log_100 = 0;           // метка последнего лога приёма 100B
    unsigned long last_log_80 = 0;            // метка последнего лога отправки 80B
    unsigned long last_log_1432 = 0;          // метка последнего лога приёма 1432B

    while (!kthread_should_stop()) {
        // Приём 100 байт от 240 (неблокирующий)
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = yanp_to_yav_buf;
        iov.iov_len = RCV_BUF_100;
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, MSG_DONTWAIT);
        if (ret >= RCV_BUF_100) {
            int id = yanp_to_yav_buf[0] | (yanp_to_yav_buf[1] << 8) |
                     (yanp_to_yav_buf[2] << 16) | (yanp_to_yav_buf[3] << 24);
            if (time_after(jiffies, last_log_100 + HZ)) { // лог раз в секунду
                pr_info("yav: rcvd 100B from 240, id=%d, [0]=%02x [1]=%02x [2]=%02x [3]=%02x\n",
                    id, yanp_to_yav_buf[0], yanp_to_yav_buf[1], yanp_to_yav_buf[2], yanp_to_yav_buf[3]);
                last_log_100 = jiffies;
            }
            atomic_set(&pkt_100_id, id);
            wake_up_interruptible(&yanp_to_yav_wq);

            // Ждём, пока пользователь запишет данные в yavlw
            wait_event_interruptible(yav_to_yals_wq, atomic_read(&yav_to_yals_ready_atomic));
            atomic_set(&yav_to_yals_ready_atomic, 0);

            // Отправляем 80 байт на 230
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
            if (time_after(jiffies, last_log_80 + HZ)) { // лог раз в секунду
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
                if (time_after(jiffies, last_log_1432 + HZ)) { // лог раз в секунду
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
    register_chrdev(0, DEVICE_NAME_YANP_TO_YAV, &yanp_to_yav_fops);
    register_chrdev(0, DEVICE_NAME_YAV_TO_YALS, &yav_to_yals_fops);
    register_chrdev(0, DEVICE_NAME_YALS_TO_YAV, &yals_to_yav_fops);
    kthread = kthread_run(net_thread, NULL, "yav_thread");
    return 0;
}

static void __exit yav_exit(void)
{
    if (kthread) kthread_stop(kthread);
    unregister_chrdev(0, DEVICE_NAME_YANP_TO_YAV);
    unregister_chrdev(0, DEVICE_NAME_YAV_TO_YALS);
    unregister_chrdev(0, DEVICE_NAME_YALS_TO_YAV);
    pr_info("yav unloaded\n");
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");