# W2MXL Shack Board simulator: the firmware's portable core (src/core) + a local web server on the Mac.
#   make            build ./sb-sim
#   make run        build and serve http://localhost:8064 (setup page from ../data, full API, feeds from fixtures)
#   make frames     regenerate ../webdev/frames.json (the web mock's preview frames)
#   make clean
CXX ?= clang++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall -Wextra -pthread -I../include -I../src -I../src/core -Ivendor
LDFLAGS += -pthread -lcurl

CORE_SRC := $(wildcard ../src/core/*.cpp) $(wildcard ../src/core/screens/*.cpp)
SRC := main.cpp $(CORE_SRC)
HDR := $(wildcard ../include/*.h) $(wildcard ../src/core/*.h) $(wildcard ../src/core/screens/*.h)

sb-sim: schema $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(SRC) -o $@ $(LDFLAGS)

# Same generator the PlatformIO builds run (writes only when ../webdev/schema.json changed).
schema:
	@python3 ../tools/gen_schema.py

run: sb-sim
	./sb-sim

frames: sb-sim
	./sb-sim --dump-frames ../webdev/frames.json

clean:
	rm -f sb-sim

.PHONY: schema run frames clean
