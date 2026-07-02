// file: yav2.c
// yav2: char devices with buffers for IPC: /dev/yavlr, /dev/yavlw, /dev/yavnr, /dev/yavtu, /dev/yavtt

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/fs.h>         // struct file_operations, register_chrdev, unregister_chrdev
#include <linux/uaccess.h>    // copy_to_user, copy_from_user
#include <linux/device.h>     // class_create, class_destroy, device_create, device_destroy
#include <linux/cdev.h>       // cdev_init, cdev_add, cdev_del
#include <linux/poll.h>       // poll_wait
#include <linux/wait.h>       // DECLARE_WAIT_QUEUE_HEAD, wake_up_interruptible
#include <linux/mutex.h>      // mutex_lock, mutex_unlock

#define YAV2_VERSION "1.0.1"
#define YAV2_DEVICE_PREFIX "yav2"
#define YAV2_DEVICES_COUNT 5
#define YAV2_BUF_SIZE 65536

struct yav2_dev {
    char buf[YAV2_BUF_SIZE];
    size_t len;
    struct mutex lock;
    wait_queue_head_t wq;
};

static struct yav2_dev yav2_devs_data[YAV2_DEVICES_COUNT];

static int yav2_open(struct inode *i, struct file *f)
{
    struct yav2_dev *d = &yav2_devs_data[iminor(i)];
    f->private_data = d;
    return 0;
}

static ssize_t yav2_read(struct file *f, char __user *buf, size_t len, loff_t *off)
{
    struct yav2_dev *d = f->private_data;
    if (mutex_lock_interruptible(&d->lock)) { return -ERESTARTSYS; }
    if (len > d->len) { len = d->len; }
    if (copy_to_user(buf, d->buf, len)) { mutex_unlock(&d->lock); return -EFAULT; }
    d->len = 0;
    mutex_unlock(&d->lock);
    return len;
}

static ssize_t yav2_write(struct file *f, const char __user *buf, size_t len, loff_t *off)
{
    struct yav2_dev *d = f->private_data;
    if (len > YAV2_BUF_SIZE) { len = YAV2_BUF_SIZE; }
    if (mutex_lock_interruptible(&d->lock)) { return -ERESTARTSYS; }
    if (copy_from_user(d->buf, buf, len)) { mutex_unlock(&d->lock); return -EFAULT; }
    d->len = len;
    mutex_unlock(&d->lock);
    wake_up_interruptible(&d->wq);
    return len;
}

static unsigned int yav2_poll(struct file *f, poll_table *wait)
{
    struct yav2_dev *d = f->private_data;
    poll_wait(f, &d->wq, wait);
    return d->len > 0 ? POLLIN | POLLRDNORM : 0;
}

static struct file_operations yav2_fops = {
    .owner = THIS_MODULE,
    .open = yav2_open,
    .read = yav2_read,
    .write = yav2_write,
    .poll = yav2_poll,
};

static struct class *yav2_class = NULL;
static dev_t yav2_devs[YAV2_DEVICES_COUNT];
static struct cdev yav2_cdevs[YAV2_DEVICES_COUNT];
static const char *yav2_dev_names[YAV2_DEVICES_COUNT] = {
    "yavlr",
    "yavlw",
    "yavnr",
    "yavtu",
    "yavtt"
};

static int __init yav2_init(void)
{
    int i, ret;
    pr_info("yav2 v%s\n", YAV2_VERSION);
    
    yav2_class = class_create(THIS_MODULE, "yav2");
    if (IS_ERR(yav2_class)) {
        pr_err("class_create failed\n");
        return PTR_ERR(yav2_class);
    }
    
    for (i = 0; i < YAV2_DEVICES_COUNT; i++) {
        mutex_init(&yav2_devs_data[i].lock);
        init_waitqueue_head(&yav2_devs_data[i].wq);
        ret = alloc_chrdev_region(&yav2_devs[i], 0, 1, yav2_dev_names[i]);
        if (ret < 0) {
            pr_err("alloc_chrdev_region failed for %s\n", yav2_dev_names[i]);
            goto cleanup;
        }
        cdev_init(&yav2_cdevs[i], &yav2_fops);
        ret = cdev_add(&yav2_cdevs[i], yav2_devs[i], 1);
        if (ret < 0) {
            pr_err("cdev_add failed for %s\n", yav2_dev_names[i]);
            unregister_chrdev_region(yav2_devs[i], 1);
            goto cleanup;
        }
        device_create(yav2_class, NULL, yav2_devs[i], NULL, yav2_dev_names[i]);
        pr_info("/dev/%s created (major %d, minor %d)\n", yav2_dev_names[i], MAJOR(yav2_devs[i]), MINOR(yav2_devs[i]));
    }
    return 0;

cleanup:
    for (i--; i >= 0; i--) {
        mutex_destroy(&yav2_devs_data[i].lock);
        device_destroy(yav2_class, yav2_devs[i]);
        cdev_del(&yav2_cdevs[i]);
        unregister_chrdev_region(yav2_devs[i], 1);
    }
    class_destroy(yav2_class);
    return ret;
}

static void __exit yav2_exit(void)
{
    int i;
    for (i = 0; i < YAV2_DEVICES_COUNT; i++) {
        mutex_destroy(&yav2_devs_data[i].lock);
        device_destroy(yav2_class, yav2_devs[i]);
        cdev_del(&yav2_cdevs[i]);
        unregister_chrdev_region(yav2_devs[i], 1);
        pr_info("/dev/%s removed\n", yav2_dev_names[i]);
    }
    class_destroy(yav2_class);
    pr_info("yav2 unloaded\n");
}

module_init(yav2_init);
module_exit(yav2_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");