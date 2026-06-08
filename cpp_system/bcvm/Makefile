# Makefile — cross-compile yav kernel module for ARM
obj-m += yav.o
yav-objs := main.o

KDIR := /mnt/c/Users/root/linux-4.4.237
CROSS := arm-linux-gnueabihf-

all:
	echo "CONFIG_MODULES=y" >> $(KDIR)/.config
	$(MAKE) -C $(KDIR) ARCH=arm CROSS_COMPILE=$(CROSS) olddefconfig
	$(MAKE) -C $(KDIR) ARCH=arm CROSS_COMPILE=$(CROSS) prepare scripts
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=arm CROSS_COMPILE=$(CROSS) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean