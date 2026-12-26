"""xdis.py DLL VMA N | xdis.py DLL -v RVA_VTABLE N (pointers in a table) - small offline disassembler (capstone)"""
import pefile,capstone,sys,struct
f=sys.argv[1]; pe=pefile.PE('game/bin32/'+f,fast_load=True); b=pe.OPTIONAL_HEADER.ImageBase; img=pe.get_memory_mapped_image()
if sys.argv[2]=='-v':
    a=int(sys.argv[3],16)-b
    for k in range(int(sys.argv[4])): print(hex(4*k),hex(struct.unpack_from('<I',img,a+4*k)[0]))
else:
    a=int(sys.argv[2],16); m=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); n=int(sys.argv[3])
    for i in list(m.disasm(bytes(img[a-b:a-b+n*8]),a))[:n]: print(hex(i.address),i.mnemonic,i.op_str)
