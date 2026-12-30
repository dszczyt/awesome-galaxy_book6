obj-m := gpuvm_hotfix.o ttm_noreclaim.o xe_queue_hotfix.o xe_fbpin_hotfix.o

KVER ?= $(shell uname -r)
KDIR ?= /usr/lib/modules/$(KVER)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
