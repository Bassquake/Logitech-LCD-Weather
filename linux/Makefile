# lcdweather - the Weather LCD applet for Linux (3DxLinux LCD Manager).
#
#   make                  build for this machine        -> build/<arch>/lcdweather
#   make ARCH=aarch64     cross build for arm64         (needs g++-aarch64-linux-gnu)
#   make dist             dist/... tar.gz for this ARCH
#   make release          dist for x86_64 and aarch64, plus SHA256SUMS
#
# Needs only a C/C++ compiler to build. At run time it uses the system's libcurl, and GTK 3 for the
# Configure dialog.

HOST := $(shell uname -m)
ARCH ?= $(HOST)
ifeq ($(ARCH),arm64)
  override ARCH := aarch64
endif
ifneq ($(ARCH),$(HOST))
  CROSS_COMPILE ?= $(ARCH)-linux-gnu-
endif
CXX := $(CROSS_COMPILE)g++
CC  := $(CROSS_COMPILE)gcc
STRIP := $(CROSS_COMPILE)strip

VERSION := $(shell sed -n 's/^\#define VER_STR "\(.*\)"/\1/p' ../cpp/version.h)
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -pthread \
            -I../cpp -I. -Ithird_party $(EXTRA_CXXFLAGS)
CFLAGS := -std=c11 -O2 -Wall -D_DEFAULT_SOURCE -pthread -Ithird_party
LDFLAGS := -pthread -static-libstdc++ -static-libgcc
LDLIBS := -ldl

BUILD ?= build/$(ARCH)
SHARED := app common icons places providers
LOCAL := canvas_linux configure_gtk font_data lcd_linux main_linux platform_linux
OBJ := $(addprefix $(BUILD)/,$(addsuffix .o,$(SHARED) $(LOCAL) 3dxlinuxlcd))
HEADERS := $(wildcard ../cpp/*.hpp ../cpp/*.h *.hpp third_party/*.h)

all: $(BUILD)/lcdweather

$(BUILD)/lcdweather: $(OBJ)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(addprefix $(BUILD)/,$(addsuffix .o,$(SHARED))): $(BUILD)/%.o: ../cpp/%.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(addprefix $(BUILD)/,$(addsuffix .o,$(LOCAL))): $(BUILD)/%.o: %.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/3dxlinuxlcd.o: third_party/3dxlinuxlcd.c $(HEADERS) | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

NAME := LCDWeather-v$(VERSION)-linux-$(ARCH)
DIST := dist/$(NAME)

dist: all
	rm -rf $(DIST) $(DIST).tar.gz
	mkdir -p $(DIST)
	cp $(BUILD)/lcdweather $(DIST)/
	$(STRIP) $(DIST)/lcdweather
	cp install.sh lcdweather.desktop FONT-LICENSE.txt $(DIST)/
	chmod 755 $(DIST)/lcdweather $(DIST)/install.sh
	tar -C dist --owner=0 --group=0 -czf $(DIST).tar.gz $(NAME)

release:
	$(MAKE) dist ARCH=x86_64
	$(MAKE) dist ARCH=aarch64
	cd dist && sha256sum LCDWeather-v$(VERSION)-linux-*.tar.gz > LCDWeather-v$(VERSION)-SHA256SUMS

clean:
	rm -rf build dist

.PHONY: all dist release clean
