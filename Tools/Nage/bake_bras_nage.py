# Fabrique les boucles des bras de nage en vue subjective (/Game/Animations/Nage/AS_BrasNage_*).
# Les clés du geste sont en C++ (Source/Selva/SelvaSwimArms.cpp) : après une modification, compiler puis
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=<ce fichier> -unattended -nullrhi
import unreal
seqs = unreal.SelvaEditorTools.bake_swim_arm_anims("/Game/Animations/Nage", "/Game/Survival_Character/Meshes/SK_Survival_Character.SK_Survival_Character")
for s in seqs:
    ok = unreal.EditorAssetLibrary.save_loaded_asset(s, False)
    unreal.log("[BrasNage] %s enregistrée=%s durée=%.3f" % (s.get_path_name(), ok, s.get_play_length()))
