// file: yanp_net.c
// Kernel module: receive 100B from 240, send 152B to 230, receive 8192B from 230

#include <linux/module.h>           // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>           // printk
#include <linux/net.h>              // socket, sockaddr_in, sock_create, kernel_sendmsg, kernel_recvmsg
#include <linux/in.h>               // struct sockaddr_in, INADDR_ANY, htons
#include <linux/fs.h>               // file_operations, register_chrdev, unregister_chrdev
#include <linux/uaccess.h>          // copy_to_user, copy_from_user
#include <linux/slab.h>             // kmalloc, kfree
#include <linux/wait.h>             // wait_queue_head_t, DECLARE_WAIT_QUEUE_HEAD, wake_up_interruptible, wait_event_interruptible
#include <linux/kthread.h>          // kthread_run, kthread_stop
#include <linux/delay.h>            // msleep

#define PROGRAM_VERSION "1.1.0"
#define DEVICE_NAME_YANP "yanp"
#define DEVICE_NAME_YAV "yav"
#define DEVICE_NAME_YALS "yals"
#define HOST_240_IP 0xF011A8C0        // 192.168.17.240 in network byte order
#define HOST_230_IP 0xE611A8C0        // 192.168.17.230 in network byte order
#define PORT_100 100
#define PORT_101 101
#define PORT_200 200
#define RCV_BUF_100 100
#define SND_BUF_152 152
#define RCV_BUF_8192 8192

static struct socket *sock_100 = NULL;
static struct socket *sock_200 = NULL;
static struct task_struct *kthread = NULL;
static char yanp_data[RCV_BUF_100];
static char yav_data[SND_BUF_152];
static char yals_data[RCV_BUF_8192];
static int yanp_ready = 0;
static int yav_ready = 0;
static int yals_ready = 0;
static DECLARE_WAIT_QUEUE_HEAD(yanp_wq);
static DECLARE_WAIT_QUEUE_HEAD(yav_wq);
static DECLARE_WAIT_QUEUE_HEAD(yals_wq);

static int yanp_open(struct inode *i, struct file *f) { return 0; }
static int yanp_release(struct inode *i, struct file *f) { return 0; }

static ssize_t yanp_read(struct file *f, char __user *buf, size_t len, loff_t *off) {
    if (wait_event_interruptible(yanp_wq, yanp_ready))
        return -ERESTARTSYS;
    if (len > RCV_BUF_100) len = RCV_BUF_100;
    if (copy_to_user(buf, yanp_data, len)) return -EFAULT;
    yanp_ready = 0;
    return len;
}

static ssize_t yav_write(struct file *f, const char __user *buf, size_t len, loff_t *off) {
    if (len > SND_BUF_152) len = SND_BUF_152;
    if (copy_from_user(yav_data, buf, len)) return -EFAULT;
    yav_ready = 1;
    wake_up_interruptible(&yav_wq);
    return len;
}

static ssize_t yals_read(struct file *f, char __user *buf, size_t len, loff_t *off) {
    if (wait_event_interruptible(yals_wq, yals_ready))
        return -ERESTARTSYS;
    if (len > RCV_BUF_8192) len = RCV_BUF_8192;
    if (copy_to_user(buf, yals_data, len)) return -EFAULT;
    yals_ready = 0;
    return len;
}

static struct file_operations yanp_fops = {
    .owner = THIS_MODULE,
    .open = yanp_open,
    .release = yanp_release,
    .read = yanp_read,
};

static struct file_operations yav_fops = {
    .owner = THIS_MODULE,
    .write = yav_write,
};

static struct file_operations yals_fops = {
    .owner = THIS_MODULE,
    .read = yals_read,
};

