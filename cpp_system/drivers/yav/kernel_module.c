// file: kernel_module.c
// yav: 240->100B->yavnr, auto->80B->230, 230->1432B->yavlr

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/net.h>        // kernel_recvmsg, kernel_sendmsg, kernel_sock_shutdown
#include <linux/in.h>         // struct sockaddr_in, INADDR_ANY
#include <linux/wait.h>       // DECLARE_WAIT_QUEUE_HEAD, wait_event_interruptible, wake_up_interruptible
#include <linux/atomic.h>     // atomic_t, ATOMIC_INIT, atomic_read, atomic_set
#include <linux/kthread.h>    // kthread_run, kthread_stop, kthread_should_stop
#include <net/netlink.h>      // netlink_kernel_create, netlink_unicast, nlmsg_hdr, nlmsg_put
#include <net/sock.h>         // sock
#include <linux/skbuff.h>     // sk_buff, alloc_skb, skb_put

#define KERNEL_MODULE_VERSION "3.0.0"
#define NETLINK_YAV_PROTO 31 // Номер протокола Netlink для YAV
#define NL_GRP_100B 1        // Группа: 100B от 240 в userspace
#define NL_GRP_80B  2        // Группа: запрос 80B от userspace
#define NL_GRP_1432B 3       // Группа: 1432B от 230 в userspace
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
static struct sock *nl_sock = NULL; // Netlink-сокет для обмена с userspace
static struct task_struct *kthread = NULL;
static char yanp_to_yav_buf[RCV_BUF_100];
static char yav_to_yals_buf[SND_BUF_80];
static char yals_to_yav_buf[RCV_BUF_1432];
static atomic_t yav_to_yals_ready_atomic = ATOMIC_INIT(0); // 1 когда userspace дал 80B
static DECLARE_WAIT_QUEUE_HEAD(yav_80b_wq); // Ожидание 80B от userspace
static atomic_t awaiting_1432 = ATOMIC_INIT(0); // Счётчик ожидаемых ответов 1432B от 230
static u32 nl_portid; // PID userspace-процесса для unicast

// Обработчик входящих Netlink-сообщений от userspace
static void nl_recv_cb(struct sk_buff *skb)
{
    struct nlmsghdr *nlh = nlmsg_hdr(skb);
    int len = nlmsg_len(nlh) - NLMSG_HDRLEN;

    nl_portid = nlh->nlmsg_pid; // Сохраняем PID отправителя для ответов

    if (nlh->nlmsg_type == NL_GRP_80B && len >= SND_BUF_80) {
        memcpy(yav_to_yals_buf, nlmsg_data(nlh), SND_BUF_80); // Копируем 80B от userspace
        atomic_set(&yav_to_yals_ready_atomic, 1); // Данные готовы
        wake_up_interruptible(&yav_80b_wq); // Будим поток отправки
    }
}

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

    // Создаём Netlink-сокет для обмена с userspace
    struct netlink_kernel_cfg cfg = {
        .input = nl_recv_cb, // Обработчик входящих от userspace
        .groups = NL_GRP_100B | NL_GRP_80B | NL_GRP_1432B,
    };
    nl_sock = netlink_kernel_create(&init_net, NETLINK_YAV_PROTO, &cfg);
    if (!nl_sock) { pr_err("netlink_kernel_create failed\n"); goto out; }

    while (!kthread_should_stop()) {
        // Приём 100 байт от 240 (неблокирующий)
        memset(&msg, 0, sizeof(msg));
        iov.iov_base = yanp_to_yav_buf;
        iov.iov_len = RCV_BUF_100;
        ret = kernel_recvmsg(sock_100, &msg, &iov, 1, RCV_BUF_100, MSG_DONTWAIT);
        if (ret >= RCV_BUF_100) {
            // Шлём 100B в userspace через Netlink
            if (nl_portid) {
                struct sk_buff *skb_100 = alloc_skb(NLMSG_SPACE(RCV_BUF_100), GFP_ATOMIC);
                if (skb_100) {
                    struct nlmsghdr *nlh = nlmsg_put(skb_100, 0, 0, NL_GRP_100B, RCV_BUF_100, 0);
                    memcpy(nlmsg_data(nlh), yanp_to_yav_buf, RCV_BUF_100);
                    nlmsg_end(skb_100, nlh);
                    netlink_unicast(nl_sock, skb_100, nl_portid, MSG_DONTWAIT);
                }
            }

            // Ждём 80B от userspace через Netlink
            wait_event_interruptible(yav_80b_wq, atomic_read(&yav_to_yals_ready_atomic));
            atomic_set(&yav_to_yals_ready_atomic, 0); // Сброс для следующего цикла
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
            atomic_inc(&awaiting_1432); // Увеличили счётчик ожидаемых ответов
        }

        // Приём 1432 байт от 230 (неблокирующий), пока есть ожидаемые ответы
        if (atomic_read(&awaiting_1432) > 0) {
            memset(&msg, 0, sizeof(msg));
            iov.iov_base = yals_to_yav_buf;
            iov.iov_len = RCV_BUF_1432;
            ret = kernel_recvmsg(sock_200, &msg, &iov, 1, RCV_BUF_1432, MSG_DONTWAIT);
            if (ret >= RCV_BUF_1432) {
                // Шлём 1432B в userspace через Netlink
                if (nl_portid) {
                    struct sk_buff *skb_1432 = alloc_skb(NLMSG_SPACE(RCV_BUF_1432), GFP_ATOMIC);
                    if (skb_1432) {
                        struct nlmsghdr *nlh = nlmsg_put(skb_1432, 0, 0, NL_GRP_1432B, RCV_BUF_1432, 0);
                        memcpy(nlmsg_data(nlh), yals_to_yav_buf, RCV_BUF_1432);
                        nlmsg_end(skb_1432, nlh);
                        netlink_unicast(nl_sock, skb_1432, nl_portid, MSG_DONTWAIT);
                    }
                }
                atomic_dec(&awaiting_1432);
            }
        }
    }

out:
    if (nl_sock) { netlink_kernel_release(nl_sock); nl_sock = NULL; }
    if (sock_100) { kernel_sock_shutdown(sock_100, SHUT_RDWR); sock_release(sock_100); sock_100 = NULL; }
    if (sock_200) { kernel_sock_shutdown(sock_200, SHUT_RDWR); sock_release(sock_200); sock_200 = NULL; }
    return 0;
}

static int __init yav_init(void)
{
    pr_info("yav v%s\n", KERNEL_MODULE_VERSION);
    kthread = kthread_run(net_thread, NULL, "yav_thread");
    return 0;
}

static void __exit yav_exit(void)
{
    if (kthread) kthread_stop(kthread);
    pr_info("yav unloaded\n");
}

module_init(yav_init);
module_exit(yav_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");