# Makefile — сборка модуля ядра yav для ARM (Elvees MCom-02)
obj-m += yav.o
yav-objs := kernel_module.o

KDIR := /mnt/c/Users/root/linux-mcom02-4.4.237
CROSS_COMPILE := arm-linux-gnueabihf-
ARCH := arm

.PHONY: all clean prepare

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

prepare:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) olddefconfig
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) prepare scripts

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean