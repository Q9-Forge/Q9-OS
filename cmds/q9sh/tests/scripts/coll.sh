#--------------------------------------------------------------------------------------------------
# File:         coll.sh
#
# Description:  bash test script: functions, case, loops, arguments, command substitution, here
#               document, exit status.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------
TMP=/dd/TMP; export TMP
greet() { echo "hi $1"; }
greet "$1"
echo "args=$#"
case $2 in
    x*) echo case-x ;;
    *)  echo case-other ;;
esac
while [ $# -gt 0 ]; do
    echo "a:$1"
    shift
done
v=`echo sub`
echo "bt=$v"
while read l; do
    echo "hd:$l"
done <<END
line1
END
exit 3
