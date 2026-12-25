"""End-to-end subprocess contract. All storage and services are isolated."""
import base64
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import uuid
import signal
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CLI = sys.argv[1]
def run(*args, data=None, code=0, env=None, cfg=None, error=None):
    e = dict(os.environ, SOMA_ROBOT='1')
    e.pop('SOMA_CONFIG_DIR', None)
    if env: e.update(env)
    a = [CLI, *args]
    if cfg is not None: a += ['--config-dir', str(cfg)]
    p = subprocess.run(a, input=data, capture_output=True, env=e, timeout=12)
    assert p.returncode == code, (a, p.returncode, p.stdout, p.stderr)
    result = json.loads(p.stdout)
    assert result['ok'] == (code == 0), result
    if error: assert result['error']['code'] == error, result
    return result

def payload(**v): return json.dumps(v).encode()

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp); cfg = root/'config'
    assert run('schema','models')['data']['command'] == 'models'
    assert run('schema','server','chat')['data']['spec']['input']['fields']=={'prompt':'string'}
    env={k:v for k,v in os.environ.items() if k not in ('SOMA_ROBOT','SOMA_OUTPUT')}
    q=subprocess.Popen([CLI,'schema'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,env=env)
    assert q.wait(timeout=5)==0
    assert json.loads(q.stdout.read())['ok']
    q.stdin.close();q.stdout.close();q.stderr.close()

    run('--bogus','--json',code=2,error='UNKNOWN_FLAG')
    run('models','list','--limit','--json',code=2,error='INVALID_ARGUMENT')
    run('models','list','--format','xml',code=2,error='INVALID_ARGUMENT')
    run('models','list','extra',code=2,error='INVALID_ARGUMENT')
    run('models','list','--port','42',code=2,error='INVALID_ARGUMENT')
    run(code=2,error='MISSING_COMMAND')
    run('schema','missing',code=2,error='INVALID_ARGUMENT')
    r=run('skills','list','--fields','name,enabled','--limit','2',cfg=cfg)
    assert r['meta']['total']>=4 and r['meta']['truncated']
    assert len(r['data']['items'])==2 and set(r['data']['items'][0])=={'name','enabled'}
    r2=run('skills','list','--fields','name,enabled','--limit','2','--cursor',r['meta']['next_cursor'],cfg=cfg)
    assert r2['data']['items'][0]!=r['data']['items'][0]
    run('skills','list','--cursor',base64.b64encode(b'2147483647').decode(),cfg=cfg,code=2,error='INVALID_ARGUMENT')
    run('models','list','--fields','missing',cfg=cfg,code=2,error='INVALID_ARGUMENT')
    assert not cfg.exists()
    # Explicit human mode beats environment/pretty; non-TTY automatically emits JSON.
    q=subprocess.run([CLI,'--format','human','--pretty'],capture_output=True,timeout=5,env=dict(os.environ,SOMA_ROBOT='1'))
    assert q.returncode==0 and q.stdout.startswith(b'soma-cli ')
    q=subprocess.run([CLI,'--pretty','schema','models','scan'],capture_output=True,timeout=5)
    assert q.returncode==0 and b'\n  "data"' in q.stdout
    assert run('skills','list',env={'SOMA_CONFIG_DIR':str(cfg)})['meta']['total']>=4
    # An explicitly selected pipe can receive input after process startup.
    q=subprocess.Popen([CLI,'agents','save','--input','-','--dry-run','--config-dir',str(cfg),'--json'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    time.sleep(.15)
    out,err=q.communicate(payload(name='Delayed',persona='Test'),timeout=5)
    assert q.returncode==0 and json.loads(out)['meta']['dry_run'],(out,err)
    assert not cfg.exists()
    p=payload(name='Producer',persona='Concise',memory='Fixture')
    run('agents','save','--input','-','--dry-run',data=b'{}',cfg=cfg,code=2,error='VALIDATION_FAILED')
    assert run('agents','save','--input','-','--dry-run',data=p,cfg=cfg)['meta']['dry_run']
    assert not cfg.exists()
    a=run('agents','save','--input','-',data=p,cfg=cfg)['data']['id']
    assert run('agents','get',a,'--fields','name,memory',cfg=cfg)['data']=={'name':'Producer','memory':'Fixture'}
    original=(cfg/'agent-profiles.json').read_bytes()
    run('agents','save','--input','-','--dry-run',data=p,cfg=cfg,code=4,error='DUPLICATE_RESOURCE')
    run('agents','remove',a,cfg=cfg,code=2,error='CONFIRMATION_REQUIRED')
    run('agents','remove',a,'--dry-run',cfg=cfg)
    assert (cfg/'agent-profiles.json').read_bytes()==original
    run('agents','remove',a,'--yes',cfg=cfg)
    run('agents','get',a,cfg=cfg,code=3,error='RESOURCE_NOT_FOUND')
    run('agents','save','--input','-',data=b'x'*262145,cfg=cfg,code=2,error='VALIDATION_FAILED')
    p=payload(name='Chat',executable=str(root/'llama-server'),model=str(root/'model.gguf'))
    run('models','save','--input','-','--dry-run',data=payload(name='Bad',executable='relative',model='relative'),cfg=cfg,code=2,error='VALIDATION_FAILED')
    run('models','save','--input','-',data=p,cfg=cfg)
    assert run('models','list',cfg=cfg)['data']['items'][0]['mtp_draft_max']==3
    p=payload(name='Chat',executable=str(root/'llama-server'),model=str(root/'model.gguf'),mtp_draft_max=5)
    run('models','save','--input','-',data=p,cfg=cfg)
    assert run('models','list',cfg=cfg)['data']['items'][0]['mtp_draft_max']==5
    run('models','save','--input','-',data=payload(name='Bad',executable=str(root/'llama-server'),model=str(root/'model.gguf'),mtp_draft_max=65),cfg=cfg,code=2,error='VALIDATION_FAILED')
    p=payload(name='Chat',executable=str(root/'llama-server'),model=str(root/'model.gguf'),self_spec=True)
    run('models','save','--input','-',data=p,cfg=cfg)
    item=run('models','list',cfg=cfg)['data']['items'][0]
    assert item['self_spec'] is True and item['mtp_draft']=='' and item['mtp_draft_max']==3
    run('models','save','--input','-',data=payload(name='Bad',executable=str(root/'llama-server'),model=str(root/'model.gguf'),mtp_draft=str(root/'mtp.gguf'),self_spec=True),cfg=cfg,code=2,error='VALIDATION_FAILED')
    run('models','save','--input','-',data=payload(name='Bad',executable=str(root/'llama-server'),model=str(root/'model.gguf'),embedding=True,self_spec=True),cfg=cfg,code=2,error='VALIDATION_FAILED')
    (root/'model.gguf').write_bytes(b'GGUF')
    assert len(run('models','scan','--dir',str(root))['data']['items'])==1
    run('models','remove','Chat','--yes',cfg=cfg)
    skill=b'---\nname: cue-sheet\ndescription: Rehearsal cues\n---\nUse cue markers.'
    run('skills','import','--input','-',data=skill,cfg=cfg)
    assert not next(s for s in run('skills','list',cfg=cfg)['data']['items'] if s['name']=='cue-sheet')['enabled']
    run('skills','enable','cue-sheet',cfg=cfg)
    run('skills','remove','cue-sheet','--yes',cfg=cfg)
    run('skills','remove','obs-scene-director','--dry-run',cfg=cfg,code=2,error='VALIDATION_FAILED')
    assert run('workflows','list',cfg=cfg)['data']['items']==[]
    run('workflows','get','missing',cfg=cfg,code=3,error='RESOURCE_NOT_FOUND')
    wid=str(uuid.uuid4())
    wf={'id':wid,'name':'Muted mic','collection':'Test','steps':[{'op':'set_input_mute','uuid':'mic','name':'Mic','owner':'','owner_name':'','item_id':'0','value':True}]}
    (cfg/'workflows.json').write_text(json.dumps({'version':1,'workflows':[wf]}))
    assert run('workflows','get',wid,cfg=cfg)['data']==wf
    run('workflows','remove',wid,'--dry-run',cfg=cfg)
    assert run('workflows','get',wid,cfg=cfg)['data']==wf
    run('workflows','remove',wid,'--yes',cfg=cfg)
    # Corrupt persisted data must not be replaced even with a valid input.
    bad=cfg/'agent-profiles.json';bad.write_bytes(b'broken')
    run('agents','save','--input','-',data=payload(name='New',persona='Test'),cfg=cfg,code=1,error='STORAGE_CORRUPT')
    assert bad.read_bytes()==b'broken'

    opts=run('overlay','options','--view','chat')['data']['items']
    assert opts
    run('overlay','draft','--view','chat','--input','-',data=b'{"invalid_key":true}',code=2,error='VALIDATION_FAILED')
    url=run('overlay','url','--view','chat','--channel','test_channel','--input','-',data=b'{}')['data']['url']
    assert url.startswith('http://127.0.0.1:5219/chat.html?')
    assert run('overlay','patch','--url',url+'&extra=a%20b#fragment','--input','-',data=b'{}')['data']['url']==url+'&extra=a%20b#fragment'
    run('overlay','url','--view','chat','--channel','invalid / channel','--input','-',data=b'{}',code=2,error='VALIDATION_FAILED')
    run('diagnose','log','--file',str(root/'absent.txt'),code=3,error='FILE_NOT_FOUND')
    log=root/'obs.txt';log.write_text('12:00:01.001: OBS started\n12:00:02.001: failed to open audio\n')
    assert run('diagnose','log','--file',str(log),'--fields','status')['data']=={'status':'analyzed'}
    crash=root/'crash.txt'
    crash.write_text('Unhandled exception: c0000005\nFault address: 123ABC (C:/PRIVATE_USER/obs-browser.dll)\nlibobs version: 33.0.1 (64-bit)\nThread ABC: PRIVATE_THREAD (Crashed)\nStack EIP Arg0 Arg1 Arg2 Arg3 Address\n0001 0002 0003 0004 0005 0006 obs-browser.dll!PRIVATE_FUNCTION\n')
    report=run('diagnose','crash','--file',str(crash))['data']
    assert report['exception_category']=='access_violation' and 'PRIVATE' not in json.dumps(report)

    assert run('diagnose','recording','--file',str(root/'model.gguf'))['data']['last_file']['state']=='nonempty'
    # Settings ledger: observed captures stay out of last-known-good until a passing canary.
    inv={'machine': {'host':'TEST','architecture':'x64','cpu':'fixture','logicalProcessors':8,'ramGiB':16,'gpus':[{'name':'GPU','memoryMiB':8192,'driverVersion':'600'}]},
         'obs': {'profile':'ProfileA','video':{'outputWidth':1920}},
         'capabilities': {'encoders':['av1','h264']},
         'service': {'api_key':'raw-secret'}}
    dry=run('ledger','capture','--input','-','--dry-run','--reason','fixture',data=json.dumps(inv).encode(),cfg=cfg)
    assert dry['meta']['dry_run'] and not (cfg/'ledger').exists()
    captured=run('ledger','capture','--input','-','--reason','fixture',data=json.dumps(inv).encode(),cfg=cfg)['data']
    assert captured['classification']=='observed' and captured['lastKnownGoodPointerPath'] is None
    assert run('ledger','status',cfg=cfg)['data']['machineCount']==1
    assert run('ledger','show','--which','latest',cfg=cfg)['data']['classification']=='observed'
    run('ledger','show','--which','good',cfg=cfg,code=3,error='RESOURCE_NOT_FOUND')
    probe={'streams':[{'codec_type':'video','codec_name':'av1','width':1920,'height':1080,'avg_frame_rate':'60/1','bits_per_raw_sample':'10','pix_fmt':'yuv420p10le','color_range':'tv','color_space':'bt709','color_transfer':'bt709','color_primaries':'bt709'},{'codec_type':'audio','codec_name':'aac'}]}
    expect={'codec':'av1','width':1920,'height':1080,'fps':60,'bitDepth':10,'colorRange':'tv','colorSpace':'bt709','colorTransfer':'bt709','colorPrimaries':'bt709'}
    blocked=run('ledger','canary','--input','-',data=json.dumps({'probe':probe,'expected':expect,'inventory':inv,'log_segment':'NVENC Error: x\n','frame_deltas':{'renderSkipped':0,'outputSkipped':0}}).encode(),cfg=cfg)['data']
    assert blocked['classification']=='BLOCKED'
    run('ledger','capture','--input','-','--canary',blocked['receiptPath'],'--reason','bad',data=json.dumps(inv).encode(),cfg=cfg,code=2,error='VALIDATION_FAILED')
    canary=run('ledger','canary','--input','-',data=json.dumps({'probe':probe,'expected':expect,'inventory':inv,'log_segment':'OBS started\n','frame_deltas':{'renderSkipped':0,'outputSkipped':0},'duration_seconds':8}).encode(),cfg=cfg)['data']
    assert canary['classification']=='WORKS' and canary['receiptPath']
    good=run('ledger','capture','--input','-','--canary',canary['receiptPath'],'--reason','good',data=json.dumps(inv).encode(),cfg=cfg)['data']
    assert good['classification']=='verified-good' and good['lastKnownGoodPointerPath']
    assert run('ledger','show','--which','good',cfg=cfg)['data']['classification']=='verified-good'
    changed=json.loads(json.dumps(inv)); changed['obs']['video']['outputWidth']=1280
    run('ledger','capture','--input','-','--canary',canary['receiptPath'],'--reason','mismatch',data=json.dumps(changed).encode(),cfg=cfg,code=2,error='VALIDATION_FAILED')
    assert run('ledger','verify',cfg=cfg)['data']['ok'] is True
    drift=run('ledger','diff','--input','-','--which','good',data=json.dumps(changed).encode(),cfg=cfg)['data']
    assert drift['classification']=='DRIFT' and drift['differenceCount']>=1
    assert run('ledger','diff','--input','-','--which','good',data=json.dumps(inv).encode(),cfg=cfg)['data']['classification']=='MATCH'
    verify=run('ledger','verify',cfg=cfg)['data']
    assert verify['ok'] is True and verify['receiptCount']>=2
    assert 'raw-secret' not in (cfg/'ledger'/captured['auditPath']).read_text()
    run('server','mcp-list','--url','https://example.com/mcp',code=2,error='INVALID_ARGUMENT')

    slow_started=threading.Event();slow_release=threading.Event()
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*a): pass
        def do_GET(self):
            key=self.headers.get('Authorization','')
            if key=='Bearer slow-fixture':
                slow_started.set();slow_release.wait(5);return
            if key and key!='Bearer test-key':
                self.send_response(401);self.end_headers();return
            body=b'{"data":[{"id":"local-fixture"}]}'
            self.send_response(200);self.send_header('Content-Type','application/json');self.end_headers();self.wfile.write(body)
        def do_POST(self):
            req=json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            if self.path=='/mcp':
                method=req['method']
                extra={}
                if method=='initialize':
                    result={'protocolVersion':'2025-11-25','capabilities':{'tools':{}},'serverInfo':{'name':'fixture','version':'1'}}
                    extra={'Mcp-Session-Id':'fixture-session'}
                elif method=='notifications/initialized':
                    assert self.headers['Mcp-Session-Id']=='fixture-session'
                    self.send_response(202);self.end_headers();return
                elif method=='tools/list':
                    assert self.headers['Mcp-Session-Id']=='fixture-session'
                    result={'tools':[{'name':'echo','inputSchema':{'type':'object'}}]}
                else: raise AssertionError(method)
                body=json.dumps({'jsonrpc':'2.0','id':req['id'],'result':result}).encode()
                self.send_response(200);self.send_header('Content-Type','application/json')
                for k,v in extra.items(): self.send_header(k,v)
                self.end_headers();self.wfile.write(body);return
            assert self.path=='/v1/chat/completions' and req['model']=='local-fixture'
            if req.get('stream'):
                body=b'data: {"choices":[{"delta":{"content":"Hi"},"finish_reason":null}]}\n\ndata: {"choices":[{"delta":{},"finish_reason":"stop"}]}\n\ndata: [DONE]\n\n'
                if req.get('stream_options')=={'include_usage':True}:
                    metrics=b'data: {"choices":[],"usage":{"prompt_tokens":5,"completion_tokens":2},"timings":{"predicted_per_second":23.5,"draft_n":4,"draft_n_accepted":3}}\n\n'
                    body=body.replace(b'data: [DONE]',metrics+b'data: [DONE]')
                mime='text/event-stream'
            else:
                body=b'{"choices":[{"message":{"content":"Hi"}}],"usage":{"prompt_tokens":5,"completion_tokens":2},"timings":{"predicted_per_second":23.5,"draft_n":4,"draft_n_accepted":3}}';mime='application/json'
            self.send_response(200);self.send_header('Content-Type',mime);self.end_headers();self.wfile.write(body)
    with ThreadingHTTPServer(('127.0.0.1',0),Handler) as server:
        thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
        port=str(server.server_port)
        assert run('server','models','--port',port)['data']['items']==[{'id':'local-fixture'}]
        assert run('server','models','--port',port,'--key-env','SOMA_CLI_TEST_KEY',env={'SOMA_CLI_TEST_KEY':'test-key'})['ok']
        run('server','models','--port',port,'--key-env','SOMA_CLI_TEST_KEY',env={'SOMA_CLI_TEST_KEY':'wrong'},code=5,error='AUTH_FAILED')
        if os.name!='nt':
            q=subprocess.Popen([CLI,'server','models','--port',port,'--key-env','SOMA_CLI_TEST_KEY','--json'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,env=dict(os.environ,SOMA_CLI_TEST_KEY='slow-fixture'))
            try:
                assert slow_started.wait(5)
                time.sleep(.1);q.send_signal(signal.SIGTERM)
                out,err=q.communicate(timeout=5)
                assert q.returncode==130 and json.loads(out)['error']['code']=='INTERRUPTED',(out,err,q.returncode)
            finally:
                slow_release.set()
                if q.poll() is None:q.kill();q.wait()

        assert run('server','mcp-list','--url','http://127.0.0.1:'+port+'/mcp','--fields','name')['data']['items']==[{'name':'echo'}]
        assert run('server','chat','--port',port,'--model','local-fixture','--input','-',data=payload(prompt='Hello'))['data']['text']=='Hi'
        p=subprocess.run([CLI,'server','chat','--port',port,'--model','local-fixture','--input','-','--stream','--json'],input=payload(prompt='Hello'),capture_output=True,timeout=12)
        assert p.returncode==0,(p.stdout,p.stderr)
        events=[json.loads(l) for l in p.stdout.splitlines()]
        assert ''.join(e['text'] for e in events[:-1] if e.get('event')=='delta')=='Hi'
        assert events[-1]['data']['text']=='Hi'
        assert 'metrics' not in events[-1]['data']
        for extra in ([],['--stream']):
            p=subprocess.run([CLI,'server','chat','--port',port,'--model','local-fixture','--input','-','--metrics','--json',*extra],input=payload(prompt='Hello'),capture_output=True,timeout=12)
            assert p.returncode==0,(p.stdout,p.stderr)
            final=json.loads(p.stdout.splitlines()[-1])['data']
            m=final['metrics']
            assert isinstance(m.pop('elapsed_ms'),int)
            assert m=={'prompt_tokens':5,'completion_tokens':2,'decode_tokens_per_second':23.5,'draft_tokens':4,'draft_accepted_tokens':3},m
        p=subprocess.run([CLI,'server','chat','--port',port,'--model','local-fixture','--input','-','--metrics','--stream','--format','human'],input=payload(prompt='Hello'),capture_output=True,timeout=12)
        assert p.returncode==0 and p.stdout==b'Hi\n',(p.stdout,p.stderr)
        assert json.loads(p.stderr)['draft_accepted_tokens']==3
        server.shutdown();thread.join()
print('Soma CLI subprocess contract PASS')
