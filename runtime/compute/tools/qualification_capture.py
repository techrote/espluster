#!/usr/bin/env python3
"""Offline first-article records. Never connects, arms, flashes, or ramps clocks.

A valid record is internally consistent evidence supplied by an operator.
It does not authenticate measurements, grant electrical admission or release
a board for fabrication. All generated records begin DRAFT_HOLD / NOT_RUN.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import zlib

SCHEMA = "espluster-first-article-v3-iso005b"
PROGRAMME = "2x2350Aw2xPSRAM-CORDWOOD"
FREQUENCIES = (15_000_000,)
MAX_MEMORY = 8 * 1024 * 1024
EXPECTED_CRC = 0x7A55DD55
FIR_OUTPUT_CRCS = [0x51E766E9] + [0xE134FE8A]*7
FIR_STATE_CRC = 0x5F23EC37
WORLD_OUTPUT_CRCS = [0x7C92D0F5, 0xA045B652]
STAGES = {
    "P0": ("Power, reset, isolation and SWD", (
        "population_and_rail_policy", "rails_within_recorded_limits",
        "reset_and_isolation", "swd_identity", "safe_idle_scope",
        "cold_ramp_both_sides_ce_clk_dq", "fixture_fail_low_and_rail_sequence")),
    "P1": ("Each RP independently", (
        "tile0_boot_and_identity", "tile1_boot_and_identity",
        "independent_reset", "safe_build_refuses_arm",
        "warm_reset_isolation_race", "debugger_loss_and_safe_recovery")),
    "P2": ("Each PSRAM independently", (
        "iso005b_standard_grade_population", "continuous_1v8_observed",
        "exact_grade_and_ce_limit", "isolation_enable_and_initialization_dwell",
        "scope_both_sides_clock_select_deselect", "stalled_select_fault_containment", "nonretriggerable_window_and_cycle", "fault_latch_and_fresh_epoch", "cs1_inversion_and_cs0_isolation",
        "each_tile_verified_prefix", "manual_frequency_admission",
        "psram_fault_quarantine")),
    "P3": ("Peer link", (
        "fixed_clock_and_ready_owners", "both_payloads_match",
        "8192_payload_clocks", "one_release_ack_clock",
        "unequal_poll_intervals", "stalled_peer_terminal_quarantine")),
    "P4": ("One S3 client", (
        "actual_silicon_gpio_mapping", "source_and_epoch_binding",
        "req_ready_cs_clock_scope", "resident_crc_readback",
        "terminal_stop_and_ownership")),
    "P5": ("Bounded sustained transport", (
        "planned_duration_and_transactions", "no_integrity_errors",
        "bounded_queues_and_retries", "exact_replay",
        "stale_epoch_refusal", "timeout_ownership_retained")),
    "P6": ("Representative resident workload", (
        "non_crc_domain_workload", "resident_handles_and_epochs",
        "independent_result_oracle", "movement_and_compute_accounting",
        "cooperative_cancel_and_deadline")),
    "P7": ("Concurrent dual RP operation", (
        "both_tile_identities", "separate_banks_and_authority_epochs",
        "concurrent_integrity", "one_tile_fault_local_continuity",
        "rails_observed_during_load", "independent_isolation_fault_and_reset")),
}

RAW_FIELDS = {
    "qmi": (
        "command_seq command arm_key population_key requested_hz test_bytes seed "
        "abort_requested snapshot_begin result state experimental completed_seq "
        "nominal_hz system_hz verified_bytes first_bad_address expected observed "
        "errors timeouts aborts read_bytes_low read_bytes_high write_bytes_low "
        "write_bytes_high transactions_low transactions_high snapshot_end"
    ).split(),
    "machine": (
        "magic version command_sequence command arm_key population_key tile "
        "bank_epoch worker_mask requested_hz psram_requested_hz verify_bytes "
        "verify_seed abort_requested snapshot_begin result state experimental "
        "completed_sequence bank_id bank_capacity psram_state verified_bytes "
        "psram_errors bank_live_objects bank_used_pages job_submitted job_completed "
        "job_failed kernel_steps kernel_time_us_low kernel_time_us_high "
        "snapshot_end source"
    ).split(),
    "transport": (
        "magic version command command_sequence acknowledged role requested_hz "
        "local_epoch remote_epoch response phase actual_hz wire_tx_bytes "
        "wire_rx_bytes descriptor_generation transport_faults source"
    ).split(),
    "s3": (
        "source token client_epoch bank_epoch workload workload_ok reason slots operations "
        "retries resident_bytes crc_repeats_requested crc_repeats crc elapsed_us "
        "dma_wait_us physical_admission samples_per_job fir_taps fir_jobs_requested "
        "fir_jobs_completed fir_jobs_released outputs_verified state_verified "
        "final_state_crc allocations_completed frees_completed kernel_macs "
        "kernel_read_bytes kernel_write_bytes"
    ).split(),
}
ARRAY_FIELDS = {
    "qmi": ("id",),
    "machine": ("client_epoch", "port_state", "port_actual_hz",
                "port_completed", "port_faults", "wire_bytes_low", "wire_bytes_high"),
    "transport": (),
    "s3": (),
}
COUNTERS = {
    "qmi": ("errors", "timeouts", "aborts"),
    "machine": ("psram_errors", "job_submitted", "job_completed", "job_failed",
                "kernel_steps"),
    "transport": ("wire_tx_bytes", "wire_rx_bytes", "transport_faults"),
    "s3": (),
}
WIDE_COUNTERS = {
    "qmi": ("read_bytes", "write_bytes", "transactions"),
    "machine": ("kernel_time_us",),
    "transport": (),
    "s3": (),
}
SHA40 = re.compile(r"[0-9a-f]{40}\Z")
SHA64 = re.compile(r"[0-9a-f]{64}\Z")


def integer(value, low=0, high=(1 << 32)-1):
    return type(value) is int and low <= value <= high


def nonempty(value):
    return isinstance(value, str) and bool(value.strip())


def raw_template(kind):
    result = {field: None for field in RAW_FIELDS[kind]}
    result.update({field: [None, None] for field in ARRAY_FIELDS[kind]})
    if kind == "s3":
        result["output_crcs"] = [None]*8
    if kind == "transport":
        result["tx"] = []
        result["rx"] = []
    return result


def capture_template(kind, tile, image_id, capture_id):
    return {
        "id": capture_id, "kind": kind, "tile": tile, "image_id": image_id,
        "expected_fault": False, "operator_arm_ref": "", "epoch_session": "", "identity": {},
        "parameters": {}, "before": {} if kind == "s3" else raw_template(kind),
        "after": raw_template(kind), "evidence": [],
    }


def record_template(source):
    if not SHA40.fullmatch(source):
        raise ValueError("source must be a full lowercase 40-digit commit SHA")
    return {
        "schema": SCHEMA, "programme": PROGRAMME, "disposition": "DRAFT_HOLD",
        "source_sha": source, "hardware_present": False,
        "session": {
            "id": "", "operator": "", "started_utc": "", "fixture_ref": "",
            "population_ref": "", "rail_policy_ref": "", "epoch_authority_ref": "",
            "board_serials": ["", ""],
            "epoch_sessions": {},
        },
        "artifacts": {},
        "requested_psram_steps_hz": list(FREQUENCIES),
        "stages": {
            stage: {
                "title": title, "status": "NOT_RUN",
                "checks": {name: False for name in checks},
                "evidence": [], "captures": [], "measurements": [],
                "notes": "",
            }
            for stage, (title, checks) in STAGES.items()
        },
    }


def file_record(path):
    p = Path(path)
    h = hashlib.sha256()
    with p.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            h.update(block)
    return {"path": str(p.resolve()), "sha256": h.hexdigest(), "bytes": p.stat().st_size}


def write_json(value, path=None):
    text = json.dumps(value, indent=2, sort_keys=False) + "\n"
    if path:
        Path(path).write_text(text, encoding="utf-8")
    else:
        print(text, end="")


class Validator:
    def __init__(self, record, directory):
        self.record = record
        self.directory = Path(directory)
        self.errors = []
        self.holds = []
        self.deltas = {}
        self.images_checked = set()

    def check(self, condition, where, message):
        if not condition:
            self.errors.append(f"{where}: {message}")
        return bool(condition)

    def file(self, item, where):
        if not self.check(isinstance(item, dict), where, "file reference must be an object"):
            return
        if not self.check(nonempty(item.get("path")) and
                          bool(SHA64.fullmatch(str(item.get("sha256", "")))) and
                          integer(item.get("bytes"), 1, (1 << 64)-1),
                          where, "need path, SHA-256 and positive byte count"):
            return
        path = Path(item["path"])
        if not path.is_absolute():
            path = self.directory / path
        try:
            actual = file_record(path)
        except (OSError, ValueError) as error:
            self.errors.append(f"{where}: {error}")
            return
        self.check(actual["sha256"] == item["sha256"] and
                   actual["bytes"] == item["bytes"], where, "file hash/size mismatch")

    def evidence(self, items, where, required=False):
        if not self.check(isinstance(items, list), where, "evidence must be a list"):
            return
        if required:
            self.check(bool(items), where, "PASS needs retained evidence files")
        for index, item in enumerate(items):
            self.file(item, f"{where}[{index}]")

    def image(self, capture, where):
        key = capture.get("image_id")
        images = self.record.get("artifacts", {})
        item = images.get(key) if isinstance(images, dict) else None
        if not self.check(isinstance(item, dict), where, "image_id must identify a retained artifact"):
            return {}
        self.check(item.get("source_sha") == self.record.get("source_sha"),
                   where, "image source must match this record")
        self.check(item.get("kind") == capture.get("kind"), where, "image kind mismatch")
        if key not in self.images_checked:
            self.file(item.get("binary"), f"artifact {key}")
            self.images_checked.add(key)
        return item

    def epochs(self, capture, where):
        sessions = self.record.get("session", {}).get("epoch_sessions", {})
        lease = sessions.get(capture.get("epoch_session")) if isinstance(sessions, dict) else None
        if not self.check(isinstance(lease, dict) and nonempty(lease.get("authority_ref")) and
                          isinstance(lease.get("epochs"), dict), where,
                          "capture needs a named fresh epoch session with authority provenance"):
            return {}
        return lease["epochs"]

    def coherent(self, snapshot, where):
        begin, end = snapshot.get("snapshot_begin"), snapshot.get("snapshot_end")
        self.check(integer(begin) and integer(end) and begin == end and begin % 2 == 0,
                   where, "snapshot_begin/end must be equal even uint32 values")

    def delta(self, before, after, name, where, wide=False):
        if wide:
            keys = (name+"_low", name+"_high")
            if not all(integer(s.get(k)) for s in (before, after) for k in keys):
                self.errors.append(f"{where}: missing uint32 halves for {name}")
                return None
            a = before[keys[0]] | before[keys[1]] << 32
            b = after[keys[0]] | after[keys[1]] << 32
        else:
            a, b = before.get(name), after.get(name)
            if not integer(a) or not integer(b):
                self.errors.append(f"{where}: missing uint32 counter {name}")
                return None
        if not self.check(b >= a, where, f"{name} decreased; separate reset/wrap sessions"):
            return None
        return b-a

    def capture(self, capture, stage, where):
        if not self.check(isinstance(capture, dict), where, "capture must be an object"):
            return
        kind = capture.get("kind")
        if not self.check(kind in RAW_FIELDS and integer(capture.get("tile"), 0, 1),
                          where, "unknown kind or tile"):
            return
        self.check(nonempty(capture.get("id")), where, "capture id required")
        after, before = capture.get("after"), capture.get("before")
        if not self.check(isinstance(after, dict) and isinstance(before, dict),
                          where, "before/after objects required"):
            return
        image = self.image(capture, where)
        self.evidence(capture.get("evidence", []), where+".evidence")
        fault = capture.get("expected_fault") is True
        params = capture.get("parameters", {})
        if not self.check(isinstance(params, dict), where, "parameters must be an object"):
            return
        if kind in ("machine", "qmi"):
            self.coherent(before, where+".before")
            self.coherent(after, where+".after")
            self.check(after.get("experimental") == image.get("experimental"),
                       where, "experimental build identity mismatch")
        if kind != "qmi":
            self.check(after.get("source") == self.record.get("source_sha"),
                       where, "target source identity mismatch")
        # QMI does not expose a source string. Bind the loaded ELF by its hash.
        if kind != "s3" and after.get("experimental", 1):
            self.check(nonempty(capture.get("operator_arm_ref")), where,
                       "armed capture needs its explicit operator arm record")
        changes = {}
        for field in COUNTERS[kind]:
            changes[field] = self.delta(before, after, field, where)
        for field in WIDE_COUNTERS[kind]:
            changes[field] = self.delta(before, after, field, where, wide=True)
        if kind == "machine":
            for field in ("port_completed", "port_faults", "wire_bytes"):
                arrays = (field+"_low", field+"_high") if field == "wire_bytes" else (field,)
                if not all(isinstance(s.get(k), list) and len(s[k]) == 2 and
                           all(integer(x) for x in s[k]) for s in (before, after) for k in arrays):
                    self.errors.append(f"{where}: invalid {field} arrays")
                    continue
                for port in range(2):
                    if field == "wire_bytes":
                        a = before[arrays[0]][port] | before[arrays[1]][port] << 32
                        b = after[arrays[0]][port] | after[arrays[1]][port] << 32
                    else:
                        a, b = before[field][port], after[field][port]
                    self.check(b >= a, where, f"{field}[{port}] decreased")
                    changes[f"{field}[{port}]"] = b-a
        self.deltas[where] = changes

        if kind == "qmi":
            for field in ("errors", "timeouts", "aborts"):
                self.check(fault or changes.get(field) == 0, where, f"unexpected {field}")
            if image.get("experimental") == 0:
                self.check(after.get("state") in (0, 5), where, "safe image changed QMI state")
            elif fault:
                self.check(after.get("state") in (4, 5) and after.get("verified_bytes") == 0,
                           where, "fault must discard verified prefix")
            else:
                requested, size = after.get("requested_hz"), after.get("test_bytes")
                self.check(requested in FREQUENCIES, where, "request not in manual frequency plan")
                self.check(integer(size, 4096, MAX_MEMORY) and size % 256 == 0,
                           where, "test_bytes must be a bounded page-aligned prefix")
                self.check(after.get("state") == 3 and after.get("result") == 0 and
                           after.get("verified_bytes") == size, where, "prefix not fully verified")
                if integer(size, 4096, MAX_MEMORY):
                    self.check((changes.get("read_bytes") or 0) >= 2*size and
                               (changes.get("write_bytes") or 0) >= 2*size,
                               where, "two-pattern verification counter exposure is missing")
                self.check(integer(after.get("nominal_hz"), 1) and
                           integer(requested, 1) and after["nominal_hz"] <= requested,
                           where, "nominal divider result must not exceed request")
                ident = after.get("id")
                self.check(isinstance(ident, list) and len(ident) == 2 and
                           all(integer(v) for v in ident) and
                           ((ident[0] >> 8) & 255) == 0x5D and
                           (((ident[0] >> 16) & 255) >> 5) == 2,
                           where, "captured EID failed existing KGD/density check")

        elif kind == "transport":
            self.check(after.get("magic") == 0x434D5431 and after.get("version") == 1,
                       where, "transport mailbox identity mismatch")
            self.check(integer(after.get("local_epoch"), 1) and integer(after.get("remote_epoch"), 1),
                       where, "nonzero authority epochs required")
            epochs = self.epochs(capture, where)
            tile, role = capture["tile"], after.get("role")
            if role in (0, 1, 2, 3):
                remote = 102-tile if role in (2, 3) else 1+tile*2+role
                self.check(after.get("local_epoch") == epochs.get(str(101+tile)) and
                           after.get("remote_epoch") == epochs.get(str(remote)),
                           where, "transport epochs do not match authority session")
                if role in (2, 3):
                    self.check(role == 2+tile, where, "peer role must match T0/T1 clock ownership")
            else:
                self.errors.append(where+": invalid transport role")
            if fault:
                self.check(after.get("phase") == 7 and (changes.get("transport_faults") or 0) > 0,
                           where, "fault must enter terminal quarantine")
            else:
                count = params.get("completed_slots")
                self.check(integer(count, 1), where, "completed_slots required")
                self.check(after.get("response") == 0 and after.get("phase") == 1 and
                           changes.get("transport_faults") == 0, where, "unclean transport result")
                if integer(count, 1):
                    self.check(changes.get("wire_tx_bytes") == 1024*count and
                               changes.get("wire_rx_bytes") == 1024*count,
                               where, "slot count does not match both byte counters")
                self.check(params.get("payload_rising_edges_per_slot") == 8192,
                           where, "retain scope count of 8192 payload clocks")
                if after.get("role") in (2, 3):
                    self.check(params.get("ack_rising_edges_per_slot") == 1,
                               where, "peer requires exactly one release ACK clock")
                for key, snap in (("tx", before), ("rx", after)):
                    self.check(isinstance(snap.get(key), list) and len(snap[key]) == 1024 and
                               all(integer(v, 0, 255) for v in snap[key]),
                               where, f"{key} must contain the captured 1024 bytes")

        elif kind == "machine":
            self.check(after.get("magic") == 0x434D4D31 and after.get("version") == 1,
                       where, "machine mailbox identity mismatch")
            if image.get("experimental") == 0:
                self.check(after.get("state") in (0, 2) and after.get("bank_capacity") == 0,
                           where, "safe build admitted a bank")
                return
            tile = capture["tile"]
            self.check(after.get("tile") == tile and after.get("bank_id") == 101+tile,
                       where, "tile/bank identity mismatch")
            epochs = self.epochs(capture, where)
            self.check(integer(after.get("bank_epoch"), 1) and
                       after.get("bank_epoch") == epochs.get(str(101+tile)),
                       where, "bank epoch does not match authority record")
            mask, client_epochs = after.get("worker_mask"), after.get("client_epoch")
            if self.check(integer(mask, 1, 3) and isinstance(client_epochs, list) and len(client_epochs) == 2,
                          where, "worker mask/client epochs invalid"):
                for p in range(2):
                    if mask & (1 << p):
                        self.check(integer(client_epochs[p], 1) and
                                   client_epochs[p] == epochs.get(str(1+2*tile+p)),
                                   where, f"worker {p} epoch mismatch")
            if not fault:
                self.check(after.get("state") == 1 and after.get("result") == 0 and
                           changes.get("psram_errors") == 0 and changes.get("job_failed") == 0 and
                           all(changes.get(f"port_faults[{p}]") == 0 for p in range(2)),
                           where, "unclean machine completion")
                mode = params.get("bank_mode")
                self.check(mode in ("SRAM", "PSRAM"), where, "bank_mode required")
                if mode == "SRAM":
                    self.check(after.get("bank_capacity") == 32768, where, "SRAM capacity mismatch")
                elif mode == "PSRAM":
                    self.check(after.get("psram_state") == 3 and
                               integer(after.get("verified_bytes"), 4096, MAX_MEMORY) and
                               after.get("bank_capacity") == after.get("verified_bytes"),
                               where, "PSRAM bank exceeds verified prefix")
            else:
                states = after.get("port_state", [])
                self.check(after.get("state") in (2, 3) or 3 in states,
                           where, "expected fault lacks stopped/quarantined state")

        elif kind == "s3":
            identity = capture.get("identity", {})
            self.check(isinstance(identity, dict), where, "COMPUTE_ARMED identity object required")
            if not isinstance(identity, dict):
                return
            tile = capture["tile"]
            client_id = identity.get("client")
            epochs = self.epochs(capture, where)
            self.check(identity.get("bank") == 101+tile and client_id in (1+2*tile, 2+2*tile),
                       where, "S3 identity bound to wrong tile")
            for key, entity in (("client_epoch", client_id), ("bank_epoch", 101+tile)):
                self.check(integer(after.get(key), 1) and after.get(key) == identity.get(key) and
                           after.get(key) == epochs.get(str(entity)), where, f"{key} mismatch")
            self.check(after.get("token") == identity.get("token") and
                       bool(re.fullmatch(r"[0-9a-f]{16}", str(after.get("token", "")))),
                       where, "S3 arm token mismatch")
            self.check(after.get("physical_admission") is False, where,
                       "firmware result must not claim physical admission")
            mode = image.get("workload", "CRC")
            self.check(mode in ("CRC", "FIR_Q15", "CA_WORLD") and
                       after.get("workload", "CRC") == mode and
                       identity.get("workload", "CRC") == mode,
                       where, "configured workload identity mismatch")
            if mode == "CRC":
                count = image.get("crc_repeats", 8)
                self.check(integer(count, 1, 512) and after.get("crc_repeats_requested") == count,
                           where, "configured repetition identity mismatch")
            elif mode == "FIR_Q15":
                self.check(image.get("fir_jobs", 8) == 8 and after.get("fir_jobs_requested") == 8,
                           where, "fixed FIR job count mismatch")
            elif mode == "CA_WORLD":
                self.check(image.get("world_jobs", 2) == 2, where, "fixed resident world job count mismatch")
            if not fault:
                self.check(after.get("workload_ok") is True and after.get("reason") == "complete",
                           where, "workload did not complete successfully")
                if mode == "CRC":
                    self.check(after.get("crc_repeats") == count and after.get("resident_bytes") == 4096 and
                               after.get("crc") == EXPECTED_CRC, where, "resident CRC witness failed")
                elif mode == "FIR_Q15":
                    self.check(after.get("resident_bytes") == 15872 and
                               after.get("samples_per_job") == 3840 and after.get("fir_taps") == 64 and
                               after.get("fir_jobs_completed") == 8 and after.get("fir_jobs_released") == 8 and
                               after.get("outputs_verified") == 8 and after.get("output_crcs") == FIR_OUTPUT_CRCS,
                               where, "persistent FIR output witness failed")
                    self.check(after.get("state_verified") is True and after.get("final_state_crc") == FIR_STATE_CRC and
                               after.get("allocations_completed") == 4 and after.get("frees_completed") == 4,
                               where, "FIR history/retirement witness failed")
                    self.check(after.get("kernel_macs") == 1966080 and after.get("kernel_read_bytes") == 63552 and
                               after.get("kernel_write_bytes") == 78848, where, "FIR kernel counters mismatch")
                elif mode == "CA_WORLD":
                    self.check(after.get("jobs_completed") == 2 and after.get("observations_verified") == 2 and
                               after.get("output_crcs") == WORLD_OUTPUT_CRCS and after.get("final_verified") is True and
                               after.get("allocations_completed") == 3 and after.get("frees_completed") == 3,
                               where, "resident world output, retained state or retirement witness failed")
                    self.check(after.get("kernel_read_bytes") == 196608 and after.get("kernel_write_bytes") == 65536,
                               where, "resident world kernel counters mismatch")
                elapsed, waiting = after.get("elapsed_us"), after.get("dma_wait_us")
                self.check(integer(elapsed, 1, (1 << 64)-1) and
                           integer(waiting, 0, (1 << 64)-1) and waiting <= elapsed and
                           integer(after.get("slots"), 1), where, "invalid timers/slot count")
            else:
                self.check(after.get("workload_ok") is False, where, "fault capture claims success")

    def stage_rules(self, stage, data):
        captures = [c for c in data.get("captures", []) if isinstance(c, dict)]
        clean = [c for c in captures if c.get("expected_fault") is not True]
        by_kind = lambda kind: [c for c in clean if c.get("kind") == kind]
        if stage == "P0":
            rows = data.get("measurements", [])
            self.check(isinstance(rows, list) and bool(rows), stage, "measured rails with owner limits required")
            for i, row in enumerate(rows if isinstance(rows, list) else []):
                if not isinstance(row, dict):
                    self.errors.append(f"{stage}.measurements[{i}]: object required")
                    continue
                low, high, value = (row.get(k) for k in ("minimum_v", "maximum_v", "measured_v"))
                valid = all(type(v) in (int, float) and -1000 < v < 1000 for v in (low, high, value))
                self.check(valid and low <= value <= high and
                           all(nonempty(row.get(k)) for k in ("node", "limit_authority_ref", "instrument_ref")),
                           f"{stage}.measurements[{i}]", "rail outside stated limits or missing provenance")
        if stage == "P1":
            safe = [c for c in by_kind("machine") if c.get("after", {}).get("experimental") == 0]
            self.check({c.get("tile") for c in safe} == {0, 1}, stage, "safe snapshots of both RPs required")
        if stage == "P2":
            qmi = by_kind("qmi")
            for tile in (0, 1):
                rows = [c for c in qmi if c.get("tile") == tile and c.get("after", {}).get("experimental") == 1]
                seen = set()
                for row in rows:
                    hz = row.get("after", {}).get("requested_hz")
                    if hz in FREQUENCIES:
                        needed = set(FREQUENCIES[:FREQUENCIES.index(hz)])
                        self.check(needed <= seen, stage, "higher frequency lacks earlier admitted clean steps")
                        seen.add(hz)
                self.check(FREQUENCIES[0] in seen, stage, f"tile {tile} lacks clean 15 MHz initial record")
        if stage == "P3":
            peers = {c.get("after", {}).get("role"): c for c in by_kind("transport")
                     if c.get("after", {}).get("role") in (2, 3)}
            self.check(set(peers) == {2, 3}, stage, "both peer roles required")
            if set(peers) == {2, 3}:
                a, b = peers[2], peers[3]
                self.check(nonempty(a.get("parameters", {}).get("exchange_id")) and
                           a.get("parameters", {}).get("exchange_id") == b.get("parameters", {}).get("exchange_id") and
                           a.get("after", {}).get("local_epoch") == b.get("after", {}).get("remote_epoch") and
                           b.get("after", {}).get("local_epoch") == a.get("after", {}).get("remote_epoch"),
                           stage, "peer exchange/epoch association mismatch")
                self.check(a.get("after", {}).get("rx") == b.get("before", {}).get("tx") and
                           b.get("after", {}).get("rx") == a.get("before", {}).get("tx"),
                           stage, "cross-peer captured payloads differ")
        if stage in ("P4", "P5"):
            self.check(bool(by_kind("machine")) and bool(by_kind("s3")), stage,
                       "machine and S3 captures required")
        if stage in ("P4", "P5", "P6", "P7"):
            for machine in by_kind("machine"):
                tile = machine.get("tile")
                before, after = machine.get("before", {}), machine.get("after", {})
                related = machine.get("parameters", {}).get("client_capture_ids", [])
                self.check(isinstance(related, list) and bool(related), stage,
                           "machine capture must identify its corresponding S3 capture ids")
                reports = [c for c in by_kind("s3") if c.get("tile") == tile and c.get("id") in related
                           and c.get("epoch_session") == machine.get("epoch_session")]
                self.check(len(reports) == len(related), stage, "unknown/mismatched client capture association")
                for report in reports:
                    client = report.get("identity", {}).get("client")
                    if client in (1+2*tile, 2+2*tile):
                        port = client-(1+2*tile)
                        a, b = before.get("port_completed", []), after.get("port_completed", [])
                        self.check(isinstance(a, list) and isinstance(b, list) and
                                   len(a) == len(b) == 2 and integer(a[port]) and integer(b[port]) and
                                   b[port]-a[port] == report.get("after", {}).get("slots"),
                                   stage, "machine completed slots differ from S3")
        if stage in ("P4", "P5", "P6", "P7"):
            for report in by_kind("s3"):
                matches = [m for m in by_kind("machine")
                           if m.get("tile") == report.get("tile") and
                           m.get("epoch_session") == report.get("epoch_session") and
                           m.get("after", {}).get("experimental") == 1 and
                           report.get("id") in m.get("parameters", {}).get("client_capture_ids", [])]
                self.check(len(matches) == 1, stage,
                           "S3 result needs exactly one supporting machine in the same tile/epoch session")
            for machine in by_kind("machine"):
                related = machine.get("parameters", {}).get("client_capture_ids", [])
                fir_count = sum(1 for c in by_kind("s3")
                                if c.get("id") in related and c.get("tile") == machine.get("tile") and
                                c.get("epoch_session") == machine.get("epoch_session") and
                                c.get("after", {}).get("workload") == "FIR_Q15")
                world_count = sum(1 for c in by_kind("s3")
                                  if c.get("id") in related and c.get("tile") == machine.get("tile") and
                                  c.get("epoch_session") == machine.get("epoch_session") and
                                  c.get("after", {}).get("workload") == "CA_WORLD")
                if fir_count or world_count:
                    before, after = machine.get("before", {}), machine.get("after", {})
                    for counter, minimum in (("job_submitted", 8*fir_count+2*world_count),
                                             ("job_completed", 8*fir_count+2*world_count),
                                             ("kernel_steps", 128*fir_count)):
                        a, b = before.get(counter), after.get(counter)
                        self.check(integer(a) and integer(b) and b-a >= minimum, stage,
                                   "supporting machine lacks resident "+counter+" exposure")
        if stage == "P5":
            plan = data.get("plan", {})
            rows = by_kind("s3")
            duration = sum(c.get("after", {}).get("elapsed_us", 0)
                           for c in rows if integer(c.get("after", {}).get("elapsed_us"), 1, (1 << 64)-1))
            slots = sum(c.get("after", {}).get("slots", 0)
                        for c in rows if integer(c.get("after", {}).get("slots"), 1))
            self.check(integer(plan.get("minimum_elapsed_us"), 1, (1 << 64)-1) and
                       integer(plan.get("minimum_slots"), 1) and
                       nonempty(plan.get("approved_before_run_ref")), stage,
                       "record duration/transaction plan before running")
            self.check(duration >= plan.get("minimum_elapsed_us", duration+1) and
                       slots >= plan.get("minimum_slots", slots+1), stage, "planned exposure not reached")
            self.check(plan.get("scope") in ("single_continuous_run", "aggregate_separate_runs"),
                       stage, "scope must distinguish continuous and aggregated exposure")
            if plan.get("scope") == "single_continuous_run":
                self.check(len(rows) == 1, stage, "continuous claim must use one uninterrupted run")
            elif plan.get("scope") == "aggregate_separate_runs":
                self.check(nonempty(plan.get("timebase_ref")), stage,
                           "aggregated runs need a common independent timebase")
                intervals = []
                for row in rows:
                    p = row.get("parameters", {})
                    start, end = p.get("interval_start_us"), p.get("interval_end_us")
                    good = integer(start, 0, (1 << 64)-1) and integer(end, 1, (1 << 64)-1)
                    self.check(good and end > start and end-start >= row.get("after", {}).get("elapsed_us", 0),
                               stage, "invalid independent run interval")
                    if good:
                        intervals.append((start, end))
                intervals.sort()
                self.check(all(intervals[i-1][1] <= intervals[i][0] for i in range(1, len(intervals))),
                           stage, "aggregated exposure intervals overlap")
        if stage == "P6":
            work = data.get("workload", {})
            self.check(work.get("domain") in ("DSP", "graphics", "cellular", "SDR", "synthesis") and
                       work.get("kernel") not in (None, "", "CRC", "COPY", "FILL") and
                       nonempty(work.get("independent_oracle_ref")) and
                       work.get("result_matches_oracle") is True and
                       integer(work.get("resident_bytes"), 1, MAX_MEMORY) and
                       integer(work.get("resident_iterations"), 2) and
                       integer(work.get("wire_bytes"), 1, (1 << 64)-1),
                       stage, "representative resident workload/oracle/accounting required")
            self.check(bool(by_kind("machine")), stage, "machine counters required")
            fir = [c for c in by_kind("s3") if c.get("after", {}).get("workload") == "FIR_Q15"]
            self.check(bool(fir), stage, "P6 needs the executable S3 FIR result")
            if fir:
                wire = sum(c.get("after", {}).get("slots", 0)*1024 for c in fir
                           if integer(c.get("after", {}).get("slots"), 1))
                self.check(work.get("domain") == "DSP" and work.get("kernel") == "CM_FIR_Q15" and
                           work.get("resident_bytes") == 15872 and work.get("resident_iterations") == 8 and
                           work.get("wire_bytes") == wire,
                           stage, "P6 workload must match FIR result and full-duplex slot byte-times")
        if stage == "P7":
            self.check({c.get("tile") for c in by_kind("machine")} == {0, 1} and
                       {c.get("tile") for c in by_kind("s3")} == {0, 1},
                       stage, "clean concurrent evidence from both tiles required")
            self.check(nonempty(data.get("concurrency_scope_ref")), stage,
                       "common timestamp/scope evidence of overlap required")

    def run(self):
        r = self.record
        if not self.check(isinstance(r, dict), "record", "object required"):
            return self.report(None)
        self.check(r.get("schema") == SCHEMA and r.get("programme") == PROGRAMME,
                   "record", "schema/programme mismatch")
        self.check(r.get("disposition") == "DRAFT_HOLD", "record", "tool cannot grant release")
        self.check(bool(SHA40.fullmatch(str(r.get("source_sha", "")))), "record", "full source SHA required")
        stages = r.get("stages")
        if not self.check(isinstance(stages, dict) and set(stages) == set(STAGES),
                          "record", "exact P0 through P7 stage set required"):
            return self.report(None)
        session = r.get("session", {})
        any_pass = any(isinstance(v, dict) and v.get("status") == "PASS" for v in stages.values())
        if any_pass:
            self.check(r.get("hardware_present") is True, "record", "physical PASS requires hardware_present=true")
            self.check(isinstance(session, dict) and
                       all(nonempty(session.get(k)) for k in ("id", "operator", "started_utc", "fixture_ref",
                           "population_ref", "rail_policy_ref", "epoch_authority_ref")),
                       "session", "operator, fixture, population, rail and epoch provenance required")
            self.check(isinstance(session.get("board_serials"), list) and
                       len(session["board_serials"]) == 2 and all(nonempty(v) for v in session["board_serials"]),
                       "session", "record both board/tile serial identifiers")
        leases = session.get("epoch_sessions", {}) if isinstance(session, dict) else {}
        self.check(isinstance(leases, dict), "session", "epoch_sessions must be an object")
        if isinstance(leases, dict):
            ordered, orders = [], set()
            for name, lease in leases.items():
                if not self.check(nonempty(name) and isinstance(lease, dict) and
                                  integer(lease.get("order"), 1) and
                                  nonempty(lease.get("authority_ref")) and
                                  isinstance(lease.get("epochs"), dict),
                                  "epoch session "+str(name), "order, authority_ref and epochs required"):
                    continue
                self.check(lease["order"] not in orders, "epoch session "+name, "duplicate order")
                orders.add(lease["order"])
                ordered.append((lease["order"], name, lease["epochs"]))
            prior = {}
            for _, name, epochs in sorted(ordered):
                for entity, value in epochs.items():
                    self.check(entity in ("101", "102", "1", "2", "3", "4") and integer(value, 1),
                               "epoch session "+name, "unknown entity or nonzero uint32 epoch missing")
                    if entity in prior and integer(value, 1):
                        self.check(value > prior[entity], "epoch session "+name,
                                   "reset/rearm epoch must increase for "+entity)
                    if integer(value, 1):
                        prior[entity] = value
        previous_pass = True
        completed = None
        capture_ids = set()
        for stage, (_, checks) in STAGES.items():
            data = stages[stage]
            if not self.check(isinstance(data, dict), stage, "stage object required"):
                previous_pass = False
                continue
            status = data.get("status")
            self.check(status in ("NOT_RUN", "HOLD", "PASS"), stage, "unknown status")
            if status != "PASS":
                self.holds.append(f"{stage}: {status}")
                previous_pass = False
                continue
            self.check(previous_pass, stage, "earlier stage is not PASS")
            values = data.get("checks", {})
            self.check(isinstance(values, dict) and all(values.get(key) is True for key in checks),
                       stage, "all named operator checks must be true")
            self.evidence(data.get("evidence"), stage+".evidence", required=True)
            captures = data.get("captures")
            if not self.check(isinstance(captures, list), stage, "captures must be a list"):
                continue
            for index, capture in enumerate(captures):
                if isinstance(capture, dict):
                    name = capture.get("id")
                    self.check(nonempty(name) and name not in capture_ids, stage, "unique capture id required")
                    capture_ids.add(name)
                self.capture(capture, stage, f"{stage}.capture[{index}]")
            self.stage_rules(stage, data)
            if previous_pass:
                completed = stage
        return self.report(completed)

    def report(self, completed):
        return {
            "schema_valid": not self.errors, "disposition": "DRAFT_HOLD",
            "release_authorized": False, "completed_through": completed if not self.errors else None,
            "errors": self.errors, "holds": self.holds, "counter_deltas": self.deltas,
            "meaning": "Internal record consistency only; no independent electrical or measurement attestation.",
        }


def validate(record, directory):
    validator = Validator(record, directory)
    try:
        return validator.run()
    except (AttributeError, TypeError, KeyError, ValueError) as error:
        validator.errors.append("malformed nested record: "+str(error))
        return validator.report(None)


def import_s3(log, tile, image_id, capture_id, epoch_session=""):
    found = {}
    for line in Path(log).read_text(encoding="utf-8").splitlines():
        for tag in ("COMPUTE_ID", "COMPUTE_ARMED", "COMPUTE_RESULT"):
            prefix = tag+" "
            if line.startswith(prefix):
                if tag in found:
                    raise ValueError("multiple "+tag+" records; split separate sessions")
                found[tag] = json.loads(line[len(prefix):])
    if set(found) != {"COMPUTE_ID", "COMPUTE_ARMED", "COMPUTE_RESULT"}:
        raise ValueError("log needs one ID, ARMED and RESULT record")
    ident, armed, result = (found[k] for k in ("COMPUTE_ID", "COMPUTE_ARMED", "COMPUTE_RESULT"))
    if len({ident.get("token"), armed.get("token"), result.get("token")}) != 1:
        raise ValueError("identity/arm/result token mismatch")
    if ident.get("source") != result.get("source"):
        raise ValueError("identity/result source mismatch")
    mode = ident.get("workload", "CRC")
    if mode not in ("CRC", "FIR_Q15", "CA_WORLD") or result.get("workload", "CRC") != mode or armed.get("workload", "CRC") != mode:
        raise ValueError("identity/arm/result workload mismatch")
    if mode == "CRC":
        if ident.get("crc_repeats_requested") != result.get("crc_repeats_requested"):
            raise ValueError("identity/result requested repetition mismatch")
    elif mode == "FIR_Q15" and (ident.get("fir_jobs_requested") != 8 or result.get("fir_jobs_requested") != 8):
        raise ValueError("identity/result fixed FIR count mismatch")
    item = capture_template("s3", tile, image_id, capture_id)
    item.update({"identity": armed, "after": result, "epoch_session": epoch_session,
                 "evidence": [file_record(log)],
                 "operator_arm_ref": "retained COMPUTE_ARMED line; attach fixture authorization separately"})
    return item



def fir_fixture(directory, source):
    """Synthetic resident-state stimulus and an independent integer oracle."""
    if not SHA40.fullmatch(source):
        raise ValueError("source must be a full commit SHA")
    root = Path(directory)
    root.mkdir(parents=True, exist_ok=True)
    samples, taps, iterations = 3840, 64, 8
    data = [(i*73+(i//17)*101) % 32768-16384 for i in range(samples)]
    coefficients = [512]*taps
    named = {
        "input.bin": struct.pack("<"+"h"*samples, *data),
        "coefficients.bin": struct.pack("<"+"h"*taps, *coefficients),
        "initial-state.bin": bytes(136),
    }
    # List-based full convolution, independent of the C circular-state layout.
    history = [0]*(taps-1)
    expected = []
    for iteration in range(iterations):
        output = []
        for value in data:
            history.append(value)
            total = sum(history[-taps:])*512
            rounded = (total+16384)//32768 if total >= 0 else -((-total+16384)//32768)
            output.append(max(-32768, min(32767, rounded)))
        name = f"expected-output-{iteration+1:02d}.bin"
        named[name] = struct.pack("<"+"h"*samples, *output)
        expected.append(name)
    # 3840 is a multiple of 64: the final circular cursor is zero.
    named["expected-final-state.bin"] = struct.pack("<IHH64h", 0x31524946, taps, 0, *data[-taps:])
    files = {}
    for name, data_bytes in named.items():
        path = root/name
        path.write_bytes(data_bytes)
        files[name] = {**file_record(path), "crc32": zlib.crc32(data_bytes)}
    manifest = {
        "kind": "synthetic_fir_stimulus_and_oracle", "physical_evidence": False,
        "source_sha": source, "domain": "DSP", "kernel": "CM_FIR_Q15",
        "kernel_id": 3, "samples_per_job": samples, "taps": taps, "iterations": iterations,
        "requested_object_bytes": {"source": samples*2, "destination": samples*2,
                                   "state": 136, "auxiliary": taps*2},
        "page_rounded_resident_bytes": 15872, "expected_macs_total": samples*taps*iterations,
        "submission": {"kernel": 3, "flags": 0, "count": samples, "param0": taps,
                       "param1": 0, "source_offset": 0, "destination_offset": 0,
                       "state_offset": 0, "deadline_us": 5000000},
        "handle_binding": "Bind four owner/epoch handles returned by ALLOC; never send pointers.",
        "state_rule": "Write initial-state.bin once; keep the state handle across eight jobs.",
        "expected_outputs": expected, "files": files,
    }
    write_json(manifest, root/"manifest.json")
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    template = sub.add_parser("template", help="create an empty NOT_RUN campaign record")
    template.add_argument("--source-sha", required=True)
    template.add_argument("--output", required=True)
    cap = sub.add_parser("capture-template", help="emit unknown/null fields, never fake observations")
    cap.add_argument("--kind", choices=RAW_FIELDS, required=True)
    cap.add_argument("--tile", type=int, choices=(0, 1), required=True)
    cap.add_argument("--image-id", required=True)
    cap.add_argument("--id", required=True)
    cap.add_argument("--output", required=True)
    artifact = sub.add_parser("artifact", help="hash a local binary and record its build identity")
    artifact.add_argument("file")
    artifact.add_argument("--kind", choices=RAW_FIELDS, required=True)
    artifact.add_argument("--source-sha", required=True)
    artifact.add_argument("--experimental", type=int, choices=(0, 1), default=0)
    artifact.add_argument("--crc-repeats", type=int, default=8)
    artifact.add_argument("--workload", choices=("CRC", "FIR_Q15", "CA_WORLD"), default="CRC")
    artifact.add_argument("--output")
    evidence = sub.add_parser("evidence", help="hash an existing evidence file")
    evidence.add_argument("file")
    evidence.add_argument("--output")
    importer = sub.add_parser("import-s3", help="parse one retained ID/ARMED/RESULT session")
    importer.add_argument("log")
    importer.add_argument("--tile", type=int, choices=(0, 1), required=True)
    importer.add_argument("--image-id", required=True)
    importer.add_argument("--id", required=True)
    importer.add_argument("--epoch-session", required=True)
    importer.add_argument("--output", required=True)
    fir = sub.add_parser("fir-fixture", help="generate synthetic input/coefficients and eight resident-state references")
    fir.add_argument("--source-sha", required=True)
    fir.add_argument("--output-dir", required=True)
    check = sub.add_parser("validate", help="check records/files; never grant board release")
    check.add_argument("record")
    check.add_argument("--require-stage", choices=STAGES)
    check.add_argument("--output")
    args = parser.parse_args(argv)
    try:
        if args.command == "template":
            write_json(record_template(args.source_sha), args.output)
        elif args.command == "capture-template":
            write_json(capture_template(args.kind, args.tile, args.image_id, args.id), args.output)
        elif args.command == "artifact":
            if not SHA40.fullmatch(args.source_sha) or not integer(args.crc_repeats, 1, 512):
                raise ValueError("full source SHA and repetition count 1..512 required")
            item = {"kind": args.kind, "source_sha": args.source_sha,
                    "experimental": args.experimental, "binary": file_record(args.file)}
            if args.kind == "s3":
                item["workload"] = args.workload
                if args.workload == "CRC":
                    item["crc_repeats"] = args.crc_repeats
                elif args.workload == "FIR_Q15":
                    item["fir_jobs"] = 8
                else:
                    item["world_jobs"] = 2
            write_json(item, args.output)
        elif args.command == "evidence":
            write_json(file_record(args.file), args.output)
        elif args.command == "fir-fixture":
            manifest = fir_fixture(args.output_dir, args.source_sha)
            print(json.dumps({"manifest": str(Path(args.output_dir)/"manifest.json"),
                              "files": len(manifest["files"]), "physical_evidence": False}))
        elif args.command == "import-s3":
            write_json(import_s3(args.log, args.tile, args.image_id, args.id, args.epoch_session), args.output)
        else:
            path = Path(args.record)
            report = validate(json.loads(path.read_text(encoding="utf-8")), path.parent)
            write_json(report, args.output)
            if not report["schema_valid"]:
                return 1
            if args.require_stage:
                done = report["completed_through"]
                if done is None or list(STAGES).index(done) < list(STAGES).index(args.require_stage):
                    return 2
        return 0
    except (OSError, ValueError, TypeError, KeyError) as error:
        print("qualification record refused: "+str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
