#!/system/bin/sh
# revive.sh — Revive del teléfono IVANNA desde dentro (537).
# Orden de Esse 2026-12-08 16:13 CST: si algo sale mal, el teléfono tiene que
# poder REVIVIRSE DESDE DENTRO, por sí mismo. Autorización para revivirlo ya
# dada de antemano por Esse.
#
# Este script es la primitiva que usa el camino de rescate del agente de
# firmware (7148ba45) y que Esse puede correr a mano desde Termux (como root).
# Vive en el módulo (magisk_module/revive.sh) y service.sh copia esta misma
# versión a /data/adb/ivanna_omega/revive.sh en cada arranque sano, para que
# sobreviva aunque el directorio del módulo esté dañado.
#
# USO (como root):
#   sh revive.sh status                 — inventario: respaldos, rachas, marcador
#   sh revive.sh module [--reboot]      — restaura el módulo bueno (sin reiniciar
#                                         salvo --reboot; no toca el arranque)
#   sh revive.sh boot-a15 --flash       — restaura el arranque A15 bueno por dd
#                                         (solo slot _a) y reinicia. Sin --flash
#                                         solo verifica e imprime lo que haría.
# NUNCA borra /data, NUNCA toca el slot _b, NUNCA flashea sin --flash.

STATE="/data/adb/ivanna_omega"
LOG="$STATE/revive.log"
BACKUP_MODULE="$STATE/good-module"
BACKUP_BOOT="$STATE/backup-boot-a15"
MODDIR_CANDIDATE="/data/adb/modules/ivanna_omega_supreme"

log() {
    echo "$(date) REVIVE-SCRIPT: $1" | tee -a "$LOG" 2>/dev/null || echo "$(date) REVIVE-SCRIPT: $1"
}

# Carga el helper de rollback (core/ivanna_revive.sh) desde el módulo o desde
# la copia de $STATE. Sin él, el subcomando module no puede correr.
load_helper() {
    for _h in "$(dirname "$0")/core/ivanna_revive.sh" \
              "$MODDIR_CANDIDATE/core/ivanna_revive.sh" \
              "$STATE/ivanna_revive.sh"; do
        if [ -f "$_h" ]; then
            . "$_h" && return 0
        fi
    done
    log "FALLO: no se encontró core/ivanna_revive.sh (ni módulo ni $STATE)"
    return 1
}

cmd_status() {
    echo "── IVANNA revive — estado ──"
    echo "módulo instalado: $(grep '^version=' "$MODDIR_CANDIDATE/module.prop" 2>/dev/null | cut -d= -f2 || echo 'ausente')"
    echo "módulo bueno:    $(grep '^version=' "$BACKUP_MODULE/module.prop" 2>/dev/null | cut -d= -f2 || echo 'ausente')"
    if [ -f "$BACKUP_MODULE/GOOD_MODULE_STAMP" ]; then
        echo "  sello bueno: $(head -3 "$BACKUP_MODULE/GOOD_MODULE_STAMP" 2>/dev/null | tr '\n' ' ')"
    fi
    echo "arranque A15:    $(ls "$BACKUP_BOOT" 2>/dev/null | tr '\n' ' ' || echo 'ausente')"
    echo "racha daemon:    $(cat "$STATE/daemon_crash_streak" 2>/dev/null || echo 0)"
    echo "racha arranque:  $(cat "$STATE/autonomous_core/boot_streak" 2>/dev/null || echo 0)"
    echo "salud último arranque: $([ -f "$STATE/ivanna_omega_last_boot_ok" ] && echo 'sí (marcador presente)' || echo 'no (sin marcador)')"
    echo "rollbacks hechos: $(ls "$STATE"/revive-rolled-back-* 2>/dev/null | tr '\n' ' ' || echo 'ninguno')"
    echo "safe_mode:      $([ -f "$MODDIR_CANDIDATE/.safe_mode" ] && echo 'ACTIVO' || echo 'no')"
    echo "slot actual:    $(getprop ro.boot.slot_suffix 2>/dev/null || echo '?')"
    echo "daemon vivo:    $(pidof ivanna_daemon >/dev/null 2>&1 && echo "sí (pid $(pidof ivanna_daemon | awk '{print $1}'))" || echo 'no')"
    echo "socket daemon:  $(grep -aq omega_daemon_socket /proc/net/unix 2>/dev/null && echo 'sí' || echo 'no')"
}