static int net_thread(void *data) {
    struct sockaddr_in addr_100, addr_200_src, addr_230;
    struct kvec iov;
    struct msghdr msg;
    int ret;

    // Create recv socket on port 100
    ret = sock_create(AF_INET, SOCK_DGRAM, IPPROTO_UDP, &sock_100);
    if (ret < 0) { printk(KERN_ERR "sock_create 100 failed\n"); return ret; }

    memset(&addr_100, 0, sizeof(addr_100));
    addr_100.sin_family = AF_INET;
    addr_100.sin_port = htons(PORT_100);
    addr_100.sin_addr.s_addr = INADDR_ANY;
    ret = sock_100->ops->bind(sock_100, (struct sockaddr *)&addr_100, sizeof(addr_100));
    if (ret < 0) { printk(KERN_ERR "bind 100 failed\n"); goto out; }

    // Create send socket bound to port 200
    ret = sock_create(AF_INET, SOCK_DGRAM, IPPROTO_UDP, &sock_200);
    if (ret < 0) { printk(KERN_ERR "sock_create 200 failed\n"); goto out; }

    memset(&addr_200_src, 0, sizeof(addr_200_src));
    addr_200_src.sin_family = AF_INET;
    addr_200_src.sin_port = htons(PORT_200);
    addr_200_src.sin_addr.s_addr = INADDR_ANY;
    ret = sock_200->ops->bind(sock_200, (struct sockaddr *)&addr_200_src, sizeof(addr_200_src));
    if (ret < 0) { printk(KERN_ERR "bind 200 failed\n"); goto out; }

    while (!kthread_should_stop()) {
        // 1) Receive 100 bytes from host 240 on port 100
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = yanp_data;
        iov.iov_len = RCV_BUF_100;
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, 0);
        if (ret < RCV_BUF_100) { msleep(10); continue; }
        yanp_ready = 1;
        wake_up_interruptible(&yanp_wq);

        // Wait for yav data from userspace
        while (!yav_ready && !kthread_should_stop()) {
            wait_event_interruptible_timeout(yav_wq, yav_ready, HZ/10);
        }
        if (kthread_should_stop()) break;

        // 2) Send 152 bytes to host 230 from port 200 to port 101
        memset(&addr_230, 0, sizeof(addr_230));
        addr_230.sin_family = AF_INET;
        addr_230.sin_port = htons(PORT_101);
        addr_230.sin_addr.s_addr = HOST_230_IP;
        memset(&msg, 0, sizeof(msg));
        msg.msg_name = &addr_230;
        msg.msg_namelen = sizeof(addr_230);
        iov.iov_base = yav_data;
        iov.iov_len = SND_BUF_152;
        ret = kernel_sendmsg(sock_200, &msg, &iov, 1, SND_BUF_152);
        yav_ready = 0;

        // 3) Receive 8192 bytes from host 230 on port 200
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = yals_data;
        iov.iov_len = RCV_BUF_8192;
        ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_8192, 0);
        if (ret >= RCV_BUF_8192) {
            yals_ready = 1;
            wake_up_interruptible(&yals_wq);
        }
    }

out:
    if (sock_100) { sock_release(sock_100); sock_100 = NULL; }
    if (sock_200) { sock_release(sock_200); sock_200 = NULL; }
    return 0;
}

static int __init yanp_net_init(void) {
    printk(KERN_INFO "yanp_net v%s\n", PROGRAM_VERSION);
    register_chrdev(0, DEVICE_NAME_YANP, &yanp_fops);
    register_chrdev(0, DEVICE_NAME_YAV, &yav_fops);
    register_chrdev(0, DEVICE_NAME_YALS, &yals_fops);
    kthread = kthread_run(net_thread, NULL, "yanp_net_thread");
    return 0;
}

static void __exit yanp_net_exit(void) {
    if (kthread) kthread_stop(kthread);
    unregister_chrdev(0, DEVICE_NAME_YANP);
    unregister_chrdev(0, DEVICE_NAME_YAV);
    unregister_chrdev(0, DEVICE_NAME_YALS);
    printk(KERN_INFO "yanp_net unloaded\n");
}

module_init(yanp_net_init);
module_exit(yanp_net_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");