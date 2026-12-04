# ESPLUSTER First Article Qualification — ISO005B

**ELECTRICAL HOLD. No fabrication, electrical admission, programming, or measured physical acceptance.**

ISO005B only: 247 engineering references, standard-grade SQN-SN (not SQNX), hardware-window candidate, separate opt-in build OFF by default. Old direct-CS0 and ISO005-only identities cannot be reused. The v3 84-byte diagnostic reports sampled logic, not an analogue measurement. Never load or arm the opt-in image on the basis of the archive. All P0-P7 remain NOT_RUN.

The Rev-A-ISO005B first article is the generic-header design. A-SAFE omits U2/U12 only; static 1.8 V and all ISO005B parts stay fitted. This is not the former direct-CS0 board. A-MEM includes both APS6404L-SQN-SN devices. A-PG is unimplemented and refused. Direct-mating SuperMini mechanics are outside this article.

## Owner start (Windows)

Extract the whole owner archive and keep it immutable. Python 3.10+ is required for the qualification CLI; the original resident laboratory and native replay remain accessible via START-HERE.cmd and REPLAY.cmd. Use a separate folder for sessions, logs and exports. At a command prompt in the archive:

    FIRST-ARTICLE.cmd --help
    FIRST-ARTICLE.cmd demo "%TEMP%\espl-demo-001"
    FIRST-ARTICLE.cmd status "%TEMP%\espl-demo-001"
    FIRST-ARTICLE.cmd init "%USERPROFILE%\espl-board-001" --population A-MEM --operator OWNER --board BOARD001
    FIRST-ARTICLE.cmd status "%USERPROFILE%\espl-board-001"
    FIRST-ARTICLE.cmd guide "%USERPROFILE%\espl-board-001"
    FIRST-ARTICLE.cmd image qmi-safe

The demo runs the actual extracted native laboratory, the existing sustained-controller plan generator (never run), and independent FIR fixture generation. It exports a labelled synthetic bundle. All P stages remain NOT_RUN. No COM port or probe is opened. If the owner has no Python, install it separately from python.org; do not substitute a stale target package.

Configure the owner session with explicit, distinct SWD target selections (probe serials or independently selected connections), serial endpoints, fixture/rail policy/epoch-authority references:

    FIRST-ARTICLE.cmd configure SESSION --debugger OpenOCD --m0 PROBE0 --m1 PROBE1 --serial COM7 --serial COM8 --fixture-ref FIXTURE_REVIEW --rail-policy-ref RAIL_REVIEW --epoch-authority-ref LEDGER_REVIEW

Substitute actual identifiers; they are not automatically discovered. Add --hardware-observation-ref only after physical inspection. The CLI records observation, not admission. Use attach SESSION P0 evidence-file for measurement logs, capture-template SESSION P1 --tile 0 --kind machine-safe --capture-id M0SAFE for a structured capture and hash-bound ELF; import-s3 SESSION P6 retained-log --tile 0 --kind FIR --capture-id FIR01 --epoch-session E01 imports existing console evidence. Populate unknown fields, checks, epoch sessions and measurement records in record.json using the inherited campaign and validator. Add an actual operator review ref with review SESSION P0 --status PASS --operator-review-ref REVIEW01 only when the validator can verify the preceding evidence. It refuses incomplete stage progression. It never grants physical admission. Export SESSION output.zip includes the complete evidence directory, consistency report, and hash manifest.

For P0 record real rail observations with `rail SESSION --node NODE --minimum-v LOW --maximum-v HIGH --measured-v VALUE --limit-ref APPROVED_LIMIT --instrument-ref METER --evidence RAW_LOG`. The tool has no default rail limits and retains out-of-range observations, which refuse PASS. `check SESSION P0 CHECK_NAME --evidence RAW_LOG` records a named check with retained evidence; review requires all checks and underlying campaign rules. `interrupt SESSION STAGE --reason REASON --evidence RAW_LOG` retains the failure and marks the stage and any later PASS as HOLD. It does not stop physical hardware or allocate new epochs. Treat interruption as a physical recovery event, not permission to retry.

