#!/usr/bin/env python3
"""Set up the uVision project files.

  esd_project.uvprojx      the application (Target 1): code only, -Os, MicroLIB
  data1_weights.uvprojx    data image @ 0x08020000  (separate project: uVision
  data2_tables.uvprojx     data image @ 0x08040000   shares one file tree across
  data3_clip.uvprojx       data image @ 0x08060000   targets, so these can't be
                                                     targets of the main project)
Idempotent.  Usage: python3 patch_uvproj.py <project dir>"""
import sys, os, re
proj = sys.argv[1]

app_groups = [
    ("App",      ["app/main.c", "app/app_ui.c", "app/clock.c", "app/kws_engine.c", "app/blobs.c", "app/buzzer.c", "app/uart_link.c"]),
    ("Audio",    ["audio/mic_i2s.c", "audio/pdm_filter.c"]),
    ("KWS",      ["kws/kws_features.c", "kws/kws_net.c"]),
    ("SelfTest", ["selftest/selftest.c"]),
    ("Drivers",  ["drivers/GLCD_16bitIF_STM32F4xx.c"]),
]
data_projects = [
    ("data1_weights", 0x08020000, "data/blob1_weights.c"),
    ("data2_tables",  0x08040000, "data/blob2_tables.c"),
    ("data3_clip",    0x08060000, "data/blob3_clip.c"),
]
inc = r".\app;.\audio;.\kws;.\selftest;.\drivers"

def sub1(pattern, repl, s, flags=re.S):
    out, n = re.subn(pattern, lambda m: repl, s, count=1, flags=flags)
    assert n == 1, pattern
    return out

def groups_xml(groups, keep_rte):
    x = ["      <Groups>"]
    for name, files in groups:
        x.append("        <Group>\n          <GroupName>%s</GroupName>\n          <Files>" % name)
        for f in files:
            x.append("            <File>\n              <FileName>%s</FileName>\n              <FileType>1</FileType>\n"
                     "              <FilePath>.\\%s</FilePath>\n            </File>" % (os.path.basename(f), f.replace("/", "\\")))
        x.append("          </Files>\n        </Group>")
    if keep_rte:
        x.append("        <Group>\n          <GroupName>::CMSIS</GroupName>\n        </Group>\n"
                 "        <Group>\n          <GroupName>::Device</GroupName>\n        </Group>")
    x.append("      </Groups>")
    return "\n".join(x)

def optx_groups(groups):
    x, fn = [], 1
    for gi, (name, files) in enumerate(groups, 1):
        x.append("  <Group>\n    <GroupName>%s</GroupName>\n    <tvExp>1</tvExp>\n    <tvExpOptDlg>0</tvExpOptDlg>\n"
                 "    <cbSel>0</cbSel>\n    <RteFlg>0</RteFlg>" % name)
        for f in files:
            x.append("    <File>\n      <GroupNumber>%d</GroupNumber>\n      <FileNumber>%d</FileNumber>\n"
                     "      <FileType>1</FileType>\n      <tvExp>0</tvExp>\n      <tvExpOptDlg>0</tvExpOptDlg>\n"
                     "      <bDave2>0</bDave2>\n      <PathWithFileName>.\\%s</PathWithFileName>\n"
                     "      <FilenameWithoutPath>%s</FilenameWithoutPath>\n      <RteFlg>0</RteFlg>\n"
                     "      <bShared>0</bShared>\n    </File>" % (gi, fn, f.replace("/", "\\"), os.path.basename(f)))
            fn += 1
        x.append("  </Group>\n")
    return "\n".join(x)

# ------------------------------------------------------------- main project
p = os.path.join(proj, "esd_project.uvprojx")
s = open(p, encoding="utf-8").read()
tgt = re.search(r"    <Target>\s*<TargetName>Target 1</TargetName>.*?\n    </Target>\n", s, re.S).group(0)
app = sub1(r"      <Groups>.*?      </Groups>", groups_xml(app_groups, True), tgt)
cads = re.search(r"<Cads>.*?</Cads>", app, re.S)
c = cads.group(0)
c = sub1(r"<Optim>\d+</Optim>", "<Optim>6</Optim>", c)                     # AC6: 6 = -Os balanced
c = sub1(r"<IncludePath>.*?</IncludePath>", "<IncludePath>%s</IncludePath>" % inc, c)
app = app[:cads.start()] + c + app[cads.end():]
app = sub1(r"<useUlib>\d</useUlib>", "<useUlib>1</useUlib>", app)         # MicroLIB
app = sub1(r"<OutputName>.*?</OutputName>", "<OutputName>esd_project</OutputName>", app)
app = sub1(r"<TextAddressRange>.*?</TextAddressRange>", "<TextAddressRange>0x08000000</TextAddressRange>", app)
targets = re.search(r"  <Targets>\n(.*?)  </Targets>", s, re.S)
s = s[:targets.start(1)] + app + s[targets.end(1):]                        # only Target 1
open(p, "w", encoding="utf-8").write(s)
main_uvprojx = s

po = os.path.join(proj, "esd_project.uvoptx")
o = open(po, encoding="utf-8").read()
o = re.sub(r"  <Target>\s*<TargetName>Data\d_\w+</TargetName>.*?\n  </Target>\n", "", o, flags=re.S)
first, rte = o.index("  <Group>\n"), o.index("  <Group>\n    <GroupName>::CMSIS</GroupName>")
o = o[:first] + optx_groups(app_groups) + "\n" + o[rte:]
open(po, "w", encoding="utf-8").write(o)
main_uvoptx = o

# ------------------------------------------------------------- data projects
for name, base, f in data_projects:
    d = main_uvprojx
    d = sub1(r"<OutputName>.*?</OutputName>", "<OutputName>%s</OutputName>" % name, d)
    d = sub1(r"      <Groups>.*?      </Groups>", groups_xml([("Data", [f, "data/blob_stub.c"])], False), d)
    d = sub1(r"<TextAddressRange>.*?</TextAddressRange>", "<TextAddressRange>0x%08X</TextAddressRange>" % base, d)
    ld = re.search(r"<LDads>.*?</LDads>", d, re.S)
    l = sub1(r"<Misc>.*?</Misc>", "<Misc>--keep=*</Misc>", ld.group(0))   # nothing references the blob
    d = d[:ld.start()] + l + d[ld.end():]
    d = sub1(r"  <RTE>.*?</RTE>", "  <RTE>\n    <apis/>\n    <components/>\n    <files/>\n  </RTE>", d)  # no startup
    open(os.path.join(proj, name + ".uvprojx"), "w", encoding="utf-8").write(d)

    o = main_uvoptx
    first = o.index("  <Group>\n")
    end = o.rindex("</ProjectOpt>")
    o = o[:first] + optx_groups([("Data", [f, "data/blob_stub.c"])]) + "\n" + o[end:]
    open(os.path.join(proj, name + ".uvoptx"), "w", encoding="utf-8").write(o)

print("main: Target 1 only;  data projects:", ", ".join(n + ".uvprojx" for n, *_ in data_projects))
