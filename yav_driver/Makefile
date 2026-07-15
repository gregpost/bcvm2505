# Makefile — сборка модуля ядра yav для ARM (Elvees MCom-02)
obj-m := yav.o
yav-objs := kernel_module.o

BR_HOME=/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot
CROSS_COMPILE ?= "$(BR_HOME)/output/host/bin/arm-none-linux-gnueabihf-"
KERNELDIR ?= "$(BR_HOME)/output/build/linux-main"
PWD := $(shell pwd)

EXTRA_CFLAGS += $(if $(DEBUG_LOG),-DYAV_DEBUG_LOG,)  // передача -DYAV_DEBUG_LOG при DEBUG_LOG=1

all:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) ARCH=arm CROSS_COMPILE=$(CROSS_COMPILE) EXTRA_CFLAGS="$(EXTRA_CFLAGS)" modules

clean:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) clean

.PHONY: all clean