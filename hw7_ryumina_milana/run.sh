#!/bin/bash
make
./server &
SERVER_PID=$!
sleep 1

mkdir -p test_run
echo "Hello" > test_run/f1.txt

./client test_run/f1.txt

kill $SERVER_PID
rm -rf test_run