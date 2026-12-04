CXX = g++
CXXFLAGS = -std=c++20 -Wall -Wextra -Werror -g
LEX = flex
YACC = bison

# Sources live in one folder per phase; everything generated goes in build/.
# Each folder is on the include path, so #include "Ast.h" works anywhere.
SRC_DIRS = src/common src/syntax src/check src/eval
BUILD = build
CPPFLAGS = $(addprefix -I,$(SRC_DIRS)) -I$(BUILD)

SOURCES = $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.C))
HEADERS = $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.h))
GENERATED = $(BUILD)/parser.cpp $(BUILD)/lexer.cpp

# The whole program is one g++ command that compiles every source, so running
# that command under bear rewrites compile_commands.json (for clangd) with every
# file on each rebuild; it can't go stale. Skipped if bear isn't installed.
# The compiler is given by full path so clangd can find its system headers.
BEAR := $(shell command -v bear 2>/dev/null)
ifneq ($(BEAR),)
RUN_CXX = $(BEAR) --output compile_commands.json -- $(shell command -v $(CXX))
else
RUN_CXX = $(CXX)
endif

.PHONY: all test clean

all: $(BUILD)/sashcheck

$(BUILD)/sashcheck: src/driver.cpp $(SOURCES) $(GENERATED) $(HEADERS) $(BUILD)/parser.hpp
	$(RUN_CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ src/driver.cpp $(SOURCES) $(GENERATED)

$(BUILD)/parser.cpp $(BUILD)/parser.hpp &: src/syntax/parser.y src/syntax/Ast.h \
                                          src/common/ProgramElem.h src/common/Value.h | $(BUILD)
	$(YACC) --defines=$(BUILD)/parser.hpp --output=$(BUILD)/parser.cpp $<

$(BUILD)/lexer.cpp: src/syntax/lexer.l $(BUILD)/parser.hpp | $(BUILD)
	$(LEX) --outfile=$@ $<

$(BUILD):
	mkdir -p $@

test: $(BUILD)/sashcheck
	bash tests/run-tests.sh ./$(BUILD)/sashcheck tests

clean:
	rm -rf $(BUILD)
