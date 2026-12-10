#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""try.py - run ci/tdlib.yml's steps for one matrix entry in its container
(debian:bullseye) with Docker, here, as GitHub would: the file itself is what
is tried, not a copy of its commands. usage: try.py ARCH OUTDIR"""
import os
import subprocess
import sys
import yaml

arch, out = sys.argv[1], os.path.abspath(sys.argv[2])
wf = yaml.safe_load(open(os.path.join(os.path.dirname(__file__), 'tdlib.yml')))
job = wf['jobs']['tdjson']
m = [x for x in job['strategy']['matrix']['include'] if x['arch'] == arch][0]
# this container's HTTP proxy may serve stale package indexes: apt asks it not to
# (the runner's own quirk, not the workflow's)
script = ['set -e', 'cd /work',
          'printf \'Acquire::http::No-Cache "true";\\nAcquire::http::Pipeline-Depth "0";\\n\' > /etc/apt/apt.conf.d/99nocache']
for k, v in wf['env'].items():
    script.append('export %s=%s' % (k, v))
for st in job['steps']:
    if 'run' not in st:
        continue
    body = st['run']
    for k, v in m.items():
        body = body.replace('${{ matrix.%s }}' % k, str(v))
    script.append('echo "==== %s"' % st['name'])
    script.append('( %s\n)' % body)
script.append('cp libtdjson-%s.so* /out/' % arch)
os.makedirs(out, exist_ok=True)
sh = os.path.join(out, 'steps.sh')
open(sh, 'w').write('\n'.join(script) + '\n')
# this container's network proxy re-signs TLS: its CA, for git and curl in the job
ca = ['-v', '/root/.ccr/ca-bundle.crt:/etc/ssl/proxy-ca.crt:ro', '-e', 'GIT_SSL_CAINFO=/etc/ssl/proxy-ca.crt',
      '-e', 'CURL_CA_BUNDLE=/etc/ssl/proxy-ca.crt', '-e', 'SSL_CERT_FILE=/etc/ssl/proxy-ca.crt'] \
    if os.path.exists('/root/.ccr/ca-bundle.crt') else []
sys.exit(subprocess.call(['docker', 'run', '--rm'] + ca + ['-v', out + ':/out', '-v', sh + ':/steps.sh:ro',
                          job['container'], 'bash', '-c', 'mkdir -p /work && bash /steps.sh']))
