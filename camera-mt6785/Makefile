obj-m += mt6785_seninf_camsv.o
obj-m += wl2866d_begonia.o
ccflags-y += -DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1

KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
