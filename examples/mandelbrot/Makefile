# Two front ends: main draws one picture into a PNG, main-gui draws the same
# picture in a window that can be zoomed without limit.
#
# main-gui needs SDL3 and is skipped when pkg-config cannot find it.
BUILD ?= ../../build-rel
LIBCAT ?= $(BUILD)/libcat.a

UNAME := $(shell uname -s)

ifeq ($(UNAME),Darwin)
# Homebrew keeps openssl out of the default search path
OPENSSL_CFLAGS := $(shell test -d /opt/homebrew/opt/openssl && echo -I/opt/homebrew/opt/openssl/include)
OPENSSL_LIBS := $(shell test -d /opt/homebrew/opt/openssl && echo -L/opt/homebrew/opt/openssl/lib) -lssl -lcrypto
# POSIX and GNU feature macros hide fd_set and other BSD names on Darwin
PLATFORM_DEFS := -D_FILE_OFFSET_BITS=64
PLATFORM_LIBS := -lpthread -lm
else ifeq ($(UNAME),Linux)
OPENSSL_CFLAGS :=
OPENSSL_LIBS := -lssl -lcrypto
PLATFORM_DEFS := -D_FILE_OFFSET_BITS=64 -D_GNU_SOURCE -D_LARGEFILE_SOURCE -D_POSIX_C_SOURCE=200112
PLATFORM_LIBS := -ldl -pthread -lm
else
OPENSSL_CFLAGS := $(shell test -d /usr/local/include && echo -I/usr/local/include)
OPENSSL_LIBS := $(shell test -d /usr/local/lib && echo -L/usr/local/lib) -lssl -lcrypto
PLATFORM_DEFS := -D_FILE_OFFSET_BITS=64
PLATFORM_LIBS := -pthread -lm
endif

CC ?= cc
CFLAGS ?= -O3 -march=native -DNDEBUG
CFLAGS += -std=gnu11 -Wall -Wextra
DEFS := -DHAVE_LIBCAT=1 -DCAT_USE_THREAD_KEY=1 -DCAT_HAVE_CURL=1 -DCAT_HAVE_OPENSSL=1 \
    -DCAT_HAVE_PQ=1 $(PLATFORM_DEFS)
INCS := -I../../include -I../../deps/libuv/include $(OPENSSL_CFLAGS) -I.
# libquadmath exists only where the compiler has __float128 and quadmath.h
QUAD := $(shell printf '#include <quadmath.h>\nint main(void){__float128 x = 0; return (int) x;}' | \
    $(CC) -x c - -o /dev/null -lquadmath 2>/dev/null && echo -lquadmath)
ifeq ($(QUAD),)
DEFS += -DMANDEL_HAVE_QUAD=0
endif
LIBS := $(LIBCAT) $(PLATFORM_LIBS) -lz $(QUAD) $(OPENSSL_LIBS)

SDL3_CFLAGS := $(shell pkg-config --cflags sdl3 2>/dev/null)
SDL3_LIBS := $(shell pkg-config --libs sdl3 2>/dev/null)

HEADERS := mandel.h png.h pool.h

all: main $(if $(SDL3_LIBS),main-gui)

main: main.c $(HEADERS) $(LIBCAT)
	$(CC) $(CFLAGS) $(DEFS) $(INCS) -o $@ main.c $(LIBS)

main-gui: main-gui.c $(HEADERS) $(LIBCAT)
	$(CC) $(CFLAGS) $(DEFS) $(INCS) $(SDL3_CFLAGS) -o $@ main-gui.c $(LIBS) $(SDL3_LIBS)

$(LIBCAT):
	cmake -S ../.. -B $(BUILD) -DCMAKE_BUILD_TYPE=Release -DLIBCAT_USE_THREAD_KEY=1 -DLIBCAT_BUILD_TESTS=OFF
	cmake --build $(BUILD) --target cat -j

clean:
	rm -f main main-gui

.PHONY: all clean
