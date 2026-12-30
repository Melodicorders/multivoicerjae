#!/bin/bash
# build.sh linux|win|demo
cd "$(dirname "$0")"; T=$1; W=""; [ $T = win ] && W="CROSS_COMPILING=true WINDOWS=true CC=x86_64-w64-mingw32-gcc-posix CXX=x86_64-w64-mingw32-g++-posix AR=x86_64-w64-mingw32-ar"
[ $T = demo ] && export DEMO=1; BT="vst3"; [ $T = demo ] && BT="jack"; [ "$2" ] && BT="$2"
rm -rf build ../build ../bin ../dpf/build; if [ ! -d /tmp/dgl-$T ]; then make -C ../dpf/dgl clean $W >/dev/null 2>&1; make -C ../dpf/dgl opengl $W 2>&1 | grep -E " error|Creating"; mkdir -p /tmp/dgl-$T; cp ../dpf/build/libdgl-opengl.a /tmp/dgl-$T/ 2>/dev/null || cp $(find ../dpf -name "libdgl-opengl.a" | head -1) /tmp/dgl-$T/; else mkdir -p ../dpf/build ../build; cp /tmp/dgl-$T/libdgl-opengl.a ../build/; fi
mkdir -p ../build; cp /tmp/dgl-$T/libdgl-opengl.a ../build/; make $W BUILD_TARGETS="$BT" 2>&1 | grep -E " error|Creating|undefined|Error"; rm -rf bin-$T; mv ../bin bin-$T; find bin-$T -type f | xargs ls -la | cut -c20-
