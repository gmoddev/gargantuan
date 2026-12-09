"""Embed two root-compiled test SPIR-V binaries; never compile or execute shaders."""
import hashlib
from pathlib import Path
import struct
import sys

def Read(PathValue):
    Data=PathValue.read_bytes()
    if not 20<=len(Data)<=1024*1024 or len(Data)%4 or struct.unpack_from('<I',Data)[0]!=0x07230203:
        raise ValueError('Expected bounded little-endian SPIR-V: '+str(PathValue))
    return Data

def Main():
    if len(sys.argv)!=4:
        raise ValueError('Usage: Embed.py vertex.spv fragment.spv output.hpp')
    Rows=['// Generated test-only SPIR-V; production shader closure is unchanged.','#pragma once','#include <array>','#include <cstdint>','namespace PreparedTextureTestShaders {']
    for Name,File in [('Vertex',Path(sys.argv[1])),('Fragment',Path(sys.argv[2]))]:
        Data=Read(File)
        Rows.append('// '+Name+' SPIR-V SHA256: '+hashlib.sha256(Data).hexdigest())
        Rows.append('alignas(4) inline constexpr std::array<std::uint8_t,'+str(len(Data))+'> '+Name+'{')
        for Offset in range(0,len(Data),16):
            Rows.append('    '+','.join('0x'+format(Value,'02x') for Value in Data[Offset:Offset+16])+',')
        Rows.append('};')
    Rows.append('}')
    Output=Path(sys.argv[3]);Output.parent.mkdir(parents=True,exist_ok=True)
    Output.write_text('\n'.join(Rows)+'\n',encoding='utf-8')

if __name__=='__main__':
    Main()
