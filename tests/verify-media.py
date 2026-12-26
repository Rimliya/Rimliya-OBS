"""Verify only synthetic lab recordings. Requires FFprobe and FFmpeg on PATH."""
from pathlib import Path
import sys, subprocess, json

root = Path(__file__).resolve().parents[1]
result = root/'evidence'/sys.argv[1]
folder = root/'.cache/portable-33/media'
name = (result/'recording.txt').read_text().strip()
assert Path(name).name == name and name.endswith('.mkv')
file = folder / name
def run(*args):
    return subprocess.check_output([str(a) for a in args], timeout=50)
info = json.loads(run('ffprobe.exe','-v','error','-show_entries',
                      'format=duration,size:stream=codec_type,codec_name,width,height,r_frame_rate',
                      '-of','json',file))
streams = {s['codec_type']:s for s in info['streams']}
v = streams['video']
assert (v['width'],v['height'],v['r_frame_rate'],v['codec_name']) == (1920,1080,'60/1','h264')
assert streams['audio']['codec_name'] == 'aac'
duration = float(info['format']['duration'])
assert duration>5
run('ffmpeg.exe','-nostdin','-v','error','-xerror','-i',file,'-map','0','-f','null','-')
def rgb(second):
    return list(run('ffmpeg.exe','-nostdin','-v','error','-ss',second,'-i',file,
                    '-map','0:v:0','-frames:v','1','-vf','crop=8:8,scale=1:1',
                    '-pix_fmt','rgb24','-f','rawvideo','pipe:1'))
a,b=rgb(1),rgb(round(duration-1,2))
assert a[0]>160 and a[2]<80 and b[0]<80 and b[2]>160, (a,b)
info.update(red=a,blue=b,full_decode='pass')
(result/'media.json').write_text(json.dumps(info,indent=2)+'\n',encoding='utf-8')
print('OK',duration,'s, H.264 + AAC, 1080p60, full decode, red and blue verified',a,b)
