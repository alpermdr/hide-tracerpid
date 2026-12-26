# ============================================================
#  hide_tracerpid - Hide TracerPid kernel module
#  Makefile for Linux 6.x/7.x (verified on 7.3.x, x86_64/arm64)
# ============================================================

# Module name (must match the source filename without the .c extension)
obj-m += hide_tracerpid.o

# Kernel build directory for the running kernel version
KDIR := /lib/modules/$(shell uname -r)/build

# Current working directory ($(CURDIR) is safer for paths with spaces)
PWD := $(CURDIR)

# Compiler flags (optional)
ccflags-y += -Wall -Wno-unused-function -Wno-unused-variable

# ------------------------------------------------------------
# Targets
# ------------------------------------------------------------

.PHONY: all clean install uninstall reload info

all:
	@echo ">> Kernel build directory : $(KDIR)"
	@test -d "$(KDIR)" || (echo "ERROR: $(KDIR) not found. Run 'sudo dnf install kernel-devel kernel-headers'." && exit 1)
	$(MAKE) -C "$(KDIR)" M="$(PWD)" modules

clean:
	$(MAKE) -C "$(KDIR)" M="$(PWD)" clean
	@rm -f *.o *.ko *.mod *.mod.c *.symvers *.order .*.cmd 2>/dev/null || true

install: all
	sudo insmod hide_tracerpid.ko
	@echo ">> Module loaded. Verify with 'lsmod | grep hide_tracerpid'."

uninstall:
	-sudo rmmod hide_tracerpid 2>/dev/null || true
	@echo ">> Module unloaded (ignored if it was not loaded)."

reload: uninstall install

info:
	@echo "Kernel version   : $(shell uname -r)"
	@echo "KDIR             : $(KDIR)"
	@echo "PWD              : $(PWD)"
	@echo "Module name      : hide_tracerpid"
	@echo ""
	@echo "Usage:"
	@echo "  make            -> build the module"
	@echo "  make clean      -> remove build artifacts"
	@echo "  make install    -> build and load (sudo)"
	@echo "  make uninstall  -> unload the module"
	@echo "  make reload     -> unload and load"
	@echo "  make info       -> show build information"
	@echo ""
	@echo "After loading:"
	@echo "  echo 'steam,cs2' | sudo tee /proc/sys/hide_tracerpid/hide_pids"
	@echo "  Note: names are matched against task->comm (max 15 characters)."
