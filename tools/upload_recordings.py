"""Pushes the Auselia watch folder to admin.auselia.com/recordings.

Lives on the lab PC as nexys4_logger/tools/upload_recordings.py, run by the AuseliaUpload scheduled
task through start_upload.bat. Every 5 minutes it sends each top-level file of watch_dir whose size
or modification time changed since the last upload to the recordings-upload Edge Function.

Reads the [upload] section of config.ini:
  function_url = https://<ref>.supabase.co/functions/v1/recordings-upload
  publishable_key = sb_publishable_...
  upload_token = <same value as the RECORDINGS_UPLOAD_TOKEN secret>

  py -3 upload_recordings.py [config.ini]          loop forever
  py -3 upload_recordings.py [config.ini] --once   one pass, then exit
"""
import configparser, datetime as dt, json, os, sys, time, urllib.parse, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
cfg_path = next((a for a in sys.argv[1:] if not a.startswith('--')), os.path.join(HERE, 'config.ini'))
cfg = configparser.ConfigParser()
cfg.read(cfg_path)
WDIR = cfg['notify'].get('watch_dir')
U = cfg['upload']
STATE = os.path.join(WDIR, 'upload_state.json')
SKIP = {'upload_state.json', 'notify_state.json', 'STOP', 'STOPPED'}
EVERY_MIN = 5


def load():
    try:
        return json.load(open(STATE))
    except Exception:
        return {}


def upload(name, path):
    url = U.get('function_url') + '?' + urllib.parse.urlencode({'name': name})
    req = urllib.request.Request(url, data=open(path, 'rb').read(), method='PUT', headers={
        'apikey': U.get('publishable_key'), 'X-Upload-Token': U.get('upload_token'),
        'Content-Type': 'application/octet-stream', 'User-Agent': 'auselia-watch-upload/1.0'})
    with urllib.request.urlopen(req, timeout=300) as r:
        return r.status


def one_pass(state):
    sent = 0
    for name in sorted(os.listdir(WDIR)):
        path = os.path.join(WDIR, name)
        if name in SKIP or not os.path.isfile(path):
            continue
        st = os.stat(path)
        sig = [st.st_size, int(st.st_mtime)]
        if state.get(name) == sig:
            continue
        try:
            upload(name, path)
            state[name] = sig
            sent += 1
        except Exception as e:
            print(dt.datetime.now(), 'upload failed', name, e)
    json.dump(state, open(STATE, 'w'))
    if sent:
        print(dt.datetime.now(), 'uploaded', sent, 'file(s)')


if __name__ == '__main__':
    state = load()
    one_pass(state)
    while '--once' not in sys.argv:
        time.sleep(EVERY_MIN * 60)
        try:
            one_pass(state)
        except Exception as e:
            print(dt.datetime.now(), 'upload error:', e)
