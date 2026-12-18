EXE      ?= klystron
CXX      ?= clang++
ARCH     ?= native
EVALFILE ?= nets/default.nnue

SOURCES  := $(wildcard src/*.cpp)
HEADERS  := $(wildcard src/*.h)
CXXFLAGS := -std=c++20 -O3 -DNDEBUG -Wall -Wextra -Wshadow -pthread -Isrc/fathom
LDFLAGS  := -pthread

# ARCH=x86-64-v3 for AVX2, x86-64-v2 for older x86 CPUs.
ifneq ($(ARCH),)
    CXXFLAGS += -march=$(ARCH)
endif

# The default network, if there is one, is built into the binary.
ifneq ($(wildcard $(EVALFILE)),)
    CXXFLAGS += -DKLYSTRON_NET='"$(EVALFILE)"'
endif

ifeq ($(OS),Windows_NT)
    LDFLAGS += -static
endif

$(EXE): $(SOURCES) $(HEADERS) $(wildcard $(EVALFILE))
	$(CXX) $(CXXFLAGS) $(SOURCES) $(LDFLAGS) -o $(EXE)

clean:
	rm -f $(EXE) $(EXE).exe

.PHONY: clean
