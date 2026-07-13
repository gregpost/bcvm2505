# Makefile — сборка модуля ядра yav для ARM (Elvees MCom-02)
obj-m := yav.o
yav-objs := kernel_module.o

BR_HOME=/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot
CROSS_COMPILE ?= "$(BR_HOME)/output/host/bin/arm-none-linux-gnueabihf-"
KERNELDIR ?= "$(BR_HOME)/output/build/linux-main"
PWD := $(shell pwd)

all:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) ARCH=arm CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) clean

.PHONY: all clean