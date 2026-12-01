"""QMP screenshot command with handshake, response validation and timeout."""
import json, socket, time
from pathlib import Path
def capture(monitor, shot, timeout=20):
    monitor,shot=Path(monitor),Path(shot).resolve()
    shot.unlink(missing_ok=True)
    deadline=time.monotonic()+timeout
    with socket.socket(socket.AF_UNIX) as sock:
        while True:
            try:
                sock.connect(str(monitor));break
            except (FileNotFoundError,ConnectionRefusedError):
                if time.monotonic()>=deadline:raise TimeoutError('QMP socket unavailable')
                time.sleep(.1)
        with sock.makefile('rb') as reader:
            def read():
                remaining=deadline-time.monotonic()
                if remaining<=0:raise TimeoutError('QMP response timeout')
                sock.settimeout(remaining)
                line=reader.readline(1024*1024)
                if not line:raise EOFError('QMP closed')
                return json.loads(line)
            if 'QMP' not in read():raise RuntimeError('Invalid QMP greeting')
            def execute(command,ident,args=None):
                request={'execute':command,'id':ident}
                if args is not None:request['arguments']=args
                sock.sendall(json.dumps(request).encode()+b'\n')
                while True:
                    response=read()
                    if response.get('id')!=ident:continue
                    if 'error' in response:raise RuntimeError('QMP '+command+': '+str(response['error']))
                    if 'return' not in response:raise RuntimeError('Invalid QMP response')
                    return response['return']
            execute('qmp_capabilities','cap')
            execute('screendump','shot',{'filename':str(shot)})
    if not shot.is_file() or shot.stat().st_size<16:raise RuntimeError('QMP success but no screenshot')
    return shot
