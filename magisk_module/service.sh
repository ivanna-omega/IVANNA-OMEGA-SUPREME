#!/system/bin/sh

MODDIR=${0%/*}

DAEMON="$MODDIR/system/bin/ivanna_daemon"
STATE="/data/adb/ivanna_omega"
LOG="$STATE/daemon.log"

mkdir -p "$STATE" || exit 1

# ── HIPÓTESIS 2 /data/adb (v2.5.442) — DAC TRANSVERSAL, MÍNIMO ──────────
# /data/adb es 0700 root en Magisk estándar: sin x en /data/adb, NINGÚN
# proceso no-root (audioserver, app) llega a $STATE aunque los archivos
# sean 0644 — open() falla con EACCES antes de mirar el archivo. Eso
# explica el ratio fijo en 1.0 (el efecto no lee asrc_ratio.shm) y la
# ausencia de asrc_frames (el efecto no puede crear/escribir el canal).
# Fix mínimo, fail-soft (nunca aborta el arranque; todo se registra):
#   * 0711 en /data/adb: solo TRÁNSITO (x) hacia rutas conocidas, SIN
#     lectura ni listado (sin r): nadie enumera /data/adb ni lee nada que
#     no conozca por nombre. NUNCA 0755 ni -R. Root y Magisk no se ven
#     afectados (sus scripts corren como root).
#   * 0711 en $STATE: mismo criterio (tránsito sin listado).
#   * Pre-crear como root los dos archivos que audioserver debe ESCRIBIR,
#     0666: asrc_frames.shm (Writer O_RDWR|O_CREAT del puente ASRC) y
#     agent_memory.bin (FusionCore: O_RDWR|O_CREAT + mmap RW; lo escriben
#     audioserver Y la app, sin grupo común — 0666 es el único DAC que
#     cubre a ambos; mismo precedente que ivanna_fusion_state, que el
#     daemon crea con 0666). touch NO trunca: la memoria existente se
#     conserva (magic+CRC la validan; corrupta → init fresco, fail-closed).
#   * asrc_ratio.shm lo crea el asrcd (root) 0644: solo se repara a 0644
#     si ya existe con otro modo; nunca se pre-crea 0666 (nadie más que
#     el asrcd lo escribe). pal_asr.off / pal_asrc.off NO se tocan: kill
#     switches solo-root (el efecto solo hace stat(), que solo exige
#     tránsito por los directorios).
# NOTA SELinux (fuera de este archivo): sepolicy.rule da a audioserver
# solo lectura sobre ivanna_data_file; la escritura del canal de frames
# y el mmap RW de agent_memory.bin exigen además `write` (ver informe
# 442). Sin esa línea, en enforcing el frames sigue sin publicarse y el
# servo no tiene medida → ratio 1.0. Este bloque deja el DAC resuelto.
if [ -d /data/adb ]; then
    chmod 0711 /data/adb 2>/dev/null || echo "$(date) DAC-STATE: no se pudo chmod 0711 /data/adb (sigue 0700; audioserver sin tránsito)" >> "$LOG"
else
    echo "$(date) DAC-STATE: /data/adb no existe (inesperado en Magisk)" >> "$LOG"
fi
chmod 0711 "$STATE" 2>/dev/null || echo "$(date) DAC-STATE: no se pudo chmod 0711 $STATE" >> "$LOG"
touch "$STATE/asrc_frames.shm" 2>/dev/null && chmod 0666 "$STATE/asrc_frames.shm" 2>/dev/null || echo "$(date) DAC-STATE: no se pudo pre-crear asrc_frames.shm 0666" >> "$LOG"
touch "$STATE/agent_memory.bin" 2>/dev/null && chmod 0666 "$STATE/agent_memory.bin" 2>/dev/null || echo "$(date) DAC-STATE: no se pudo pre-crear agent_memory.bin 0666" >> "$LOG"
[ -f "$STATE/asrc_ratio.shm" ] && chmod 0644 "$STATE/asrc_ratio.shm" 2>/dev/null
# 518 — telemetría viva del ASRC (asrc_telemetry.shm): la crea el asrcd
# (root) 0644 con O_TRUNC en su arranque; se pre-crea aquí para que exista
# con el modo correcto desde el boot (mismo patrón que asrc_frames.shm,
# pero 0644: solo el asrcd la escribe; la app la lee por JNI directo y
# los scripts de salud la leen como shell). touch NO trunca: si el daemon
# ya publicó, el bloque se conserva (magic+CRC lo validan).
touch "$STATE/asrc_telemetry.shm" 2>/dev/null && chmod 0644 "$STATE/asrc_telemetry.shm" 2>/dev/null || echo "$(date) DAC-STATE: no se pudo pre-crear asrc_telemetry.shm 0644" >> "$LOG"

# ═══════════════════════════════════════════════════════════════════════════
# DAEMON ASRC (ivanna_asrcd) — v2.5.397
#
# CAUSA RAIZ del defecto de la 396: este bloque se insertó ANTES del primer
# "exit 0" del script, que está DENTRO del camino "daemon ya activo". O sea:
# el daemon nuevo sólo arrancaba si el daemon VIEJO ya estaba sano; en un
# arranque limpio el script salía antes y ivanna_asrcd NUNCA se ejecutaba.
# Aquí va arriba, antes de cualquier return temprano, y con verificación real
# de proceso (no se asume que setsid funcionó).
# ivanna_daemon (viejo) y ivanna_asrcd (nuevo) son independientes: no comparten
# socket ni estado. El primero sirve el diagnóstico de la app; el segundo es el
# cerebro ASRC.
# ═══════════════════════════════════════════════════════════════════════════
ASRCD_BIN="$MODDIR/system/bin/ivanna_asrcd"
# v2.5.440 — cinturón y tirantes del permiso +x: el binario llegó a la 439
# como -rw-r--r-- (el zip lo guardó sin el bit de ejecución pese al chmod
# 755 de la CI) y el [ -x ] de abajo falló en boot ("ivanna_asrcd AUSENTE").
# service.sh lo repara en cada arranque antes de comprobarlo; el chequeo
# en el empaquetado de la CI (build.yml) también lo exige ahora.
chmod 755 "$ASRCD_BIN" 2>/dev/null
if [ -x "$ASRCD_BIN" ] && [ ! -f "$STATE/pal_asr.off" ]; then
    if pidof ivanna_asrcd >/dev/null 2>&1; then
        echo "$(date) ivanna_asrcd ya estaba corriendo (pid $(pidof ivanna_asrcd | awk '{print $1}'))" >> "$LOG"
        setprop persist.ivanna.asrcd.active 1 2>/dev/null
    else
        # v2.5.440 — setsid -f NO existe en el toybox de este teléfono
        # ("Unknown option 'f'"): el supervisor intentó relanzar el asrcd
        # a las 07:58:35 y falló por esto. Lanzamiento portable con nohup
        # + fondo, mismo patrón que el supervisor de este mismo archivo
        # (probado en vivo: arranca y sobrevive al cierre de la sesión).
        # v2.5.442 — los nombres .bin NO los lee nadie: los defaults
        # compilados son asrc_ratio.shm / asrc_frames.shm
        # (ivanna_asrc_ipc.h kDefaultShm; ivanna_asrc_bridge.cpp
        # g_ratio_path/g_frames_path) y omega_effect.cpp nunca llama
        # configure() — el asrcd escribía .bin que nadie leía y el efecto
        # leía .shm que nadie escribía. Segunda causa independiente del
        # ratio 1.0 y de la ausencia de frames (además del DAC 0700).
        nohup "$ASRCD_BIN" \
            --ratio "$STATE/asrc_ratio.shm" \
            --frames "$STATE/asrc_frames.shm" \
            --kill "$STATE/pal_asr.off" \
            --telemetry "$STATE/asrc_telemetry.shm" \
            --period-ms 20 >> "$STATE/asrcd.log" 2>&1 < /dev/null &
        sleep 1
        if pidof ivanna_asrcd >/dev/null 2>&1; then
            echo "$(date) ivanna_asrcd ARRANCADO pid=$(pidof ivanna_asrcd | awk '{print $1}')" >> "$LOG"
            # FASE 4 (536): pin a los núcleos grandes A78 (cpu6-7), igual
            # que el daemon (ver abajo). Fail-soft: si no hay taskset, se
            # sigue igual y queda registrado en el log.
            # 537 — SINTAXIS TOYBOX: `taskset -pc 6,7` NO existe en el taskset
            # de Android (toybox no tiene -c); en el arranque de la 536 dio
            # "taskset: Unknown option 'c'" y daemon/asrcd quedaron en 0-7.
            # La forma toybox es `taskset -p <máscara-hex> <pid>` (c0 = 6-7).
            if command -v taskset >/dev/null 2>&1; then
                taskset -p c0 "$(pidof ivanna_asrcd | awk '{print $1}')" >> "$LOG" 2>&1 || true
            fi
            setprop persist.ivanna.asrcd.active 1 2>/dev/null
        else
            # fail-soft: el modulo arranca, el audio queda intacto (ratio 1.0)
            echo "$(date) ivanna_asrcd NO arranco -> fail-closed, ratio 1.0, audio intacto" >> "$LOG"
            setprop persist.ivanna.asrcd.active 0 2>/dev/null
        fi
    fi
else
    if [ ! -x "$ASRCD_BIN" ]; then
        echo "$(date) ivanna_asrcd AUSENTE (build aarch64 pendiente de CI) -> ASRC inactivo, el resto arranca igual" >> "$LOG"
    else
        echo "$(date) pal_asr.off presente -> ivanna_asrcd no arranca (kill switch)" >> "$LOG"
    fi
    setprop persist.ivanna.asrcd.active 0 2>/dev/null
fi

# Supervision continua: un solo supervisor vivo (verificado por cmdline, no solo por PID).
if [ -z "$IVANNA_SUPERVISED" ] && [ -f "$MODDIR/supervisor.sh" ]; then
    SUP_OLD=$(cat "$STATE/supervisor.pid" 2>/dev/null)
    case "$SUP_OLD" in ''|*[!0-9]*) SUP_OLD="" ;; esac
    if [ -z "$SUP_OLD" ] || ! grep -aq supervisor.sh "/proc/$SUP_OLD/cmdline" 2>/dev/null; then
        chmod 755 "$MODDIR/supervisor.sh" 2>/dev/null
        nohup sh "$MODDIR/supervisor.sh" >/dev/null 2>&1 &
    fi
fi

# ═══════════════════════════════════════════════════════════════════════════════
# v2.5.394 — ÁRBITRO DE RUTAS A/B + DESCUBRIMIENTO DE SESSION ID (Ruta B)
#
# Se lanza AL PRINCIPIO y desacoplado del daemon a propósito: el diagnóstico de
# Ruta B tiene que existir aunque el daemon tarde en levantar o falle, porque el
# síntoma original era justamente "no hay rastro en los logs".
#
# Instancia única verificada por cmdline (no solo por PID), igual que el
# supervisor: si quedó una instancia colgada de un arranque anterior, se mata.
RUTAB="$MODDIR/core/rutab_link.sh"
if [ -f "$RUTAB" ]; then
    chmod 755 "$RUTAB" 2>/dev/null
    RB_OLD=$(cat "$STATE/rutab.pid" 2>/dev/null)
    case "$RB_OLD" in ''|*[!0-9]*) RB_OLD="" ;; esac
    if [ -n "$RB_OLD" ] && grep -aq rutab_link.sh "/proc/$RB_OLD/cmdline" 2>/dev/null; then
        echo "$(date) RUTAB: árbitro ya vivo (pid $RB_OLD)" >> "$LOG"
    else
        if [ -n "$RB_OLD" ]; then
            # P3-1 (2026-12-10): peligro PID reutilizado: el cmdline NO es
            # rutab_link.sh, así que este PID puede ser otro proceso del
            # sistema. NO se mata: se registra y se arranca la instancia
            # nueva (rutab tiene su propio guard de instancia única).
            echo "$(date) RUTAB: pid $RB_OLD ya no es rutab_link.sh (reutilizado) - NO se mata; relanzando" >> "$LOG"
        fi
        nohup sh "$RUTAB" daemon >/dev/null 2>&1 &
        echo "$(date) RUTAB: árbitro lanzado (session discovery 3 s, arbitraje A/B con histéresis, clamp de ejes)" >> "$LOG"
    fi
else
    echo "$(date) RUTAB: core/rutab_link.sh ausente — sin árbitro de rutas (Ruta B sin diagnóstico)" >> "$LOG"
fi

# FIX (omega_shm, causa raiz MLS): la app (untrusted_app:s0:cXXX,...) leia
# /data/adb/ivanna_omega/omega_shm pero su write()/mmap(PROT_WRITE) era
# denegado en bucle (>100 denials en 10 s, ver logcat "denied { write }
# ... omega_shm"). Las reglas "allow untrusted_app adb_data_file file write"
# no bastaban: aplicadas en vivo con rc=0 los denials seguian, porque el bloqueo
# es una restriccion MLS (categorias distintas entre app y archivo s0), que es
# independiente de las reglas allow. Verificado en Moto G85 (Android 15,
# Magisk 30.7): marcar el tipo como mlstrustedobject llevo los denials a 0.
#
# CAMBIO (auditoria linea 3, 2026-11-10): el bypass MLS ya NO se aplica a
# adb_data_file entero (eso eximia de MLS a TODO /data/adb/, de todos los
# modulos). Ahora el bypass vive solo en el tipo dedicado ivanna_data_file
# (sepolicy.rule seccion 0) y service.sh reetiqueta /data/adb/ivanna_omega
# y /data/vendor/ivanna_audio a ese tipo justo despues de aplicar la
# policy (bloque SELINUX-RELABEL, mas abajo). Los archivos nuevos heredan
# el tipo del directorio padre, asi que omega_shm y el snapshot nacen ya
# como ivanna_data_file. Si el reetiquetado falla, queda registrado en
# daemon.log (SELINUX-BOOT) y el control por socket sigue funcionando;
# NO se reanade el typeattribute amplio como fallback silencioso.
# (Antes aqui: magiskpolicy --live "typeattribute adb_data_file mlstrustedobject" — eliminado.)

# FIX (Ruta B, Moto G85 2026-11-09): Magisk 31.1 NO carga sepolicy.rule en boot,
# así que las reglas live de customize.sh no sobreviven al reinicio. Sin ellas,
# audioserver no puede leer el snapshot del demonio
# (/data/adb/ivanna_omega/omega_control_snapshot) y el efecto queda sin control
# aunque el daemon responda. Se reaplica la policy COMPLETA en vivo en cada
# arranque, con el mismo fallback línea por línea de customize.sh
# (magiskpolicy --live --apply aborta al primer tipo inexistente en esta
# versión de Android y no aplicaría ninguna regla).
# v2.5.386 — A PRUEBA DE BRICK: magiskpolicy sin timeout podía colgar el
# arranque si el binario se quedaba esperando (nunca se vio, pero service.sh
# corre en boot y NO puede permitirse un cuelgue). run_bounded ejecuta con
# `timeout 15` cuando el applet existe (toybox) y directo cuando no; el
# bucle línea por línea además está topado a 200 reglas.
run_bounded() {
    if command -v timeout >/dev/null 2>&1; then
        timeout 15 "$@" 2>/dev/null
    else
        "$@" 2>/dev/null
    fi
}
if command -v magiskpolicy >/dev/null 2>&1 && [ -f "$MODDIR/sepolicy.rule" ]; then
    if run_bounded magiskpolicy --live --apply "$MODDIR/sepolicy.rule"; then
        echo "$(date) SELINUX-BOOT: sepolicy.rule aplicada (--apply)" >> "$LOG"
    else
        SE_OK=0; SE_FAIL=0; SE_N=0
        while IFS= read -r RULE; do
            SE_N=$((SE_N+1)); [ "$SE_N" -gt 200 ] && break
            case "$RULE" in ''|'#'*) continue ;; esac
            if run_bounded magiskpolicy --live "$RULE"; then SE_OK=$((SE_OK+1)); else SE_FAIL=$((SE_FAIL+1)); fi
        done < "$MODDIR/sepolicy.rule"
        echo "$(date) SELINUX-BOOT: sepolicy.rule línea por línea: $SE_OK aplicadas, $SE_FAIL omitidas (tipos ausentes en esta versión)" >> "$LOG"
    fi
else
    echo "$(date) SELINUX-BOOT: magiskpolicy o sepolicy.rule no disponible — policy no reaplicada en boot" >> "$LOG"
fi

# SELINUX-RELABEL (auditoria linea 3, 2026-11-10): alcance minimo del
# bypass MLS. Solo /data/adb/ivanna_omega (estado, SHM, snapshot) y
# /data/vendor/ivanna_audio (canal ASRC, via asrc_link.sh) se etiquetan
# como ivanna_data_file, el unico tipo mlstrustedobject. Debe correr
# DESPUES de aplicar sepolicy.rule (el tipo tiene que existir en la
# policy viva antes de chcon) y ANTES de levantar el daemon (los
# archivos que el daemon crea heredan el tipo del directorio padre).
# Verificacion: ls -Zd debe mostrar ivanna_data_file. Si falla, se
# registra y se sigue: el socket de control funciona igual; solo la
# escritura del SHM por la app puede volver a dar denials MLS.
if command -v chcon >/dev/null 2>&1; then
    IVANNA_CTX="u:object_r:ivanna_data_file:s0"
    chcon -R "$IVANNA_CTX" "$STATE" 2>/dev/null
    if ls -Zd "$STATE" 2>/dev/null | grep -q ivanna_data_file; then
        echo "$(date) SELINUX-BOOT: reetiquetado ivanna_data_file OK ($STATE)" >> "$LOG"
    else
        echo "$(date) SELINUX-BOOT: FALLO reetiquetado ivanna_data_file ($STATE sigue sin ese tipo; revisar sepolicy.rule seccion 0 y magiskpolicy --live 'type ivanna_data_file')" >> "$LOG"
    fi
else
    echo "$(date) SELINUX-BOOT: chcon no disponible — sin reetiquetado ivanna_data_file" >> "$LOG"
fi

# Load the decision engine if present; keep boot compatible with older packages.
# 537 — FAIL-SOFT: antes un core corrupto/ausente mataba service.sh aquí
# (exit 1) y el daemon NUNCA arrancaba, aunque el audio y el daemon estuvieran
# sanos. Ahora solo se registra y se sigue: el gate de abajo ya contempla el
# motor ausente (gate legacy) y el revive cubre el resto.
CORE="$MODDIR/core/ivanna_autonomous_core.sh"
if [ -f "$CORE" ]; then
    . "$CORE" || echo "$(date) ERROR: no se pudo cargar el motor autónomo — se sigue con gate legacy" >> "$LOG"
fi

# SAFMUS: map whole-device resource conditions before starting the shared daemon.
# The probe is read-only; it publishes a bounded budget for later consumers.
SAFMUS_AUDIO_AUDIT="$MODDIR/core/safmus_audio_effect_audit.sh"
if [ -f "$SAFMUS_AUDIO_AUDIT" ]; then
    chmod 755 "$SAFMUS_AUDIO_AUDIT" 2>/dev/null
    "$SAFMUS_AUDIO_AUDIT" >> "$LOG" 2>&1
fi

SAFMUS_ENV="$MODDIR/core/safmus_environment_optimizer.sh"
if [ -x "$SAFMUS_ENV" ]; then
    "$SAFMUS_ENV" >> "$LOG" 2>&1
elif [ -f "$SAFMUS_ENV" ]; then
    chmod 755 "$SAFMUS_ENV" 2>/dev/null
    "$SAFMUS_ENV" >> "$LOG" 2>&1
fi

# Rotación de log: daemon.log crecía sin límite en /data (>1 MiB → .old).
if [ -f "$LOG" ]; then
    LOG_SZ=$(wc -c < "$LOG" 2>/dev/null || echo 0)
    case "$LOG_SZ" in ''|*[!0-9]*) LOG_SZ=0 ;; esac
    if [ "$LOG_SZ" -gt 1048576 ]; then
        mv -f "$LOG" "$LOG.old" 2>/dev/null
    fi
fi

chmod 755 "$DAEMON" 2>/dev/null
chmod 755 "$MODDIR/system/bin/ivanna_client" 2>/dev/null
chmod 755 "$MODDIR/service.sh" 2>/dev/null

if pidof ivanna_daemon >/dev/null 2>&1; then
    # FIX (síntoma exacto reportado: panel muestra DAEMON=CORRIENDO en verde
    # y SOCKET=DESCONECTADO en rojo al mismo tiempo): pidof solo confirma que
    # existe un proceso con ese nombre, NUNCA que esté sirviendo el socket de
    # verdad. Si un arranque anterior dejó el proceso colgado ANTES de
    # llegar a bind() (o atorado en su propio loop de reintento — ver
    # ivanna_daemon.cpp, 12 intentos de 500ms), este script se rendía aquí
    # con "ya estaba activo" y jamás volvía a intentar nada — el usuario
    # quedaba atorado hasta un reinicio completo del dispositivo, sin que
    # nada en el módulo lo detectara ni corrigiera solo.
    # Mismo comando exacto que ya usa la app (MagiskBridge.kt) para decidir
    # SOCKET=CONECTADO/DESCONECTADO, para no divergir de lo que el usuario ve.
    if grep -aq omega_daemon_socket /proc/net/unix 2>/dev/null; then
        echo "$(date) daemon ya estaba activo y el socket ya está bindeado" >> "$LOG"
        # Existing healthy instance satisfies the same runtime-health contract.
        touch /data/adb/ivanna_omega_last_boot_ok 2>/dev/null
        exit 0
    fi
    echo "$(date) proceso ivanna_daemon encontrado pero SIN socket en /proc/net/unix — instancia colgada de un arranque anterior, matando y relanzando" >> "$LOG"
    for p in $(pidof ivanna_daemon); do kill -9 "$p" 2>/dev/null; done
    sleep 1
fi

# Anti-bootloop: Si el módulo está en safe_mode, no iniciar daemon
if [ -f "$MODDIR/.safe_mode" ]; then
    echo "$(date) SAFE_MODE activo — abortando arranque de ivanna_daemon" >> "$LOG"
    setprop persist.ivanna.daemon_active 0 2>/dev/null
    exit 0
fi

# Gate the launch through the autonomous decision engine when available.
# The module safe-mode flag above remains the authoritative emergency veto.
if command -v decision_evaluate >/dev/null 2>&1; then
    decision_evaluate "DAEMON_RUNTIME"
    DECISION_RC=$?
    if [ "$DECISION_RC" -ne 0 ]; then
        echo "$(date) DECISION VETO: DAEMON_RUNTIME rc=$DECISION_RC state=$(get_state)" >> "$LOG"
        setprop persist.ivanna.daemon_active 0 2>/dev/null
        exit 0
    fi
else
    echo "$(date) WARN: motor de decisiones ausente; se conserva gate legacy" >> "$LOG"
fi

# Detección de bucles de choque continuos
# 537 — AUTO-REVIVE (orden de Esse 2026-12-08 16:13 CST): antes, 5 caídas
# seguidas dejaban el módulo muerto en .safe_mode PARA SIEMPRE (hasta que
# alguien lo quitara a mano). Ahora se intenta PRIMERO volver al módulo bueno
# que vive dentro del teléfono (core/ivanna_revive.sh) y reiniciar una vez;
# solo si no hay respaldo bueno, si es la misma versión o si esta versión ya
# se revivió una vez, se cae al .safe_mode de siempre (y se sale limpio con
# exit 0: el script terminó, no hay nada más que hacer en este arranque).
CRASH_COUNT_FILE="$STATE/daemon_crash_streak"
CRASHES=$(cat "$CRASH_COUNT_FILE" 2>/dev/null || echo 0)
# Contador corrupto/no numérico: tratar como 0 (evita "integer expression expected").
case "$CRASHES" in ''|*[!0-9]*) CRASHES=0 ;; esac
if [ "$CRASHES" -ge 5 ]; then
    MODULE_VER=$(grep '^version=' "$MODDIR/module.prop" 2>/dev/null | cut -d= -f2)
    MODULE_VER="${MODULE_VER:-desconocida}"
    if [ -f "$MODDIR/core/ivanna_revive.sh" ]; then
        . "$MODDIR/core/ivanna_revive.sh"
        if ivanna_try_rollback "$MODDIR" "$MODULE_VER" "daemon_crash_streak=$CRASHES"; then
            echo "$(date) REVIVE: modulo bueno restaurado sobre $MODULE_VER; reiniciando para revivir" >> "$LOG"
            sync 2>/dev/null
            reboot 2>/dev/null || setprop sys.powerctl reboot 2>/dev/null
            exit 0
        fi
    else
        echo "$(date) REVIVE: core/ivanna_revive.sh ausente — sin rollback posible" >> "$LOG"
    fi
    echo "$(date) FATAL: 5 caídas consecutivas de ivanna_daemon y sin rollback posible. Activando .safe_mode" >> "$LOG"
    touch "$MODDIR/.safe_mode"
    setprop persist.ivanna.daemon_active 0 2>/dev/null
    exit 0
fi

rm -f "$STATE/daemon.pid"
# FIX (socket nunca conectaba, confirmado en dispositivo real por el usuario):
# un daemon anterior muerto sin cleanup podía dejar omega_shm corrupto o con
# tamaño viejo. El siguiente arranque de service.sh nunca lo limpiaba, así
# que el daemon nuevo podía fallar al recrear/mapear la SHM esperada por la
# app. Verificado por eliminación contra el resto de su secuencia manual:
# chmod 755 y "rm daemon.pid" ya los hacía este script; --socket explícito
# es idéntico al default (DEFAULT_SOCKET_PATH="@omega_daemon_socket" en
# ivanna_daemon.cpp) — ninguna de esas tres cambiaba nada. Esta línea sí.
rm -f "$STATE/omega_shm"

echo "$(date) iniciando ivanna_daemon" >> "$LOG"

# Canal de estado ASRC / reloj HAL (/data/vendor/ivanna_audio). Sin este
# directorio el daemon no puede publicar asrc_state ni abrir clock_snapshot.v2
# (ENOENT) y el panel ASRC queda vacio. Ver asrc_link.sh para la causa raiz.
ASRC_LINK="$MODDIR/asrc_link.sh"
if [ -f "$ASRC_LINK" ]; then
    . "$ASRC_LINK"
    if ivanna_asrc_link_prepare; then
        echo "$(date) ASRC-LINK: $CLOCK_DIR listo" >> "$LOG"
    else
        echo "$(date) ASRC-LINK: FALLO creando $CLOCK_DIR" >> "$LOG"
    fi
fi

# Verificación ASRC v5 en arranque (SOLO LECTURA: ivanna_asrc_preload_status
# lee /proc/<pid>/maps y /proc/<pid>/environ del HAL y el directorio del
# canal; no cambia el entorno de ningún proceso, no reinicia el HAL ni
# escribe archivos — lo prohíben tests/test_preload_link.py). El HAL
# arranca antes que este script, así que si el overlay.d inyectó la .so
# ya debe verse mapeada. Un veredicto distinto de LOADED solo se registra
# como WARNING: el audio y el arranque del daemon no dependen de este
# chequeo, y el kill switch (pal_asrc.off) es bypass intencional, no fallo.
if command -v ivanna_asrc_preload_status >/dev/null 2>&1; then
    ASRC_CHECK=$(ivanna_asrc_preload_status 2>&1)
    echo "$ASRC_CHECK" >> "$LOG"
    case "$ASRC_CHECK" in
        *asrc_verdict=LOADED*)
            echo "$(date) ASRC-CHECK: write-stage v5 mapeado en el HAL" >> "$LOG" ;;
        *)
            echo "$(date) ASRC-CHECK: WARNING write-stage v5 no confirmado en el HAL (ver líneas ASRC arriba; el audio sigue sin depender de esto)" >> "$LOG" ;;
    esac
fi

# Control autenticado solo por socket UNIX abstracto. El daemon rechaza TCP
# deliberadamente; no pasar un flag de fallback que la app no debe usar.
#
# El daemon es el plano de control (sockets/SHM/watchdog/sondeo de reloj),
# no el callback que procesa PCM. CORRECCIÓN FASE 4 (536): el flag
# --realtime que se pasaba aquí era MUERTO — ivanna_daemon.cpp es
# `int main()` sin argumentos y no existe ninguna opción "realtime" ni
# ninguna llamada a sched_* en el daemon; el comentario anterior que
# decía que el daemon "fuerza SCHED_OTHER" no se verificaba en código.
# El flag se retira y el comentario se corrige. La prioridad RT extrema
# se reserva a un hilo de audio dedicado y medido.
"$DAEMON" >> "$LOG" 2>&1 &

PID=$!
echo "$PID" > "$STATE/daemon.pid"

# FASE 4 (536): aislamiento de núcleos en runtime — el daemon (plano de
# control, no el camino de PCM) se fija a los núcleos grandes A78 (cpu6-7)
# para que no compita con el táctil ni con los servicios en los A55. Sin
# SCHED_FIFO: hace I/O y la prioridad RT se reserva a los hilos de audio
# medidos. Fail-soft: si no hay taskset, se sigue igual.
# 537 — SINTAXIS TOYBOX: `taskset -pc 6,7` NO existe en Android (ver el
# asrcd arriba); `taskset -p c0` es la forma toybox (c0 = cpu6-7).
if command -v taskset >/dev/null 2>&1; then
    taskset -p c0 "$PID" >> "$LOG" 2>&1 || true
fi

# El daemon crea los archivos con 0660 root:root; se abre lectura a la app
# cuando aparecen. Segundo plano, termina solo.
if command -v ivanna_asrc_link_watch >/dev/null 2>&1; then
    ( n=$(ivanna_asrc_link_watch); echo "$(date) ASRC-LINK: $n archivo(s) del canal con permisos de lectura" >> "$LOG" ) >/dev/null 2>&1 &
fi

# Confirm both process survival and the actual abstract socket, not PID alone.
SOCKET_READY=0
i=0
while [ "$i" -lt 20 ]; do
    if ! kill -0 "$PID" 2>/dev/null; then
        break
    fi
    if grep -aq omega_daemon_socket /proc/net/unix 2>/dev/null; then
        SOCKET_READY=1
        break
    fi
    i=$((i + 1))
    sleep 0.5 2>/dev/null || sleep 1
done

if kill -0 "$PID" 2>/dev/null && [ "$SOCKET_READY" -eq 1 ]; then
    echo "$(date) daemon listo PID=$PID socket=@omega_daemon_socket" >> "$LOG"
    # Relabel Ruta B (0038, v2.5.461; 0043: rutas nuevas en /data/adb/ivanna_omega):
    # el beacon, el bus local y la evidencia los crea el daemon en arranque con el
    # tipo heredado del directorio (ivanna_data_file, lo etiqueta el bloque
    # SELINUX-RELABEL); audioserver no puede escribirlos (EACCES) hasta que
    # queden como ivanna_data_file (sepolicy.rule ya lo permite). El daemon
    # también lo hace (precreateAndRelabelLocalFile); esto es cinturón +
    # tirantes en boot, cuando el socket ya está listo y los archivos
    # existen. No fatal si falla: el doctor lo repara en vivo vía root.
    # 0043: en /data/local/tmp el kernel veía estos archivos como `unlabeled`
    # pese al chcon (beacon 72 B en ceros, G85 v2.5.462); por eso se mudaron.
    if command -v chcon >/dev/null 2>&1; then
        IVANNA_CTX="${IVANNA_CTX:-u:object_r:ivanna_data_file:s0}"
        for _f in "$STATE/omega_effect_beacon" "$STATE/omega_effect_ctrl_local" "$STATE/omega_effect_evidence"; do
            if [ -e "$_f" ]; then
                chcon "$IVANNA_CTX" "$_f" 2>/dev/null
                if ls -Z "$_f" 2>/dev/null | grep -q ivanna_data_file; then
                    echo "$(date) SELINUX-BOOT: relabel Ruta B OK ($_f)" >> "$LOG"
                else
                    echo "$(date) SELINUX-BOOT: FALLO relabel Ruta B ($_f sigue sin ivanna_data_file)" >> "$LOG"
                fi
            fi
        done
        # H6 (auditoría 39): el snapshot lleva su propio tipo
        # (ivanna_snapshot_file, solo lectura para app/audioserver). El
        # daemon también lo re-etiqueta tras su primer openWriter()
        # (relabelFile): este bloque es cinturón + tirantes en boot,
        # cuando el fichero ya existe. Si aún no existe (el daemon lo crea
        # en su primera iteración del bucle), el re-etiquetado del daemon
        # lo cubre. No fatal si falla: el doctor lo repara en vivo vía root.
        if [ -e "$STATE/omega_control_snapshot" ]; then
            chcon "u:object_r:ivanna_snapshot_file:s0" "$STATE/omega_control_snapshot" 2>/dev/null
            if ls -Z "$STATE/omega_control_snapshot" 2>/dev/null | grep -q ivanna_snapshot_file; then
                echo "$(date) SELINUX-BOOT: relabel snapshot OK ($STATE/omega_control_snapshot)" >> "$LOG"
            else
                echo "$(date) SELINUX-BOOT: FALLO relabel snapshot ($STATE/omega_control_snapshot sigue sin ivanna_snapshot_file)" >> "$LOG"
            fi
        fi
        # BUG 519 (verificado en vivo 2026-12-03): el snapshot y la llave
        # HMAC nacían 0640 root:audioserver y el servicio de audio
        # (hal_audio_default, grupo audio 1005 — NO grupo audioserver)
        # recibía EACCES en openReader(). El daemon ya los crea/repara
        # como 0640 root:audio en openWriter()/generateHmacKey(), pero
        # este bloque cubre los ficheros que ya existen de la 519 (o de
        # un hot fix 0644) ANTES de que el daemon arranque: cinturón +
        # tirantes en cada boot, igual que el chcon de arriba. No fatal
        # si falla: el daemon lo repara en su primer openWriter().
        for _f in "$STATE/omega_control_snapshot" "$STATE/snapshot_hmac.key"; do
            if [ -e "$_f" ]; then
                chgrp audio "$_f" 2>/dev/null
                chmod 0640 "$_f" 2>/dev/null
                echo "$(date) DAC-519: permisos snapshot/llave reparados ($_f: $(ls -l "$_f" 2>/dev/null | awk '{print $1, $3, $4}'))" >> "$LOG"
            fi
        done
    fi
    # 0043: los archivos legacy de /data/local/tmp ya no los lee nadie (el
    # kernel los veía como unlabeled pese a chcon); se eliminan solo si los
    # nuevos existen, para no dejar un beacon en ceros que confunda el
    # diagnóstico en el próximo arranque.
    if [ -e "$STATE/omega_effect_beacon" ] && [ -e "$STATE/omega_effect_ctrl_local" ]; then
        rm -f /data/local/tmp/omega_effect_beacon /data/local/tmp/omega_effect_ctrl_local /data/local/tmp/omega_effect_evidence 2>/dev/null
        echo "$(date) SELINUX-BOOT: legacy Ruta B en /data/local/tmp eliminado" >> "$LOG"
    fi
    setprop persist.ivanna.daemon_active 1 2>/dev/null
    command -v set_state >/dev/null 2>&1 && set_state "OPTIMAL"
    echo "0" > "$CRASH_COUNT_FILE"
    # Health marker consumed by post-fs-data on the next boot. It certifies
    # only that the IVANNA daemon survived and its control socket was observed;
    # it is not a claim that Android completed every boot phase.
    touch /data/adb/ivanna_omega_last_boot_ok 2>/dev/null
    CLIENT="$MODDIR/system/bin/ivanna_client"
    if [ -x "$CLIENT" ]; then
        if [ -f "$STATE/supreme_axes.cfg" ]; then
            "$CLIENT" "$(cat "$STATE/supreme_axes.cfg")" >> "$LOG" 2>&1
            echo "$(date) 5 Ejes Supremos restaurados desde supreme_axes.cfg" >> "$LOG"
        else
            "$CLIENT" "SET_SUPREME_PRESET:supreme" >> "$LOG" 2>&1
            echo "$(date) 5 Ejes Supremos inicializados con preset supreme" >> "$LOG"
        fi
    fi
else
    if kill -0 "$PID" 2>/dev/null; then
        echo "$(date) ERROR daemon vivo pero socket no listo tras 10 s" >> "$LOG"
        command -v set_state >/dev/null 2>&1 && set_state "DEGRADED"
    else
        echo "$(date) ERROR daemon murió antes de quedar listo" >> "$LOG"
        command -v set_state >/dev/null 2>&1 && set_state "DEGRADED"
    fi
    setprop persist.ivanna.daemon_active 0 2>/dev/null
    echo $((CRASHES + 1)) > "$CRASH_COUNT_FILE"
fi


# ═══════════════════════════════════════════════════════════════════════════
# FASE 4 (537) — AFINIDAD DE AUDIO EN ARRANQUE + VIGILANTE DE HILOS
# En caliente (2026-12-08) se movieron a c0 (cpu6-7) las IRQ de audio movibles
# (dwc3 = USB, el camino al Genezi; swr_master_irq = SoundWire). Las demás
# (glink-native-adsp, wcd937x, swr_wake_irq) NO se pueden mover: el kernel
# rechaza la escritura y se dejan como están, sin forzar. Aquí se reaplica lo
# movible en cada arranque, descubierto POR NOMBRE en /proc/interrupts (los
# números de IRQ cambian entre arranques y con el kernel de A16; el nombre no).
# Fail-soft: si no se puede escribir, queda registrado y se sigue.
for _irq in $(awk '$NF=="dwc3" || $NF=="swr_master_irq" {print $1}' /proc/interrupts 2>/dev/null | tr -d ':'); do
    case "$_irq" in ''|*[!0-9]*) continue ;; esac
    if echo c0 > "/proc/irq/$_irq/smp_affinity" 2>/dev/null; then
        echo "$(date) FASE4-IRQ: irq $_irq -> c0 (efectiva $(cat /proc/irq/$_irq/effective_affinity 2>/dev/null || echo '?'))" >> "$LOG"
    else
        echo "$(date) FASE4-IRQ: irq $_irq NO se pudo mover (kernel la rechaza; se deja)" >> "$LOG"
    fi
done
unset _irq

# Los hilos FastMixer/AudioOut_* de audioserver nacen cuando suena audio (no
# existen en un arranque en frío), así que un vigilante en fondo los pinea
# cuando aparecen. Solo esos dos nombres (nunca AudioIn, binder, ni los
# hilos "effect" del HAL, que viven en otro proceso). LÍMITE DEL CPUSET
# (medido 2026-12-08): audioserver vive en /foreground (0-6), así que el pin
# efectivo es cpu6 (máscara 0x40), NO 6-7; el cpuset NO se toca aquí (decisión
# de Esse pendiente). Se comprueba la afinidad real antes de pinear (así los
# TID reutilizados se vuelven a pinear y no hace falta lista), y los fallos se
# registran una sola vez por TID para no inundar el log.
if command -v taskset >/dev/null 2>&1; then
    (
        _failed=""
        while :; do
            # P3-2 (2026-12-10): salir si el módulo se desactiva o se
            # quita (hoy el vigilante sobrevive al módulo).
            if [ -f "$MODDIR/disable" ] || [ -f "$MODDIR/remove" ] || [ -f "$MODDIR/.safe_mode" ]; then
                exit 0
            fi
            # Acotar la lista de fallidos: los TIDs se reutilizan; un TID
            # viejo que falló no debe bloquear para siempre el reintento de
            # un hilo nuevo con ese mismo número. (_failed es una cadena
            # separada por espacios, no un array: se cuenta por palabras.)
            set -- $_failed
            if [ "$#" -gt 32 ]; then
                _failed=""
            fi
            _as=$(pidof audioserver 2>/dev/null | awk '{print $1}')
            if [ -n "$_as" ] && [ -d "/proc/$_as/task" ]; then
                for _t in /proc/$_as/task/*; do
                    _tid=${_t##*/}
                    _comm=$(cat "$_t/comm" 2>/dev/null)
                    case "$_comm" in
                        FastMixer|AudioOut_*)
                            _aff=$(grep Cpus_allowed_list "/proc/$_tid/status" 2>/dev/null | awk '{print $2}')
                            if [ "$_aff" != "6" ] && [ "$_aff" != "6-7" ]; then
                                case " $_failed " in
                                    *" $_tid "*) ;;
                                    *)
                                        if taskset -p c0 "$_tid" >/dev/null 2>&1; then
                                            echo "$(date) FASE4-PIN: $_comm ($_tid) -> c0 (efectivo $(grep Cpus_allowed_list /proc/$_tid/status 2>/dev/null | awk '{print $2}'))" >> "$LOG"
                                        else
                                            _failed="$_failed $_tid"
                                            echo "$(date) FASE4-PIN: $_comm ($_tid) NO se pudo pinear (se deja; no se reintenta)" >> "$LOG"
                                        fi
                                        ;;
                                esac
                            fi
                            ;;
                    esac
                done
            fi
            sleep 15 2>/dev/null || sleep 15
        done
    ) >/dev/null 2>&1 &
fi

# 537 — AUTO-REVIVE: copia de revive.sh + helper en $STATE, para que el camino
# de rescate (agente de firmware) y Esse los tengan a mano aunque el directorio
# del módulo esté dañado. Se refresca en cada arranque (la copia de $STATE es
# la de reserva; la del módulo es la fuente). Solo si existen y no están vacíos.
if [ -s "$MODDIR/revive.sh" ]; then
    cp -f "$MODDIR/revive.sh" "$STATE/revive.sh" 2>/dev/null
    chmod 755 "$STATE/revive.sh" 2>/dev/null
fi
if [ -s "$MODDIR/core/ivanna_revive.sh" ]; then
    cp -f "$MODDIR/core/ivanna_revive.sh" "$STATE/ivanna_revive.sh" 2>/dev/null
fi
