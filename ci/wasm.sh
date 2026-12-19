#!/bin/bash
#
#  ci/wasm.sh
#  testrixa
#
#  WebAssembly verification: the suite built with emcc and run on Node, once per
#  allocator. Run it inside an emscripten/emsdk image from the root of a
#  writable copy of the tree:
#
#    make wasm                  # pinned image, clean copy of the tree
#
#  Flags match a real consumer (C++20, -O2, wasm exceptions, growable memory,
#  no pthreads), so a pass here is a statement about that configuration, not a
#  convenient one.
#
#  Two things are platform facts rather than testrixa bugs, and both are
#  asserted here so a change in either is noticed:
#
#  1. -sMALLOC=mimalloc defines twelve of the C++ allocation operators as strong
#     symbols (Emscripten made mimalloc's alias forwarders weak but not the
#     nothrow/aligned forms written out with bodies), so any program that
#     replaces every operator -- the standard allows it, testrixa does it --
#     fails to link with "duplicate symbol". Link with
#     -Wl,--allow-multiple-definition: wasm-ld keeps the first definition,
#     which is the program's object file, and every form then reaches the
#     tracker. The script checks that the link still fails without the flag;
#     when Emscripten fixes it, that check fails and this note can go.
#
#  2. There are no threads without -pthread. concurrency::run reports itself as
#     unsupported (never clean) instead of throwing std::system_error out of the
#     runner; testThread.cpp asserts that contract on this target.
#

set -eu

MALLOCS="${*:-mimalloc dlmalloc}"

CXXSTD="-std=c++20 -fwasm-exceptions"
EMLDFLAGS="-fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB \
-sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=8MB -sENVIRONMENT=web,worker,node \
-Wl,--allow-multiple-definition"

echo "== toolchain =="
emcc --version | head -1
node --version

# Fails the script unless `cmd` exits with `want`.
expect_exit() {
    want=$1; shift
    set +e; "$@"; got=$?; set -e
    if [ "$got" != "$want" ]; then
        echo "FAIL: expected exit $want, got $got: $*"
        exit 1
    fi
}

for m in $MALLOCS; do
    echo
    echo "== emcc -sMALLOC=$m : suite =="
    make -C tests clean >/dev/null
    make -C tests CC=em++ CPPLAGS="$CXXSTD" \
        LDFLAGS="-sMALLOC=$m $EMLDFLAGS" TARGET=testAll.js
    ( cd tests && node testAll.js )         # basic + measure
    ( cd tests && node testAll.js --mem )   # memory phase
done

echo
echo "== exit codes through node =="
tmp=$(mktemp -d)
cat > "$tmp/fail.cpp" <<'EOF'
#define TEST_RUN_TERM
#include <testrixa/testrixa.h>
TESTCASE_BEGIN(mustFail)
TESTCASE_BASIC(mustFail) {
    TESTCASE_GROUP_START(fails) { CHECK(1 == 2); } TESTCASE_GROUP_END(fails)
    TESTCASE_RETURN
}
TESTCASE_MEASURE(mustFail) { TESTCASE_RETURN }
TESTCASE_END(mustFail)
EOF
em++ $CXXSTD -O2 -Iinclude -sMALLOC=dlmalloc $EMLDFLAGS -o "$tmp/fail.js" "$tmp/fail.cpp"
expect_exit 1 node "$tmp/fail.js" >/dev/null 2>&1
echo "a failing test exits 1"

echo
echo "== mimalloc operator conflict (see note 1) =="
cat > "$tmp/impl.cpp" <<'EOF'
#define TESTRIXA_MEMORY_IMPLEMENTATION
#include <testrixa/memory.h>
int* volatile sink;   // escapes, so -O2 cannot elide the pair ([expr.new]/10)
int main() {
    const auto r = testrixa::memory::measure([]{ sink = new int; delete sink; });
    return r.allocations == 1 && r.frees == 1 ? 0 : 1;
}
EOF
expect_exit 1 em++ $CXXSTD -O2 -Iinclude -sMALLOC=mimalloc -o "$tmp/impl.js" "$tmp/impl.cpp" 2>/dev/null
echo "without --allow-multiple-definition: link fails (still an Emscripten issue)"
em++ $CXXSTD -O2 -Iinclude -sMALLOC=mimalloc $EMLDFLAGS -o "$tmp/impl.js" "$tmp/impl.cpp"
node "$tmp/impl.js"
echo "with it: links, and the allocation reaches the tracker"

rm -rf "$tmp"
echo
echo "wasm: all passed"
