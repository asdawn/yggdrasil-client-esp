# firmware/Makefile — 主机仿真目标（Linux g++ / Windows MinGW-w64 通用）。
# ESP32 真机走 platformio/esp-idf 工程，接口与 hal/hal.h 对齐，留硬件到位后补。
CXX ?= g++
CXXFLAGS ?= -std=c++17 -O1 -Wall -Wextra -I. -Icore -Igen -Ihal -Igame
OUT ?= ../../builds/firmware/fw_sim
SRC = hal/sim/sim.cpp game/main.cpp
GUI_SRC = hal/sim/sim.cpp sim/gui_win32.cpp
ifeq ($(OS),Windows_NT)
LDLIBS ?= -lws2_32
GUI_LDLIBS ?= -lws2_32 -lgdi32 -luser32
all: sim gui
else
all: sim
endif

sim: $(SRC) core/tlv_codec.h core/frame_stream.h core/entity_pool.h core/drawbuf.h \
     game/session.h game/scene.h gen/messages_gen.h
	@mkdir -p ../../builds/firmware 2>/dev/null || true
	$(CXX) $(CXXFLAGS) $(SRC) -o $(OUT) $(LDLIBS)

# 小喵机模拟器（Win32 GDI 窗口；同一套 Session/DrawBuf/drawScene）
gui: $(GUI_SRC) core/tlv_codec.h core/frame_stream.h core/entity_pool.h core/drawbuf.h \
     game/session.h game/scene.h gen/messages_gen.h hal/hal.h
	@mkdir -p ../../builds/firmware 2>/dev/null || true
	$(CXX) $(CXXFLAGS) $(GUI_SRC) -o ../../builds/firmware/fw_gui $(GUI_LDLIBS)

# 回放验收（依赖 ../test/replay_p2.bin，由 robot -capture 产出）
check: sim
	./$(OUT) --replay ../test/replay_p2.bin --speed 800 --quiet --ppm ../test/img/fwsim_replay.ppm
	@echo "F 线仿真 PASS (exit $$?)"

clean:
	rm -f $(OUT) ../../builds/firmware/fw_gui

.PHONY: all sim check clean