A-SAFE may establish P0/P1 independently but cannot pass the A-MEM P2-P7 chain. Maintain a separate board/population session for A-MEM. A failed or interrupted session is HOLD; preserve logs and obtain a fresh authority epoch before any subsequent hardware trial.

## SWD / serial workflow — deliberately manual

Reference: https://www.raspberrypi.com/documentation/microcontrollers/debug-probe.html and https://docs.kicad.org/9.0/en/cli/cli.html for CAD commands. A Raspberry Pi Debug Probe or a supported CMSIS-DAP compatible SWD probe is a candidate, not an assumed owner possession. Confirm OpenOCD supports RP2350 and the exact probe, and use an ARM GDB matching the SDK ELF. Use an independently reviewed probe/interface configuration and explicit serial selection. Do not use a generic Pico2 flash/UF2 installation workflow: the custom CS0 reaches PSRAM only through the proposed isolation circuit. Inspect rail and reset state before connecting; the probe does not power the target. No OTP, flash, unattended reset or automatic command sequencing.

The CLI image command verifies all archive hashes, target source/tree and ELF hash and prints the exact file. Operator loads only a stage-approved SRAM/no_flash ELF using the qualified OpenOCD/GDB procedure. Record actual probe, tile, loader command and ELF hash; do not execute arbitrary commands generated by this tool. The app does not launch OpenOCD, GDB, esptool, open COM, reset, flash, or write mailboxes. ROM before the SRAM application begins remains outside safe-idle guarantees. Never halt during QMI direct mode. Use the target README and inherited FIRST-ARTICLE.md for exact manual mailbox semantics. Obtain a coherent read-only binary dump of qmi_mailbox at an admitted idle snapshot, then run qmi-decode DUMP; equal even begin/end and exact 31-word little-endian length are required. Machine and transport also have exact-layout `mailbox-decode KIND DUMP` support; transport additionally requires `--repeat SECOND_DUMP`, an identical acknowledged idle or terminal dump, not a hardware coherence guarantee. `snapshot SESSION P1 M0SAFE before DUMP` imports a retained dump into an existing capture and preserves its raw bytes; use `after` for the second capture boundary. For transport, supply `--repeat` at each boundary. Explicit arm references, parameters, and epoch records still require operator entry. No command reads an actual probe. Arithmetic divider values are not measured clocks.

For P5, use the inherited source/runtime/fabric/transport003/tools/benchctl.py and its BENCH.md with its own explicit fixture review, matching target packages, epoch ledger and arm gate. The resident archive does not contain TRANSPORT-003 target firmware unless separately supplied from its source-matched workflow; never substitute the compute transport diagnostic. The new demo runs only the plan subcommand. A live sustained controller requires its separately qualified package and manual admission. For P6 retain FIR, and supplement with CA_WORLD capture: two eight-generation jobs, final readback, output CRCs 7c92d0f5 and a045b652, three allocations and frees, 196608 read bytes and 65536 written bytes. The inherited native oracle and resident visual report exercise the numerical contract. A console assertion is not independently measured physical parallelism.

## Manufacturing evidence (KiCad 9, Python 3 with pcbnew)

Run from a clean, exact committed checkout; output outside the repo, new directory each time:

    python qualification/first_article/preflight.py --repo . --population A-SAFE --output /tmp/espl-a-safe
    python qualification/first_article/preflight.py --repo . --population A-MEM --output /tmp/espl-a-mem --package /path/to/release
    python qualification/first_article/interface_audit.py --repo . --output /tmp/espl-interface.json
    python -B -m unittest discover -s qualification/first_article -p "test_*.py"

Return 1 on FAIL and 2 on HOLD/no release authorization. KiCad version, actual commands/exit codes, native ERC XML/netlist and DRC JSON, native fabrication exports, source file hashes and result hashes are retained. The checker runs ERC and existing native electrical pin graph validators from an isolated copy; a missing PCB is HOLD, not PASS. DRC includes schematic parity and all severities. Four copper layers, nonempty edge geometry, footprint references and numbered net-connected pads are verified independently via pcbnew and native XML. The future specialist must supply the actual layout before those checks can execute. KiCad default net naming and footprint-library identities must agree exactly. Mechanical-only footprints should be represented explicitly in the engineering ledger/source rather than silently ignored.

