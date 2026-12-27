# libusb: what drivers for USB devices need. (It's not a shared library: it's small, and
# few programs use it)
C_CODE = usb.c
CLEAN = libusb.a

all: libusb.a

LIB_NAME = libusb

INSTALL_LIBS = libusb.a

# (usb/usb.h is in lib)
CFLAGS += $(LIBC_CFLAGS)

include $(BUILD_HELPERS)/Makefile.common
