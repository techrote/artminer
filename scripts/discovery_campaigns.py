"""Reproducible developer evidence helper, never a product runtime dependency.
C++ performs all mutation, rendering, descriptors and archive decisions.
"""
import argparse, base64, hashlib, json, os, pathlib, platform, shutil, subprocess, time
from discovery_studies import ppm, png_bytes, contact_sheet

def write_json(path,value):
    pending=path.with_suffix(path.suffix+'.pending')
    pending.write_text(json.dumps(value,indent=2),encoding='utf-8');pending.replace(path)

def measured(command,directory,stem):
    started=time.perf_counter()
    wrapped=([shutil.which('stdbuf'),'-oL'] if shutil.which('stdbuf') else [])+command
    events=[]
    process=subprocess.Popen(wrapped,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,bufsize=1)
    with (directory/(stem+'.log')).open('w',encoding='utf-8') as log:
        for line in process.stdout:
            log.write(line);log.flush()
            events.append({'elapsed_seconds':time.perf_counter()-started,'text':line.rstrip()})
    process.stdout.close()
    if hasattr(os,'wait4'):
        _,status,usage=os.wait4(process.pid,0)
        process.returncode=os.waitstatus_to_exitcode(status)
        resources={'user_seconds':usage.ru_utime,'system_seconds':usage.ru_stime,
                   'peak_rss_kib':usage.ru_maxrss if platform.system()=='Linux' else None}
    else:
        process.wait();resources={'user_seconds':None,'system_seconds':None,'peak_rss_kib':None}
    result={'command':command,'exit_code':process.returncode,'wall_seconds':time.perf_counter()-started,
            'events':events,**resources}
    write_json(directory/(stem+'.timing.json'),result)
    return result

def presentation(exe,campaign,directory,selection):
    dump=directory/('images-'+selection)
    result=measured([exe,'discovery-dump',str(campaign),str(dump),selection],directory,'presentation-'+selection)
    if result['exit_code']:return result
    items=[]
    for image in sorted(dump.glob('*.ppm'),key=lambda p:int(p.stem)):
        w,h,data=ppm(image)
        image.with_suffix('.png').write_bytes(png_bytes(w,h,data))
        items.append({'candidate_index':int(image.stem),'ppm':str(image),'width':w,'height':h})
    if items:
        data=contact_sheet(items,directory/('contact-'+selection+'.png'),columns=8)
        write_json(directory/('contact-'+selection+'.json'),items)
        if directory.name.endswith('-20261208-archive'):
            print('ARTMINER_IMAGE_BEGIN '+directory.name,flush=True)
            print('ARTMINER_IMAGE_DATA '+base64.b64encode(data).decode('ascii'),flush=True)
            print('ARTMINER_IMAGE_END '+directory.name,flush=True)
        print('CAMPAIGN_CONTACT_ORDER '+directory.name+' '+json.dumps([i['candidate_index'] for i in items]),flush=True)
    return result

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',required=True);parser.add_argument('--output',required=True)
    parser.add_argument('--plan',default='docs/artistic-discovery-001/campaign-plan.json')
    parser.add_argument('--presentation',choices=['none','all','elites'],default='elites')
    parser.add_argument('--resume',action='store_true')
    args=parser.parse_args()
    root=pathlib.Path(__file__).resolve().parents[1]
    plan_path=pathlib.Path(args.plan)
    if not plan_path.is_absolute():plan_path=root/plan_path
    plan=json.loads(plan_path.read_text(encoding='utf-8'))
    exe=str(pathlib.Path(args.exe).resolve());output=pathlib.Path(args.output).resolve()
    output.mkdir(parents=True,exist_ok=args.resume)
    if (output/'plan.json').exists() and json.loads((output/'plan.json').read_text())!=plan:
        raise RuntimeError('campaign plan changed; use a new destination')
    write_json(output/'plan.json',plan)
    founders=output/'founders';founders.mkdir(exist_ok=True)
    for name in plan['founders']:
        dst=founders/(name+'.amr')
        if not dst.exists():shutil.copyfile(root/'docs/artistic-discovery-001/founders'/(name+'.amr'),dst)
    source=pathlib.Path(exe).parent/'artminer-build-source.txt'
    source_text=source.read_text() if source.exists() else ''
    if 'algorithm_source '+plan['algorithm_source'] not in source_text:
        raise RuntimeError('executable algorithm source differs from predeclared plan')
    write_json(output/'machine.json',{'platform':platform.platform(),'processor':platform.processor(),
        'cpu_count':os.cpu_count(),'executable_sha256':hashlib.sha256(pathlib.Path(exe).read_bytes()).hexdigest(),
        'build_source':source_text,'note':'Shared host CPU canonical measurements. No physical GPU or UI throughput claim.'})
    records=[]
    for founder in plan['founders']:
        for seed in plan['seeds']:
            for strategy in plan['strategies']:
                identity=f'{founder}-{seed}-{strategy}';directory=output/identity
                directory.mkdir(exist_ok=True);campaign=directory/'campaign.amd'
                record={'id':identity,'founder':founder,'seed':seed,'strategy':strategy,'directory':str(directory)}
                if not campaign.exists():
                    command=[exe,'discovery','create',str(founders/(founder+'.amr')),str(campaign),
                        str(plan['candidate_count']),str(seed),str(plan['dimension']),
                        '--radius',str(plan['mutation_radius']),'--exploration',str(plan['exploration']),
                        '--generation',str(plan['generation_size']),'--families',','.join(plan['families']),
                        '--axes',plan['axes'],'--objectives',plan['objectives'],'--elites',str(plan['elites_per_bin'])]
                    if strategy=='quarry_baseline':command.append('--baseline')
                    record['create']=measured(command,directory,'create')
                    if record['create']['exit_code']:
                        records.append(record);write_json(output/'runs.json',records);continue
                run_file=directory/'run.timing.json'
                if args.resume and run_file.exists() and json.loads(run_file.read_text())['exit_code']==0:
                    record['run']=json.loads(run_file.read_text())
                else:record['run']=measured([exe,'discovery','run',str(campaign),str(plan['workers'])],directory,'run')
                if record['run']['exit_code']==0:
                    receipts=directory/'receipts.tsv'
                    if not receipts.exists():
                        record['receipts']=measured([exe,'discovery','receipts',str(campaign),str(receipts)],directory,'receipts')
                    if args.presentation!='none' and not (directory/('images-'+args.presentation)).exists():
                        record['presentation']=presentation(exe,campaign,directory,args.presentation)
                records.append(record);write_json(output/'runs.json',records)
                print('CAMPAIGN_RUN '+json.dumps({k:v for k,v in record.items() if k not in ['create','receipts','presentation']}),flush=True)
    if len(records)!=len(plan['founders'])*len(plan['seeds'])*len(plan['strategies']):
        raise RuntimeError('missing planned campaign')
    if any(r.get('run',{}).get('exit_code',1) for r in records):
        raise RuntimeError('one or more campaigns failed; preserved logs contain the failure')
if __name__=='__main__':main()
