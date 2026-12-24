#!/bin/bash
# Builds and runs the online module's host tests (macOS or Linux) in build/tests. They use loopback
# servers only.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$here/..
out=${1:-$root/build/tests/online}
mkdir -p "$out"
out=$(cd "$out" && pwd)
m=$here/bbnet20
flags=(-std=gnu++2b -O1 -UNDEBUG -w -pthread -I"$here/tests/thd_shim" -I"$m" -I"$m/thd" -I"$m/vendor/bbhost_shim"
    -I"$root/renderer/shim" -I"$root/renderer/shadps4" -I"$root/third_party/httplib"
    -I"$root/third_party/nlohmann-json/include" -include "$root/renderer/shim/bbport_arm64_compat.h")

run() {
    local name=$1; shift
    if ! "${CXX:-c++}" "${flags[@]}" -o "$out/$name" "$here/tests/$name.cpp" "$here/tests/guest_call_stub.cpp" "$@" \
        > "$out/$name.build.log" 2>&1; then
        echo "FAIL build $name (see $out/$name.build.log)"; return 1
    fi
    if "$out/$name" > "$out/$name.log" 2>&1; then echo "ok   $name"
    else echo "FAIL $name (see $out/$name.log)"; return 1; fi
}

pids=()
run test_thd_filter & pids+=($!)
run test_update_http "$here/update/bb_update_http.cpp" & pids+=($!)
run test_thd_rejoin "$m/thd/thd_session.cpp" & pids+=($!)
run test_thd_session "$m/thd/thd_session.cpp" & pids+=($!)
run test_thd_signaling_ingress "$m/thd/thd_session.cpp" & pids+=($!)
run test_thd_vendored_signaling "$m/thd/thd_session.cpp" "$m/thd/thd_bbhost_glue.cpp" \
    "$m/vendor/bbhost/np_signaling.cpp" & pids+=($!)
failed=0
for p in "${pids[@]}"; do wait "$p" || failed=$((failed + 1)); done
echo "$failed failed"
[[ $failed == 0 ]]
