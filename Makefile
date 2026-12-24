CC      ?= cc
CFLAGS  ?= -O2 -g
WARN    := -std=c11 -Wall -Wextra -Werror -fno-strict-aliasing
C99_WARN := -std=c99 -Wall -Wextra -Werror -fno-strict-aliasing
SAN     := -std=c99 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Werror -fno-strict-aliasing

INC     := -Imugfx/desktop/external/vulkan/include -Imugfx/desktop -Imugfx/mu_lib -Isrc
LIBS    := -lm -ldl -lpthread
DEPEND  := -MMD -MP

DOMAIN_SRC := src/board.c src/rules.c src/vm.c src/puzzles.c src/solver.c src/gen.c src/chapters.c src/progress.c src/app.c
DOMAIN_OBJ := build/board.o build/rules.o build/vm.o build/puzzles.o build/solver.o build/gen.o build/chapters.o build/progress.o build/app.o
DOMAIN_HDR := src/board.h src/rules.h src/vm.h src/puzzles.h src/solver.h src/gen.h src/chapters.h src/progress.h src/app.h

GLFW_DIR := mugfx/desktop/external/glfw
GLFW_SRC := context init input monitor platform vulkan window egl_context osmesa_context \
            null_init null_monitor null_window null_joystick \
            posix_module posix_time posix_thread posix_poll linux_joystick

ifeq ($(WAYLAND),1)
WINDOW_SYSTEM  := wayland
GLFW_SRC       += wl_init wl_monitor wl_window
GLFW_FLAGS     := -D_GLFW_WAYLAND -DHAVE_MEMFD_CREATE -Ibuild/wayland
PLATFORM_FLAGS := -DPLATFORM_NO_LIBDECOR
else
WINDOW_SYSTEM  := x11
GLFW_SRC       += x11_init x11_monitor x11_window xkb_unicode glx_context
GLFW_FLAGS     := -D_GLFW_X11
PLATFORM_FLAGS :=
endif
GLFW_OBJ := $(GLFW_SRC:%=build/glfw/%.o)

.PHONY: all run shot test syntax check clean FORCE

all: build/app

build/app: build/main.o $(DOMAIN_OBJ) build/sfx.o build/platform.o build/fg.o build/vk.o build/text.o build/mu.o $(GLFW_OBJ)
	$(CC) $^ -o $@ $(LIBS)

build/main.o: src/main.c $(DOMAIN_HDR) src/sfx.h Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(INC) $(DEPEND) -c $< -o $@

build/board.o: src/board.c src/board.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/rules.o: src/rules.c src/rules.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/vm.o: src/vm.c src/vm.h src/board.h src/rules.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/puzzles.o: src/puzzles.c src/puzzles.h src/vm.h src/board.h src/rules.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/solver.o: src/solver.c src/solver.h src/puzzles.h src/vm.h src/board.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/gen.o: src/gen.c src/gen.h src/solver.h src/puzzles.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/chapters.o: src/chapters.c src/chapters.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/progress.o: src/progress.c src/progress.h src/chapters.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/app.o: src/app.c $(DOMAIN_HDR) src/sfx.h Makefile | build
	$(CC) $(CFLAGS) $(C99_WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/sfx.o: src/sfx.c src/sfx.h Makefile | build
	$(CC) $(CFLAGS) $(WARN) -Imugfx/mu_lib -Isrc $(DEPEND) -c $< -o $@

build/platform.o: mugfx/desktop/platform.c Makefile build/window-system | build
	$(CC) $(CFLAGS) $(WARN) $(INC) $(PLATFORM_FLAGS) $(DEPEND) -c $< -o $@

build/vk.o: mugfx/desktop/vk.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(INC) $(DEPEND) -c $< -o $@

build/fg.o: mugfx/desktop/fg.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(INC) $(DEPEND) -c $< -o $@

build/text.o: mugfx/desktop/text.c mugfx/desktop/text.h Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(INC) $(DEPEND) -c $< -o $@

build/mu.o: mugfx/mu_lib/mu.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(DEPEND) -c $< -o $@

build/glfw/%.o: $(GLFW_DIR)/src/%.c Makefile build/window-system | build/glfw
	$(CC) $(CFLAGS) -std=c99 -w $(GLFW_FLAGS) -D_DEFAULT_SOURCE -I$(GLFW_DIR)/include $(DEPEND) -c $< -o $@

PROTOCOLS := $(patsubst $(GLFW_DIR)/deps/wayland/%.xml,build/wayland/%-client-protocol,$(wildcard $(GLFW_DIR)/deps/wayland/*.xml))
ifeq ($(WAYLAND),1)
$(GLFW_OBJ): | $(PROTOCOLS:%=%.h) $(PROTOCOLS:%=%-code.h)
endif

build/wayland/%-client-protocol.h: $(GLFW_DIR)/deps/wayland/%.xml | build/wayland
	wayland-scanner client-header $< $@

build/wayland/%-client-protocol-code.h: $(GLFW_DIR)/deps/wayland/%.xml | build/wayland
	wayland-scanner private-code $< $@

build/window-system: FORCE | build
	@echo $(WINDOW_SYSTEM) | cmp -s - $@ || echo $(WINDOW_SYSTEM) > $@

build build/glfw build/wayland:
	mkdir -p $@

test: | build
	$(CC) $(SAN) -Imugfx/mu_lib -Isrc $(DOMAIN_SRC) tests/test_app.c -o build/test_app -lm -lpthread
	$(CC) $(SAN) -Imugfx/mu_lib -Isrc src/board.c src/rules.c src/vm.c tests/test_vm.c -o build/test_vm -lm
	$(CC) $(SAN) -Imugfx/mu_lib -Isrc src/board.c src/rules.c src/vm.c src/puzzles.c src/solver.c src/gen.c src/chapters.c src/progress.c tests/test_solver_gen.c -o build/test_solver_gen -lm -lpthread
	LD_PRELOAD= ./build/test_app
	LD_PRELOAD= ./build/test_vm
	LD_PRELOAD= ./build/test_solver_gen

syntax:
	$(CC) $(WARN) $(INC) -fsyntax-only src/main.c
	$(CC) $(C99_WARN) -Imugfx/mu_lib -Isrc -fsyntax-only $(DOMAIN_SRC) tests/test_app.c tests/test_vm.c tests/test_solver_gen.c

run: build/app
	./build/app

shot: build/app
	./build/app --shot build/shot.png

check: test shot
	$(MAKE) -C mugfx check

clean:
	rm -rf build

FORCE:

-include $(wildcard build/*.d build/glfw/*.d)
