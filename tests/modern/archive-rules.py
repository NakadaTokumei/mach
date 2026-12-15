#!/usr/bin/env python3
"""Check ODE multi-archive membership and module-local basename isolation."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

rule, cc, ar = sys.argv[1:]
env = {k: v for k, v in os.environ.items()
       if k not in ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL', 'MAKEOVERRIDES')}
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for module, names in (('a', ('a', 'c')), ('b', ('b',))):
        (root / module).mkdir()
        for name in names:
            (root / module / (name + '.c')).write_text(f'int {name}(void) {{ return 1; }}\n')
    makefile = root / 'Makefile'
    source = f'''.DEFAULT_GOAL := all
RULES_MK := {rule}
TARGET_CC := {cc}
TARGET_AR := {ar}
dir-target = build$(1)
SRCDIR := $(CURDIR)/a
OBJDIR := $(CURDIR)/out/a
C_OFILES := a.o c.o
LIBRARIES := same.a other.a
same.a_OFILES := a.o c.o
other.a_OFILES := c.o
RULE_DEPS := $(CURDIR)/Makefile
include $(RULES_MK)
SRCDIR := $(CURDIR)/b
OBJDIR := $(CURDIR)/out/b
C_OFILES := b.o
LIBRARIES := same.a
same.a_OFILES := b.o
RULE_DEPS := $(CURDIR)/Makefile
include $(RULES_MK)
all: $(CURDIR)/out/a/same.a $(CURDIR)/out/a/other.a $(CURDIR)/out/b/same.a
'''
    def build():
        subprocess.run(['make', '--no-print-directory', '-j2'], cwd=root, env=env,
                       check=True, stdout=subprocess.DEVNULL)
    def members(path):
        return subprocess.check_output([ar, 't', str(root / path)], text=True).splitlines()
    makefile.write_text(source)
    build()
    assert members('out/a/same.a') == ['a.o', 'c.o']
    assert members('out/a/other.a') == ['c.o']
    assert members('out/b/same.a') == ['b.o']
    makefile.write_text(source.replace('same.a_OFILES := a.o c.o', 'same.a_OFILES := a.o'))
    build()
    assert members('out/a/same.a') == ['a.o']
    assert members('out/a/other.a') == ['c.o']
    assert members('out/b/same.a') == ['b.o']
print('GNU Make ODE archives: multiple libraries / same basename isolation / obsolete member removal PASS')
