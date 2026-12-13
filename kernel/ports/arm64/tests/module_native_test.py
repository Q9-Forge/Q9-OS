#!/usr/bin/env python3
"""Native field readers, executable-prefix checks and callback boundaries."""
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/module-native-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "module_native.h"
static void put64(uint8_t *p,uint64_t n) { for(unsigned int i=0;i<8;i++)p[i]=(uint8_t)(n>>(8*i)); }
int main(void) {
 uint8_t bytes[24];for(unsigned int i=0;i<sizeof(bytes);i++)bytes[i]=(uint8_t)(17*i+3);
 for(unsigned int off=0;off<8;off++) {
  uint64_t expected=0;for(unsigned int i=0;i<8;i++)expected|=(uint64_t)bytes[off+i]<<(8*i);
  assert(q9a_read16(bytes+off)==(uint16_t)expected);
  assert(q9a_read32(bytes+off)==(uint32_t)expected);
  assert(q9a_read64(bytes+off)==expected);
 }
 uint8_t image[128] __attribute__((aligned(16)))={0};uintptr_t base=(uintptr_t)image;
 for(size_t size=0;size<=sizeof(image);size++) {
  for(unsigned int off=0;off<=sizeof(image);off++) {
   int expected=!(off&3) && off>=88 && size>=4 && off+4<=size-4;
   assert(q9a_module_code_address(image,size,base+off)==expected);
  }
 }
 assert(!q9a_module_code_address(image,sizeof(image),base-4));
 assert(!q9a_module_code_address(image,sizeof(image),UINTPTR_MAX-3));
 put64(image+88,0x14000006);put64(image+96,Q9A_PROFILE_MAGIC);put64(image+104,Q9A_EXECUTION_ABI);
 assert(q9a_program_profile(image,88,112));
 for(unsigned int byte=88;byte<112;byte++) {
  image[byte]^=1;assert(!q9a_program_profile(image,88,112));image[byte]^=1;
 }
 assert(!q9a_program_profile(image,84,112) && !q9a_program_profile(image,89,112));
 assert(!q9a_program_profile(image,88,111) && !q9a_program_profile(image,88,80));
 puts("PASS native readers, prefix/ABI rejection and complete-instruction callback bounds; ASan/UBSan");return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),str(source),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
