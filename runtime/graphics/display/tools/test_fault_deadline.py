#!/usr/bin/env python3
"""Exercise actual CYD fault/drain/recovery branches with a host clock.

The source branches are extracted from main.c, not reimplemented here. The
portable DMA ownership pool is linked unchanged. UART emission, time and the
minimal SPI descriptor bookkeeping are host doubles; this is not a board test.
An unconditional deadline-renewal mutation must fail the same executable check.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[4]
SOURCE = ROOT / "runtime/graphics/targets/cyd-playback/main/main.c"
DISPLAY = ROOT / "runtime/graphics/display"


def block(source: str, marker: str, start: int = 0) -> str:
    """Return a named C brace block while ignoring string/comment braces."""
    begin = source.index(marker, start)
    opening = source.index("{", begin)
    depth = 0
    state = "code"
    i = opening
    while i < len(source):
        c = source[i]
        following = source[i + 1:i + 2]
        if state in ("string", "char"):
            if c == "\\":
                i += 2
                continue
            if c == ('"' if state == "string" else "'"):
                state = "code"
        elif state == "line":
            if c == "\n":
                state = "code"
        elif state == "comment":
            if c == "*" and following == "/":
                state = "code"
                i += 2
                continue
        elif c == "/" and following in ("/", "*"):
            state = "line" if following == "/" else "comment"
            i += 2
            continue
        elif c in ('"', "'"):
            state = "string" if c == '"' else "char"
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if not depth:
                return source[begin:i + 1]
        i += 1
    raise ValueError("unterminated source block: " + marker)


PREFIX = r'''
#include <stdbool.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx_display.h"
#define GFX_SOURCE_SHA "HOST-EXTRACTED-BRANCH-TEST"
#define GD_DRAIN_TIMEOUT_US UINT64_C(500000)
typedef struct {
    bool ownership_unproven;
    uint16_t driver_accepted, driver_retired;
} gd_packet;
static struct {
    bool faulted, running, draining, summary_pending, panel_ready;
    uint32_t run_id;
    uint64_t drain_deadline_us;
    gd_pool pool;
    gd_packet packets[GD_MAX_BUFFERS];
    gd_frame frame;
    gd_metrics metrics;
} app;
static uint64_t clock_us;
static unsigned faults, quarantines, summaries, clears, refusals, checks;
static char first_fault[512];
static gd_lease loans[2];
static uint64_t now_us(void) { return clock_us; }
static void require(bool condition, const char *message) {
    ++checks;
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(2); }
}
static void emit(const char *format, ...) {
    char line[512]; va_list args;
    va_start(args, format); (void)vsnprintf(line, sizeof(line), format, args); va_end(args);
    if (strstr(line, "gfx_fault")) {
        if (!faults) { memcpy(first_fault, line, sizeof(first_fault)); first_fault[511] = 0; }
        ++faults;
    }
    if (strstr(line, "gfx_quarantine")) ++quarantines;
    if (strstr(line, "gfx_cleared")) ++clears;
    if (strstr(line, "gfx_refused")) ++refusals;
}
static void report_summary(void) { ++summaries; }
'''

TESTS = r'''
static void setup(bool borrowed) {
    memset(&app, 0, sizeof(app));
    faults = quarantines = summaries = clears = refusals = 0;
    memset(first_fault, 0, sizeof(first_fault));
    clock_us = 1000; app.run_id = 1; app.running = true; app.panel_ready = true;
    const size_t capacities[2] = {32, 32};
    require(gd_pool_init(&app.pool, 2, capacities) == GD_OK, "pool initialization");
    if (borrowed) {
        for (unsigned i = 0; i < 2; ++i) {
            require(gd_acquire(&app.pool, 0, &loans[i]) == GD_OK, "acquire actual pool lease");
            require(gd_publish(&app.pool, loans[i], 16) == GD_OK, "publish test bytes");
            require(gd_borrow(&app.pool, loans[i], 2, clock_us, 250000) == GD_OK, "borrow actual pool lease");
            require(gd_accepted(&app.pool, loans[i], 0) == GD_OK, "accept descriptor zero");
            require(gd_accepted(&app.pool, loans[i], 1) == GD_OK, "accept descriptor one");
            require(gd_submission_end(&app.pool, loans[i], true) == GD_OK, "complete submission");
            app.packets[loans[i].slot].driver_accepted = 3;
        }
        require(gd_frame_begin(&app.frame, 1, 0, 1, 2, 76800, 50000, true) == GD_OK,
                "active frame before injected failure");
    }
}

static void loans_remain_borrowed(void) {
    require(!resources_retired(), "outstanding descriptors are not retirement proof");
    for (unsigned i = 0; i < 2; ++i) {
        const gd_buffer *b = &app.pool.slots[loans[i].slot];
        require(b->state == GD_QUARANTINED, "borrowed allocation remains quarantined");
        require(b->accepted_mask == 3 && b->retired_mask == 0, "no fabricated pool retirements");
        require(app.packets[loans[i].slot].driver_accepted == 3 &&
                app.packets[loans[i].slot].driver_retired == 0, "no fabricated driver retirements");
        require(gd_release(&app.pool, loans[i]) == GD_BUSY, "DMA loan cannot be released");
    }
}

int main(void) {
    setup(true);
    fault("first_error", 7);
    require(faults == 1 && strstr(first_fault, "first_error") != NULL, "first fault retained");
    require(app.faulted && !app.running && app.draining, "first fault starts HOLD drain");
    require(app.drain_deadline_us == 501000, "first absolute deadline");
    require(app.metrics.failed_frames == 1, "active frame fails once");
    loans_remain_borrowed();
    for (unsigned i = 1; i <= 4; ++i) {
        clock_us = 1000 + i * 100000;
        fault("persistent_driver_error", (int)i);
        require(app.drain_deadline_us == 501000, "absolute drain deadline changed");
        foreground_drain();
        require(!summaries && !quarantines, "drain does not terminate prematurely");
    }
    clock_us = 501000; fault("persistent_driver_error", 5); foreground_drain();
    require(!app.draining && app.faulted && !app.summary_pending, "absolute drain enters stable HOLD");
    require(summaries == 1 && quarantines == 1 && faults == 1, "one fault, quarantine and terminal summary");
    for (unsigned i = 0; i < 10; ++i) {
        clock_us += 100000; fault("still_broken_driver", 6); foreground_drain();
        require(!app.draining && !app.summary_pending, "repeated fault does not reopen completed HOLD");
        require(summaries == 1 && quarantines == 1 && faults == 1, "repeated fault does not duplicate evidence");
    }
    require(app.metrics.failed_frames == 1, "repeated fault does not refail the frame");
    loans_remain_borrowed();
    clear_for_test();
    require(refusals == 1 && app.faulted && !clears, "clear refuses outstanding DMA loans");
    require(!admission_guard_for_test(), "new run cannot clear HOLD implicitly");
    for (unsigned i = 0; i < 2; ++i) {
        require(gd_retire(&app.pool, loans[i], 0) == GD_OK, "late first descriptor retirement");
        app.packets[loans[i].slot].driver_retired |= 1;
        require(gd_release(&app.pool, loans[i]) == GD_BUSY, "partial retirement cannot release a loan");
        require(gd_retire(&app.pool, loans[i], 1) == GD_OK, "late final descriptor retirement");
        app.packets[loans[i].slot].driver_retired |= 2;
        require(gd_release(&app.pool, loans[i]) == GD_OK, "real retirement permits release");
    }
    require(resources_retired() && app.faulted, "retirement alone does not clear the fault");
    clear_for_test();
    require(clears == 1 && !app.faulted && !app.draining && !app.panel_ready, "explicit retired recovery clears state");
    require(admission_guard_for_test(), "retired explicit clear allows later run admission");
    fault("next_session_failure", 9);
    require(faults == 2 && app.draining && app.drain_deadline_us == clock_us + 500000,
            "a separately cleared session receives its own finite deadline");

    setup(true);
    stop_run(true);
    require(app.drain_deadline_us == 501000, "cancellation starts its own deadline");
    clock_us = 200000; fault("error_during_cancellation", 1);
    require(app.drain_deadline_us == 501000, "fault preserves the earlier cancellation deadline");
    clock_us = 501000; foreground_drain();
    require(summaries == 1 && quarantines == 1 && !app.draining, "cancel/fault resolves at original deadline");
    loans_remain_borrowed();

    setup(false);
    fault("no_borrowed_descriptors", 1); foreground_drain();
    require(summaries == 1 && !quarantines && !app.draining, "already retired resources resolve immediately");
    clock_us += 1000000; fault("persistent_error_after_retirement", 2); foreground_drain();
    require(summaries == 1 && faults == 1 && !app.draining, "retired fault does not reopen summary");
    printf("PASS %u checks; actual source branches, host clock and portable ownership pool\n", checks);
    return 0;
}
'''


def harness(source: str, mutation: bool = False) -> str:
    fault = block(source, "static void fault(")
    if mutation:
        old = "    app.faulted = true; app.running = false;\n"
        if fault.count(old) != 1:
            raise ValueError("fault mutation point changed")
        fault = fault.replace(old, old + "    app.draining = true;\n"
                              "    app.drain_deadline_us = now_us() + GD_DRAIN_TIMEOUT_US;\n"
                              "    app.summary_pending = true;\n")
    main = source.index("void app_main(void)")
    drain = block(source, "if (app.draining) {", main)
    summary = block(source, "if (!app.running && !app.draining && app.summary_pending) {", main)
    clear = block(source, 'if (!strcmp(line, "clear")) {', source.index("static void command("))
    admission = "if (app.running || app.draining || app.faulted || !resources_retired()) return false;"
    if admission not in block(source, "static bool start_run(void)"):
        raise ValueError("start_run admission guard changed; review extractor")
    return (PREFIX + block(source, "static bool resources_retired(void)") + "\n" + fault + "\n"
            + block(source, "static void stop_run(bool cancelled)") + "\n"
            + "static void foreground_drain(void) {\n" + drain + "\n" + summary + "\n}\n"
            + 'static void clear_for_test(void) { const char *line = "clear";\n' + clear + "\n}\n"
            + "static bool admission_guard_for_test(void) { " + admission + " return true; }\n"
            + TESTS)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    source = SOURCE.read_text(encoding="utf-8")
    evidence = {"schema": "espluster.graphics.display-fault-deadline.v1",
                "measurement_class": "host_functional_test",
                "target_execution": False,
                "source_sha256": hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
                "pool_source_sha256": hashlib.sha256((DISPLAY / "gfx_display.c").read_bytes()).hexdigest(),
                "compiler": subprocess.check_output([args.cc, "--version"], text=True).splitlines()[0],
                "controls": []}
    with tempfile.TemporaryDirectory(prefix="espl-gfx-fault-deadline-") as directory:
        directory = Path(directory)
        for mutation in (False, True):
            text = harness(source, mutation)
            cfile = directory / ("renewal-negative.c" if mutation else "fault-deadline.c")
            binary = cfile.with_suffix("")
            cfile.write_text(text, encoding="utf-8")
            command = [args.cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                       "-I", str(DISPLAY), str(cfile), str(DISPLAY / "gfx_display.c"), "-o", str(binary)]
            subprocess.run(command, check=True, capture_output=True, text=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
            if mutation:
                if result.returncode != 2 or "absolute drain deadline changed" not in result.stderr:
                    raise AssertionError("deadline-renewal negative control was not detected: " + result.stdout + result.stderr)
            elif result.returncode:
                raise AssertionError(result.stdout + result.stderr)
            evidence["controls"].append({"mutation": mutation,
                "harness_sha256": hashlib.sha256(text.encode()).hexdigest(),
                "compile_flags": ["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"],
                "returncode": result.returncode, "stdout": result.stdout, "stderr": result.stderr,
                "expected_result_observed": True})
    evidence["status"] = "PASS"
    encoded = json.dumps(evidence, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(encoded, encoding="utf-8")
    print(encoded, end="")


if __name__ == "__main__":
    main()
