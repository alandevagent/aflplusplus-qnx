# AFL++ for QNX SDP 8.0, built with AFL++'s own makefiles and the SDK's qcc.
# Included by nto-<cpu>/Makefile; run as `make -C ports/AFLplusplus install` from the workspace.
#
# Two things are built for each CPU:
#   for the target  afl-fuzz and its tools, installed under $(INSTALL_ROOT)/<cpu>/$(PREFIX)/bin
#   for the host    afl-qcc and afl-q++ (the compiler wrapper, its GCC plugins and the runtime
#                   that is linked into fuzzed programs), installed under $(HOST_INSTALL_ROOT)
ifndef QCONFIG
QCONFIG=qconfig.mk
endif
include $(QCONFIG)
include $(MKFILES_ROOT)/qmacros.mk

NAME=AFLplusplus

# The AFL++ source tree: by default a sibling of this repository's checkout.
QNX_PROJECT_ROOT ?= $(PRODUCT_ROOT)/../../$(NAME)

# Where `make install` puts the target's files on the host (INSTALL_ROOT_nto is $QNX_TARGET
# unless you point it at a staging folder with INSTALL_ROOT_nto=... USE_INSTALL_ROOT=true).
INSTALL_ROOT ?= $(INSTALL_ROOT_$(OS))
# The prefix the files will have on the target.
PREFIX ?= usr/local
# Where the host-side compiler wrapper goes: bin/afl-qcc, bin/afl-q++ and lib/afl/.
# It is specific to one CPU, so the default keeps it in that CPU's folder.
HOST_INSTALL_ROOT ?= $(CURDIR)/host

QCC_TARGET = gcc_nto$(CPUVARDIR)
NTO = nto$(CPU)
TOOLS = afl-fuzz afl-showmap afl-tmin afl-analyze afl-gotcpu afl-cmin
PLUGINS = afl-gcc-pass.so afl-gcc-cmplog-pass.so afl-gcc-cmptrs-pass.so

# Replace the SDK's default `all` with AFL++'s own build below.
ALL_DEPENDENCIES = $(NAME)_all
.PHONY: $(NAME)_all install check clean

include $(MKFILES_ROOT)/qtargets.mk

ifndef NO_TARGET_OVERRIDE
# The host tools and the target tools are built in separate copies of the source: both
# builds write objects with the same names.
$(NAME)_all:
	@test -f $(QNX_PROJECT_ROOT)/GNUmakefile || { echo "AFL++ source not found at $(QNX_PROJECT_ROOT)"; exit 1; }
	rm -rf build && mkdir -p build
	cp -a $(QNX_PROJECT_ROOT) build/host
	cp -a $(QNX_PROJECT_ROOT) build/target
	# Host: afl-cc, then the GCC plugins against the plugin headers of QNX's gcc.
	cd build/host && $(MAKE) -f GNUmakefile.llvm ./afl-cc
	cd build/host && $(MAKE) afl-showmap NO_PYTHON=1
	cd build/host && $(MAKE) -f GNUmakefile.gcc_plugin CC=$(NTO)-gcc CXX=g++ $(addprefix ./,$(PLUGINS))
	# The runtime and the libFuzzer-style driver are linked into fuzzed programs: built for the target.
	cd build/host && $(MAKE) -f GNUmakefile.gcc_plugin CC="qcc -V$(QCC_TARGET)" CPPFLAGS=-DUSEMMAP=1 ./afl-compiler-rt.o
	cd build/host && $(MAKE) -C utils/aflpp_driver CC="qcc -V$(QCC_TARGET)" AR=$(NTO)-ar LLVM_CONFIG=false libAFLDriver.a
	# Target: the fuzzer and its tools.
	cd build/target && $(MAKE) SYS=QNX ARCH=$(CPU) CC="qcc -V$(QCC_TARGET)" AFL_NO_X86=1 NO_PYTHON=1 $(TOOLS)

install check: $(NAME)_all
	mkdir -p $(INSTALL_ROOT)/$(CPUVARDIR)/$(PREFIX)/bin
	cd build/target && cp $(TOOLS) $(INSTALL_ROOT)/$(CPUVARDIR)/$(PREFIX)/bin/
	mkdir -p $(HOST_INSTALL_ROOT)/bin $(HOST_INSTALL_ROOT)/lib/afl/include
	cp build/host/afl-cc $(HOST_INSTALL_ROOT)/bin/
	ln -sf afl-cc $(HOST_INSTALL_ROOT)/bin/afl-gcc-fast
	ln -sf afl-cc $(HOST_INSTALL_ROOT)/bin/afl-g++-fast
	cd build/host && cp $(PLUGINS) afl-compiler-rt.o libAFLDriver.a dynamic_list.txt $(HOST_INSTALL_ROOT)/lib/afl/
	cp build/host/include/afl-ijon-min.h $(HOST_INSTALL_ROOT)/lib/afl/include/
	sh $(PROJECT_ROOT)/mkwrapper.sh $(HOST_INSTALL_ROOT)/bin $(QCC_TARGET)

clean iclean spotless:
	rm -rf build host

uninstall: clean
	cd $(INSTALL_ROOT)/$(CPUVARDIR)/$(PREFIX)/bin && rm -f $(TOOLS)
endif
