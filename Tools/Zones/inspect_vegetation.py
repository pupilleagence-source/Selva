"""Inventaire des maillages de vegetation des zones : Nanite oui/non, triangles, materiaux masques ou qui ondulent (WPO).
Usage : Tools/Zones/ue_script.ps1 inspect_vegetation.py   (journal : %TEMP%/selva_zones_inspect_vegetation.log)"""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zones_vegetation as zv  # noqa: E402

for nom, f in sorted(zv.familles().items()):
    for m in f[0]:
        if not m:
            continue
        ns = m.get_editor_property("nanite_settings")
        mats = []
        for sm in m.get_editor_property("static_materials"):
            mi = sm.material_interface
            if mi is None:
                continue
            base = mi.get_base_material()
            blend = str(base.get_editor_property("blend_mode")).split(".")[-1] if base else "?"
            mats.append("%s(%s)" % (mi.get_name(), blend))
        unreal.log("[Zones] veg %-14s %-40s nanite=%s ombre=%s tris=%d %s" % (
            nom, m.get_name(), ns.enabled, f[5], m.get_num_triangles(0), " ".join(mats)))
