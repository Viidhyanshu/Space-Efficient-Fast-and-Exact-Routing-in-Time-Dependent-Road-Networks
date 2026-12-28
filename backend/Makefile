CXX = clang++
CXXFLAGS = -std=c++20 -O3 -Wall -Wextra -Iinclude
TEST_CXXFLAGS = -std=c++20 -O2 -g -Wall -Wextra -Iinclude

GRAPH_SRCS = $(wildcard src/graph/*.cpp)
CCH_SRCS = $(wildcard src/cch/*.cpp)
ALGO_SRCS = $(wildcard src/algorithms/*.cpp)
UTIL_SRCS = $(wildcard src/utils/*.cpp)
API_SRCS = $(wildcard src/api/*.cpp)

CORE_SRCS = $(GRAPH_SRCS) $(CCH_SRCS) $(ALGO_SRCS) $(UTIL_SRCS) $(API_SRCS)
CORE_OBJS = $(CORE_SRCS:.cpp=.o)

TARGET = bin/routing_engine
TEST_BINS = $(patsubst tests/%.cpp,bin/tests/%,$(wildcard tests/*.cpp))

all:
	@if [ -f src/main.cpp ]; then $(MAKE) $(TARGET); else echo "No src/main.cpp yet — core objects ready."; fi

$(TARGET): src/main.cpp $(CORE_OBJS)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $^

run: $(TARGET)
	@if [ -f .env ]; then set -a && . ./.env && set +a; fi; ./$(TARGET) --port 8080 --grid 12 12

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

test: $(TEST_BINS)
	@for t in $(TEST_BINS); do echo "Running $$t..."; ./$$t || exit 1; done

bench: bin/benchmark_catchup
	./bin/benchmark_catchup

bin/benchmark_catchup: bench/benchmark_catchup.cpp $(CORE_OBJS)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $^

bin/tests/%: tests/%.cpp $(CORE_OBJS)
	@mkdir -p bin/tests
	$(CXX) $(TEST_CXXFLAGS) -o $@ $^

clean:
	rm -rf src/*/*.o src/*.o bin

.PHONY: all test clean
