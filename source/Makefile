NAME = Multivoicer
CXXFLAGS += -std=gnu++17 -Wno-misleading-indentation $(if $(DEMO),-DMV_DEMO)
FILES_DSP = Multivoicer.cpp
FILES_UI = UI.cpp
UI_TYPE = opengl
USE_NANOVG = true
include ../dpf/Makefile.plugins.mk
TARGETS += $(BUILD_TARGETS)
all: $(TARGETS)
