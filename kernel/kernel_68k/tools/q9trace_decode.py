#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9trace_decode.py
#
# Description:  Decodes the service call trace ring buffer of the Q9 kernel from a Q9-Flux dump
#               (local_images/q9dbg_dump.txt). The dump holds the buffer raw (header line and lines
#               "T <offset> <hex>"); reading starts at the read offset, "used" bytes, ring-wise:
#               exactly what Q$Q9Dbg sub function 6 returns. Record format see q9m68k_trace.h
#               (12-byte head: type, length, callcode, flags [depth 0-3, carry 4, truncated 5],
#               PID.w, tick.l, fine time.w). From detail level 2 on (trace on sets it) entry and
#               return records carry D0, D1, D2, A0, A1 of the caller (inputs or outputs), entries
#               with a name parameter also the name (q9m68k_dbg.c, Q9DBG_PAY_REGS).
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage: q9trace_decode.py <dump> [options]
#   --last N       only the last N lines
#   --pid P        only process P
#   --code +Q$Open -Q$ID ...  only these (+) or without these (-) calls; no sign = only these
#   --err          only calls that end with carry (error)
#   --name TEXT    only calls whose name parameter contains TEXT
#   --regs         always print all five registers (raw view)
#   --events       show entry and return separately instead of one call line
#   --bin / --text force the dump kind; else a .bin file is a raw binary dump (linear
#                  record stream from the oldest record, as Q$Q9Dbg sub function 6
#                  returns it), anything else a text dump
#--------------------------------------------------------------------------------------------------
import re
import sys

