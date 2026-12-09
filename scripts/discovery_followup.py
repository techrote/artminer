"""Bounded artist-directed followup and actual process-interruption replay.
Developer evidence only; product search is implemented in native C++.
"""
import argparse, hashlib, json, pathlib, shutil, subprocess, time
from discovery_campaigns import measured, presentation, write_json

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',required=True);parser.add_argument('--campaigns',required=True)
    parser.add_argument('--output',required=True)
    args=parser.parse_args();exe=str(pathlib.Path(args.exe).resolve())
    source=pathlib.Path(args.campaigns)/'woven-currents-20261208-archive'/'images-all'
    out=pathlib.Path(args.output);out.mkdir(parents=True,exist_ok=False)
    plan={'version':1,'purpose':'Develop two visually reviewed flow systems with meaningful structural and parameter locks.',
        'parent_campaign':'woven-currents-20261208-archive','parent_indices':[20,35],
        'count':128,'seed':424201,'dimension':128,'workers':[1,2],
        'families':['parameters','topology','crossover'],'radius':0.12,'exploration':0.2,
        'parameter_locks':['recurrence:fold','recurrence:trap','palette:a0','palette:a1'],
        'structural_locks':['recurrence'],'allowed_prefixes':['core.discovery.'],
        'constraint':'contrast:0.03:0.98','status':'Agent directed development; owner HOLD'}
    write_json(out/'plan.json',plan)
    for index in plan['parent_indices']:shutil.copyfile(source/(str(index)+'.amr'),out/('parent-'+str(index)+'.amr'))
    manifest=out/'campaign.amd'
    command=[exe,'discovery','create',str(out/'parent-20.amr'),str(manifest),'128','424201','128',
        '--founder',str(out/'parent-35.amr'),'--radius','0.12','--exploration','0.2','--generation','16',
        '--families','parameters,topology,crossover','--allow','core.discovery.','--lock-node','recurrence',
        '--constraint','contrast:0.03:0.98','--elites','3']
    for lock in plan['parameter_locks']:command+=['--lock',lock]
    records=[]
    def run(command,name):
        result=measured(command,out,name);records.append({'name':name,**result})
        if result['exit_code']:raise RuntimeError(name+' failed; retained log explains why')
        return result
    run(command,'create')
    full=out/'uninterrupted.amd';crash=out/'interrupted.amd'
    shutil.copyfile(manifest,full);shutil.copyfile(manifest,crash)
    run([exe,'discovery','run',str(manifest),'2','--epochs','2'],'bounded-prefix')
    shutil.copyfile(str(manifest)+'.checkpoint',out/'preserved-prefix.checkpoint')
    run([exe,'discovery','resume',str(manifest),'2'],'resume')
    run([exe,'discovery','run',str(full),'1'],'uninterrupted-worker1')
    started=time.perf_counter()
    process=subprocess.Popen(['stdbuf','-oL',exe,'discovery','run',str(crash),'2'],
        stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
    first=process.stdout.readline()
    if not first.startswith('progress '):
        process.kill();process.communicate();raise RuntimeError('No durable prefix before interruption')
    process.kill();remainder=process.communicate()[0]
    (out/'actual-interruption.log').write_text(first+remainder,encoding='utf-8')
    if process.returncode!=-9:raise RuntimeError('Expected actual SIGKILL of the test child process')
    records.append({'name':'actual process interruption','exit_code':process.returncode,
        'first_durable_progress':first.strip(),'elapsed_seconds':time.perf_counter()-started})
    shutil.copyfile(str(crash)+'.checkpoint',out/'preserved-crash-prefix.checkpoint')
    run([exe,'discovery','resume',str(crash),'2'],'crash-resume')
    hashes={p.name:hashlib.sha256(pathlib.Path(str(p)+'.checkpoint').read_bytes()).hexdigest() for p in [manifest,full,crash]}
    if len(set(hashes.values()))!=1:raise RuntimeError('Worker/cancellation/crash checkpoint equivalence failed')
    run([exe,'discovery','replay',str(manifest),'all','--pixels'],'independent-replay')
    run([exe,'discovery','receipts',str(manifest),str(out/'receipts.tsv')],'receipts')
    presentation(exe,manifest,out,'all')
    result={'checkpoint_sha256':hashes,'all_identical':True,'records':records,
        'note':'Presentation and verification rerenders are separate from the128candidate creative search budget.'}
    write_json(out/'verification.json',result)
    print('FOLLOWUP_VERIFIED '+json.dumps({'checkpoint_sha256':hashes,'all_identical':True}),flush=True)
if __name__=='__main__':main()
