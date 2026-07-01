// file: yav2.c
// yav2: 4 char devices /dev/yals_to_yav, /dev/yav_to_yals, /dev/yanp_to_yav, /dev/timecodes_udp, /dev/timecodes_tftp

#include <linux/module.h>     // MODULE_LICENSE, MODULE_AUTHOR, module_init, module_exit
#include <linux/kernel.h>     // pr_info, pr_err
#include <linux/fs.h>         // struct file_operations, register_chrdev, unregister_chrdev
#include <linux/uaccess.h>    // copy_to_user, copy_from_user

#define PROGRAM_VERSION "1.0.0"
#define DEVICE_PREFIX "yav2"
#define DEVICES_COUNT 5

static struct file_operations fops = {
    .owner = THIS_MODULE,
};

static int __init yav2_init(void)
{
    pr_info("yav2 v%s\n", PROGRAM_VERSION);
    register_chrdev(0, "yals_to_yav", &fops);
    register_chrdev(0, "yav_to_yals", &fops);
    register_chrdev(0, "yanp_to_yav", &fops);
    register_chrdev(0, "timecodes_udp", &fops);
    register_chrdev(0, "timecodes_tftp", &fops);
    return 0;
}

static void __exit yav2_exit(void)
{
    unregister_chrdev(0, "yals_to_yav");
    unregister_chrdev(0, "yav_to_yals");
    unregister_chrdev(0, "yanp_to_yav");
    unregister_chrdev(0, "timecodes_udp");
    unregister_chrdev(0, "timecodes_tftp");
    pr_info("yav2 unloaded\n");
}

module_init(yav2_init);
module_exit(yav2_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("elvees");