"""virustotal.py <folder> <version> <file>...: has VirusTotal scan the files of a release and writes the result into README.md and README.ru.md, between the marks "virustotal".
Without a version ("") the result is only shown: for files that aren't released yet.
<file>: a name in the folder, or Setup.exe!core/some.dll for a file in the zip that Setup.exe carries. The key comes from the variable VT_API_KEY.
VirusTotal takes files of up to 650 MB, and four requests a minute from a free key."""
import sys, os, io, json, time, hashlib, uuid, zipfile, datetime, urllib.request, urllib.error
API = os.environ.get('VT_URL', 'https://www.virustotal.com/api/v3'); PAUSE = float(os.environ.get('VT_PAUSE', 16)); KEY = os.environ.get('VT_API_KEY', '').strip(); last = 0

def ask(path, data=None, allowed=(404,), **headers):
    """The answer, or None for one of the allowed errors."""
    global last
    for _ in range(10):
        time.sleep(max(0, last + PAUSE - time.time())); last = time.time()
        try:
            with urllib.request.urlopen(urllib.request.Request(path if path.startswith('http') else API + path, data, {'x-apikey': KEY, **headers}), timeout=600) as r: return json.load(r)
        except urllib.error.HTTPError as e:
            if e.code in allowed: return None
            if e.code not in (429, 500, 502, 503, 504): sys.exit('VirusTotal answers %d: %s' % (e.code, e.read().decode('utf-8', 'replace')[:300]))
        except OSError as e: print('  ', e, flush=True)
        time.sleep(PAUSE * 2)
    sys.exit('VirusTotal does not answer')

def send(name, data):
    """Starts a scan and returns its number. A file that is known there is scanned anew instead of being sent again."""
    sha = hashlib.sha256(data).hexdigest(); a = ask('/files/' + sha) and ask('/files/%s/analyse' % sha, b'', (403, 404, 409))
    if not a:
        to = '/files' if len(data) <= 32 << 20 else ask('/files/upload_url')['data']; mark = uuid.uuid4().hex
        body = ('--%s\r\nContent-Disposition: form-data; name="file"; filename="%s"\r\nContent-Type: application/octet-stream\r\n\r\n' % (mark, name)).encode() + data + ('\r\n--%s--\r\n' % mark).encode()
        a = ask(to, body, (), **{'Content-Type': 'multipart/form-data; boundary=' + mark})
    print('sent  ', name, sha, flush=True); return sha, a['data']['id']

def result(name, number):
    """How many scanners gave an answer, and the names of those that object."""
    end = time.time() + 3000
    while time.time() < end:
        a = ask('/analyses/' + number)
        if a and a['data']['attributes']['status'] == 'completed':
            r = a['data']['attributes']['results']; bad = sorted(k for k, v in r.items() if v['category'] in ('malicious', 'suspicious'))
            n = sum(v['category'] in ('malicious', 'suspicious', 'undetected', 'harmless') for v in r.values())
            if n: print('done  ', name, len(bad), 'of', n, *('%s: %s' % (b, r[b].get('result')) for b in bad), flush=True); return n, bad
        time.sleep(PAUSE)
    sys.exit('VirusTotal has not finished ' + name)

TEXT = {
    'README.md': ('| File | Antivirus programs that object | |', '%s of %d', 'report', '*Files of [version %s](../../releases/tag/v%s), checked on %s ([log](%s)).*', '%Y-%m-%d', 'Names with `ml` or `confidence` in the reports are guesses of machine learning. New programs without a signature get them easily.'),
    'README.ru.md': ('| Файл | Сколько антивирусов против | |', '%s из %d', 'отчёт', '*Файлы [версии %s](../../releases/tag/v%s), проверено %s ([журнал](%s)).*', '%d.%m.%Y', 'Названия с `ml` или `confidence` в отчётах — это догадки машинного обучения. Новые программы без подписи легко под них попадают.')}
def table(rows, version, language):
    head, of, report, foot, day, alarm = TEXT[language]; out = [head, '| --- | --- | --- |']
    for name, sha, n, bad in rows:
        label = ' → '.join('`%s`' % p.split('/')[-1] for p in name.split('!'))
        out.append('| %s | %s%s | [%s](https://www.virustotal.com/gui/file/%s) |' % (label, of % ('**%d**' % len(bad), n), ' (%s)' % ', '.join(bad) if bad else '', report, sha))
    log = '%s/%s/actions/runs/%s' % tuple(os.environ.get(k, '') for k in ('GITHUB_SERVER_URL', 'GITHUB_REPOSITORY', 'GITHUB_RUN_ID'))
    return '\n'.join(out + (['', foot % (version, version, datetime.date.today().strftime(day), log)] if version else []) + (['', alarm] if any(r[3] for r in rows) else []))

if __name__ == '__main__':
    folder, version, names = sys.argv[1], sys.argv[2].lstrip('v'), sys.argv[3:]
    if not KEY: sys.exit('The secret VT_API_KEY is missing: gh secret set VT_API_KEY')
    def load(name):
        outer, _, inner = name.partition('!')
        if not inner: return open(os.path.join(folder, outer), 'rb').read()
        b = load(outer)
        with zipfile.ZipFile(io.BytesIO(b[:b.rindex(b'PK\5\6') + 22])) as z: return z.read(inner)      # in the resources of the program or behind it
    sent = [(n, *send(n.split('!')[-1].split('/')[-1], load(n))) for n in names]; rows = [(n, sha, *result(n, number)) for n, sha, number in sent]
    START, END = '<!-- virustotal: written by .github/virustotal.py -->', '<!-- /virustotal -->'
    for f in TEXT if version else ():
        s = open(f, encoding='utf-8', newline='').read(); a, b = s.index(START) + len(START), s.index(END)
        open(f, 'w', encoding='utf-8', newline='').write(s[:a] + '\n' + table(rows, version, f) + '\n' + s[b:])
    if 'GITHUB_STEP_SUMMARY' in os.environ: open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8').write(table(rows, version, 'README.md') + '\n')
