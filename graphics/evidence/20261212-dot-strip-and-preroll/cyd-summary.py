import csv,json,statistics as st
from pathlib import Path
rows=[]; profile=[]
def load(p):
 return [json.loads(x) for x in p.read_text().splitlines() if x]
def pick(v,x):
 s=sorted(v);return s[(len(s)*x+99)//100-1] if s else None
for cases in sorted(Path('.').glob('cinematic-index-*/*/cases.ndjson')):
 if not cases.stat().st_size: continue
 recs=load(cases.with_name('records.ndjson'))
 for r in load(cases):
  s=r['summary']; c=r['config']; cfg=r['settings']; st_=r['stats'];rid=c['run_id']
  logs=[j for j in recs if j.get('run_id')==rid]
  gram=[j for j in logs if j.get('type')=='gfx_gram']
  fr=[j for j in logs if j.get('type')=='gfx_frame']
  measured=s.get('completed_full_frames')
  rows.append(dict(port=r['port'],case=r['label'],seconds=cfg['duration'],target=cfg['fps'],split_crc=cfg['indexstrip'],instrumented=cfg['instrument'],display_hz=cfg['clock'],recorded_fps=r['distinct_fps'],frames=measured,missed=s['missed_deadlines'],dropped=s['dropped_frames'],repeated=s['repeated_frames'],faults=s['failed_frames'],quiet_log_drops=s['log_drop_count'],frame_p95_us=st_.get('frame_total_us',{}).get('p95'),prep_p95_us=st_.get('preparation_us',{}).get('p95'),crc_p95_us=st_.get('verification_us',{}).get('p95'),gram_samples=sum(g['samples'] for g in gram),gram_bad=sum(g['rgb_bad'] for g in gram),manifest=c['manifest_sha256']))
  if fr and 'attribution' in r['label']:
   e=next(j['epoch_us'] for j in logs if j.get('type')=='gfx_timing_origin')
   fps=cfg['fps']
   for j in fr:
    i=j['frame_index']; due0=e+i*1000000//fps; due1=e+(i+1)*1000000//fps
    work=j['frame_total_us']; retire=j['last_retire_us']; actual=retire-work
    profile.append(dict(mode=cfg['indexstrip'],frame=i,corpus=j['corpus_frame_index'],start_late_us=actual-due0,work_us=work,budget_us=due1-due0,end_late_us=retire-due1,miss=j['deadline_missed'],over_budget=work>due1-due0))
for name,data in [('cyd-v3.csv',rows),('cyd-attribution.csv',profile)]:
 if data:
  with open(name,'w',newline='',encoding='utf-8') as f:
   wr=csv.DictWriter(f,fieldnames=data[0]);wr.writeheader();wr.writerows(data)
for z in (0,1):
 q=[j for j in profile if j['mode']==z]
 if q:print('attribute',z,len(q),'miss',sum(j['miss'] for j in q),'work',sum(j['over_budget'] for j in q),'miss <= budget',sum(j['miss'] and not j['over_budget'] for j in q),'start p95',pick([j['start_late_us'] for j in q],95),'work p95',pick([j['work_us'] for j in q],95))
print(json.dumps({'cases':len(rows),'gram_samples':sum(x['gram_samples'] for x in rows),'gram_mismatches':sum(x['gram_bad'] for x in rows),'long':[x for x in rows if x['seconds']>=60]}))

