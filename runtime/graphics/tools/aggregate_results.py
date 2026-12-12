#!/usr/bin/env python3
"""Conservative raw-record analysis; no host text is promoted to optical evidence."""
from __future__ import annotations
import argparse,collections,hashlib,json,math,pathlib,re,statistics
from capture_serial import parse_record,record_failure,workload_plan,identity_matches

NATIVE_PIXELS=320*240

def quantiles(values):
    if not values:return None
    if any(isinstance(v,bool) or not isinstance(v,(int,float)) or not math.isfinite(v) or v<0 for v in values):raise ValueError('invalid timing sample')
    v=sorted(values)
    return {'samples':len(v),'median':statistics.median(v),'p95':v[math.ceil(.95*len(v))-1],
            'p99':v[math.ceil(.99*len(v))-1],'max':v[-1],'percentile_method':'nearest-rank'}

def uint(record,key):
    value=record.get(key)
    if isinstance(value,bool) or not isinstance(value,int) or value<0:raise ValueError('missing/invalid nonnegative integer: '+key)
    return value

def boolean(record,key):
    if not isinstance(record.get(key),bool):raise ValueError('missing/invalid boolean: '+key)
    return record[key]

def _attested(receipt,records):
    if not receipt:return False
    return (receipt.get('schema')=='espluster.graphics.serial-capture.v1' and
        receipt.get('measurement_class')=='physical-board-capture' and receipt.get('complete_capture') is True and
        receipt.get('source_observed') is True and receipt.get('failures')==[] and
        isinstance(receipt.get('lease_id'),str) and bool(receipt['lease_id']) and
        re.fullmatch('[0-9a-f]{64}',str(receipt.get('lease_sha256',''))) is not None and
        re.fullmatch('[0-9a-f]{64}',str(receipt.get('image_sha256',''))) is not None and
        re.fullmatch('[0-9a-f]{40}',str(receipt.get('image_source',''))) is not None and
        receipt.get('records')==len(records))

