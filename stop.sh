#!/usr/bin/env bash
pkill -INT -x client1 2>/dev/null || true
pkill -INT -x client2 2>/dev/null || true
pkill -INT -x client3 2>/dev/null || true