FUNCS = {
    0x00: 'Q$Link',
    0x01: 'Q$Load',
    0x02: 'Q$UnLink',
    0x03: 'Q$Fork',
    0x04: 'Q$Wait',
    0x05: 'Q$Chain',
    0x06: 'Q$Exit',
    0x07: 'Q$Mem',
    0x08: 'Q$Send',
    0x09: 'Q$Icpt',
    0x0A: 'Q$Sleep',
    0x0B: 'Q$SSpd',
    0x0C: 'Q$ID',
    0x0D: 'Q$SPrior',
    0x0E: 'Q$STrap',
    0x0F: 'Q$PErr',
    0x10: 'Q$PrsNam',
    0x11: 'Q$CmpNam',
    0x12: 'Q$SchBit',
    0x13: 'Q$AllBit',
    0x14: 'Q$DelBit',
    0x15: 'Q$Time',
    0x16: 'Q$STime',
    0x17: 'Q$CRC',
    0x18: 'Q$GPrDsc',
    0x19: 'Q$GBlkMp',
    0x1A: 'Q$GModDr',
    0x1B: 'Q$CpyMem',
    0x1C: 'Q$SUser',
    0x1D: 'Q$UnLoad',
    0x1E: 'Q$RTE',
    0x1F: 'Q$GPrDBT',
    0x20: 'Q$Julian',
    0x21: 'Q$TLink',
    0x22: 'Q$DFork',
    0x23: 'Q$DExec',
    0x24: 'Q$DExit',
    0x25: 'Q$DatMod',
    0x26: 'Q$SetCRC',
    0x27: 'Q$SetSys',
    0x28: 'Q$SRqMem',
    0x29: 'Q$SRtMem',
    0x2A: 'Q$IRQ',
    0x2B: 'Q$IOQu',
    0x2C: 'Q$AProc',
    0x2D: 'Q$NProc',
    0x2E: 'Q$VModul',
    0x2F: 'Q$FindPD',
    0x30: 'Q$AllPD',
    0x31: 'Q$RetPD',
    0x32: 'Q$SSvc',
    0x33: 'Q$IODel',
    0x37: 'Q$GProcP',
    0x38: 'Q$Move',
    0x39: 'Q$AllRAM',
    0x3A: 'Q$Permit',
    0x3B: 'Q$Protect',
    0x3C: 'Q$SetImg',
    0x3D: 'Q$FreeLB',
    0x3E: 'Q$FreeHB',
    0x3F: 'Q$AllTsk',
    0x40: 'Q$DelTsk',
    0x41: 'Q$SetTsk',
    0x42: 'Q$ResTsk',
    0x43: 'Q$RelTsk',
    0x44: 'Q$DATLog',
    0x45: 'Q$DATTmp',
    0x46: 'Q$LDAXY',
    0x47: 'Q$LDAXYP',
    0x48: 'Q$LDDDXY',
    0x49: 'Q$LDABX',
    0x4A: 'Q$STABX',
    0x4B: 'Q$AllPrc',
    0x4C: 'Q$DelPrc',
    0x4D: 'Q$ELink',
    0x4E: 'Q$FModul',
    0x4F: 'Q$MapBlk',
    0x50: 'Q$ClrBlk',
    0x51: 'Q$DelRAM',
    0x52: 'Q$SysDbg',
    0x53: 'Q$Event',
    0x54: 'Q$Gregor',
    0x55: 'Q$SysID',
    0x56: 'Q$Alarm',
    0x57: 'Q$SigMask',
    0x58: 'Q$ChkMem',
    0x59: 'Q$UAcct',
    0x5A: 'Q$CCtl',
    0x5B: 'Q$GSPUMp',
    0x5C: 'Q$SRqCMem',
    0x5D: 'Q$POSK',
    0x5E: 'Q$Panic',
    0x5F: 'Q$MBuf',
    0x60: 'Q$Trans',
    0x61: 'Q$FIRQ',
    0x62: 'Q$Sema',
    0x63: 'Q$SigReset',
    0x64: 'Q$DAttach',
    0x65: 'Q$Flash',
    0x66: 'Q$PwrMan',
    0x67: 'Q$Crypt',
    0x70: 'Q$HLProto',
    0x80: 'Q$Attach',
    0x81: 'Q$Detach',
    0x82: 'Q$Dup',
    0x83: 'Q$Create',
    0x84: 'Q$Open',
    0x85: 'Q$MakDir',
    0x86: 'Q$ChgDir',
    0x87: 'Q$Delete',
    0x88: 'Q$Seek',
    0x89: 'Q$Read',
    0x8A: 'Q$Write',
    0x8B: 'Q$ReadLn',
    0x8C: 'Q$WritLn',
    0x8D: 'Q$GetStt',
    0x8E: 'Q$SetStt',
    0x8F: 'Q$Close',
    0x92: 'Q$SGetSt',
    0x7F: 'Q$Q9Dbg',
}
ERRORS = {
    0xC8: 'Q$PTHFUL',
    0xC9: 'Q$BPNUM',
    0xCA: 'Q$POLL',
    0xCB: 'Q$BMODE',
    0xCC: 'Q$DEVOVF',
    0xCD: 'Q$BMID',
    0xCE: 'Q$DIRFUL',
    0xCF: 'Q$MEMFUL',
    0xD0: 'Q$UNKSVC',
    0xD1: 'Q$MODBSY',
    0xD2: 'Q$BPADDR',
    0xD3: 'Q$EOF',
    0xD4: 'Q$VCTBSY',
    0xD5: 'Q$NES',
    0xD6: 'Q$FNA',
    0xD7: 'Q$BPNAM',
    0xD8: 'Q$PNNF',
    0xD9: 'Q$SLF',
    0xDA: 'Q$CEF',
    0xDB: 'Q$IBA',
    0xDC: 'Q$HANGUP',
    0xDD: 'Q$MNF',
    0xDE: 'Q$NOCLK',
    0xDF: 'Q$DELSP',
    0xE0: 'Q$IPRCID',
    0xE1: 'Q$PARAM',
    0xE2: 'Q$NOCHLD',
    0xE3: 'Q$ITRAP',
    0xE4: 'Q$PRCABT',
    0xE5: 'Q$PRCFUL',
    0xE6: 'Q$IFORKP',
    0xE7: 'Q$KWNMOD',
    0xE8: 'Q$BMCRC',
    0xE9: 'Q$SIGNAL',
    0xEA: 'Q$NEMOD',
    0xEB: 'Q$BNAM',
    0xEC: 'Q$BMHP',
    0xED: 'Q$NORAM',
    0xEE: 'Q$DNE',
    0xEF: 'Q$NOTASK',
    0xF0: 'Q$UNIT',
    0xF1: 'Q$SECT',
    0xF2: 'Q$WP',
    0xF3: 'Q$CRC',
    0xF4: 'Q$READ',
    0xF5: 'Q$WRITE',
    0xF6: 'Q$NOTRDY',
    0xF7: 'Q$SEEK',
    0xF8: 'Q$FULL',
    0xF9: 'Q$BTYP',
    0xFA: 'Q$DEVBSY',
    0xFB: 'Q$DIDC',
    0xFC: 'Q$LOCK',
    0xFD: 'Q$SHARE',
    0xFE: 'Q$DEADLK',
    0xFF: 'Q$FORMAT'
}

