#!/usr/bin/env python3
"""Genera nfc1_frames.json a partir del init de QEMU (fuente de verdad).
No transcribe a mano: extrae los 13 NTFs del initramfs y los decodifica
con la misma logica del handler 6.1.182 (ntf.c).
Uso: python3 gen_frames.py
"""
import json, re, os

HERE = os.path.dirname(os.path.abspath(__file__))
INIT = os.path.expanduser("~/workspace/caza-50/work/r6-nfc1-qemu/initramfs/init")

# DEST_MAX por (iface, mode), segun ntf.c 6.1.182
def dest_max(iface, mode):
    if iface == 0x02 and mode == 0x00:  # ISO-DEP NFC-A
        return 20, "iso_dep_nfca_rats_res"
    if iface == 0x02 and mode == 0x01:  # ISO-DEP NFC-B
        return 50, "iso_dep_nfcb_attrib_res"
    if iface == 0x03 and mode in (0x00, 0x02):  # NFC-DEP poll
        return 62, "nfc_dep_poll_atr_res"
    if iface == 0x03 and mode in (0x80, 0x82):  # NFC-DEP listen
        return 62, "nfc_dep_listen_atr_req"
    return 0, "unknown"

MODE_NAME = {0x00: "NFC-A passive poll", 0x01: "NFC-B passive poll",
             0x02: "NFC-F passive poll", 0x80: "NFC-A passive listen",
             0x82: "NFC-F passive listen"}
IFACE_NAME = {0x02: "ISO-DEP", 0x03: "NFC-DEP", 0x00: "FRAME"}

def decode(ntf):
    """Decodifica un NTF completo (con header NCI de 3 bytes).
    Devuelve dict con los campos del handler. Sigue ntf.c 6.1.182."""
    assert ntf[0] == 0x61 and ntf[1] == 0x05, "no es RF_INTF_ACTIVATED_NTF"
    plen_hdr = ntf[2]
    p = ntf[3:]  # payload entregado (el largo entregado manda, no plen)
    d = {"plen_header": plen_hdr, "plen_delivered": len(p)}
    if len(p) < 7:
        d["stage"] = "rejected_short_header"
        d["verdict"] = "rejected"
        return d
    d["rf_discovery_id"] = p[0]
    d["rf_interface"] = p[1]
    d["rf_protocol"] = p[2]
    d["activation_rf_tech_and_mode"] = p[3]
    d["max_data_pkt_payload_size"] = p[4]
    d["initial_num_credits"] = p[5]
    d["rf_tech_specific_params_len"] = p[6]
    tech_len = p[6]
    d["iface_name"] = IFACE_NAME.get(p[1], "?")
    d["mode_name"] = MODE_NAME.get(p[3], "0x%02x" % p[3])
    # Guarda de tech params (rf_params extractors): el extractor solo se
    # llama si tech_len>0. NFC-A poll exige >=2 (sens_res). tech_len==0
    # salta el extractor sin error.
    if tech_len > 0 and p[3] == 0x00 and tech_len < 2:
        d["stage"] = "rejected_tech_params"
        d["verdict"] = "rejected"
        d["reject_reason"] = "NFC-A poll rf_params exige tech_len>=2 (sens_res); tech_len=%d" % tech_len
        return d
    off = 7 + tech_len
    if len(p) < off + 4:
        d["stage"] = "rejected_short_tail"
        d["verdict"] = "rejected"
        return d
    d["data_exch_rf_tech_and_mode"] = p[off]
    d["data_exch_tx_bit_rate"] = p[off+1]
    d["data_exch_rx_bit_rate"] = p[off+2]
    aplen = p[off+3]
    d["activation_params_len"] = aplen
    act = p[off+4:off+4+aplen]
    d["activation_params_hex"] = act.hex()
    if aplen == 0:
        d["stage"] = "skipped_aplen0"
        d["verdict"] = "skipped"
        d["len_byte"] = None; d["copy"] = 0; d["remain"] = 0; d["oob"] = 0
        return d
    if len(act) < aplen:
        d["stage"] = "rejected_short_act"
        d["verdict"] = "rejected"
        return d
    lb = act[0]
    dmax, kind = dest_max(p[1], p[3])
    d["extractor"] = kind
    d["dest_max"] = dmax
    d["len_byte"] = lb
    d["copy"] = min(lb, dmax)
    d["remain"] = aplen - 1
    d["oob"] = d["copy"] - d["remain"]
    d["verdict"] = "oob" if d["oob"] > 0 else "in_range"
    d["stage"] = "extracted"
    return d

