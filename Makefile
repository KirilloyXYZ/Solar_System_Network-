CXX = clang++
CPPFLAGS += -Ithird_party/cspice/include
LIBS = third_party/cspice/lib/cspice.a
FLAGS = -std=c++17 -Wall -Wextra -Wpedantic -O2 -g
SAN = -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
HEADERS = $(wildcard lab1/*.hpp lab2/*.hpp graph/*.hpp network/*.hpp routing/*.hpp simulation/*.hpp physics/*.hpp experiments/*.hpp tests/*.hpp)
CORE = $(wildcard network/*.cpp routing/*.cpp simulation/*.cpp physics/*.cpp experiments/Experiments.cpp)
.PHONY: all run tests run_tests check clean
all: gui
build:
	mkdir -p build
tests: build/tests
build/tests: tests/tests.cpp $(HEADERS) $(CORE) Makefile | build
	$(CXX) $(FLAGS) $(CPPFLAGS) $< $(CORE) $(LIBS) -o $@
run_tests: tests
	./build/tests
check: | build
	$(CXX) $(FLAGS) $(CPPFLAGS) $(SAN) tests/tests.cpp $(CORE) $(LIBS) -o build/check
	./build/check
clean:
	rm -rf build
include Application.mk
