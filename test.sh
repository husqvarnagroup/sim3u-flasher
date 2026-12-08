#!/bin/bash
# SPDX-FileCopyrightText: GARDENA GmbH
#
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Runs the flasher against the fake SWD target.

set -euo pipefail

flasher=("${1:?usage: $0 <binary>}" --soc fake --swclk PA0 --swdio PA1)
out=$(dirname "$1")
log=$out/test.log
fw=$out/fw.bin

# Runs a command that has to fail, and checks the error message. A non-zero
# exit status alone would also result from unrelated breakage.
expect_fail()
{
    want=$1
    shift
    if "$@" > "$log" 2>&1; then
        echo "should have failed: $*" >&2
        exit 1
    fi
    if ! grep -q "$want" "$log"; then
        echo "wrong failure, expected: $want" >&2
        cat "$log" >&2
        exit 1
    fi
}

"${flasher[@]}" -d | tee "$log"
grep -q 'IDCODE: 0x2ba01477' "$log"

# An odd size leaves a trailing byte, padded to a halfword with 0xFF
head -c 4095 /dev/urandom > "$fw"
"${flasher[@]}" "$fw" | tee "$log"
grep -q 'Verification passed' "$log"

# A WAIT is backpressure, so the retry loop has to ride it out and still
# arrive at the same flash contents
SWD_FAKE_WAIT_EVERY=3 "${flasher[@]}" "$fw" > "$log"
grep -q 'Verification passed' "$log"

"${flasher[@]}" -e "$fw" > "$log"
grep -q 'Erase complete' "$log"
if grep -q 'Write complete' "$log"; then
    echo "erase-only run wrote the image" >&2
    exit 1
fi

# A FAULT is not backpressure and must not be retried away.
expect_fail 'ack=4' env SWD_FAKE_FAULT_AT=206 "${flasher[@]}" "$fw"
if grep -q 'Resuming CPU\|Resetting CPU' "$log"; then
    echo "failed run let the CPU run" >&2
    exit 1
fi
# Transfer 44 clears ERASEEN after the first page erase
expect_fail 'Erase failed' env SWD_FAKE_FAULT_AT=44 "${flasher[@]}" -e "$fw"
# Transfer 100 resumes the CPU before the reset, after erasing the image's
# four pages
expect_fail 'CPU reset failed' env SWD_FAKE_FAULT_AT=100 "${flasher[@]}" -e "$fw"
# Transfer 20 belongs to the device init. Nothing has been erased yet, so the
# CPU has to run on.
expect_fail 'Device init failed' env SWD_FAKE_FAULT_AT=20 "${flasher[@]}" -e "$fw"
grep -q 'CPU running' "$log"
expect_fail 'Unexpected IDCODE' env SWD_FAKE_IDCODE=0x12345678 "${flasher[@]}" -d
# Other chips share the IDCODE, so the part number has to be checked before
# the CPU is halted. 0x55313634 is "U164".
expect_fail 'Unexpected device ID' env SWD_FAKE_DEVICEID1=0x55313634 "${flasher[@]}" "$fw"
if grep -q 'Halting CPU' "$log"; then
    echo "wrong device was halted" >&2
    exit 1
fi
expect_fail 'Verify mismatch' "${flasher[@]}" -v "$fw"

# The fake flash comes up holding 0x5A ('Z'). Only the image bytes are
# compared, not the rest of the last word.
printf Z > "$out/z.bin"
"${flasher[@]}" -v "$out/z.bin" > "$log"
grep -q 'Verification passed' "$log"
expect_fail 'mutually exclusive' "${flasher[@]}" -e -v "$fw"
expect_fail 'No such file' "${flasher[@]}" "$out/no-such-file.bin"
