#!/usr/bin/env python3
"""Verify downloaded GFX001 CI artifacts without executing any firmware.

Checks the original GitHub ZIP digests, each retained build receipt, source
markers, target configuration evidence and complete host test populations.
Produces the explicit candidate manifest consumed by package_evaluator.py.
No network, device discovery, serial access, reset or flash operation occurs.
"""
import argparse
import hashlib
import json
import pathlib
import re
import zipfile


IDF_PROFILES = {
    'cyd40', 'cyd80', 'cyd40-cinematic20', 'cyd80-cinematic20',
    's3-accelerator', 's3-accelerator-pie', 's3-accelerator-quad40',
    's3-internal-control', 's3-quad40', 's3-quad80',
    's3-quad120-conditional', 's3-octal40', 's3-octal80',
    's3-octal120-experimental', 's3-stream-quad40',
}
SOURCE_TREE = '61d5893784bd41600562214ed6b52b3017e09bf4'
SDK = 'fcae32885b0296b32044cb99ecbdc50d98dddb83'


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read(path):
    return json.loads(path.read_text(encoding='utf-8'))


def check_file(root, name, expected):
    p = (root / name).resolve()
    require(p.is_relative_to(root.resolve()) and p.is_file(), 'missing/escaping file: ' + name)
    require(digest(p) == expected['sha256'], 'file hash mismatch: ' + str(p))
    require(p.stat().st_size == expected['bytes'], 'file size mismatch: ' + str(p))


