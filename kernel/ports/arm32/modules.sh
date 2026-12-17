# Included by build.sh. Use the service-block implementations of Q9.
common=../../../tools/image/common
scf=../../../manager/scf/scf_common
io=../../../ioman/paramblock
fat=../../../manager/fatfm
python3 "$common/scf_options.py" "$out/scf_options.inc"
config init "$common/init.S" -DQ9_INIT_CPU=0x41524d -DQ9_INIT_PROCS=32 '-DQ9_INIT_NAME="Q9 Pi Zero"' '-DQ9_INIT_REV="ARM32"'
config term "$common/desc_term.S" -DQ9_TERM_PORT=0 '-DQ9_TERM_DRIVER="sczero"'
windows=""
for n in $(PYTHONPATH=../../../tools python3 -c 'from q9build.device_descriptor import BOOT_WINDOW_UNITS; print(*BOOT_WINDOW_UNITS)'); do
    config "w$n" "$common/desc_term.S" "-DQ9_TERM_NAME=\"w$n\"" -DQ9_TERM_PORT=0 '-DQ9_TERM_DRIVER="sczero"' "-DQ9_TERM_UNIT=$((n-1))"
    windows="$windows w$n"
done
config w "$common/desc_term.S" -DQ9_TERM_SELECTOR -DQ9_TERM_PORT=0 '-DQ9_TERM_DRIVER="sczero"'
config dd "$common/desc_dd.S" '-DQ9_DD_NAME="dd"' '-DQ9_DD_DRIVER="sdbind"' '-DQ9_DD_FM="fatfm"' -DQ9_DD_PORT=1 -DQ9_DD_UNIT=1
resident ioman 0xc01 q9iox_init -DQ9_IOMAN module_calls.c call_manager.S "$io"/q9ioman.c "$io/q9ioman_dev.c" "$io/q9ioman_alias.c"
resident scf 0xd01 start_manager -DQ9_SCF -I"$scf" manager_entry.c "$scf/q9scf.c" ../../core/q9k_string.c
resident pkman 0xd01 start_manager -DQ9_PKMAN manager_entry.c ../../../manager/pkman/paramblock/pkman.c
resident pkdvr 0xe01 pk_driver -DQ9_PKDVR bindings.c ../../../driver/scf/pkdvr/pkdvr.c ../../core/q9k_string.c
for unit in 0 1; do
    config "pty$unit" "$common/desc_pty.S" "-DQ9_PTY_NAME=\"pty$unit\"" -DQ9_PTY_UNIT=$unit -DQ9_PTY_MASTER
    config "tty$unit" "$common/desc_pty.S" "-DQ9_PTY_NAME=\"tty$unit\"" -DQ9_PTY_UNIT=$unit
done
resident sczero 0xe01 start_binding -DQ9_TERM bindings.c ../../core/q9k_string.c
resident sdbind 0xe01 start_binding bindings.c ../../core/q9k_string.c
case ${Q9_DD_SUBDIR:-} in
    '') fat_root= ;;
    *[!A-Za-z0-9_]*) echo "Invalid Q9_DD_SUBDIR" >&2; exit 1 ;;
    *) fat_root="-DQ9_FAT_ROOT=\"/$Q9_DD_SUBDIR\"" ;;
esac
resident fatfm 0xd01 start_manager $fat_root -I"$fat/service" -Wno-misleading-indentation -DFF_USE_MKFS=1 manager_entry.c "$fat/service/fatfm.c" "$fat/vendor/ff.c" "$fat/vendor/ffunicode.c" "$fat/string.c" ../../core/q9k_string.c
power=$(PYTHONPATH="$tools/ports/common" python3 -c 'from q9_commands import programs,power_operations; print(programs("shared")["reboot"],power_operations()["reboot"])')
program reboot -DQ9_PARAMBLOCK "-DQ9_POWER_OPERATION=${power##* }" "$tools/${power% *}"
program merge "$tools/SYSTEM/merge/merge.c"
program sysgo -DQ9_WINDOW_CONSOLE '-DQ9_STARTUP_PATH="/dd/startup"' '-DQ9_PLATFORM_NAME="Pi Zero"' '-DQ9_SYSTEM_BANNER="Q9-OS/ARM32"' ../../../cmds/sysgo/sysgo.c
program q9sh -DQ9SH_Q9_RUNTIME -DQ9SH_NO_NATIVE_MAIN '-DQ9SH_PLATFORM_NAME="Pi Zero"' "$rt/q9param.c" ../../../cmds/q9sh/q9sh.c
for m in init ioman scf pkman pkdvr pty0 tty0 pty1 tty1 sczero term w $windows sdbind fatfm dd reboot sysgo q9sh; do cat "$out/$m.mod"; done > "$out/startup.mods"
