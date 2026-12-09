#!/usr/bin/env bash
# GENIVI/COVESA CANdb as ported by qnx-ports: fuzz the CAN .dbc parser.
NAME=CANdb
REPO=https://github.com/qnx-ports/CANdb.git
COMMIT=eb33c39da049a41837f26fecb54173170a4d9e6e
source "$(dirname "$0")/../common.sh"

git -C "$SRC" submodule -q update --init --depth 1 3rdParty/spdlog 3rdParty/cpp-peglib

# CMake's configure_file() step: embed the grammar in a header.
GEN=$WORK/gen/$NAME; mkdir -p "$GEN"
{ printf '#ifndef DBC_GRAMMAR_HPP\n#define DBC_GRAMMAR_HPP\n#include <string>\n'
  printf 'std::string dbc_grammar = R"(\n'; cat "$SRC/src/dbc_grammar.peg"; printf ')";\n#endif\n'
} > "$GEN/dbc_grammar.hpp"

afl_build c++ fuzz_dbc "$HERE/fuzz_dbc.cpp" \
  "$SRC/src/dbcparser.cpp" "$SRC/src/parsererror.cpp" "$SRC/src/stringutils.cpp" \
  -std=gnu++17 -I"$SRC/src" -I"$GEN" -I"$SRC/3rdParty/cpp-peglib" \
  -I"$SRC/3rdParty/spdlog/include" -I"$SRC/3rdParty/expected"

cp "$SRC/tests/dbc/gm_global_a_chassis.dbc" "$SRC/tests/dbc/prop/comfort.dbc" "$OUT/seeds/"