FUNCS[0x7F] = 'Q$Q9Dbg'
FUNC_BY_NAME = {v.lower(): k for k, v in FUNCS.items()}
TYPES = {1: '->', 2: '<-', 3: '+>', 4: '<+', 5: '!!', 6: 'PI', 7: 'TB'}

# Register meaning per call: (inputs, outputs) as {register: label}. Only registers with a
# certain meaning are listed; all others appear raw (if not 0). Name calls show the name.
CALLS = {
    0x00: ({'d0': 'typlang'}, {'d0': 'typlang', 'd1': 'attrrev', 'a0': 'nameptr', 'a1': 'entry'}), # Q$Link
    0x01: ({'d0': 'mode', 'd1': 'color'}, {'d0': 'typlang', 'd1': 'attrrev', 'a1': 'entry'}), # Q$Load
    0x02: ({'a2': 'module'}, {}),                                                 # Q$UnLink
    0x03: ({'d0': 'typlang', 'd1': 'extra', 'd2': 'parsize', 'a0': 'modptr', 'a1': 'parptr'}, {'d0': 'pid', 'a0': 'nameptr'}), # Q$Fork; D3 is not in the trace record
    0x04: ({}, {'d0': 'pid', 'd1': 'status'}),                                   # Q$Wait
    0x06: ({'d1': 'status'}, {}),                                                # Q$Exit
    0x07: ({'d0': 'size'}, {'d0': 'size', 'a1': 'end'}),                  # Q$Mem
    0x08: ({'d0': 'pid', 'd1': 'signal'}, {}),                                   # Q$Send
    0x0A: ({'d0': 'ticks'}, {'d0': 'rest'}),                                     # Q$Sleep
    0x0C: ({}, {'d0': 'pid', 'd1': 'group.user', 'd2': 'prio'}),            # Q$ID
    0x0D: ({'d0': 'pid', 'd1': 'prio'}, {}),                                     # Q$SPrior
    0x28: ({'d0': 'size'}, {'d0': 'size', 'a2': 'address'}),               # Q$SRqMem
    0x29: ({'d0': 'size', 'a2': 'address'}, {}),                              # Q$SRtMem
    0x2E: ({'a1': 'module'}, {}),                                                 # Q$VModul
    0x80: ({'d0': 'mode'}, {}),                                                 # Q$Attach (A2 is not logged)
    0x82: ({'d0': 'path'}, {'d0': 'path'}),                                      # Q$Dup
    0x83: ({'d0': 'mode', 'd1': 'attr', 'd2': 'size'}, {'d0': 'path'}),     # Q$Create
    0x84: ({'d0': 'mode'}, {'d0': 'path'}),                                     # Q$Open
    0x85: ({'d0': 'mode', 'd1': 'access', 'd2': 'size'}, {}),               # Q$MakDir
    0x86: ({'d0': 'mode'}, {}),                                                # Q$ChgDir
    0x87: ({'d0': 'mode'}, {}),                                                # Q$Delete
    0x88: ({'d0': 'path', 'd1': 'pos'}, {}),                                     # Q$Seek
    0x89: ({'d0': 'path', 'd1': 'count', 'a0': 'buffer'}, {'d1': 'read'}),   # Q$Read
    0x8A: ({'d0': 'path', 'd1': 'count', 'a0': 'buffer'}, {'d1': 'written'}),    # Q$Write
    0x8B: ({'d0': 'path', 'd1': 'max', 'a0': 'buffer'}, {'d1': 'read'}),      # Q$ReadLn
    0x8C: ({'d0': 'path', 'd1': 'max', 'a0': 'buffer'}, {'d1': 'written'}),       # Q$WritLn
    0x8D: ({'d0': 'path', 'd1': 'function'}, {}),                                # Q$GetStt
    0x8E: ({'d0': 'path', 'd1': 'function'}, {}),                                # Q$SetStt
    0x8F: ({'d0': 'path'}, {}),                                                  # Q$Close
}
REGS = ('d0', 'd1', 'd2', 'a0', 'a1')
MODULE_NAME_CALLS = {0x00, 0x01, 0x02, 0x03, 0x05, 0x21, 0x22, 0x4D}
PATH_NAME_CALLS = {0x83, 0x84, 0x85, 0x86, 0x87}

