#!/usr/bin/env python3
"""dis.py EXE VA [LEN]: disassemble guest code; W32 import calls are named."""
import sys,pefile,capstone
pe=pefile.PE(sys.argv[1],fast_load=True); pe.parse_data_directories([1]); b=pe.OPTIONAL_HEADER.ImageBase
imp={i.address:(i.name or b'#%d'%i.ordinal).decode() for d in pe.DIRECTORY_ENTRY_IMPORT for i in d.imports}
va=int(sys.argv[2],16); n=int(sys.argv[3],0) if len(sys.argv)>3 else 0x80
for i in capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32).disasm(pe.get_data(va-b,n),va):
    nm=next((v for k,v in imp.items() if hex(k) in i.op_str),'')
    print(f"{i.address:x}  {i.mnemonic} {i.op_str}"+(f"   ; {nm}" if nm else ''))