The strict first-article release contract extends release_manifest.schema.json: schema=1, revision=Rev-A-ISO005B, source_commit/source_tree exact, population, hardware_files mapping as emitted by source-identity.json, kicad_version equal to the fresh native report, files mapping of every release payload except source-manifest.json and checksums.sha256. The outer checksums.sha256 must cover every other file including the source manifest. Keep distinct packages for A-SAFE and A-MEM. Separate drill/ required; Gerber archive uses X2 file functions and matching KiCad 9 geometry regenerated with plot/drill origin. This first implementation intentionally refuses unknown output conventions rather than guessing transformations. It compares exact normalized Gerber drawing commands and Excellon commands (only creation comments removed), so use matching KiCad version/export flags. It checks fitted reference sets, exact known MPN and LCSC IDs, CPL side, 0.02 mm coordinate and 0.1 degree direct KiCad rotation tolerances. JLC-specific placement rotation correction, manually fitted connectors, stencil variant and pad/pin-1 geometry must be reviewed and explicitly reconciled in successor integration. Current conservative checker may reject a valid differently formatted package. Assembly PDF header is a structural check, not visual proof.

Review PCB stackup, decoupling/current paths, SI/return, pad accessibility, assembly drawing, connector/pin-1, board dimensions and exact part substitution separately. LCSC catalog identity: https://www.lcsc.com/product-detail/C42411118.html (RP2350A) and https://www.lcsc.com/product-detail/C5360304.html (APS6404L-SQN-SN). This does not establish actual JLCPCB assembly stock/eligibility. Capture the actual JLC order-time report with the selected service and board parameters. F8 remains HOLD regardless of any structural checker result. P0-P7 remain NOT_RUN in CI.

## Successor handoff

Electrical-closure and physical-PCB branches are independent. Integrate reviewed electrical contracts, board and footprint changes, then rerun both populations and source-matched builds. Reconcile exact engineering references/MPNs, manual assembly policy, package geometry/origin/rotation convention, actual library/footprint IDs and updated net graph tests. Establish native PCB positive/negative fixtures against the actual board, including intentional unrouting, DNP errors and bad orientations, before F7 admission. This tool does not invent a PCB or manufacture one. Runtime SRAM/stack high-water, measured clocks, power, temperature, DMA timing, PSRAM bandwidth and actual concurrency remain physical observations. No unsupported results are inferred.

CI adds host test/interface and native CAD evidence jobs, reuses the existing GCC/Clang/MSVC and eight target build matrix, and extends the independently replayed resident owner archive. No predecessor result authorizes a changed tree. 

## ISO005 overriding admission policy

The 005 schematic is a candidate, not a manufacturing release. The normal safe and experimental builds both compile the independent ISO005 hardware-enable option OFF. No attached fixture or digital PG reading grants admission. An explicit future electrical review must resolve internal reset and stalled-select hazards before a live PSRAM experiment. Never use a debugger halt during an active transaction; even unexpected debug loss is an unresolved electrical hazard. The old direct-CS0 population key is refused. Review `hardware/rp2350/dual-cordwood/NATIVE-QMI-ISOLATION-CLOSURE-005.md` rather than following obsolete direct-CS0 instructions in historical documents.

For a read-only, externally captured coherent idle/terminal dump of the separate `iso005_diag` symbol, use `FIRST-ARTICLE.cmd isolation-decode DUMP`. This prints sampled digital levels, requested state, reason, dwell and build option; it does not measure rails, establish safe switching or authorize a reset. Attach the raw dump and independent oscilloscope evidence separately. The ISO005 P2 evidence schema accepts only the 5 MHz candidate, pending grade and timing closure. P0-P7 remain NOT_RUN. Do not enable memory on the strength of this archive.
