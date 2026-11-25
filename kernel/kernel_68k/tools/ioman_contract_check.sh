#!/bin/sh
#--------------------------------------------------------------------------------------------------
# File:         ioman_contract_check.sh
#
# Description:  Checks that the key instructions of the call contract between the kernel and the
#               I/O manager or an external service (docs/KERNEL_IOMAN_CONTRACT.md) are still in
#               q9m68k_entry.a. A miss means contract and code have drifted apart: adapt the
#               document or the code.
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
# Usage: tools/ioman_contract_check.sh [q9m68k_entry.a]
#--------------------------------------------------------------------------------------------------
here=$(cd "$(dirname "$0")" && pwd)
src=${1:-$here/../q9m68k_entry.a}
fail=0

#--------------------------------------------------------------------------------------------------
# Function:     check
# Description:  Reports ok if the text is in the source, else FAIL.
# Parameter:    $1 description, $2 text (fixed string)
# Return:       -
#--------------------------------------------------------------------------------------------------
check() {
    if grep -q -F -- "$2" "$src"; then
        echo "ok    $1"
    else
        echo "FAIL  $1  (missing: $2)"
        fail=1
    fi
}

# Call: frame layout, A3 from the second table half, A6 = 0, nesting depth
check "R\$a7 high word = callcode"               'move.w  ($1370).w,$3c(sp)'
check "R\$a7 low word = caller D0.w"             'move.w  d0,$3e(sp)'
check "A5 = frame base"                          'movea.l sp,a5'
check "A3 from the table half +\$400"            'adda.w   #$0400,a0'
check "A0 restored from the frame"               'movea.l $20(a5),a0'
check "trap path flag cleared for foreign code"  'clr.w   Q9M_InTrapPath'
check "nesting depth raised"                     'addq.l  #1,$3ac(a4)'
check "nesting depth lowered"                    'subq.l  #1,$3ac(a0)'
check "A6 = 0 for the handler"                   'suba.l  a6,a6'
# Return: keep the CCR, lock the way back, D1 not from the frame, CCR back
check "CCR of the handler kept"                  'move.w  sr,-(sp)'
check "way back locked against nesting"          'ori.w   #$0700,sr'
check "frame -> registers (without D1)"          'movem.l 6(sp),d0-d7/a0-a6'
check "handler CCR back"                         'move.w  (sp)+,ccr'
# Co-users and routing
check "co-user count"                            'Q9M_MgrRefs'
check "external callcodes through Q\$SSvc"       'Q9M_SSvcExternalBase'
check "manager routines per callcode"            'Q9M_MgrRoutineTable'

[ "$fail" -eq 0 ] && echo "I/O manager contract: all anchors present"
exit $fail