def check_sums(root, missing_allowed=()):
    missing = []
    for line in (root / 'SHA256SUMS').read_text().splitlines():
        expected, name = line.split('  ', 1)
        if root.name == 'rp2350':
            name = pathlib.PurePosixPath(name).name
        p = (root / name).resolve()
        require(p.is_relative_to(root.resolve()), 'escaping digest path')
        if not p.exists() and name in missing_allowed:
            missing.append({'path': name, 'sha256': expected})
            continue
        require(p.is_file() and digest(p) == expected, 'digest manifest mismatch: ' + str(p))
    return missing


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('artifacts', 'downloads', 'ci-artifacts', 'ci-jobs', 'output'):
        parser.add_argument('--' + key, required=True, type=pathlib.Path)
    parser.add_argument('--source', required=True)
    args = parser.parse_args()
    require(re.fullmatch('[0-9a-f]{40}', args.source), 'full source identity required')
    root = args.artifacts.resolve()
    ci = read(args.ci_jobs)
    require(ci['source_commit'] == args.source, 'CI source mismatch')
    jobs = ci['jobs']
    require(len(jobs) == 20 and all(j['status'] == 'completed' and j['conclusion'] == 'success' for j in jobs), 'incomplete/failed selected CI matrix')
    metadata = {a['id']: a for a in read(args.ci_artifacts)['artifacts']}
    require(len(metadata) == 20, 'expected twenty published artifacts')
    directories = {p.name for p in root.iterdir() if p.is_dir()}
    require(directories == IDF_PROFILES | {'host-gcc', 'host-clang', 'host-msvc', 'esp8266', 'rp2350'}, 'artifact population mismatch')
    downloads = []
    for folder in sorted(root.iterdir()):
        if not folder.is_dir():
            continue
        receipt = read(folder / 'DOWNLOAD-RECEIPT.json')
        artifact_id = receipt.get('artifact_id', receipt.get('id'))
        item = metadata[artifact_id]
        require(receipt['source_commit'] == args.source, 'download source mismatch')
        require(item['workflow_run']['head_sha'] == args.source and item['workflow_run']['id'] == ci['run_id'], 'artifact belongs to another source/run')
        archive = args.downloads / (folder.name + '.zip')
        require(archive.stat().st_size == item['size_in_bytes'], 'archive size mismatch')
        require('sha256:' + digest(archive) == item['digest'], 'GitHub artifact digest mismatch')
        with zipfile.ZipFile(archive) as z:
            require(z.testzip() is None, 'archive CRC failure')
            for member in z.infolist():
                if member.is_dir():
                    continue
                target = (folder / member.filename).resolve()
                require(target.is_relative_to(folder.resolve()), 'escaping ZIP path')
                require(target.is_file() and target.read_bytes() == z.read(member), 'extracted file differs from original archive')
        downloads.append({'profile': folder.name, 'artifact_id': artifact_id, 'archive_sha256': digest(archive), 'archive_bytes': archive.stat().st_size})

    firmware = []
    for name in sorted(IDF_PROFILES):
        folder = root / name
        r = read(folder / 'receipt.json')
        require(r['source_commit'] == args.source and r['source_tree'] == SOURCE_TREE, 'target source/tree mismatch')
        require(r['sdk_commit'] == SDK and r['sdk_version'] == '5.5.1', 'SDK mismatch')
        require(r['profile'] == name and r['exit_code'] == 0 and r['size_exit_code'] == 0 and not r['preflight_unqualified'], 'unqualified target build')
        require(r['physical_measurements'] is False and r['physical_admission'] is False, 'unexpected physical claim')
        for path, expected in r['files'].items():
            check_file(folder, path, expected)
        check_sums(folder)
        app = next(folder / p for p in r['files'] if '/' not in p and p.endswith('.bin'))
        require(args.source.encode() in app.read_bytes(), 'application source marker absent')
        config = folder / 'configuration-check.json'
        if config.exists():
            c = read(config)
            require(c['status'] == 'pass' and not c['errors'] and c['sdkconfig_sha256'] == digest(folder / 'sdkconfig'), 'configuration verification mismatch')
        firmware.append({k: r[k] for k in ('profile', 'target', 'intended_hardware_condition', 'sdk_version', 'sdk_commit', 'memory_mode', 'psram_requested_mhz', 'flash_requested_mhz', 'lcd_requested_hz', 'clock_experimental', 'vector_experimental', 'compiler')})
        firmware[-1].update({'receipt': name + '/receipt.json', 'application': name + '/' + app.name, 'application_bytes': app.stat().st_size, 'application_sha256': digest(app), 'sdkconfig_sha256': digest(folder / 'sdkconfig'), 'physical_measurements': False})

    hosts = []
    for label, expected_count in (('gcc', 38), ('clang', 38), ('msvc', 37)):
        folder = root / ('host-' + label) / 'host-package'
        r = read(folder / 'receipt.json')
        require(r['source_commit'] == args.source and r['source_tree'] == SOURCE_TREE, 'host source mismatch')
        require(r['compiled_worker_identity']['source_commit'] == args.source, 'compiled worker identity mismatch')
        for entry in r['files']:
            check_file(folder, entry['path'], entry)
        log = (folder / 'Testing/Temporary/LastTest.log').read_text()
        require(log.count('\nTest Passed.') == expected_count and '\nTest Failed.' not in log, 'host test population mismatch')
        hosts.append({'compiler': label, 'passed': expected_count, 'failed': 0, 'receipt': 'host-' + label + '/host-package/receipt.json', 'receipt_sha256': digest(folder / 'receipt.json')})

    for name in ('esp8266-sram', 'esp8266-flash'):
        folder = root / 'esp8266' / name
        r = read(folder / 'receipt.json')
        require(r['source_commit'] == args.source and r['status'] == 'BUILD_ONLY_MATCHED' and not r['issues'], 'ESP8266 source or qualification mismatch')
        require(r['physical'] is False and r['hardware_operated'] is False, 'unexpected ESP8266 physical claim')
        require(r['checks']['elf_reconstructs_identical_bin'] is True and r['resources']['fits'], 'ESP8266 binary identity/resource mismatch')
        for path, expected in r['artifacts'].items():
            check_file(folder, path, expected)
        check_sums(folder)
        firmware.append({'profile': name, 'receipt': 'esp8266/' + name + '/receipt.json', 'intended_hardware_condition': r['intended_profile'], 'sdk': r['sdk'], 'packages': r['actual_packages'], 'memory_mode': r['role'], 'cpu_requested_mhz': r['requested_cpu_mhz'], 'flash_requested_mhz': r['requested_flash_mhz'], 'resources': {k: v for k, v in r['resources'].items() if k != 'section_bytes'}, 'physical_measurements': False})

    folder = root / 'rp2350'
    require((folder / 'source.txt').read_text().strip() == args.source, 'RP source mismatch')
    missing = check_sums(folder, ('espl_graphics_rp2350_reference.dis', 'espl_graphics_rp2350_reference.hex'))
    require(args.source.encode() in (folder / 'espl_graphics_rp2350_reference.elf').read_bytes(), 'RP compiled source marker absent')
    size = (folder / 'size.txt').read_text().splitlines()[1].split()
    firmware.append({'profile': 'rp2350-sram-reference', 'intended_hardware_condition': 'Identified stock Raspberry Pi Pico 2; separately admitted SRAM/SWD loading only', 'sdk': 'Pico SDK 2.2.0', 'sdk_commit': 'a1438dff1d38bd9c65dbd693f0e5db4b9ae91779', 'compiler': 'GNU Arm 13.2.1 (hosted job log)', 'platform': 'rp2350-arm-s', 'memory_mode': 'no_flash; internal SRAM; PSRAM initialization disabled', 'cpu_requested_hz': 150000000, 'clock_basis': 'Pinned SDK RP2350 default; no application override; not a measured frequency', 'stdio_usb': False, 'stdio_uart': False, 'text_bytes': int(size[0]), 'data_bytes': int(size[1]), 'bss_bytes': int(size[2]), 'application': 'rp2350/espl_graphics_rp2350_reference.bin', 'application_sha256': digest(folder / 'espl_graphics_rp2350_reference.bin'), 'auxiliary_outputs_not_uploaded_by_CI': missing, 'physical_measurements': False})
    entries = [{'path': p.relative_to(root).as_posix(), 'bytes': p.stat().st_size, 'sha256': digest(p)} for p in sorted(root.rglob('*')) if p.is_file()]
    result = {'schema': 'espluster.graphics.evaluation-candidate.v1', 'disposition': 'Experimental / Draft / HOLD', 'firmware_source_commit': args.source, 'firmware_source_tree': SOURCE_TREE, 'base_resident_compute_commit': 'a10f71d661c7e0d7a5c7518700438345ec3dd106', 'pull_request': 'https://github.com/techrote/espluster/pull/30', 'physical_measurements': False, 'physical_admission': False, 'report_and_package_source': 'Separately recorded by SOURCE-MAP.json in the produced evaluator; later delivery-only changes do not replace this firmware source', 'workflow_run_id': ci['run_id'], 'workflow_url': 'https://github.com/techrote/espluster/actions/runs/' + str(ci['run_id']), 'workflow_conclusion': 'success', 'jobs_passed': len(jobs), 'firmware_profiles': firmware, 'host_qualification': hosts, 'downloads': downloads, 'artifact_files': entries, 'delivery_input_verifier_sha256': digest(pathlib.Path(__file__)), 'remaining_boundaries': ['No new physical board or optical presentation evidence', 'Actual board population, pin identity, owner authorization and exclusive lease required', '80MHz LCD and 120MHz PSRAM candidates are isolated experimental profiles', 'No direct CYD-S3 bulk streaming backend or physical distributed camera renderer', 'Native browser execution of the offline reviewer remains unverified', 'Original RP2350 SHA256SUMS also names two auxiliary .dis/.hex files omitted by CI upload; BIN/ELF/map/resource records are supplied and verified']}
    require(len(firmware) == 18, 'firmware profile count mismatch')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'status': 'PASS', 'source': args.source, 'ci_jobs': len(jobs), 'firmware_profiles': len(firmware), 'host_tests': hosts, 'artifact_files': len(entries), 'artifact_bytes': sum(x['bytes'] for x in entries), 'physical_measurements': False}))


if __name__ == '__main__':
    main()
