# ============================= INTERWEAVE BUILD =============================
# make            build the library, benchmarks (full and _small), tests and tools into build/
# make test       build everything and run the full test suite (build/tools/run_tests)
# make clean      remove build/

CXX      := g++
CC       := gcc
CXXFLAGS := -std=c++17 -Wall -Wextra -O2 -g -fPIC -I. -Iinclude -pthread
CFLAGS   := -std=c11 -Wall -Wextra -O2 -g -pthread
LDLIBS   := -ldl -pthread
BUILD    := build

# ---------------------------- CORE LIBRARY ----------------------------
CORE_SRCS := $(wildcard kernel/*.cpp sched/*.cpp explore/*.cpp analyze/*.cpp)
CORE_OBJS := $(CORE_SRCS:%.cpp=$(BUILD)/%.o)
LIB_SRCS := $(CORE_SRCS) $(filter-out launcher/main.cpp, $(wildcard launcher/*.cpp))
LIB_OBJS := $(LIB_SRCS:%.cpp=$(BUILD)/%.o)
LIB      := $(BUILD)/libinterweave.a
MAIN_OBJ := $(BUILD)/launcher/main.o

# ---------------------------- PROGRAMS UNDER TEST ----------------------------
# every bench/X.cpp gives build/bench/X and build/bench/X_small (compiled with -DIW_SMALL)
BENCH_SRCS  := $(wildcard bench/*.cpp)
BENCH_BINS  := $(BENCH_SRCS:bench/%.cpp=$(BUILD)/bench/%)
SMALL_BINS  := $(BENCH_SRCS:bench/%.cpp=$(BUILD)/bench/%_small)
TPROG_SRCS  := $(wildcard tests/progs/*.cpp)
TPROG_BINS  := $(TPROG_SRCS:tests/progs/%.cpp=$(BUILD)/tests/%)

# ---------------------------- UNIT TESTS AND TOOLS (own main) ----------------------------
UNIT_SRCS := $(wildcard tests/*.cpp)
UNIT_BINS := $(UNIT_SRCS:tests/%.cpp=$(BUILD)/tests/unit_%)
TOOL_SRCS := $(wildcard tools/*.cpp)
TOOL_BINS := $(TOOL_SRCS:tools/%.cpp=$(BUILD)/tools/%)

# ---------------------------- PTHREAD SHIM AND DEMOS ----------------------------
SHIM_SRCS := $(wildcard shim/*.cpp)
SHIM_OBJS := $(SHIM_SRCS:%.cpp=$(BUILD)/%.o)
SHIM_LIB  := $(if $(SHIM_SRCS),$(BUILD)/libiwshim.so)
DEMO_SRCS := $(wildcard bench/*.c)
DEMO_BINS := $(DEMO_SRCS:bench/%.c=$(BUILD)/demo/%)

ALL := $(LIB) $(BENCH_BINS) $(SMALL_BINS) $(TPROG_BINS) $(UNIT_BINS) $(TOOL_BINS) $(SHIM_LIB) $(DEMO_BINS)

.PHONY: all clean test
.SECONDARY:

all: $(ALL)

test: all
	./$(BUILD)/tools/run_tests


$(LIB): $(LIB_OBJS)
	@mkdir -p $(dir $@)
	rm -f $@
	ar rcs $@ $^

# compile any .cpp into build/<same path>.o, recording header dependencies in a .d file
$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# small variants of the benchmarks
$(BUILD)/bench/%_small.o: bench/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -DIW_SMALL -MMD -MP -c $< -o $@

$(BUILD)/bench/%: $(BUILD)/bench/%.o $(MAIN_OBJ) $(LIB)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/tests/unit_%: $(BUILD)/tests/%.o $(LIB)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/tests/%: $(BUILD)/tests/progs/%.o $(MAIN_OBJ) $(LIB)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/tools/%: $(BUILD)/tools/%.o $(LIB)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# the shim bundles the kernel and explorer (not the launcher, which needs iw_main) into one library
$(BUILD)/libiwshim.so: $(SHIM_OBJS) $(CORE_OBJS)
	$(CXX) $(CXXFLAGS) -shared -Wl,-z,defs -o $@ $^ $(LDLIBS)

# demo C programs are ordinary pthread programs: plain gcc, no interweave headers
$(BUILD)/demo/%: bench/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $< -o $@

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
