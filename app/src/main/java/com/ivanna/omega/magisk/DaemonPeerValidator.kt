/*
 * © 2026 Luis Uriel Pimentel Pérez — IVANNA N-P-E
 * DaemonPeerValidator.kt — H3 (auditoría 512): el cliente valida el peer
 * del socket abstracto con SO_PEERCRED (UID 0 + PID válido) ANTES de
 * aceptar HELLO o enviar comandos. El daemon ya valida al peer del lado
 * servidor (daemon_command_responder.h, isAuthorizedControlPeer); el lado
 * app no tenía equivalente: cualquier app con INTERNET podía bindear
 * "@omega_daemon_socket" y suplantar al daemon (el abstract namespace no
 * tiene control de acceso por nombre).
 *
 * Kotlin puro, sin C++: android.system.Os.getsockoptUcred(fd, SOL_SOCKET,
 * SO_PEERCRED) es API pública desde API 21 (precedente en el repo:
 * ShmManager.kt usa android.system.Os.fstat). Fail-closed: credenciales
 * no legibles = peer inválido, no se envía nada.
 */
package com.ivanna.omega.magisk

import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import android.system.StructUcred
import android.util.Log
import java.io.FileDescriptor

/** Credenciales del peer leídas con SO_PEERCRED. */
data class PeerCreds(val pid: Int, val uid: Int, val gid: Int)

/** Resultado de la validación del peer. */
sealed class PeerValidation {
    data class Valid(val pid: Int, val uid: Int) : PeerValidation()
    data class Invalid(val reason: String) : PeerValidation()
}

object DaemonPeerValidator {
    private const val TAG = "DaemonPeerValidator"

    /** El daemon ivanna_daemon corre como root (service.sh, UID 0). */
    const val EXPECTED_DAEMON_UID: Int = 0

    /**
     * Decisión pura sobre credenciales ya leídas. Válido solo si el peer
     * es UID 0 con PID positivo. null = no se pudieron leer: fail-closed.
     */
    fun validateCreds(creds: PeerCreds?): PeerValidation {
        if (creds == null) {
            return PeerValidation.Invalid("credenciales del peer no legibles (SO_PEERCRED falló)")
        }
        if (creds.uid != EXPECTED_DAEMON_UID) {
            return PeerValidation.Invalid(
                "peer UID ${creds.uid} != daemon UID $EXPECTED_DAEMON_UID (suplantación del socket abstracto)"
            )
        }
        if (creds.pid <= 0) {
            return PeerValidation.Invalid("peer PID inválido: ${creds.pid}")
        }
        return PeerValidation.Valid(pid = creds.pid, uid = creds.uid)
    }

    /**
     * Lee las credenciales del peer de un socket conectado. null si el fd
     * no es un socket válido o Os no está disponible (host de pruebas).
     * Nunca lanza.
     */
    fun readPeerCreds(fd: FileDescriptor): PeerCreds? {
        return try {
            val ucred: StructUcred = Os.getsockoptUcred(fd, OsConstants.SOL_SOCKET, OsConstants.SO_PEERCRED)
            PeerCreds(pid = ucred.pid, uid = ucred.uid, gid = ucred.gid)
        } catch (e: ErrnoException) {
            Log.w(TAG, "getsockoptUcred falló: ${e.message}")
            null
        } catch (_: Throwable) {
            // Stub de unit test en host (Os no disponible) u otro fallo:
            // sin credenciales no hay validación posible (fail-closed arriba).
            null
        }
    }

    /**
     * Valida el peer de un fd. El lector es inyectable para tests
     * (el lector real es [readPeerCreds]). Un lector que lanza o que
     * devuelve null es Invalid, sin propagar (fail-closed).
     */
    fun validatePeer(
        fd: FileDescriptor,
        reader: (FileDescriptor) -> PeerCreds? = ::readPeerCreds
    ): PeerValidation {
        val creds = try {
            reader(fd)
        } catch (e: Throwable) {
            Log.w(TAG, "lector de credenciales del peer falló: ${e.message}")
            null
        }
        return validateCreds(creds)
    }
}
