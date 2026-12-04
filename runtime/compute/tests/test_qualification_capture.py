#!/usr/bin/env python3
"""Synthetic software fixtures only; these are never hardware observations."""
import copy
import importlib.util
import json
import struct
from pathlib import Path
import tempfile
import unittest

PATH = Path(__file__).resolve().parents[1] / "tools" / "qualification_capture.py"
SPEC = importlib.util.spec_from_file_location("qualification_capture", PATH)
Q = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(Q)
SOURCE = "a" * 40


class QualificationRecords(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.binary = self.root / "synthetic.bin"
        self.binary.write_bytes(b"synthetic software fixture, not firmware")
        self.record = Q.record_template(SOURCE)
        self.record["session"]["epoch_sessions"]["synthetic"] = {
            "order": 1, "authority_ref": "synthetic authority fixture", "epochs": {"101": 7, "1": 9}}

    def tearDown(self):
        self.temp.cleanup()

    def image(self, kind, experimental=1, repeats=8):
        key = "synthetic-" + kind
        self.record["artifacts"][key] = {
            "kind": kind, "source_sha": SOURCE, "experimental": experimental,
            "crc_repeats": repeats, "binary": Q.file_record(self.binary),
        }
        return key

    def verify_capture(self, capture):
        validator = Q.Validator(self.record, self.root)
        validator.capture(capture, "P2", "synthetic")
        return validator

    def s3(self, repeats=128):
        result = {
            "source": SOURCE, "token": "1"*16, "client_epoch": 9, "bank_epoch": 7,
            "workload_ok": True, "reason": "complete", "slots": 1302,
            "operations": 650, "retries": 0, "resident_bytes": 4096,
            "crc_repeats_requested": repeats, "crc_repeats": repeats,
            "crc": Q.EXPECTED_CRC, "elapsed_us": 2000000, "dma_wait_us": 1000000,
            "physical_admission": False,
        }
        c = Q.capture_template("s3", 0, self.image("s3", 0, repeats), "s3-synthetic")
        c["after"] = result
        c["epoch_session"] = "synthetic"
        c["identity"] = {"token": "1"*16, "client": 1, "bank": 101,
                         "client_epoch": 9, "bank_epoch": 7}
        return c

    def fir_s3(self):
        c = self.s3(8)
        self.record["artifacts"][c["image_id"]].update(workload="FIR_Q15", fir_jobs=8)
        c["identity"]["workload"] = "FIR_Q15"
        for key in ("crc", "crc_repeats", "crc_repeats_requested"):
            c["after"].pop(key)
        c["after"].update(
            workload="FIR_Q15", slots=332, resident_bytes=15872, samples_per_job=3840,
            fir_taps=64, fir_jobs_requested=8, fir_jobs_completed=8, fir_jobs_released=8,
            outputs_verified=8, output_crcs=list(Q.FIR_OUTPUT_CRCS), state_verified=True,
            final_state_crc=Q.FIR_STATE_CRC, allocations_completed=4, frees_completed=4,
            kernel_macs=1966080, kernel_read_bytes=63552, kernel_write_bytes=78848)
        return c

    def test_resident_world_requires_all_witnesses(self):
        c=self.s3(8)
        self.record["artifacts"][c["image_id"]].update(workload="CA_WORLD",world_jobs=2)
        c["identity"]["workload"]="CA_WORLD"
        c["after"].update(workload="CA_WORLD",jobs_completed=2,observations_verified=2,
                          output_crcs=list(Q.WORLD_OUTPUT_CRCS),final_verified=True,
                          allocations_completed=3,frees_completed=3,
                          kernel_read_bytes=196608,kernel_write_bytes=65536)
        self.assertEqual(self.verify_capture(c).errors,[])
        for field,value in (("jobs_completed",1),("observations_verified",1),("output_crcs",[0,0]),
                            ("final_verified",False),("frees_completed",2),("kernel_read_bytes",0),
                            ("source","b"*40),("workload","CRC")):
            bad=copy.deepcopy(c);bad["after"][field]=value
            self.assertTrue(self.verify_capture(bad).errors,field)
        log=self.root/"world.log"
        ident={"source":SOURCE,"token":"1"*16,"workload":"CA_WORLD","physical_admission":False}
        log.write_text("COMPUTE_ID "+json.dumps(ident)+"\n"+
                       "COMPUTE_ARMED "+json.dumps(c["identity"])+"\n"+
                       "COMPUTE_RESULT "+json.dumps(c["after"])+"\n",encoding="utf-8")
        imported=Q.import_s3(log,0,c["image_id"],c["id"],"synthetic")
        self.assertEqual(self.verify_capture(imported).errors,[])
        log.write_text("COMPUTE_ID "+json.dumps(ident)+"\nCOMPUTE_ARMED "+json.dumps(c["identity"])+"\n",encoding="utf-8")
        with self.assertRaises(ValueError):Q.import_s3(log,0,c["image_id"],c["id"],"synthetic")

    def test_fir_result_requires_every_output_state_and_retirement(self):
        c = self.fir_s3()
        self.assertEqual(self.verify_capture(c).errors, [])
        for field, wrong in (("final_state_crc", 0), ("frees_completed", 3),
                             ("fir_jobs_released", 7), ("kernel_macs", 0)):
            changed = copy.deepcopy(c)
            changed["after"][field] = wrong
            self.assertTrue(self.verify_capture(changed).errors, field)
        reset = copy.deepcopy(c)
        reset["after"]["output_crcs"][1] = Q.FIR_OUTPUT_CRCS[0]
        self.assertTrue(self.verify_capture(reset).errors)
        self.record["artifacts"][c["image_id"]]["workload"] = "CRC"
        self.assertTrue(self.verify_capture(c).errors)

    def test_fir_log_import_preserves_mode_and_fixed_job_count(self):
        c = self.fir_s3()
        ident = {"source": SOURCE, "token": "1"*16, "workload": "FIR_Q15",
                 "fir_jobs_requested": 8, "physical_admission": False}
        log = self.root / "synthetic-fir.log"
        def save():
            log.write_text("COMPUTE_ID "+json.dumps(ident)+"\n"+
                           "COMPUTE_ARMED "+json.dumps(c["identity"])+"\n"+
                           "COMPUTE_RESULT "+json.dumps(c["after"])+"\n", encoding="utf-8")
        save()
        imported = Q.import_s3(log, 0, c["image_id"], c["id"], "synthetic")
        self.assertEqual(self.verify_capture(imported).errors, [])
        ident["workload"] = "CRC"
        save()
        with self.assertRaisesRegex(ValueError, "workload mismatch"):
            Q.import_s3(log, 0, c["image_id"], c["id"], "synthetic")

    def test_p6_refuses_crc_only_evidence(self):
        data = {"captures": [self.s3()], "workload": {
            "domain": "DSP", "kernel": "CM_FIR_Q15", "independent_oracle_ref": "synthetic",
            "result_matches_oracle": True, "resident_bytes": 15872,
            "resident_iterations": 8, "wire_bytes": 1024,
        }}
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P6", data)
        self.assertTrue(any("executable S3 FIR result" in e for e in v.errors))

    def test_p6_rejects_orphan_fir_and_zero_compute_exposure(self):
        crc, fir = self.s3(), self.fir_s3()
        crc["id"], fir["id"] = "crc-result", "fir-result"
        machine = {
            "id": "machine", "kind": "machine", "tile": 0, "epoch_session": "synthetic",
            "parameters": {"client_capture_ids": ["crc-result"]},
            "before": {"port_completed": [0, 0], "job_submitted": 0, "job_completed": 0, "kernel_steps": 0},
            "after": {"experimental": 1, "port_completed": [1302, 0],
                      "job_submitted": 128, "job_completed": 128, "kernel_steps": 640},
        }
        data = {"captures": [machine, crc, fir], "workload": {
            "domain": "DSP", "kernel": "CM_FIR_Q15", "independent_oracle_ref": "synthetic",
            "result_matches_oracle": True, "resident_bytes": 15872,
            "resident_iterations": 8, "wire_bytes": 332*1024,
        }}
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P6", data)
        self.assertTrue(any("supporting machine" in e for e in v.errors))
        machine["parameters"]["client_capture_ids"] = ["fir-result"]
        machine["after"].update(port_completed=[332, 0], job_submitted=8, job_completed=8, kernel_steps=0)
        data["captures"] = [machine, fir]
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P6", data)
        self.assertTrue(any("kernel_steps exposure" in e for e in v.errors))
        machine["after"]["kernel_steps"] = 128
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P6", data)
        self.assertEqual(v.errors, [])
        machine["epoch_session"] = "different-run"
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P6", data)
        self.assertTrue(any("supporting machine" in e for e in v.errors))

    def qmi(self):
        c = Q.capture_template("qmi", 0, self.image("qmi"), "qmi-synthetic")
        c["operator_arm_ref"] = "synthetic explicit arm fixture"
        for snap in (c["before"], c["after"]):
            snap.update({field: 0 for field in Q.COUNTERS["qmi"]})
            for field in Q.WIDE_COUNTERS["qmi"]:
                snap[field+"_low"] = snap[field+"_high"] = 0
            snap.update(snapshot_begin=2, snapshot_end=2, experimental=1)
        c["after"].update(state=3, result=0, requested_hz=15000000,
                          nominal_hz=15000000, test_bytes=4096, verified_bytes=4096,
                          read_bytes_low=8704, write_bytes_low=8192,
                          transactions_low=200, id=[0x00405D00, 0])
        return c

    def test_empty_template_cannot_qualify(self):
        r = Q.validate(self.record, self.root)
        self.assertTrue(r["schema_valid"])
        self.assertEqual(len(r["holds"]), 8)
        self.assertIsNone(r["completed_through"])
        self.assertFalse(r["release_authorized"])

    def test_pass_requires_physical_record_and_prior_stages(self):
        self.record["stages"]["P2"]["status"] = "PASS"
        r = Q.validate(self.record, self.root)
        self.assertFalse(r["schema_valid"])
        self.assertTrue(any("hardware_present" in e for e in r["errors"]))
        self.assertTrue(any("earlier stage" in e for e in r["errors"]))

    def test_binary_mutation_is_refused(self):
        c = self.s3()
        self.binary.write_bytes(b"changed artifact")
        self.assertTrue(any("hash/size mismatch" in e for e in self.verify_capture(c).errors))

    def test_s3_good_and_mismatched_identities(self):
        c = self.s3()
        self.assertEqual(self.verify_capture(c).errors, [])
        for field, wrong in (("bank_epoch", 8), ("crc_repeats_requested", 512),
                             ("crc", 0), ("physical_admission", True)):
            changed = copy.deepcopy(c)
            changed["after"][field] = wrong
            self.assertTrue(self.verify_capture(changed).errors, field)

    def test_s3_log_import_preserves_raw_identity(self):
        c = self.s3()
        ident = {"source": SOURCE, "token": "1"*16, "crc_repeats_requested": 128,
                 "physical_admission": False}
        log = self.root / "synthetic-s3.log"
        lines = ["COMPUTE_ID "+json.dumps(ident),
                 "COMPUTE_ARMED "+json.dumps(c["identity"]),
                 "COMPUTE_RESULT "+json.dumps(c["after"])]
        log.write_text("\n".join(lines)+"\n", encoding="utf-8")
        imported = Q.import_s3(log, 0, c["image_id"], c["id"], "synthetic")
        self.assertEqual(imported["after"], c["after"])
        self.assertEqual(self.verify_capture(imported).errors, [])
        log.write_text("\n".join(lines+[lines[-1]])+"\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "multiple"):
            Q.import_s3(log, 0, c["image_id"], c["id"], "synthetic")

    def test_qmi_prefix_exposure_and_coherent_snapshot(self):
        c = self.qmi()
        self.assertEqual(self.verify_capture(c).errors, [])
        for field, wrong in (("verified_bytes", 8192), ("read_bytes_low", 1),
                             ("snapshot_end", 3), ("timeouts", 1)):
            changed = copy.deepcopy(c)
            changed["after"][field] = wrong
            self.assertTrue(self.verify_capture(changed).errors, field)

    def test_reset_epoch_reuse_is_refused(self):
        self.record["session"]["epoch_sessions"]["reused"] = {
            "order": 2, "authority_ref": "synthetic reset", "epochs": {"101": 7, "1": 9}}
        r = Q.validate(self.record, self.root)
        self.assertFalse(r["schema_valid"])
        self.assertTrue(any("epoch must increase" in e for e in r["errors"]))

    def test_counter_reset_is_not_a_large_positive_delta(self):
        v = Q.Validator(self.record, self.root)
        self.assertIsNone(v.delta({"n": 0xFFFFFFFF}, {"n": 0}, "n", "synthetic"))
        self.assertIn("decreased", v.errors[0])

    def test_safe_machine_cannot_claim_an_armed_bank(self):
        c = Q.capture_template("machine", 0, self.image("machine", 0), "safe-synthetic")
        for snap in (c["before"], c["after"]):
            snap.update({field: 0 for field in Q.COUNTERS["machine"]})
            snap.update(snapshot_begin=2, snapshot_end=2, source=SOURCE,
                        magic=0x434D4D31, version=1, experimental=0,
                        kernel_time_us_low=0, kernel_time_us_high=0,
                        port_completed=[0, 0], port_faults=[0, 0],
                        wire_bytes_low=[0, 0], wire_bytes_high=[0, 0])
        c["after"].update(state=0, bank_capacity=0)
        self.assertEqual(self.verify_capture(c).errors, [])
        c["after"].update(state=1, bank_capacity=32768)
        self.assertTrue(any("safe build admitted" in e for e in self.verify_capture(c).errors))

    def test_malformed_nested_record_fails_closed(self):
        self.record["stages"]["P5"]["status"] = "PASS"
        self.record["stages"]["P5"]["plan"] = []
        r = Q.validate(self.record, self.root)
        self.assertFalse(r["schema_valid"])
        self.assertFalse(r["release_authorized"])

    def test_fir_fixture_keeps_state_and_never_claims_measurements(self):
        root = self.root / "fir-synthetic"
        m = Q.fir_fixture(root, SOURCE)
        self.assertFalse(m["physical_evidence"])
        self.assertEqual(m["expected_macs_total"], 1966080)
        self.assertEqual(m["page_rounded_resident_bytes"], 15872)
        self.assertEqual((root/"initial-state.bin").read_bytes(), bytes(136))
        first = (root/m["expected_outputs"][0]).read_bytes()
        warm = (root/m["expected_outputs"][1]).read_bytes()
        final = (root/m["expected_outputs"][-1]).read_bytes()
        self.assertEqual(struct.unpack("<h", first[:2])[0], -256)
        self.assertNotEqual(first, warm)
        self.assertEqual(warm, final)
        self.assertEqual(len((root/"expected-final-state.bin").read_bytes()), 136)
        self.assertEqual([m["files"][name]["crc32"] for name in m["expected_outputs"]], Q.FIR_OUTPUT_CRCS)
        self.assertEqual(m["files"]["expected-final-state.bin"]["crc32"], Q.FIR_STATE_CRC)
        for item in m["files"].values():
            self.assertEqual(Q.file_record(item["path"])["sha256"], item["sha256"])

    def test_aggregate_exposure_cannot_double_count_overlap(self):
        a, b = self.s3(), self.s3()
        a["parameters"].update(interval_start_us=0, interval_end_us=2000000)
        b["parameters"].update(interval_start_us=1000000, interval_end_us=3000000)
        data = {"captures": [a, b], "plan": {
            "minimum_elapsed_us": 4000000, "minimum_slots": 2604,
            "approved_before_run_ref": "synthetic plan", "timebase_ref": "synthetic timer",
            "scope": "aggregate_separate_runs",
        }}
        v = Q.Validator(self.record, self.root)
        v.stage_rules("P5", data)
        self.assertTrue(any("intervals overlap" in e for e in v.errors))


if __name__ == "__main__":
    unittest.main()