cmd_module() {
    local do_reboot=0
    [ "$1" = "--reboot" ] && do_reboot=1
    load_helper || return 1
    local version
    version=$(grep '^version=' "$MODDIR_CANDIDATE/module.prop" 2>/dev/null | cut -d= -f2)
    version="${version:-desconocida}"
    if ivanna_try_rollback "$MODDIR_CANDIDATE" "$version" "revive.sh module manual"; then
        log "módulo bueno restaurado sobre $version"
        if [ "$do_reboot" -eq 1 ]; then
            log "reiniciando ahora"
            sync 2>/dev/null
            reboot 2>/dev/null || setprop sys.powerctl reboot 2>/dev/null
        else
            log "sin --reboot: el módulo bueno queda instalado; reinicia para activarlo"
        fi
        return 0
    fi
    log "no se restauró el módulo bueno (ver $LOG: sin respaldo, misma versión o rollback ya hecho)"
    return 1
}

cmd_boot_a15() {
    local do_flash=0
    [ "$1" = "--flash" ] && do_flash=1
    local slot
    slot=$(getprop ro.boot.slot_suffix 2>/dev/null)
    if [ "$slot" != "_a" ]; then
        log "FALLO: el slot actual es '${slot:-?}', no _a — los respaldos A15 son del slot _a; no se flashea"
        return 1
    fi
    if [ ! -d "$BACKUP_BOOT" ]; then
        log "FALLO: no existe $BACKUP_BOOT"
        return 1
    fi
    # Verificar cada imagen contra SHA256SUMS ANTES de tocar nada.
    local ok=1
    for _img in boot_a.img init_boot_a.img vendor_boot_a.img vbmeta_a.img; do
        if [ ! -f "$BACKUP_BOOT/$_img" ]; then
            log "FALLO: falta $BACKUP_BOOT/$_img"; ok=0
        fi
    done
    if [ "$ok" -ne 1 ]; then return 1; fi
    if [ -f "$BACKUP_BOOT/SHA256SUMS" ]; then
        ( cd "$BACKUP_BOOT" && sha256sum -c SHA256SUMS 2>&1 | tee -a "$LOG" ) || {
            log "FALLO: las huellas no coinciden — NO se flashea nada"
            return 1
        }
    else
        log "AVISO: sin SHA256SUMS en $BACKUP_BOOT — se flashea sin verificar huellas (no recomendado)"
    fi
    if [ "$do_flash" -ne 1 ]; then
        log "verificación OK. Para restaurar de verdad: sh revive.sh boot-a15 --flash (reinicia al terminar)"
        return 0
    fi
    log "restaurando arranque A15 por dd (slot _a)"
    dd if="$BACKUP_BOOT/boot_a.img" of=/dev/block/by-name/boot_a bs=4096 2>>"$LOG" || { log "FALLO dd boot_a"; return 1; }
    dd if="$BACKUP_BOOT/init_boot_a.img" of=/dev/block/by-name/init_boot_a bs=4096 2>>"$LOG" || { log "FALLO dd init_boot_a"; return 1; }
    dd if="$BACKUP_BOOT/vendor_boot_a.img" of=/dev/block/by-name/vendor_boot_a bs=4096 2>>"$LOG" || { log "FALLO dd vendor_boot_a"; return 1; }
    dd if="$BACKUP_BOOT/vbmeta_a.img" of=/dev/block/by-name/vbmeta_a bs=4096 2>>"$LOG" || { log "FALLO dd vbmeta_a"; return 1; }
    sync 2>/dev/null
    log "arranque A15 restaurado; reiniciando ahora"
    reboot 2>/dev/null || setprop sys.powerctl reboot 2>/dev/null
    return 0
}

case "$1" in
    status)   cmd_status ;;
    module)   cmd_module "$2" ;;
    boot-a15) cmd_boot_a15 "$2" ;;
    *) echo "uso: sh revive.sh status | module [--reboot] | boot-a15 [--flash]" ;;
esac
