# sash

sash ("sane shell") is a compiler/interpreter project combining shell commands
with expressions, functions, and structured control flow.

## Install dependencies on Linux

You need a C++20-capable `g++`, GNU Make with grouped-target support (4.3 or
newer), Flex, Bison, and Bash.

On Ubuntu or Debian:

```sh
sudo apt update
sudo apt install build-essential flex bison
```

On Fedora:

```sh
sudo dnf install gcc-c++ make flex bison bash
```

Optional: install `bear` if you want the build to generate
`compile_commands.json` for an editor using clangd. It is not required to build.

## Build

Run these commands from the directory containing this README and the Makefile:

```sh
make
```

The executable is `build/sashcheck`. Flex and Bison generate the lexer and parser
in `build/`; no separate generation step is needed.

To rebuild from scratch:

```sh
make clean
make
```

If Bear is installed but causes problems, bypass it with `make BEAR=`.

## Try sash

Run a script file:

```sh
./build/sashcheck tests/basic.sash
```

Or create a small script and run it:

```sh
cat > /tmp/hello.sash <<'EOF'
/bin/echo hello
EOF
./build/sashcheck /tmp/hello.sash
```

Read a script from standard input:

```sh
printf '/bin/echo hello\n' | ./build/sashcheck
```

Start an interactive session:

```sh
./build/sashcheck -i
```

At the `sash>` prompt, enter sash code such as `/bin/echo hello`. Multiline
constructs show a continuation prompt, `...>`, until the input is complete.
Press **Ctrl+D** on an empty line to exit. Running `./build/sashcheck` without
arguments also selects interactive mode when standard input is a terminal.

See `tests/*.sash` for more syntax examples, including functions and commands.

## Run tests

Run the script-based suite:

```sh
make test
```

Build and run the unit tests in `tests/unit`:

```sh
make test-unit
```

## Source layout

- `src/syntax/`: lexer, parser, and AST.
- `src/check/`: types, symbols, scopes, and semantic checking.
- `src/eval/`: runtime bindings and evaluation.
- `src/common/`: shared values, source locations, and undo logging.
- `src/driver.cpp`: script and interactive entry points.
- `tests/`: sash programs and unit tests.
