CXX := g++

SRC_DIRS := $(shell find src -type d)
INCLUDES := $(addprefix -I,$(SRC_DIRS))

CXXFLAGS := -std=c++17 -I./ -I./src $(INCLUDES) -I./imgui -I./imgui/backends \
    -IC:/msys64/mingw32/include

LDFLAGS := -LC:/msys64/mingw32/lib \
    -lglfw3 -lportaudio -lopengl32 -lgdi32 -luser32 -lshell32 -lkernel32

IMGUI_DIR := imgui
IMGUI_SRCS := \
    $(IMGUI_DIR)/imgui.cpp \
    $(IMGUI_DIR)/imgui_draw.cpp \
    $(IMGUI_DIR)/imgui_widgets.cpp \
    $(IMGUI_DIR)/imgui_tables.cpp \
    $(IMGUI_DIR)/backends/imgui_impl_glfw.cpp \
    $(IMGUI_DIR)/backends/imgui_impl_opengl3.cpp

SRC := main.cpp
OBJS := $(SRC:.cpp=.o) $(IMGUI_SRCS:.cpp=.o)

all: main.exe

main.exe: $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	find . -name "*.o" -type f -delete
	rm -f $(TARGET)
