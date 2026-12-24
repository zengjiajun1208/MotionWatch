# 分层 Makefile：app / common / config / modules（capture|detect|encoding|transport）/ tests

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread -DSPDLOG_HEADER_ONLY

FFMPEG_CFLAGS := $(shell pkg-config --cflags libavcodec libavformat libavutil 2>/dev/null)
FFMPEG_LIBS   := $(shell pkg-config --libs   libavcodec libavformat libavutil 2>/dev/null)

# 分层目录清单（新增模块目录时在这里加一行即可）
DIRS := \
    src/app \
    src/common/log \
    src/common/model \
    src/common/util \
    src/modules/capture \
    src/modules/detect \
    src/modules/encoding \
    src/modules/transport

INCLUDES := -Iconfig $(addprefix -I,$(DIRS)) $(FFMPEG_CFLAGS)
LIBS     := -ljpeg -lmicrohttpd -pthread $(FFMPEG_LIBS)

TARGET   := motion_slim2
SOURCES  := $(foreach d,$(DIRS),$(wildcard $(d)/*.cpp))
HEADERS  := $(foreach d,$(DIRS),$(wildcard $(d)/*.hpp)) config/config.h

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SOURCES) -o $@ $(LIBS)

clean:
	rm -f $(TARGET)

run: $(TARGET)
	./$(TARGET)
