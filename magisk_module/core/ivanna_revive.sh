#!/system/bin/sh
# ivanna_revive.sh — Auto-revive del módulo IVANNA (537).
# Orden de Esse 2026-12-08 16:13 CST: si algo sale mal, el teléfono tiene que
# poder REVIVIRSE DESDE DENTRO, por sí mismo. Autorización para revivirlo ya
# dada de antemano por Esse.
#
# IDEA: el módulo guarda DENTRO del teléfono lo necesario para volver al estado
# que funciona (respaldo del módulo bueno en $STATE/good-module, creado en la
# instalación por customize.sh y verificado en vivo en 2026-12-08: 2.5.536,
# 136M, 329 archivos; y respaldo del arranque bueno en
# $STATE/backup-boot-a15, 4 imágenes A15 verificadas). Cuando el módulo nuevo
# falla varios arranques seguidos, en vez de quedarse muerto en safe_mode para
# siempre, se restaura el módulo bueno y se reinicia UNA vez. Si el bueno
# también falla, NO se insiste: se cae al safe_mode de siempre y queda registro.
#
# LÍMITES (para que el revive no se vuelva un bucle):
#   * Un solo rollback por versión mala (marcador revive-rolled-back-<versión>).
#   * El respaldo debe pasar la integridad mínima (module.prop + daemon
#     ejecutable) y NO ser la misma versión que ya está instalada.
#   * La restauración se hace por staging en $STATE (nunca un directorio
#     temporal bajo /data/adb/modules, que Magisk cargaría como módulo).
#   * El llamador DEBE reiniciar INMEDIATAMENTE cuando esto devuelve 0, sin
#     leer más archivos del módulo: la restauración reemplaza el directorio
#     del módulo en vivo (el shell conserva el fd del script viejo, pero nada
#     más debe leerse de ahí).
#   * Los dos contadores de fallos se resetean en el rollback (daemon_crash_
#     streak de service.sh y boot_streak del guarda de post-fs-data): el módulo
#     bueno empieza limpio. Si el bueno también falla, los contadores vuelven
#     a subir desde 0 y a los 3 arranques malos se cae al safe_mode (sin otro
#     rollback: el marcador lo impide).
#   * Esto cubre fallos DESPUÉS de post-fs-data (daemon que no arranca, .so
#     rota, scripts rotos). Un fallo ANTES (kernel, arranque temprano) no llega
#     aquí: ese es el camino de rescate del agente de firmware (slot _b /
#     fastboot con los respaldos de $STATE/backup-boot-a15).
#   * NUNCA se borra /data ni se toca el slot _b desde aquí.
#
# USO (source, no ejecutar directo):
#   . "$MODDIR/core/ivanna_revive.sh"
#   if ivanna_try_rollback "$MODDIR" "$VERSION" "motivo"; then reboot; exit 0; fi

IVANNA_REVIVE_STATE="/data/adb/ivanna_omega"
IVANNA_REVIVE_BACKUP="$IVANNA_REVIVE_STATE/good-module"
IVANNA_REVIVE_LOG="$IVANNA_REVIVE_STATE/revive.log"

ivanna_revive_log() {
    echo "$(date) REVIVE: $1" >> "$IVANNA_REVIVE_LOG" 2>/dev/null
}

# ivanna_try_rollback <moddir> <versión-mala> <motivo>
# Devuelve 0 si restauró el módulo bueno (el llamador DEBE reiniciar ya).
# Devuelve 1 si no se pudo o no se debe (el llamador cae al safe_mode).
ivanna_try_rollback() {
    local moddir="$1" version="$2" reason="$3"
    local marker staging good_version
    [ -n "$moddir" ] && [ -n "$version" ] && [ -n "$reason" ] || return 1
    marker="$IVANNA_REVIVE_STATE/revive-rolled-back-$version"
    # Guarda anti-bucle: esta versión ya se revivió una vez.
    if [ -f "$marker" ]; then
        ivanna_revive_log "rollback ya hecho para $version, no se repite ($reason)"
        return 1
    fi
    # Integridad mínima del respaldo: module.prop + daemon ejecutable.
    if [ ! -f "$IVANNA_REVIVE_BACKUP/module.prop" ] || \
       [ ! -x "$IVANNA_REVIVE_BACKUP/system/bin/ivanna_daemon" ]; then
        ivanna_revive_log "sin respaldo bueno (falta module.prop o daemon ejecutable) ($reason)"
        return 1
    fi
    good_version=$(grep '^version=' "$IVANNA_REVIVE_BACKUP/module.prop" 2>/dev/null | cut -d= -f2)
    if [ -n "$good_version" ] && [ "$good_version" = "$version" ]; then
        ivanna_revive_log "el respaldo bueno es la misma version $version, no se restaura ($reason)"
        return 1
    fi
    ivanna_revive_log "restaurando modulo bueno ${good_version:-?} sobre $version ($reason)"
    # Staging en $STATE (fuera de /data/adb/modules): si la copia falla, el
    # módulo vivo queda intacto y se devuelve 1 sin tocar nada.
    staging="$IVANNA_REVIVE_STATE/revive-staging"
    rm -rf "$staging" 2>/dev/null
    if ! cp -a "$IVANNA_REVIVE_BACKUP" "$staging" 2>/dev/null; then
        ivanna_revive_log "FALLO copiando el respaldo a staging (modulo vivo intacto)"
        rm -rf "$staging" 2>/dev/null
        return 1
    fi
    if [ ! -f "$staging/module.prop" ] || [ ! -x "$staging/system/bin/ivanna_daemon" ]; then
        ivanna_revive_log "FALLO staging incompleto (modulo vivo intacto)"
        rm -rf "$staging" 2>/dev/null
        return 1
    fi
    rm -f "$staging/.safe_mode" "$staging/disable" "$staging/remove" 2>/dev/null
    # Intercambio: borrar el módulo vivo y mover el staging a su lugar. Si el
    # mv falla, el staging sobrevive en $STATE y revive.sh puede reintentarlo
    # a mano; el log dice exactamente dónde quedó.
    rm -rf "$moddir" 2>/dev/null
    if ! mv "$staging" "$moddir" 2>/dev/null; then
        ivanna_revive_log "FALLO moviendo staging a $moddir (staging en $staging, reintentar con revive.sh module)"
        return 1
    fi
    # El módulo bueno empieza limpio: sin latch, sin contadores de fallos.
    rm -f "$moddir/.safe_mode" "$moddir/disable" "$moddir/remove" 2>/dev/null
    rm -f "$IVANNA_REVIVE_STATE/daemon_crash_streak" \
          "$IVANNA_REVIVE_STATE/autonomous_core/boot_streak" \
          "$IVANNA_REVIVE_STATE/autonomous_core/boot_streak_ts" 2>/dev/null
    printf '%s\n' "$(date) version_mala=$version version_buena=${good_version:-?} motivo=$reason" \
        > "$marker" 2>/dev/null
    sync 2>/dev/null
    ivanna_revive_log "restaurado ${good_version:-?} sobre $version; el llamador debe reiniciar AHORA"
    return 0
}