#--------------------------------------------------------------------------------------------------
# Function:     name_label
# Description:  Returns the label of the name parameter of a call (module, device, file, path,
#               name).
# Parameter:    code
# Return:       label
#--------------------------------------------------------------------------------------------------
def name_label(code):
    if code in MODULE_NAME_CALLS:
        return 'module'
    if code == 0x80:
        return 'device'
    if code in PATH_NAME_CALLS:
        return 'file' if code in (0x83, 0x84) else 'path'
    return 'name'


#--------------------------------------------------------------------------------------------------
# Function:     load
# Description:  Reads the trace buffer from a text dump.
# Parameter:    path
# Return:       (header dict or None, buffer bytes)
#--------------------------------------------------------------------------------------------------
def load(path):
    hdr = None
    data = bytearray()
    for line in open(path, errors='replace'):
        m = re.match(r'--- Q9-Trace-Puffer addr=(\w+) size=(\w+) wr=(\w+) rd=(\w+) used=(\w+) '
                     r'written=(\w+) lost=(\w+) enabled=(\w+)', line)
        if m:
            hdr = {k: int(v, 16) for k, v in zip(
                ('addr', 'size', 'wr', 'rd', 'used', 'written', 'lost', 'enabled'), m.groups())}
            continue
        if hdr and line.startswith('T '):
            data += bytes.fromhex(line.split()[2])
    return hdr, bytes(data)


#--------------------------------------------------------------------------------------------------
# Function:     load_bin
# Description:  Reads a raw binary dump; the record stream is already linear, the header is built
#               so records() reads it from offset 0.
# Parameter:    path
# Return:       (header dict, data)
#--------------------------------------------------------------------------------------------------
def load_bin(path):
    data = open(path, 'rb').read()
    n = len(data)
    return {'addr': 0, 'size': n, 'wr': 0, 'rd': 0, 'used': n, 'written': n,
            'lost': 0, 'enabled': 1}, data


#--------------------------------------------------------------------------------------------------
# Function:     records
# Description:  Yields the records of the ring buffer from the read offset.
# Parameter:    hdr, data
# Return:       generator of (state, offset, bytes)
#--------------------------------------------------------------------------------------------------
def records(hdr, data):
    size, rd, used = hdr['size'], hdr['rd'], hdr['used']
    if size <= 0 or rd >= size or used > size or len(data) < size:
        yield ('broken', 0, b'invalid buffer bounds')
        return
    stream = bytes(data[(rd + i) % size] for i in range(used))
    off = 0
    while off < len(stream):
        if off + 12 > len(stream):
            yield ('broken', off, stream[off:])
            return
        rlen = stream[off + 1]
        if rlen < 12 or off + rlen > len(stream):
            yield ('broken', off, stream[off:min(off + max(rlen, 12), len(stream))])
            return
        yield ('ok', off, stream[off:off + rlen])
        off += rlen


#--------------------------------------------------------------------------------------------------
# Function:     parse
# Description:  Splits a record into a dict (head, registers, name).
# Parameter:    rec
# Return:       dict
#--------------------------------------------------------------------------------------------------
def parse(rec):
    r = {
        'type': rec[0], 'len': rec[1], 'code': rec[2], 'flags': rec[3],
        'depth': rec[3] & 0x0F, 'carry': bool(rec[3] & 0x10), 'trunc': bool(rec[3] & 0x20),
        'pid': (rec[4] << 8) | rec[5], 'tick': int.from_bytes(rec[6:10], 'big'),
        'regs': None, 'name': None,
    }
    if r['type'] == 5 and r['len'] >= 16:
        r['lost'] = int.from_bytes(rec[12:16], 'big')
    if r['type'] == 6 and r['len'] >= 14:
        r['user'] = int.from_bytes(rec[12:14], 'big')
    if r['type'] == 7 and r['len'] >= 16:
        r['time_raw'] = int.from_bytes(rec[12:16], 'big')
    if r['type'] in (1, 2) and r['len'] >= 32:
        vals = [int.from_bytes(rec[12 + 4 * i:16 + 4 * i], 'big') for i in range(5)]
        r['regs'] = dict(zip(REGS, vals))
        if r['len'] > 32:
            n = rec[32]
            r['name'] = rec[33:33 + n].decode('latin1')
    return r