def analyse(records,receipt=None):
    problems=[];groups=collections.defaultdict(list);frames=collections.defaultdict(list);summaries=collections.defaultdict(list)
    configs={};origins={};memory_samples=[];memory_ends=[];kernel_samples=[];kernel_ends=[];memory_ids=[];kernel_ids=[];skips=[]
    attested=_attested(receipt,records);sources=set();invalid=0;selftests=[]
    admitted_run=receipt.get('display_run_id') if receipt else None
    for r in records:
        try:
            if not isinstance(r,dict) or not isinstance(r.get('type'),str):raise ValueError('missing record type')
            kind=r['type'];source=r.get('source_sha',r.get('source'))
            if source is not None:
                if not isinstance(source,str) or not re.fullmatch('[0-9a-f]{40}',source):problems.append('invalid source identity')
                else:sources.add(source)
                if receipt and source!=receipt.get('image_source'):problems.append('source mismatch')
            failure=record_failure(r)
            if failure:problems.append(failure)
            if kind.startswith('gfx_') and kind in ('gfx_config','gfx_timing_origin','gfx_frame','gfx_summary'):
                run=uint(r,'run_id')
                # status before a workload can print an old or zero-run summary.
                # It is identity/state evidence, never this capture's terminal.
                if r.get('_capture_workload_sent') is False or run==0:continue
                if admitted_run is not None and run!=admitted_run:problems.append('unexpected display run identity');continue
                if kind=='gfx_config':
                    boolean(r,'instrument')
                    if run in configs:problems.append('duplicate display configuration inside run')
                    configs[run]=r
                elif kind=='gfx_timing_origin':
                    if run in origins:problems.append('duplicate display timing origin')
                    origins[run]=r
                elif kind=='gfx_frame':frames[run].append(r)
                else:summaries[run].append(r)
            elif kind=='GFX_MEMORY_ID':memory_ids.append(r)
            elif kind=='GFX_ID':kernel_ids.append(r)
            elif kind=='GFX_MEMORY_END':memory_ends.append(r)
            elif kind=='GFX_BENCH_DONE':kernel_ends.append(r)
            elif kind=='GFX_MEMORY_SKIP':skips.append(r)
            elif kind=='GFX_SELFTEST':selftests.append(r)
            elif kind=='GFX_MEMORY_SAMPLE':
                if r.get('ok') is not True:raise ValueError('memory sample lacks exact integrity result')
                uint(r,'repeat');elapsed=uint(r,'elapsed_us');size=uint(r,'bytes');uint(r,'offset_alignment');uint(r,'checksum')
                if not size or any(not isinstance(r.get(k),str) or not r[k] for k in ('memory','operation')):raise ValueError('missing memory sample population')
                key=('memory',r.get('memory'),r.get('operation'),r['bytes'],r['offset_alignment'])
                groups[json.dumps(key)].append(elapsed);memory_samples.append(r)
            elif kind=='GFX_SAMPLE':
                if r.get('exact') is not True:raise ValueError('kernel sample lacks exactness')
                for name in ('op','candidate','pixels','calls','repeat','elapsed_us'):uint(r,name)
                if r['op']>5 or r['candidate'] not in (0,1) or r['calls']!=32:raise ValueError('unknown kernel benchmark population')
                key=('kernel',r['op'],r['candidate'],r['pixels'],r['calls'])
                groups[json.dumps(key)].append(r['elapsed_us']);kernel_samples.append(r)
        except (ValueError,KeyError,TypeError) as error:invalid+=1;problems.append(str(error))
    if len(sources)>1:problems.append('mixed source identities')
    if receipt and receipt.get('image_source') not in sources:problems.append('receipt source absent from records')
    if receipt and not attested:problems.append('capture incomplete, malformed or source unattested')
    run_results=[];valid_terminals=0;aggregate_runs=0
    for run in sorted(set(frames)|set(summaries)|set(configs)):
        rows=frames[run];finals=summaries[run];config=configs.get(run);summary=finals[-1] if finals else None
        if config is None:problems.append('display run missing configuration');continue
        if len(finals)!=1:problems.append('display run requires exactly one final summary')
        if summary is None:continue
        valid_terminals+=1
        try:
            if summary.get('status')!='COMPLETE_TRANSFER_ONLY':problems.append('display run not complete')
            counts={k:uint(summary,k) for k in ('completed_transfers','completed_full_frames','distinct_frames','repeated_frames',
                'missed_deadlines','dropped_frames','failed_frames','transmitted_pixels','last_completed_retire_us')}
            elapsed=uint(summary,'elapsed_us');duration=uint(config,'duration_s');fps=uint(config,'fps_target')
            origin=origins.get(run)
            if not origin or origin.get('deadline_semantics')!='final_dma_retirement':raise ValueError('missing/invalid display timing origin')
            epoch=uint(origin,'epoch_us')
            if not epoch:raise ValueError('invalid zero display epoch')
            if not elapsed or not duration or elapsed<duration*1000000:problems.append('display interval does not cover the configured duration')
            if counts['failed_frames']:problems.append('failed display frame')
            positions=counts['distinct_frames']+counts['repeated_frames']
            if not positions:problems.append('display run contains no completed frame positions')
            if counts['completed_full_frames']>counts['completed_transfers'] or counts['distinct_frames']>counts['completed_transfers'] or counts['completed_transfers']>positions:
                problems.append('impossible display completion counters')
            if counts['missed_deadlines']>positions or counts['transmitted_pixels']>counts['completed_transfers']*NATIVE_PIXELS:
                problems.append('impossible display coverage/deadline counters')
            instrument=boolean(config,'instrument');transfers=[]
            if instrument:
                if not rows:problems.append('instrumented run missing raw frame samples')
                indices=[uint(r,'frame_index') for r in rows]
                if indices!=list(range(len(rows))):problems.append('missing, duplicate or reordered frame samples')
                totals=collections.Counter();previous_crc=None;previous_retire=0
                for r in rows:
                    pixels=uint(r,'transmitted_pixels');changed=uint(r,'changed_pixels');regions=uint(r,'regions')
                    first=uint(r,'first_submit_us');last=uint(r,'last_retire_us');transfer=uint(r,'display_transfer_us')
                    for field in ('preparation_us','decode_us','frame_total_us'):uint(r,field)
                    repeated=boolean(r,'repeated');missed=boolean(r,'deadline_missed');dropped=uint(r,'dropped');intended=uint(r,'timestamp_us')
                    expected_deadline=epoch+(r['frame_index']+1)*1000000//fps if fps else 0
                    if intended!=expected_deadline or missed!=(bool(intended) and last>intended):problems.append('frame deadline differs from declared pacing/retirement')
                    crc=r.get('content_crc32')
                    if not isinstance(crc,str) or not re.fullmatch('[0-9a-f]{8}',crc):raise ValueError('invalid frame content CRC')
                    if pixels>NATIVE_PIXELS or changed>pixels:problems.append('invalid frame changed/transmitted coverage')
                    if repeated!=(previous_crc==crc):problems.append('repeated-frame flag differs from content transition')
                    if pixels:
                        if not regions or first<epoch or last<first or first<previous_retire or last>epoch+elapsed or transfer!=last-first:problems.append('invalid display submission/retirement chronology')
                        transfers.append(r);previous_retire=last
                    elif regions or first or last or transfer or changed or not repeated:problems.append('invalid unchanged zero-region frame')
                    previous_crc=crc
                    totals['completed_transfers']+=pixels>0;totals['completed_full_frames']+=pixels==NATIVE_PIXELS
                    totals['distinct_frames']+=not repeated;totals['repeated_frames']+=repeated
                    totals['missed_deadlines']+=missed;totals['dropped_frames']+=dropped;totals['transmitted_pixels']+=pixels
                if positions!=len(rows):problems.append('raw samples do not reconcile with completed frame positions')
                if any(totals[k]!=counts[k] for k in totals):problems.append('raw samples do not reconcile with transfer/coverage/content counters')
                if previous_retire!=counts['last_completed_retire_us']:problems.append('last retired transfer differs from final summary')
            else:
                aggregate_runs+=1
                if rows:problems.append('aggregate-only run unexpectedly contains raw frame samples')
                if receipt and receipt.get('aggregate_only') is not True:problems.append('instrumentation-off run was not explicitly admitted as aggregate-only')
            if receipt and receipt.get('aggregate_only') is True and instrument:problems.append('capture aggregate-only mode conflicts with target configuration')
            run_results.append({'run_id':run,'evidence_scope':'per-frame-transfer-records' if instrument else 'aggregate-only-no-frame-latency',
                'raw_frame_positions':len(rows),'zero_transfer_positions':positions-counts['completed_transfers'],
                'display_transfer_us':quantiles([r['display_transfer_us'] for r in transfers]),
                'frame_total_us':quantiles([r['frame_total_us'] for r in rows]),
                'preparation_us':quantiles([r['preparation_us'] for r in rows]),'decode_us':quantiles([r['decode_us'] for r in rows]),
                'distinct_content_transitions_per_second':counts['distinct_frames']*1e6/elapsed if elapsed else None,
                'completed_full_transfers_per_second':counts['completed_full_frames']*1e6/elapsed if elapsed else None,
                'completed_partial_transfers_per_second':(counts['completed_transfers']-counts['completed_full_frames'])*1e6/elapsed if elapsed else None,
                'missed_deadlines':counts['missed_deadlines'],'repeated_frames':counts['repeated_frames'],
                'dropped_frames':counts['dropped_frames'],'transmitted_pixels':counts['transmitted_pixels'],
                'optical_verified':False,'verify_each_frame':config.get('verify_each_frame')})
        except (ValueError,KeyError,TypeError) as error:invalid+=1;problems.append(str(error))
    if memory_samples or memory_ends:
        identities=[(r['memory'],r['operation'],r['bytes'],r['offset_alignment'],r['repeat']) for r in memory_samples]
        if len(identities)!=len(set(identities)):problems.append('duplicate memory sample identity')
        if len(memory_ends)!=1 or not memory_samples:problems.append('memory campaign requires samples and one final record')
        if len(memory_ids)!=1:problems.append('memory campaign requires one matching identity')
        token=memory_ids[0].get('token') if memory_ids else None
        if not isinstance(token,str) or not re.fullmatch('[0-9a-f]{16}',token):problems.append('invalid memory campaign token')
        if any(r.get('token')!=token for r in memory_samples+memory_ends):problems.append('memory sample/terminal token mismatch')
        if any(r.get('ok') is not True for r in memory_ends):problems.append('memory final result is not an explicit pass')
        valid_terminals+=len(memory_ends)
    if kernel_samples or kernel_ends:
        if len(kernel_ends)!=1 or not kernel_samples:problems.append('kernel campaign requires samples and one final record')
        if len(kernel_ids)!=1:problems.append('kernel campaign requires one matching identity')
        if not selftests or any(r.get('exact') is not True for r in selftests):problems.append('missing/failed kernel selftest')
        if any(type(r.get('dropped_telemetry')) is not int or r['dropped_telemetry']!=0 for r in kernel_ends):problems.append('kernel final telemetry counter is absent or nonzero')
        valid_terminals+=len(kernel_ends)
    if receipt:
        try:
            commands=receipt.get('commands_requested',[]);plan=workload_plan(commands)
            identification=receipt.get('identification',{})
            if not commands or not isinstance(identification,dict) or not identity_matches(identification,commands[0],receipt.get('image_source')):problems.append('receipt lacks the requested exact identity')
            elif not any(all(r.get(k)==v for k,v in identification.items()) for r in records):problems.append('receipt identity absent from raw records')
            if plan:
                terminals=receipt.get('terminal_records',[])
                if len(terminals)!=1 or terminals[0].get('type')!=plan['terminal_type'] or not any(all(r.get(k)==v for k,v in terminals[0].items()) for r in records):problems.append('receipt terminal does not match captured final record')
                if valid_terminals!=1:problems.append('capture has an unexpected number of campaign terminals')
                sent=[r.get('command') for r in receipt.get('commands_sent',[]) if isinstance(r,dict)]
                if sent!=receipt.get('commands_requested'):problems.append('receipt command transmission is incomplete')
                if plan['verb']=='run':
                    if admitted_run is None or admitted_run not in summaries:problems.append('requested display run lacks its terminal identity')
                    if any(c.split()[0] in ('status','export','stop') for c in sent[plan['command_index']+1:]):problems.append('display terminal is ambiguous or capture was cancelled')
                elif plan['verb']=='BENCH' and not memory_ends:problems.append('requested memory workload lacks its terminal')
                elif plan['verb']=='BENCHG':
                    if not kernel_ends:problems.append('requested kernel workload lacks its terminal')
                    repeats=int(plan['command'].split()[2]);expected={(op,candidate,n) for op in range(6) for candidate in (0,1) for n in (1,7,16,64,240,320,1024,4096)}
                    observed=collections.defaultdict(list)
                    for r in kernel_samples:observed[(r['op'],r['candidate'],r['pixels'])].append(r['repeat'])
                    if set(observed)!=expected or any(sorted(v)!=list(range(repeats)) for v in observed.values()):problems.append('kernel samples do not cover the requested complete matrix')
            elif valid_terminals:problems.append('unsolicited campaign lacks an admitted workload command')
        except (ValueError,KeyError,TypeError,IndexError,AttributeError) as error:problems.append('malformed receipt command plan: '+str(error))
    if not valid_terminals:problems.append('no final campaign record')
    admission='FAIL_OR_INCONCLUSIVE' if problems else ('CAPTURE_VALID_AGGREGATE_ONLY' if attested and aggregate_runs else 'CAPTURE_VALID_TRANSFER_ONLY' if attested else 'UNATTESTED')
    return {'schema':'espluster.graphics.analysis.v1','measurement_class':'physical-board-capture-analysis' if attested else 'unattested-log-analysis',
        'physical_display_observation':False,'admission':admission,'problems':sorted(set(problems)),
        'record_count':len(records),'invalid_records':invalid,'runs':run_results,'skipped_operations':skips,
        'memory_sample_count_reconciliation':'firmware_has_no_total_sample_counter' if memory_samples else None,
        'timing_groups':{k:quantiles(v) for k,v in groups.items()},'raw_samples_discarded':0}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('input',type=pathlib.Path);p.add_argument('--capture-receipt',type=pathlib.Path);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
    data=a.input.read_bytes();receipt=json.loads(a.capture_receipt.read_text()) if a.capture_receipt else None
    if receipt and receipt.get('records_file_sha256')!=hashlib.sha256(data).hexdigest():raise ValueError('captured record file hash mismatch')
    records=[];bad=0
    for line in data.decode('utf-8',errors='strict').splitlines():
        try:r=parse_record(line)
        except ValueError:r=None
        if r is None:bad+=1
        else:records.append(r)
    result=analyse(records,receipt);result['input_sha256']=hashlib.sha256(data).hexdigest();result['unparsed_lines']=bad
    if bad:result['problems'].append('unparsed/malformed record lines');result['admission']='FAIL_OR_INCONCLUSIVE'
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
    raise SystemExit(2 if result['problems'] else 0)
if __name__=='__main__':main()
