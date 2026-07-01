// file: yav2.c
// yav2: 4 char devices /dev/yals_to_yav, /dev/yav_to_yals, /dev/yanp_to_yav, /dev/timecodes_udp, /dev/timecodes_tftp

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/fs.h>         // struct file_operations, register_chrdev, unregister_chrdev
#include <linux/uaccess.h>    // copy_to_user, copy_from_user
#include <linux/device.h>     // class_create, class_destroy, device_create, device_destroy
#include <linux/cdev.h>       // cdev_init, cdev_add, cdev_del

#define YAV2_VERSION "1.0.0"
#define YAV2_DEVICE_PREFIX "yav2"
#define YAV2_DEVICES_COUNT 5

static struct file_operations yav2_fops = {
    .owner = THIS_MODULE,
};

static struct class *yav2_class = NULL;
static dev_t yav2_devs[YAV2_DEVICES_COUNT];
static struct cdev yav2_cdevs[YAV2_DEVICES_COUNT];
static const char *yav2_dev_names[YAV2_DEVICES_COUNT] = {
    "yals_to_yav",
    "yav_to_yals",
    "yanp_to_yav",
    "timecodes_udp",
    "timecodes_tftp"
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