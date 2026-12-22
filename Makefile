CXX ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
PYTHON ?= python3

.PHONY: all benchmark clean

all: main

main: main.cpp Makefile
	$(CXX) $(CPPFLAGS) -std=c++11 $(CXXFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@

benchmark: main
	$(PYTHON) benchmark.py

clean:
	$(RM) main
