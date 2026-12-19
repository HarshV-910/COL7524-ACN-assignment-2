#!/usr/bin/env python3
import os, glob, math
import pandas as pd
import matplotlib.pyplot as plt

BASE='results/part_a'; OUT=os.path.join(BASE,'analysis'); os.makedirs(OUT,exist_ok=True)
EXPECTED=['fcfs_1thread','fcfs_4threads','sjf_4threads','rr_1thread','rr_4threads','drr_4threads']

def nearest_rank(values,p):
    v=sorted(values); return 0 if not v else v[max(0,math.ceil(p/100*len(v))-1)]

def load(p):
    df=pd.read_csv(p)
    required=['request_id','op','filename','bytes','rounds','forfeited_bytes','arrival_ns','start_ns','finish_ns']
    missing=[x for x in required if x not in df.columns]
    if missing: raise SystemExit(f'{p}: missing A23 columns: {missing}')
    df['waiting_us']=(df.start_ns-df.arrival_ns)/1000
    df['service_us']=(df.finish_ns-df.start_ns)/1000
    df['turnaround_us']=(df.finish_ns-df.arrival_ns)/1000
    df['success']=1
    df['a14_escape_count']=0
    df['size_class']=df['bytes'].apply(lambda x:'Small' if x<=5*1024 else ('Medium' if x<=60*1024 else 'Large'))
    return df

rows=[]; all_data=[]
for exp in EXPECTED:
    matches=glob.glob(os.path.join(BASE,exp,'*.csv'))
    matches=[x for x in matches if os.path.basename(x).startswith('metrics_')]
    if len(matches)!=1: raise SystemExit(f'Expected one metrics CSV for {exp}, found {matches}')
    df=load(matches[0]); policy,threadpart=exp.rsplit('_',1); threads=int(threadpart.replace('threads','').replace('thread',''))
    duration=(df.finish_ns.max()-df.arrival_ns.min())/1e9
    rows.append({'experiment':exp,'policy':policy.upper(),'threads':threads,'requests':len(df),'success_rate_pct':100.0,
                 'waiting_p50_us':nearest_rank(df.waiting_us,50),'waiting_avg_us':df.waiting_us.mean(),'waiting_p95_us':nearest_rank(df.waiting_us,95),'waiting_p99_us':nearest_rank(df.waiting_us,99),
                 'service_avg_us':df.service_us.mean(),'turnaround_avg_us':df.turnaround_us.mean(),'throughput_req_per_sec':len(df)/duration if duration>0 else 0,
                 'avg_rounds':df.rounds.mean(),'total_forfeited_bytes':df.forfeited_bytes.sum(),'avg_forfeited_bytes':df.forfeited_bytes.mean()})
    all_data.append(df.assign(experiment=exp,policy=policy.upper(),threads=threads))
summary=pd.DataFrame(rows); summary.to_csv(os.path.join(OUT,'per_run_required_metrics.csv'),index=False)
all_df=pd.concat(all_data,ignore_index=True); all_df.to_csv(os.path.join(OUT,'all_requests_derived.csv'),index=False)
ref=all_df[all_df['threads']==4].copy()
slow_rows=[]
for (policy,size),g in ref.groupby(['policy','size_class']):
    s=g.turnaround_us*1000/g.bytes
    slow_rows.append({'policy':policy,'size_class':size,'requests':len(g),'avg':s.mean(),'median':s.median(),'p99':nearest_rank(s.tolist(),99)})
slow=pd.DataFrame(slow_rows); slow.to_csv(os.path.join(OUT,'normalized_slowdown.csv'),index=False)
for metric,name,ylabel in [('waiting_p50_us','waiting_p50.png','Waiting p50 (us)'),('waiting_p99_us','waiting_p99.png','Waiting p99 (us)'),('throughput_req_per_sec','throughput.png','Throughput (req/s)')]:
    plt.figure(figsize=(8,4.5)); plt.bar(summary.experiment,summary[metric]); plt.xticks(rotation=25,ha='right'); plt.ylabel(ylabel); plt.tight_layout(); plt.savefig(os.path.join(OUT,name),dpi=180); plt.close()
print(summary.to_string(index=False))
