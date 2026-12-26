# Thin wrapper over CMakeLists.txt for Linux and macOS (the real build; Windows: tools/win/build.bat).
# Needs tools/fetch-deps.sh once (Dawn prebuilt + SDL3 + fonts into build/deps); `make` runs it if missing.
# CMake build dir: build/obj. Executables: build/ffd and build/ffd-headless. CMAKE_GENERATOR=Ninja make works too.
CMAKE ?= $(shell test -x .venv/bin/cmake && echo .venv/bin/cmake || echo cmake)
BUILD = build/obj
JOBS ?= $(shell getconf _NPROCESSORS_ONLN)
# Test-only environment hooks (src/runtime/testhooks.h, Fable 6.3): ON for dev builds, OFF for release packages (make dist,
# tools/linux/package.sh pass TEST_HOOKS=OFF). Every make sets the cached CMake option to this value, so the next plain make after a
# package build is a test build again (a switch rebuilds only the few files that include testhooks.h).
TEST_HOOKS ?= ON
# extra configure options, e.g. CI: CMAKE_ARGS=-DFFD_GENERATE=OFF (build/gen decrypted from the codegen job, no orig/)
CMAKE_ARGS ?=
hooks_sync = grep -qx 'FFD_TEST_HOOKS:BOOL=$(TEST_HOOKS)' $(1)/CMakeCache.txt || $(CMAKE) -DFFD_TEST_HOOKS=$(TEST_HOOKS) $(1) >/dev/null
DAWN  = build/deps/dawn/lib/libwebgpu_dawn.a

all: $(BUILD)/CMakeCache.txt v113engine
	$(call hooks_sync,$(BUILD))
	$(CMAKE) --build $(BUILD) --parallel $(JOBS)

# macOS: the 1.1.3 engine object linked into build/ffd (docs/LAUNCHER.md section 6), built in build/v113-hook when dynarmic is fetched
# (tools/v113/fetch-dynarmic.sh); without it build/ffd plays 1.2.0 only (CMake option FFD_WITH_V113 is then OFF).
V113 = build/v113-hook
# Linux: the engine library build/v113-hook/libffd113.so, copied next to build/ffd and loaded at run time.
v113engine: | $(BUILD)/CMakeCache.txt  # (the configure step makes build/gen, which the engine includes)
	@if [ "`uname`" = Darwin ] && [ -f build/third_party/dynarmic/CMakeLists.txt ]; then \
	  test -f $(V113)/CMakeCache.txt || $(CMAKE) -S src/v113 -B $(V113) -G Ninja -DCMAKE_BUILD_TYPE=Release || exit 1; \
	  $(call hooks_sync,$(V113)) || exit 1; \
	  $(CMAKE) --build $(V113) --target ffd113engine || exit 1; fi
	@if [ "`uname`" = Linux ] && [ -f build/third_party/dynarmic/CMakeLists.txt ]; then \
	  test -f $(V113)/CMakeCache.txt || $(CMAKE) -S src/v113 -B $(V113) -G Ninja -DCMAKE_BUILD_TYPE=Release || exit 1; \
	  $(call hooks_sync,$(V113)) || exit 1; \
	  $(CMAKE) --build $(V113) --target ffd113 --parallel $(JOBS) || exit 1; fi

SDL3  = build/deps/sdl3/lib/libSDL3.a

# One fetch at a time: with `make -j` a two-target rule ran tools/fetch-deps.sh twice in parallel (both
# writing build/deps/dawn.tmp). SDL3 depends on Dawn, so the first fetch (which gets both) always finishes
# before the second rule runs; fetch-deps.sh skips what is already there, so the second is a no-op.
# (Grouped targets `&:` need GNU make 4.3; macOS ships 3.81.)
$(DAWN):
	tools/fetch-deps.sh
$(SDL3): $(DAWN)
	@test -f $@ || tools/fetch-deps.sh

# a failed configure (no orig/, no .venv) must not leave CMakeCache.txt behind, or the next make skips it
$(BUILD)/CMakeCache.txt: $(DAWN) $(SDL3)
	$(CMAKE) -S . -B $(BUILD) $(CMAKE_ARGS) || { rm -f $@; exit 1; }

# macOS: build/FFDimensions.app (ad-hoc signed); dist: zip + dmg in build/dist/ (tools/package-macos.sh)
dist: TEST_HOOKS = OFF
app dist: all
	$(CMAKE) --build $(BUILD) --target $@

# generated C only (tools/win/build.sh uses these; no deps needed)
build/gen/funcs.h: tools/recomp/ffdrecomp.py orig/lib/arm64-v8a/libjniproxy.so analysis/functions.tsv analysis/jumptables.txt
	$(CMAKE) -DPY=$(CURDIR)/.venv/bin/python -DSRC=$(CURDIR) -DOUT=$(CURDIR)/build/gen -P tools/run-generator.cmake

build/gen/import_hashes.h: config/ffd-1.2.0.sha256 config/ffd-1.2.0-extracted.sha256 config/ffd-1.2.0-contents.txt config/ffd-1.1.3.sizes tools/mkhashes.sh
	tools/mkhashes.sh

# coverage build (docs/COVERAGE.md): generated C in build/gen-cov, objects in build/obj-cov, build/ffd-headless-cov + build/ffd-cov
cov: build/obj-cov/CMakeCache.txt
	$(CMAKE) --build build/obj-cov --parallel $(JOBS)
build/obj-cov/CMakeCache.txt: $(DAWN) $(SDL3)
	$(CMAKE) -S . -B build/obj-cov -DFFD_COVERAGE=ON || { rm -f $@; exit 1; }

clean:
	rm -rf $(BUILD) build/ffd-headless build/ffd
.PHONY: all v113engine app dist cov clean
