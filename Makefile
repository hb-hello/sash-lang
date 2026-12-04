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

.PHONY: all test clean

all: $(BUILD)/sashcheck

$(BUILD)/sashcheck: src/driver.cpp $(SOURCES) $(GENERATED) $(HEADERS) $(BUILD)/parser.hpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ src/driver.cpp $(SOURCES) $(GENERATED)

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
