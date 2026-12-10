#!/usr/bin/env python3
"""
sb_bootstream.py — parse a decrypted SB v2 *boot section* (a stream of
sb_instruction_* commands) and reconstruct what the i.MX boot ROM loads.

LOAD(addr,len,crc): copy len bytes to RAM@addr
FILL(addr,len,pat): memset
JUMP/CALL(addr):     transfer control
Produces:
  - loadmap.txt         : the command listing
  - ram_image.bin       : all LOAD payloads laid out at their target addresses
                          (sparse gaps zero-filled) -> carve this with binwalk
  - load_<addr>.bin     : each individual LOAD payload (only the big ones by default)

Usage: sb_bootstream.py section_0_0.bin outdir [min_dump_size]
"""
import sys, os, struct, zlib

OPC = {0:'NOP',1:'TAG',2:'LOAD',3:'FILL',4:'JUMP',5:'CALL',6:'MODE'}

def main():
    data = open(sys.argv[1],'rb').read()
    outdir = sys.argv[2] if len(sys.argv)>2 else 'boot_out'
    min_dump = int(sys.argv[3],0) if len(sys.argv)>3 else 0x4000
    os.makedirs(outdir, exist_ok=True)

    loads=[]; off=0; log=[]
    while off+16 <= len(data):
        chk,op = data[off],data[off+1]
        fl = struct.unpack_from('<H',data,off+2)[0]
        if op==2: # LOAD addr,len,crc  (payload follows, padded to 16)
            addr,ln,crc = struct.unpack_from('<III',data,off+4)
            payload = data[off+16:off+16+ln]
            calc = zlib.crc32(payload) & 0xffffffff   # note: SB uses CRC-32; may differ in poly
            loads.append((addr,ln,payload))
            log.append(f"@{off:#08x} LOAD addr={addr:#010x} len={ln:#x} crc={crc:#010x}")
            off += 16 + ((ln+15)&~15)
        elif op==3:
            addr,ln,pat = struct.unpack_from('<III',data,off+4)
            log.append(f"@{off:#08x} FILL addr={addr:#010x} len={ln:#x} pat={pat:#010x}")
            off += 16
        elif op in (4,5):
            addr,z,arg = struct.unpack_from('<III',data,off+4)
            log.append(f"@{off:#08x} {OPC[op]} addr={addr:#010x} arg={arg:#x}")
            off += 16
        elif op==0:
            log.append(f"@{off:#08x} NOP"); off += 16
        elif op==1:
            ident,ln,fl2 = struct.unpack_from('<III',data,off+4)
            log.append(f"@{off:#08x} TAG id={ident:#x} len={ln:#x} flags={fl2:#x}")
            off += 16
        else:
            # not a known opcode -> we've run past the command region into raw data
            log.append(f"@{off:#08x} <end of recognizable stream; opcode={op:#x}>")
            break

    open(os.path.join(outdir,'loadmap.txt'),'w').write('\n'.join(log))
    print(f"[*] {len(loads)} LOAD commands, {len(log)} total instructions")

    if loads:
        lo = min(a for a,_,_ in loads)
        hi = max(a+l for a,l,_ in loads)
        print(f"[*] RAM span: {lo:#x} .. {hi:#x}  ({hi-lo} bytes)")
        ram = bytearray(hi-lo)
        for a,l,p in loads:
            ram[a-lo:a-lo+len(p)] = p
        open(os.path.join(outdir,'ram_image.bin'),'wb').write(ram)
        print(f"[*] wrote ram_image.bin ({len(ram)} bytes) base={lo:#x}")

        # dump big individual payloads
        big=[(a,l,p) for a,l,p in loads if l>=min_dump]
        big.sort(key=lambda t:-t[1])
        print(f"[*] {len(big)} LOAD payloads >= {min_dump:#x}:")
        for a,l,p in big:
            fn=os.path.join(outdir,f"load_{a:08x}_{l:x}.bin")
            open(fn,'wb').write(p)
            print(f"      {fn}  addr={a:#x} len={l:#x}")

if __name__=='__main__':
    main()
