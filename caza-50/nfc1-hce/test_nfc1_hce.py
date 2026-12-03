#!/usr/bin/env python3
"""Pruebas del harness HCE solo lectura NFC-1.
Corre: python3 test_nfc1_hce.py
No toca hardware ni el telefono."""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HARNESS = os.path.join(HERE, "nfc1_hce_harness.py")
sys.path.insert(0, HERE)
import nfc1_hce_harness as h

FAILURES = []


def check(name, cond, extra=""):
    print("%s %s %s" % ("OK  " if cond else "FAIL", name, extra))
    if not cond:
        FAILURES.append(name)


def run_cli(*args):
    r = subprocess.run([sys.executable, HARNESS, *args],
                       capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr


def main():
    variants = h.load_frames()
    check("13 variantes cargadas", len(variants) == 13)

    # 1. Decodificacion coincide con el veredicto R6 (tabla 3.2).
    for vid in h.ORDER:
        d = h.decode_ntf(variants[vid])
        exp = h.EXPECTED[vid]
        ok = (d["verdict"] == exp[0]
              and d.get("activation_params_len") == exp[1]
              and d.get("len_byte") == exp[2]
              and d.get("copy") == exp[3]
              and d.get("remain") == exp[4]
              and d.get("oob") == exp[5])
        if vid == "V10":
            ok = d["verdict"] == "skipped" and \
                d.get("activation_params_len") == 0
        check("veredicto %s" % vid, ok,
              "(%s aplen=%s len=%s oob=%s)" % (d["verdict"],
               d.get("activation_params_len"), d.get("len_byte"),
               d.get("oob")))

    # 2. Regla formal: OOB <=> len>=aplen (aplen>=1, len<=DEST_MAX).
    for vid in h.ORDER:
        d = h.decode_ntf(variants[vid])
        if d["verdict"] in ("oob", "in_range") and d.get("len_byte") is not None:
            rule = (d["oob"] > 0) == (d["len_byte"] >= d["activation_params_len"])
            check("regla len>=aplen %s" % vid, rule)

    # 3. Payload del peer == activation params del NTF (salvo V8).
    for vid in h.ORDER:
        pl = h.peer_payload(vid, variants[vid])
        d = h.decode_ntf(variants[vid])
        if vid == "V8":
            check("V8 sin payload de peer", pl is None)
        else:
            check("peer payload %s" % vid,
                  pl is not None and pl.hex() == d["activation_params_hex"])

    # 4. Guarda de solo lectura: allowlist de lectura, resto rechazado.
    read_apdus = {
        "SELECT": "00a4040007d2760000850101",
        "READ BINARY": "00b0000000",
        "READ RECORD": "00b2010400",
        "GET DATA": "00cb3fff00",
        "GET RESPONSE": "00c0000000",
    }
    for name, hx in read_apdus.items():
        cls, _ = h.classify_apdu(bytes.fromhex(hx))
        check("lectura permitida: %s" % name, cls == "READ")
    write_apdus = {
        "UPDATE BINARY": "00d600000141424344",
        "WRITE BINARY": "00d000000141424344",
        "UPDATE RECORD": "00dc01040041424344",
        "APPEND RECORD": "00e200000441424344",
        "ERASE BINARY": "000e000000",
        "PUT DATA": "00da0100024142",
        "ENVELOPE": "00c200000441424344",
        "INS desconocido": "00ff000000",
    }
    for name, hx in write_apdus.items():
        cls, _ = h.classify_apdu(bytes.fromhex(hx))
        check("escritura rechazada: %s" % name, cls in ("WRITE", "OTHER"))

    # 5. El peer rechaza escrituras y sigue leyendo despues.
    for vid in ("V1", "V3", "V7"):
        peer = h.ReadOnlyPeer(vid, variants[vid])
        peer.activate()
        r = peer.handle_apdu(bytes.fromhex("00b0000000"))
        check("peer %s READ BINARY OK" % vid, r == h.NDEF_READONLY_MSG + h.SW_OK)
        r = peer.handle_apdu(bytes.fromhex("00d600000141424344"))
        check("peer %s UPDATE BINARY rechazado" % vid, r == h.SW_FUNC_NOT_SUPPORTED)
        r = peer.handle_apdu(bytes.fromhex("00b0000000"))
        check("peer %s READ tras rechazo OK" % vid, r == h.NDEF_READONLY_MSG + h.SW_OK)
        n_ref = sum(1 for e in peer.log if "REFUSED" in e)
        check("peer %s registro REFUSED" % vid, n_ref >= 1)

    # 6. CLI: validate / list / payloads / simulate / proxmark.
    rc, out, _ = run_cli("validate")
    check("CLI validate exit 0", rc == 0)
    check("CLI validate 13/13", "13/13 coinciden" in out)
    rc, out, _ = run_cli("list")
    check("CLI list exit 0", rc == 0 and "V11" in out)
    rc, out, _ = run_cli("simulate", "--variant", "V1")
    check("CLI simulate V1 exit 0", rc == 0 and "nunca escribio" in out)
    rc, out, _ = run_cli("simulate", "--variant", "V7")
    check("CLI simulate V7 exit 0", rc == 0)
    rc, out, _ = run_cli("proxmark", "--out",
                         os.path.join(HERE, "nfc1_pm3.txt"))
    check("CLI proxmark exit 0", rc == 0)
    check("CLI proxmark script existe",
          os.path.exists(os.path.join(HERE, "nfc1_pm3.txt")))
    # 7. Ninguna variante de escritura en el frames JSON.
    import json
    with open(os.path.join(HERE, "nfc1_frames.json")) as f:
        data = json.load(f)
    kinds = {v["kind"] for v in data["variants"]}
    check("sin variantes de escritura en frames",
          kinds <= {"trigger", "control"})
    check("13 variantes en frames", len(data["variants"]) == 13)
    print()
    if FAILURES:
        print("FALLOS: %d (%s)" % (len(FAILURES), ", ".join(FAILURES)))
        return 1
    print("TODO VERDE.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
