#!/usr/bin/env bash
# SampleMorphz: the probe and the files test under ASan/UBSan, and the files test under TSan. Linux or WSL, from the project folder:
#   python tools/files_test.py   then   wsl -- bash tools/check_linux.sh
set -u
F="-std=c++17 -g -I../../framework -Isrc"
mkdir -p build/linux/san
g++ $F -O1 -fsanitize=address,undefined -fno-omit-frame-pointer tests/probe.cpp -o build/linux/san/probe -lpthread & a=$!
g++ $F -O1 -fsanitize=address,undefined -shared -fPIC src/SampleMorphz.cpp -o build/linux/san/asan.so & b=$!
g++ $F -O1 -fsanitize=thread -shared -fPIC src/SampleMorphz.cpp -o build/linux/san/tsan.so & c=$!
g++ $F -O1 -fsanitize=address,undefined tests/files_test.cpp -o build/linux/san/files_asan -ldl -lpthread & d=$!
g++ $F -O1 -fsanitize=thread tests/files_test.cpp -o build/linux/san/files_tsan -ldl -lpthread & e=$!
wait $a $b $c $d $e || exit 1
for p in pitch morph motion state bank stress; do (timeout 280 build/linux/san/probe $p > build/linux/san/$p.log 2>&1; echo "$p exit $?  reports $(grep -c 'runtime error\|ERROR: Addr\|LeakSan' build/linux/san/$p.log)") & done
for k in asan tsan; do
 t=build/linux/san/$k-tree; rm -rf $t; mkdir -p $t; cp -r build/linux/drive $t/drive
 mv "$t/drive/SampleMorphz Samples/Sub/gone.wav" "$t/drive/SampleMorphz Samples/Sub/Deep.wav" 2>/dev/null
 v="$t/drive/VST2 Plugins/GreasyCratez - VST - SampleMorphz/VST"; cp build/linux/san/$k.so "$v/samplemorphz.so"
 (cd $t; timeout 280 ../files_$k "drive/VST2 Plugins/GreasyCratez - VST - SampleMorphz/VST/samplemorphz.so" "drive/SampleMorphz Samples" > ../files_$k.log 2>&1; echo "files $k exit $?  FAIL $(grep -c FAIL ../files_$k.log)  reports $(grep -c 'WARNING: Thread\|runtime error\|ERROR: Addr' ../files_$k.log)") &
done
wait
