CXX = g++
CXXFLAGS = -std=c++20 -Wall -Wextra -Werror -g
LEX = flex
YACC = bison

# Sources live in one folder per phase; everything generated goes in build/.
# Each folder is on the include path, so #include "Ast.h" works anywhere.
SRC_DIRS = src/common src/context src/syntax src/check src/eval
BUILD = build
CPPFLAGS = $(addprefix -I,$(SRC_DIRS)) -I$(BUILD)

SOURCES = $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.C))
HEADERS = $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.h))
GENERATED = $(BUILD)/parser.cpp $(BUILD)/lexer.cpp
UNIT_TESTS = $(patsubst tests/unit/%.cpp,$(BUILD)/tests/unit/%,\
                       $(wildcard tests/unit/*.cpp))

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

.PHONY: all test test-unit test-sigint test-redirection clean

all: $(BUILD)/sashcheck

$(BUILD)/sashcheck: src/driver.cpp $(SOURCES) $(GENERATED) $(HEADERS) $(BUILD)/parser.hpp
	$(RUN_CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ src/driver.cpp $(SOURCES) $(GENERATED)

$(BUILD)/parser.cpp $(BUILD)/parser.hpp &: src/syntax/parser.y src/syntax/Ast.h \
                                          src/common/ProgramElem.h src/common/Value.h src/check/Literal.h | $(BUILD)
	$(YACC) --defines=$(BUILD)/parser.hpp --output=$(BUILD)/parser.cpp $<

$(BUILD)/lexer.cpp: src/syntax/lexer.l $(BUILD)/parser.hpp | $(BUILD)
	$(LEX) --outfile=$@ $<

$(BUILD):
	mkdir -p $@

test: $(BUILD)/sashcheck
	bash tests/run-tests.sh ./$(BUILD)/sashcheck tests

test-sigint: $(BUILD)/sashcheck
	python3 tests/sigint.py ./$(BUILD)/sashcheck

test-redirection: $(BUILD)/sashcheck
	python3 tests/redirection.py ./$(BUILD)/sashcheck

# Each unit test supplies main(); list its implementation dependencies here.
$(BUILD)/tests/unit/values: src/common/Value.C
$(BUILD)/tests/unit/value-ops: src/common/Value.C src/common/ValueOps.C
$(BUILD)/tests/unit/undo-log: src/common/UndoLog.C
$(BUILD)/tests/unit/bindings: src/common/UndoLog.C
$(BUILD)/tests/unit/scopes: src/common/UndoLog.C
$(BUILD)/tests/unit/cmd-finder: src/eval/CmdFinder.C
$(BUILD)/tests/unit/cmd-runner: src/eval/CmdRunner.C src/eval/CmdFinder.C \
  src/common/Value.C src/common/ValueOps.C
$(BUILD)/tests/unit/types: src/common/UndoLog.C src/check/Type.C
$(BUILD)/tests/unit/function-check $(BUILD)/tests/unit/function-eval $(BUILD)/tests/unit/builtins: src/common/UndoLog.C src/check/Literal.C \
  src/syntax/Ast.C src/check/Check.C src/check/CheckContext.C src/check/Type.C \
  src/common/Builtins.C src/eval/Eval.C src/eval/EvalHelpers.C \
  src/eval/CmdRunner.C src/eval/CmdFinder.C \
  src/common/Value.C src/common/ValueOps.C

$(BUILD)/tests/unit/%: tests/unit/%.cpp $(HEADERS) | $(BUILD)/tests/unit
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -UNDEBUG -o $@ $(filter %.cpp %.C,$^)

$(BUILD)/tests/unit:
	mkdir -p $@

test-unit: $(UNIT_TESTS)
	@set -e; for test in $(UNIT_TESTS); do "./$$test"; echo "$$test passed"; done

clean:
	rm -rf $(BUILD)
