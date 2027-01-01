"""tools/release.py v<version>: signs and publishes the draft that the workflow Build has made for this tag. Needs gh, gpg and the hardware token with the release key.
The remaster only updates itself to releases with this signature (Installer.cs, class Signature). Without it a release can be downloaded, but nobody gets it by the update.
Before signing: the commit of the tag has to be signed by the same key, and SHA256SUMS has to come from a build of exactly this commit."""
import sys, os, json, subprocess, tempfile
REPOSITORY, KEY = 'Danpiel/tak-kingdoms-remaster', '09A3E978A69DEAF1DB6A0F223617EDC8425AEF1C'
tag = sys.argv[1]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
def out(*a, **k): return subprocess.run(a, check=True, stdout=subprocess.PIPE, **k).stdout.decode()
gpg = (subprocess.run(['git', 'config', 'gpg.program'], stdout=subprocess.PIPE, cwd=root).stdout.decode().strip() or 'gpg')
def signed_by_me(status): return any(l.split()[1:2] == ['VALIDSIG'] and KEY in l.split() for l in status.split('\n'))
commit = out('gh', 'api', f'repos/{REPOSITORY}/commits/{tag}', '--jq', '.sha').strip()
subprocess.run(['git', 'fetch', '-q', f'https://github.com/{REPOSITORY}.git', commit], check=True, cwd=root)
if not signed_by_me(subprocess.run(['git', 'verify-commit', '--raw', commit], stderr=subprocess.PIPE, cwd=root).stderr.decode()): sys.exit(f'{commit} is not signed by {KEY}')
release = json.loads(out('gh', 'release', 'view', tag, '--repo', REPOSITORY, '--json', 'isDraft,assets'))
if not release['isDraft']: sys.exit(f'{tag} is published already')
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['gh', 'release', 'download', tag, '--repo', REPOSITORY, '--dir', d, '--pattern', 'SHA256SUMS'], check=True); sums = os.path.join(d, 'SHA256SUMS')
    subprocess.run(['gh', 'attestation', 'verify', sums, '--repo', REPOSITORY, '--source-digest', commit], check=True, stdout=subprocess.DEVNULL)
    lines = open(sums, encoding='utf-8').read().split('\n'); assert lines[0] == f'# {REPOSITORY} {tag}', lines[0]
    listed = {l[66:]: 'sha256:' + l[:64] for l in lines[1:] if l}; there = {a['name']: a['digest'] for a in release['assets']}
    wrong = [n for n in listed if there.get(n) != listed[n]] + [n for n in there if n.startswith('Setup') and n not in listed]
    if wrong: sys.exit('Not the files of the build: ' + ', '.join(wrong))
    print(*lines, sep='\n'); subprocess.run([gpg, '--local-user', KEY + '!', '--output', sums + '.sig', '--detach-sign', sums], check=True)
    if not signed_by_me(out(gpg, '--status-fd', '1', '--verify', sums + '.sig', sums)): sys.exit('The signature is not good')
    subprocess.run(['gh', 'release', 'upload', tag, sums + '.sig', '--repo', REPOSITORY, '--clobber'], check=True)
subprocess.run(['gh', 'release', 'edit', tag, '--repo', REPOSITORY, '--draft=false', '--latest'], check=True)
subprocess.run(['gh', 'workflow', 'run', 'virustotal.yml', '--repo', REPOSITORY, '--ref', 'main'], check=True)
print(tag, 'is out, VirusTotal looks at it now')
