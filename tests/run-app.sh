#!/bin/sh
# run-app.sh <engine res folder>: the app test (build/test_app) with the local test server beside it, then its frames
python3 tests/server.py &
server=$!
sleep 1
FS_RES=$1 build/test_app
result=$?
kill "$server"
[ "$result" = 0 ] || exit "$result"
python3 tests/frames.py build
