CC := i686-w64-mingw32-gcc
CXX := i686-w64-mingw32-g++
AR := i686-w64-mingw32-ar
CFLAGS := -O2
CXXFLAGS := -O2 -std=c++20 -Wall -Wextra -shared -static-libgcc -static-libstdc++
OUT_DIR := ../../build
LUA_DIR := ../../third_party/lua
LUA_OBJ_DIR := $(OUT_DIR)/lua_obj
LUA_LIB := $(OUT_DIR)/liblua.a
TARGET := $(OUT_DIR)/dinput8.dll

LUA_SRCS := $(filter-out $(LUA_DIR)/lua.c $(LUA_DIR)/luac.c $(LUA_DIR)/onelua.c, $(wildcard $(LUA_DIR)/*.c))
LUA_OBJS := $(patsubst $(LUA_DIR)/%.c,$(LUA_OBJ_DIR)/%.o,$(LUA_SRCS))

SRCS := dinput8_proxy.cpp \
	../core/addresses.cpp \
	../core/mod_registry.cpp \
	../core/mode_registry.cpp \
	../core/lua_runtime.cpp \
	../core/texture_loader.cpp \
	../core/core_qol.cpp \
	../core/update_checker.cpp \
	../modules/camera_shake/camera_shake.cpp \
	../modules/hitstop/hitstop.cpp \
	../modules/rapid_play/rapid_play.cpp \
	../modules/restored_content/restored_content.cpp \
	../modules/wild_modes/wild_modes.cpp \
	../modules/weapon_fusion/weapon_fusion.cpp \
	../modules/visual_remaster/visual_remaster.cpp \
	../modules/smart_ai/smart_ai.cpp \
	../modules/controls_fix/controls_fix.cpp
LIBS := $(LUA_LIB) -lgdiplus -lopengl32 -lgdi32

all: $(TARGET)

$(OUT_DIR) $(LUA_OBJ_DIR):
	mkdir -p $@

$(LUA_OBJ_DIR)/%.o: $(LUA_DIR)/%.c | $(LUA_OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(LUA_LIB): $(LUA_OBJS) | $(OUT_DIR)
	$(AR) rcs $@ $^

$(TARGET): $(SRCS) $(LUA_LIB) ../core/addresses.h ../core/mod_registry.h ../core/mode_registry.h ../core/lua_runtime.h ../core/texture_loader.h ../core/core_qol.h ../core/update_checker.h ../modules/camera_shake/camera_shake.h ../modules/hitstop/hitstop.h ../modules/rapid_play/rapid_play.h ../modules/restored_content/restored_content.h ../modules/wild_modes/wild_modes.h ../modules/weapon_fusion/weapon_fusion.h ../modules/visual_remaster/visual_remaster.h ../modules/smart_ai/smart_ai.h ../modules/controls_fix/controls_fix.h dinput8_proxy.def | $(OUT_DIR)
	$(CXX) $(CXXFLAGS) -I.. -I$(LUA_DIR) $(SRCS) dinput8_proxy.def -o $(TARGET) -Wl,--kill-at $(LIBS)

clean:
	rm -f $(TARGET)

distclean:
	rm -rf $(TARGET) $(LUA_LIB) $(LUA_OBJ_DIR)

.PHONY: all clean distclean
