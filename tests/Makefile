include Makefile.sources

TARGET_NAME = geargrafx-tests
GIT_VERSION := $(shell git describe --abbrev=7 --dirty --always --tags)
UNAME_S := $(shell uname -s)
PLATFORM = "undefined"

OBJECTS += $(SOURCES_C:.c=.o) $(SOURCES_CXX:.cpp=.o)

INCLUDES += -I$(SRC_DIR)
INCLUDES += -I$(DEPS_DIR)/libchdr/include
INCLUDES += -I$(DEPS_DIR)/lzma/include
INCLUDES += -I$(DEPS_DIR)/minivorbis
INCLUDES += -I$(DEPS_DIR)/miniz
INCLUDES += -I$(DEPS_DIR)/json
INCLUDES += -I$(DEPS_DIR)/qon
INCLUDES += -I$(DEPS_DIR)/zstd

USE_CLANG ?= 0
ifeq ($(USE_CLANG), 1)
    CXX = clang++
    CC = clang
else
    CXX = g++
    CC = gcc
endif

CPPFLAGS += $(INCLUDES)
CPPFLAGS += -Wall -Wextra -Wformat -fno-exceptions -DGG_TESTING=1 -DGG_DISABLE_DISASSEMBLER=1 -DEMULATOR_BUILD=\"$(GIT_VERSION)\" -DZ7_ST -DZSTD_DISABLE_ASM
CXXFLAGS += -std=c++11
CFLAGS += -std=c99

$(DEPS_DIR)/%.o: CPPFLAGS += -w

DEBUG ?= 0
ifeq ($(DEBUG), 1)
    CPPFLAGS +=-DDEBUG -g3
else
    CPPFLAGS +=-DNDEBUG -O3 -flto=auto
    LDFLAGS += -O3 -flto=auto
endif

SANITIZE ?= 0
ifeq ($(SANITIZE), 1)
    CPPFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
    LDFLAGS += -fsanitize=address,undefined
endif

ifeq ($(UNAME_S), Linux) #LINUX
    PLATFORM = "Linux"
    TARGET := $(TARGET_NAME)
else ifeq ($(UNAME_S), Darwin) #APPLE
    PLATFORM = "macOS"
    LDFLAGS += -L/usr/local/lib
    CPPFLAGS += -I/usr/local/include -I/opt/local/include
    TARGET := $(TARGET_NAME)
else
    PLATFORM = "Generic Unix-like/BSD"
    CXXFLAGS += -std=gnu++11
    TARGET := $(TARGET_NAME)
endif

all: $(TARGET)
	@echo Build complete for $(PLATFORM)

$(TARGET): $(OBJECTS)
	$(CXX) -o $@ $(OBJECTS) $(LDFLAGS)

READAHEAD_TEST_OBJECTS = cdrom_readahead_test.o cdrom_cuebin_readahead.o \
    $(SRC_DIR)/cdrom_image.o $(SRC_DIR)/media_file.o $(SRC_DIR)/media_file_native.o \
    $(SRC_DIR)/flac_decoder.o $(SRC_DIR)/ogg_vorbis_decoder.o \
    $(DEPS_DIR)/libchdr/src/libchdr_flac.o $(DEPS_DIR)/minivorbis/minivorbis.o

.PHONY: check-readahead
check-readahead: cdrom-readahead-test
	./cdrom-readahead-test

cdrom-readahead-test: $(READAHEAD_TEST_OBJECTS)
	$(CXX) -o $@ $^ $(LDFLAGS) -pthread

cdrom_readahead_test.o: CPPFLAGS += -DGG_ENABLE_CDROM_CUEBIN_READAHEAD -fno-access-control -pthread
cdrom_readahead_test.o: $(SRC_DIR)/cdrom_cuebin_image.h

cdrom_cuebin_readahead.o: $(SRC_DIR)/cdrom_cuebin_image.cpp $(SRC_DIR)/cdrom_cuebin_image.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -DGG_ENABLE_CDROM_CUEBIN_READAHEAD -pthread -c -o $@ $<

%.o: %.mm
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

%.o: %.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJECTS) $(TARGET) cdrom_readahead_test.o cdrom_cuebin_readahead.o cdrom-readahead-test