# Metadatos por variante (del veredicto R6; la decodificacion los verifica)
META = {
 "V0":  dict(name="control bien formado (selftest)", kind="control",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="ATS bien formado; en rango. Control positivo."),
 "V1":  dict(name="t1 ISO-DEP NFC-A", kind="trigger",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="OOB 20. Caso principal T1."),
 "V2":  dict(name="t3 ISO-DEP NFC-B", kind="trigger",
             peer_role="ISO-DEP tag NFC-B (poll)", peer_field="attrib_res",
             note="OOB 50. Caso T3."),
 "V3":  dict(name="t2 NFC-DEP poll", kind="trigger",
             peer_role="NFC-DEP target (poll)", peer_field="atr_res",
             note="OOB 62. Caso T2."),
 "V3-retry": dict(name="t2 NFC-DEP poll (reintento)", kind="trigger",
             peer_role="NFC-DEP target (poll)", peer_field="atr_res",
             note="Repite V3: repetibilidad del disparo."),
 "V4":  dict(name="frontera aplen=2", kind="trigger",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="OOB 19. Frontera CBMC B_APLEN2."),
 "V5":  dict(name="control aplen=21", kind="control",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="En rango (len<=aplen-1). Control C1."),
 "V6":  dict(name="control len=0", kind="control",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="Sin copia. Control C2."),
 "V7":  dict(name="minimo OOB", kind="trigger",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="OOB 1. Minimo posible (CBMC B_MIN1)."),
 "V8":  dict(name="tech params cortos", kind="control",
             peer_role="N/A (control de handler)", peer_field=None,
             peer_deliverable=False,
             note="tech_len=1 < 2: el handler rechaza en -EINVAL antes de activation params. Control de guarda; NO es un disparo del peer (los tech params vienen del anti-colision, no de una respuesta del peer)."),
 "V9":  dict(name="plen miente (5)", kind="trigger",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="Header plen=5 pero se entregan 12 B; manda el largo entregado. OOB 20. La mentira de plen es propiedad del transporte NCI (la pone el NFCC), no del peer; el payload del peer es el mismo que V1."),
 "V10": dict(name="aplen=0", kind="control",
             peer_role="ISO-DEP tag NFC-A (poll)", peer_field="ats",
             note="aplen=0 salta la extraccion. Control."),
 "V11": dict(name="NFC-DEP listen", kind="trigger",
             peer_role="NFC-DEP initiator (el peer sondea, el G85 escucha)", peer_field="atr_req",
             note="OOB 62 en la rama listen. Requiere el G85 en modo escucha NFC-DEP (P2P), no en polling."),
}

def main():
    txt = open(INIT).read()
    frames = {}
    for m in re.finditer(r'sending (V\d+(?:-retry)?)\s*"\s*\n?printf \'([^\']+)\'', txt):
        name, esc = m.group(1), m.group(2)
        ntf = bytes.fromhex(esc.replace('\\x', ''))
        frames[name] = ntf
    order = ["V0","V1","V2","V3","V3-retry","V4","V5","V6","V7","V8","V9","V10","V11"]
    out = {"cve": "CVE-2026-80796", "kernel": "6.1.182 (android14-6.1-2026-12)",
           "handler": "nci_rf_intf_activated_ntf_packet (net/nfc/nci/ntf.c)",
           "rule": "con aplen>=1, OOB <=> len_byte>=aplen (copy=min(len_byte,DEST_MAX), remain=aplen-1)",
           "source": "initramfs QEMU R6 (13 envios, corrida 2 definitiva)",
           "variants": []}
    for vid in order:
        ntf = frames[vid]
        dec = decode(ntf)
        meta = META[vid]
        # payload del peer = los activation params (lo que el peer responde)
        peer_hex = dec.get("activation_params_hex")
        peer_deliv = meta.get("peer_deliverable", True)
        v = {"id": vid, "name": meta["name"], "kind": meta["kind"],
             "ntf_hex": ntf.hex(), "ntf_len": len(ntf),
             "decoded": dec, "peer_role": meta["peer_role"],
             "peer_field": meta["peer_field"],
             "peer_payload_hex": peer_hex if peer_deliv else None,
             "peer_deliverable": peer_deliv,
             "note": meta["note"]}
        out["variants"].append(v)
    with open(os.path.join(HERE, "nfc1_frames.json"), "w") as f:
        json.dump(out, f, indent=2)
    # resumen de verificacion
    for v in out["variants"]:
        d = v["decoded"]
        print("%-8s %-28s verdict=%-9s aplen=%s len=%s copy=%s remain=%s oob=%s" % (
            v["id"], v["name"], d.get("verdict"), d.get("activation_params_len"),
            d.get("len_byte"), d.get("copy"), d.get("remain"), d.get("oob")))
    print("OK -> nfc1_frames.json (%d variantes)" % len(out["variants"]))

if __name__ == "__main__":
    main()
