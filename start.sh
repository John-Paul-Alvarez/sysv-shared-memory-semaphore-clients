#!/usr/bin/env bash
set -e

# Client 3 owns shared-memory and semaphore initialization, so it must start first.
./client3 &
sleep 1
./client1 &
./client2 &

wait
