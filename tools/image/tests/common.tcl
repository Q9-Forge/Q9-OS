#--------------------------------------------------------------------------------------------------
# File:         common.tcl
#
# Description:  Shared part of the image tests: starts the emulator with the image and defines
#               quit. Sourced by the *.exp tests after setting "tag".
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
#
# Arguments of the test: <emulator root> <image> <log file>
# Environment: Q9_TEST_TIMEOUT (seconds per wait step, default 40)

set flux    [lindex $argv 0]
set image   [lindex $argv 1]
set logfile [lindex $argv 2]
set timeout 40
if {[info exists env(Q9_TEST_TIMEOUT)]} { set timeout $env(Q9_TEST_TIMEOUT) }
# The serial interface takes characters slower than the emulator would feed a whole line.
set send_slow {1 0.05}
log_file -noappend $logfile
spawn "$flux/build/macos/q9.exe" --rom "$flux/local_images/roms/romimage.dev.running.BIN" \
    --cf $image
# Raw bytes: with UTF-8 a single byte >= $80 (end bit of a module name) reads as end of file.
fconfigure $spawn_id -encoding iso8859-1

#--------------------------------------------------------------------------------------------------
# Function:     quit
# Description:  Prints the result, ends the emulator (Ctrl-^, it ignores SIGTERM while running)
#               and exits.
# Parameter:    code    exit code, msg  result text ("OK" or "FAIL ...")
# Return:       does not return
#--------------------------------------------------------------------------------------------------
proc quit {code msg} {
    puts "\n$::tag: $msg"
    catch {send "\x1e"}
    expect -timeout 3 eof
    catch {exec kill -KILL [exp_pid]}
    exit $code
}