#--------------------------------------------------------------------------------------------------
# Function:     errname
# Description:  Returns the name of an error code.
# Parameter:    code
# Return:       name
#--------------------------------------------------------------------------------------------------
def errname(code):
    code &= 0xFFFF
    return ERRORS.get(code, '#%03d' % code)


# Labels whose value is only a word/byte of the register, and labels shown decimal.
MASKS = {'typlang': 0xFFFF, 'mode': 0xFF, 'attr': 0xFF, 'access': 0xFF, 'path': 0xFFFF, 'signal': 0xFFFF, 'status': 0xFFFF,
         'prio': 0xFFFF, 'paths': 0xFFFF, 'pid': 0xFFFF, 'attrrev': 0xFFFF}
DECIMAL = {'pid', 'path', 'paths', 'ticks', 'size', 'count', 'read', 'written', 'signal',
           'status', 'prio', 'extra', 'parsize', 'color', 'rest', 'max', 'access'}


#--------------------------------------------------------------------------------------------------
# Function:     fmt_regs
# Description:  Register part of a line: labelled registers, the others only if not 0 (all with
#               --regs).
# Parameter:    r, labels, raw
# Return:       text
#--------------------------------------------------------------------------------------------------
def fmt_regs(r, labels, raw):
    regs = r['regs']
    if regs is None:
        return ''
    parts = []
    for reg in REGS:
        v = regs[reg]
        if r.get('name') is not None and reg == 'a0' and not raw:
            continue
        if reg in labels:
            lab = labels[reg]
            v &= MASKS.get(lab, 0xFFFFFFFF)
            if lab == 'group.user':
                value = '%d.%d' % ((v >> 16) & 0xFFFF, v & 0xFFFF)
            else:
                value = ('%d' % v) if lab in DECIMAL else '$%X' % v
            parts.append('%s=%s' % (lab, value))
        elif raw or v != 0:
            parts.append('%s=$%X' % (reg, v))
    return ' '.join(parts)


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Parses the options, decodes and filters the records and prints the lines.
# Parameter:    -
# Return:       exit code
#--------------------------------------------------------------------------------------------------
def main():
    if len(sys.argv) < 2:
        print('usage: q9trace_decode.py <dump> [--last N] [--pid P] [--code +NAME -NAME ...] [--err] [--name TEXT] [--regs] [--events] [--bin|--text]')
        return 2
    args = sys.argv[2:]

    def opt(name, n=1):
        if name in args:
            i = args.index(name)
            return args[i + 1:i + 1 + n]
        return None

    last = opt('--last')
    last = int(last[0]) if last else None
    pidf = opt('--pid')
    pidf = int(pidf[0]) if pidf else None
    namef = opt('--name')
    namef = namef[0] if namef else None
    errf = '--err' in args
    raw = '--regs' in args
    events = '--events' in args
    inc, exc = set(), set()
    if '--code' in args:
        for a in args[args.index('--code') + 1:]:
            if a.startswith('--'):
                break
            sign = a[0] if a[0] in '+-' else '+'
            nm = a.lstrip('+-').lower()
            if nm not in FUNC_BY_NAME:
                print('unknown call: %s' % a)
                return 2
            (exc if sign == '-' else inc).add(FUNC_BY_NAME[nm])

    binary = '--bin' in args or (sys.argv[1].lower().endswith('.bin')
                                 and '--text' not in args)
    hdr, data = (load_bin if binary else load)(sys.argv[1])
    if not hdr:
        print('no trace buffer in the dump (development kernel? trace switched on?)')
        return 1
    print('buffer %(addr)08x, %(size)d bytes, used %(used)d, written %(written)d, '
          'lost %(lost)d, on=%(enabled)d' % hdr)

    recs = []
    for state, off, rec in records(hdr, data):
        if state != 'ok':
            recs.append({'bad': '  ?? unreadable record at %d: %s' % (off, rec.hex())})
            break
        recs.append(parse(rec))

    # Pair entry and return: same process and depth, next return record (calls without
    # return such as Q$Sleep/Q$Wait/Q$Exit stay unpaired).
    open_calls = {}
    for r in recs:
        if 'bad' in r or r['type'] not in (1, 2):
            continue
        key = (r['pid'], r['depth'], r['code'])
        if r['type'] == 1:
            open_calls[key] = r
            r['ret'] = None
        else:
            e = open_calls.pop(key, None)
            if e is not None:
                e['ret'] = r
                r['entry'] = e

    out = []
    for r in recs:
        if 'bad' in r:
            out.append(r['bad'])
            continue
        if r['type'] == 5:
            out.append('%8d  !! %d records lost' % (r['tick'], r.get('lost', 0)))
            continue
        if r['type'] == 6:
            user = r.get('user')
            if user is None:
                out.append('%8d  pid %2d  PI user info incomplete' % (r['tick'], r['pid']))
            else:
                out.append('%8d  pid %2d  PI user %d.%d' %
                           (r['tick'], r['pid'], user >> 8, user & 0xFF))
            continue
        if r['type'] == 7:
            raw_time = r.get('time_raw')
            if raw_time is None:
                out.append('%8d  TB time base incomplete' % r['tick'])
            else:
                out.append('%8d  TB Q$Time raw value=$%08X' % (r['tick'], raw_time))
            continue
        if pidf is not None and r['pid'] != pidf:
            continue
        if r['type'] in (1, 2):
            if not events and r['type'] == 2 and r.get('entry') is not None:
                continue
            if inc and r['code'] not in inc:
                continue
            if r['code'] in exc:
                continue
            owner = r if r['type'] == 1 else r.get('entry')
            ret = r.get('ret') if r['type'] == 1 else r
            if errf and not (ret is not None and ret['carry']):
                continue
            if namef and not (owner is not None and owner['name'] and namef in owner['name']):
                continue
        elif errf or namef or inc:
            continue
        depth = r['depth']
        name = FUNCS.get(r['code'], '$%02X' % r['code'])
        ind = '  ' * depth
        prefix = '%8d  pid %2d  ' % (r['tick'], r['pid'])
        if r['type'] in (1, 2) and not events:
            line = prefix + ind + name
            ins, outs = CALLS.get(r['code'], ({}, {}))
            args_text = fmt_regs(r, ins, raw)
            named = ('%s="%s"%s' % (name_label(r['code']), r['name'], '...' if r['trunc'] else '')) if r['name'] is not None else ''
            fields = [v for v in (named, args_text) if v]
            line += '(' + ', '.join(fields) + ')'
            ret = r.get('ret')
            if ret is not None:
                if ret['carry']:
                    rv = ('error %s (%d)' % (errname(ret['regs']['d1']), ret['regs']['d1'] & 0xFFFF)) if ret['regs'] else 'error'
                    line += ' -> ' + rv
                else:
                    ret_view = dict(ret)
                    ret_view['name'] = r.get('name')
                    rv = fmt_regs(ret_view, outs, raw)
                    if rv: line += ' -> ' + rv
                line += '  %d ticks' % ((ret['tick'] - r['tick']) & 0xFFFFFFFF)
        else:
            line = prefix + ind + TYPES.get(r['type'], '?') + ' ' + name
            if r['type'] in (1, 2):
                ins, outs = CALLS.get(r['code'], ({}, {}))
                if r['type'] == 1 and r['name'] is not None:
                    line += ' %s="%s"%s' % (name_label(r['code']), r['name'], '...' if r['trunc'] else '')
                event_view = r
                if r['type'] == 2 and r.get('entry') is not None:
                    event_view = dict(r)
                    event_view['name'] = r['entry'].get('name')
                if r['type'] == 2 and r['carry']:
                    if r['regs'] is not None:
                        line += ' error %s (%d)' % (errname(r['regs']['d1']), r['regs']['d1'] & 0xFFFF)
                    else:
                        line += ' error'
                else:
                    regs_text = fmt_regs(event_view, ins if r['type'] == 1 else outs, raw)
                    if regs_text:
                        line += ' ' + regs_text
        out.append(line)
    if last:
        out = out[-last:]
    print('\n'.join(out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
