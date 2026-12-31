PRODUCT   := GLKGraphicsPatch
VER       := 0.1.0
SDK       := deps/MacKernelSDK
LILU      := deps/Lilu/Lilu
OUT       := build
OBJ       := $(OUT)/obj
KEXT      := $(OUT)/$(PRODUCT).kext
CONTENTS  := $(KEXT)/Contents

COMMON_FLAGS := -arch x86_64 -target x86_64-apple-macos10.14 \
	-mkernel -nostdinc -fno-builtin -fno-common -mno-red-zone -fno-stack-protector \
	-O2 -Wall -Wextra -Wno-unused-parameter \
	-DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT \
	-DPRODUCT_NAME=$(PRODUCT) -DMODULE_VERSION=$(VER) \
	-I$(SDK)/Headers -I$(LILU) -Isrc

CXX_FLAGS := -std=c++17 -fno-rtti -fno-exceptions -fapple-kext -Wno-inconsistent-missing-override

OBJS := $(OBJ)/kern_start.o $(OBJ)/DisplayEngine.o $(OBJ)/Accelerator.o $(OBJ)/bmi2hook.o $(OBJ)/UserIgcPatch.o $(OBJ)/plugin_start.o $(OBJ)/kmod_info.o

.PHONY: all clean

all: $(CONTENTS)/MacOS/$(PRODUCT) $(CONTENTS)/Info.plist
	@echo "Built $(KEXT)"

$(OBJ):
	mkdir -p $(OBJ) $(CONTENTS)/MacOS

$(OBJ)/kern_start.o: src/kern_start.cpp src/DisplayEngine.hpp src/Accelerator.hpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/DisplayEngine.o: src/DisplayEngine.cpp src/DisplayEngine.hpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/Accelerator.o: src/Accelerator.cpp src/Accelerator.hpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/bmi2hook.o: src/bmi2hook.cpp src/bmi2hook.hpp src/bmi2emu.hpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/UserIgcPatch.o: src/UserIgcPatch.cpp src/UserIgcPatch.hpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/plugin_start.o: $(LILU)/Library/plugin_start.cpp | $(OBJ)
	clang++ $(COMMON_FLAGS) $(CXX_FLAGS) -c $< -o $@

$(OBJ)/kmod_info.o: src/kmod_info.c | $(OBJ)
	clang $(COMMON_FLAGS) -c $< -o $@

$(CONTENTS)/MacOS/$(PRODUCT): $(OBJS)
	clang++ -arch x86_64 -target x86_64-apple-macos10.14 -nostdlib \
		-Xlinker -kext -Xlinker -no_uuid \
		$(OBJS) $(SDK)/Library/x86_64/libkmod.a -lcc_kext -o $@

$(CONTENTS)/Info.plist: src/Info.plist | $(OBJ)
	cp $< $@

clean:
	rm -rf $(OUT)
