CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -Iinclude
HEADER := include/gclab/gclab.hpp
EXAMPLES := $(patsubst examples/%.cpp,build/%,$(wildcard examples/*.cpp))
.PHONY: all run test bench examples sanitize
all: build/my_code build/template_blank build/tests build/benchmarks examples
build:
	mkdir -p build
build/my_code: playground/my_code.cpp $(HEADER) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
build/template_blank: playground/template_blank.cpp $(HEADER) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
build/tests: tests/tests.cpp $(HEADER) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
build/benchmarks: bench/benchmarks.cpp $(HEADER) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
build/%: examples/%.cpp examples/item.hpp $(HEADER) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
run: build/my_code
	./build/my_code
test: build/tests
	./build/tests
bench: build/benchmarks
	./build/benchmarks
examples: $(EXAMPLES)
sanitize:
	sh tools/sanitize.sh
